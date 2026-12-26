# -*- coding: utf-8 -*-
"""Tests du Remote Script avec un faux Live : python3 Tests/test_bridge.py"""
import json
import os
import shutil
import sys
import tempfile
import time
import types
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "Ableton", "DovakyBeat"))
import jobs  # noqa: E402


class FakeEnvelope(object):
    def __init__(self):
        self.steps = []

    def insert_step(self, time, length, value):
        self.steps.append((time, length, value))

    def value_at(self, time):
        value = None
        for start, length, v in self.steps:   # la derniere marche posee l'emporte
            if start <= time < start + length:
                value = v
        return value


class FakeClip(object):
    def __init__(self, length):
        self.length = length
        self.name = ""
        self.notes = None
        self.envelopes = {}

    def set_notes(self, notes):
        self.notes = list(notes)

    def automation_envelope(self, param):
        return self.envelopes.get(id(param))

    def create_automation_envelope(self, param):
        self.envelopes[id(param)] = FakeEnvelope()
        return self.envelopes[id(param)]

    def envelope_for(self, param):
        return self.envelopes.get(id(param))


class FakeLiveParam(object):
    def __init__(self, name, low, high, value, items=None, display=None):
        self.name = name
        self.min, self.max, self.value = low, high, value
        self.default_value = value
        self.is_quantized = bool(items) or (name in ("Device On",))
        self._items = items or []
        self._display = display or (lambda v: "%.2f" % v)

    @property
    def value_items(self):
        if not self.is_quantized:   # comme Live : RuntimeError sur un parametre continu
            raise RuntimeError("Only quantized parameters have value items")
        return self._items

    def str_for_value(self, v):
        return self._display(v)


def hz_display(v):
    # 0..1 en echelle log de 20 Hz a 20 kHz, comme un bouton de frequence
    hz = 20.0 * (1000.0 ** v)
    return "%.2f kHz" % (hz / 1000.0) if hz >= 1000.0 else "%d Hz" % int(round(hz))


def seconds_display(v):
    s = 0.2 * (300.0 ** v)   # 200 ms .. 60 s
    return "%d ms" % int(round(s * 1000)) if s < 1.0 else "%.2f s" % s


class FakeEffect(object):
    def __init__(self, browser_name):
        self.name = browser_name
        if browser_name == "Auto Filter":
            self.class_name = "AutoFilter"
            self.parameters = [FakeLiveParam("Device On", 0, 1, 1),
                               FakeLiveParam("Filter Type", 0, 3, 0, ["Lowpass", "Highpass", "Bandpass", "Notch"]),
                               FakeLiveParam("Frequency", 0.0, 1.0, 0.8, display=hz_display),
                               FakeLiveParam("Resonance", 0.0, 1.0, 0.2)]
        elif browser_name == "Utility":
            self.class_name = "StereoGain"
            self.parameters = [FakeLiveParam("Device On", 0, 1, 1),
                               FakeLiveParam("Gain", -100.0, 35.0, 0.0, display=lambda v: "-inf dB" if v <= -100 else "%.1f dB" % v),
                               FakeLiveParam("Mute", 0, 1, 0, ["Off", "On"])]
        else:
            self.class_name = "Reverb"
            self.parameters = [FakeLiveParam("Device On", 0, 1, 1),
                               FakeLiveParam("Decay Time", 0.0, 1.0, 0.5, display=seconds_display),
                               FakeLiveParam("Dry/Wet", 0.0, 1.0, 0.5)]


class FakeSlot(object):
    def __init__(self):
        self.clip = None

    @property
    def has_clip(self):
        return self.clip is not None

    def create_clip(self, length):
        self.clip = FakeClip(length)

    def delete_clip(self):
        self.clip = None


class FakeAudioClip(object):
    """Clip audio de Live 12 : Live devine le tempo a l'import (ici, deux fois trop lent)."""

    def __init__(self, path, seconds=2.0, guessed_beats=8.0):
        self.file_path = path
        self.name = os.path.splitext(os.path.basename(path))[0]
        self.warping = False
        self.warp_mode = 4
        self.start_marker = 0.0
        self.warp_markers = [types.SimpleNamespace(beat_time=0.0, sample_time=0.0),
                             types.SimpleNamespace(beat_time=guessed_beats, sample_time=seconds)]
        self.gain = 0.4
        self.pitch_coarse = 0
        self.looping = True
        self.loop_start = 0.0
        self.loop_end = guessed_beats
        self.envelopes = {}

    @property
    def end_marker(self):
        return self.warp_markers[-1].beat_time

    @end_marker.setter
    def end_marker(self, value):
        if value > self.end_marker + 1e-6:
            raise RuntimeError("marker after the end of the sample")

    def move_warp_marker(self, beat_time, distance):
        for marker in self.warp_markers:
            if abs(marker.beat_time - beat_time) < 1e-9:
                marker.beat_time += distance
                return
        raise RuntimeError("no warp marker there")

    @property
    def gain_display_string(self):
        return "%.1f dB" % ((self.gain - 0.4) * 40.0)   # 0.4 -> 0 dB, 1.0 -> +24 dB

    def automation_envelope(self, param):
        return self.envelopes.get(id(param))

    def create_automation_envelope(self, param):
        self.envelopes[id(param)] = FakeEnvelope()
        return self.envelopes[id(param)]


class FakeSlot12(FakeSlot):
    def create_audio_clip(self, path):
        self.clip = FakeAudioClip(path)


class FakeSample(object):
    """Sample d'un Simpler (Live 11 et plus) : marqueurs et tranches en echantillons."""

    def __init__(self, path, length=48000):
        self.file_path = path
        self.length = length
        self._start = 0
        self._end = length - 1
        self.warping = True
        self.slicing_style = 0
        self.slices = [0]

    # Comme Live : un marqueur hors du sample (la fin vaut au plus length - 1) ou un debut apres la fin est refuse
    @property
    def start_marker(self):
        return self._start

    @start_marker.setter
    def start_marker(self, frame):
        if frame < 0 or frame >= self.length or frame >= self._end:
            raise RuntimeError("Cannot set marker outside of the sample")
        self._start = frame

    @property
    def end_marker(self):
        return self._end

    @end_marker.setter
    def end_marker(self, frame):
        if frame <= self._start or frame >= self.length:
            raise RuntimeError("Cannot set marker outside of the sample")
        self._end = frame

    def clear_slices(self):
        self.slices = [0]

    def insert_slice(self, frame):
        self.slices.append(frame)


def ms_display(v):
    return "%.2f ms" % v if v < 1000.0 else "%.2f s" % (v / 1000.0)


class FakeDevice(object):
    def __init__(self, path):
        self.class_name = "OriginalSimpler"
        self.name = "Simpler"
        self.sample = FakeSample(path) if path else None
        self.playback_mode = 0
        self.slicing_playback_mode = 0
        self.retrigger = False
        # Volume du Simpler : -36 .. +6 dB, -12 dB par defaut (comme dans Live)
        self.parameters = [FakeLiveParam("Device On", 0, 1, 1), FakeLiveParam("Transpose", -48.0, 48.0, 0.0),
                           FakeLiveParam("Volume", -36.0, 6.0, -12.0, display=lambda v: "%.1f dB" % v),
                           FakeLiveParam("Detune", -50.0, 50.0, 0.0),
                           FakeLiveParam("Fade In", 0.0, 2000.0, 0.0, display=ms_display),
                           FakeLiveParam("Fade Out", 0.0, 2000.0, 0.1, display=ms_display),
                           FakeLiveParam("Trigger Mode", 0, 1, 0, ["Trigger", "Gate"]),
                           FakeLiveParam("Ve Attack", 0.1, 20000.0, 0.1, display=ms_display),
                           FakeLiveParam("Ve Sustain", 0.0, 1.0, 0.5),
                           FakeLiveParam("Ve Release", 0.0, 20000.0, 50.0, display=ms_display),
                           FakeLiveParam("S Loop On", 0, 1, 1, ["Off", "On"]),
                           FakeLiveParam("Vol < Vel", 0.0, 1.0, 0.35)]

    def param(self, name):
        return [p for p in self.parameters if p.name == name][0]


class FakeParam(object):
    min, max, value = 0.0, 1.0, 0.85

    def str_for_value(self, v):
        # approximation lineaire suffisante pour le test : 0.85 -> 0 dB, 1.0 -> +6 dB (maximum du fader)
        return "%.1f dB" % ((v - 0.85) * 40.0)


class FakeTrack(object):
    def __init__(self, name=""):
        self.name = name
        self.color = 0
        self.devices = []
        self.clip_slots = [FakeSlot() for _ in range(8)]
        self.mixer_device = types.SimpleNamespace(volume=FakeParam())

    def delete_device(self, index):
        del self.devices[index]


class FakeTrack12(FakeTrack):
    """Live 12.1 et plus : insertion directe des devices, clips audio."""

    def __init__(self, name=""):
        FakeTrack.__init__(self, name)
        self.clip_slots = [FakeSlot12() for _ in range(8)]

    def insert_device(self, name):
        device = FakeDevice(None) if name == "Simpler" else FakeEffect(name)
        if name == "Simpler":
            device.replace_sample = lambda path: setattr(device, "sample", FakeSample(path))
        self.devices.append(device)
        return device


class FakeAudioTrack(FakeTrack12):
    has_midi_input = False


class FakeSong(object):
    def __init__(self, track_class=FakeTrack):
        self.track_class = track_class
        self.tracks = [track_class("Dovaky Beat"), track_class("Bass")]
        self.scenes = [types.SimpleNamespace(name="s%d" % i) for i in range(3)]
        self.view = types.SimpleNamespace(selected_track=self.tracks[0], selected_scene=self.scenes[1])
        self.signature_numerator = 4
        self.signature_denominator = 4
        self.current_song_time = 0.0

    def create_midi_track(self, index):
        self.tracks.insert(index, self.track_class())

    def create_audio_track(self, index):
        self.tracks.insert(index, FakeAudioTrack())

    def create_scene(self, index):
        self.scenes.insert(index, types.SimpleNamespace(name=""))
        for track in self.tracks:
            track.clip_slots.insert(index, FakeSlot())
        return self.scenes[index]


class FakeItem(object):
    def __init__(self, name, path=None, children=None):
        self.name = name
        self.path = path
        self._children = children or []
        self.is_loadable = path is not None

    @property
    def children(self):
        return list(self._children)


class FakeBrowser(object):
    """Simule l'indexation de Live : la User Library n'est visible qu'apres quelques ticks."""

    def __init__(self, library_dir, delay_calls, song):
        self.library_dir = library_dir
        self.calls = 0
        self.delay_calls = delay_calls
        self.song = song

    def _scan(self, path):
        items = []
        for name in sorted(os.listdir(path)):
            full = os.path.join(path, name)
            if os.path.isdir(full):
                items.append(FakeItem(name, None, self._scan(full)))
            else:
                items.append(FakeItem(name, full))
        return items

    @property
    def user_library(self):
        self.calls += 1
        if self.calls < self.delay_calls:
            return FakeItem("User Library", None, [])
        return FakeItem("User Library", None, self._scan(self.library_dir))

    @property
    def audio_effects(self):
        # Live 12 range les effets par familles
        return FakeItem("Audio Effects", None, [
            FakeItem("Dynamics", None, [FakeItem("Compressor", "effect:Compressor")]),
            FakeItem("EQ & Filters", None, [FakeItem("Auto Filter", "effect:Auto Filter")]),
            FakeItem("Reverb & Delay", None, [FakeItem("Reverb", "effect:Reverb")])])

    def load_item(self, item):
        track = self.song.view.selected_track
        if item.path.startswith("effect:"):
            track.devices.append(FakeEffect(item.path[len("effect:"):]))
        else:
            track.devices.append(FakeDevice(item.path))


class FakePluginDevice(object):
    """Un plug-in charge dans Live (VST3 / AU)."""

    def __init__(self, name):
        self.class_name = "PluginDevice"
        self.name = name
        self.parameters = [FakeLiveParam("Device On", 0, 1, 1)]


class FakeSamplerBrowser(FakeBrowser):
    """Navigateur avec le Dovaky Sampler dans les plug-ins. Le plugin charge prend le reglage depose
    ("sampler.claim") apres "claim_delay" ticks, sauf s'il est d'une version qui ne le fait pas."""

    installed = True
    claims = True

    def __init__(self, library_dir, delay_calls, song, jobs_dir):
        FakeBrowser.__init__(self, library_dir, delay_calls, song)
        self.jobs_dir = jobs_dir
        self.patches = []

    @property
    def plugins(self):
        if not self.installed:
            return FakeItem("Plug-ins", None, [FakeItem("VST3", None, [])])
        sampler = FakeItem("Dovaky Sampler", "plugin:Dovaky Sampler")
        return FakeItem("Plug-ins", None, [FakeItem("Audio Units", None, [FakeItem("Dovaky", None, [sampler])]),
                                           FakeItem("VST3", None, [FakeItem("Dovaky", None, [sampler])])])

    def load_item(self, item):
        if not item.path.startswith("plugin:"):
            return FakeBrowser.load_item(self, item)
        self.song.view.selected_track.devices.append(FakePluginDevice(item.path[len("plugin:"):]))
        claim = os.path.join(self.jobs_dir, "sampler.claim")
        if self.claims and os.path.exists(claim):
            with open(claim) as handle:
                self.patches.append(json.load(handle))
            os.remove(claim)
            with open(os.path.join(self.jobs_dir, "sampler.answer"), "w") as handle:
                json.dump({"ok": True, "message": "", "uid": "uid-new"}, handle)


class BridgeTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.jobs_dir = os.path.join(self.tmp, "Jobs")
        self.library = os.path.join(self.tmp, "User Library")
        self.export = os.path.join(self.tmp, "Exports", "Beat 1")
        for d in (self.jobs_dir, self.library, self.export):
            os.makedirs(d)

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def _write_job(self, target="session", buildup=None, job_id="123-abc", folder="Beat 1", names=("Kick", "Clap", "Hat"),
                   mode=None, links=None, samples=None, notes=None, simpler=None, sampler=None, states=None):
        tracks = []
        export = os.path.join(self.tmp, "Exports", folder)
        if not os.path.isdir(export):
            os.makedirs(export)
        for lane, (name, volume) in enumerate((n, -6.0 if n == "Clap" else 0.0) for n in names):
            sample = os.path.join(export, (samples or {}).get(name, "%s - test.wav" % name))
            with open(sample, "wb") as handle:
                handle.write(b"RIFF")
            spec = {"name": name, "color": 0xff5a36, "sample": sample, "sampleName": os.path.basename(sample),
                    "volumeDb": volume, "lane": lane,
                    "notes": (notes or {}).get(name, [[60, 0.0, 0.25, 127], [60, 1.0, 0.25, 100]])}
            if links and name in links:
                spec["link"] = links[name]
            if name == "Drums":   # mode loop : Simpler en Slicing, une note par 1/16 qui joue
                spec["simpler"] = {"mode": "slicing", "transpose": 0, "firstNote": 36,
                                   "slices": [k * 3000 for k in range(16)]}
                spec["notes"] = [[36 + k, k * 0.25, 0.25, 127] for k in range(16) if k % 4 != 0]
            else:
                spec["simpler"] = (simpler or {}).get(name, {"mode": "one-shot", "transpose": 0, "start": 0, "end": -1,
                                                              "attackMs": 0, "fadeOutMs": 0})
            if sampler and name in sampler:
                spec["instrument"] = "sampler"
                spec["sampler"] = dict(sampler[name], sample=sample)
                spec["state"] = (states or {}).get(name, {"source": "/lib/test.wav", "tune": 0.0, "volume": -4.5})
            if buildup:
                spec["buildupRole"] = {"Kick": "cut", "Snare": "roll"}.get(name, "keep")
            tracks.append(spec)
        job = {"version": 1, "id": job_id, "folderName": folder, "bpm": 128,
               "lengthBeats": buildup * 4.0 if buildup else 16.0, "target": target, "tracks": tracks}
        if buildup:
            job["buildup"] = {"bars": buildup, "effects": ["filter", "reverb", "pitch", "roll"]}
        if mode:
            job["mode"] = mode
        with open(os.path.join(self.jobs_dir, "%s.json" % job_id), "w") as handle:
            json.dump(job, handle)

    def _run(self, delay_calls=5, target="session", song=None, browser=FakeBrowser, on_tick=None, **job):
        self._write_job(target, **job)
        job_id = job.get("job_id", "123-abc")
        data, working = jobs.pick_next_job(self.jobs_dir)
        self.assertTrue(working.endswith(".working"))
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "%s.json" % job_id)))

        song = song or FakeSong()
        app = types.SimpleNamespace(browser=browser(self.library, delay_calls, song, self.jobs_dir) if browser is not FakeBrowser
                                    else FakeBrowser(self.library, delay_calls, song))
        self.browser = app.browser
        live = types.SimpleNamespace(Clip=types.SimpleNamespace())  # pas de MidiNoteSpecification -> set_notes
        runner = jobs.JobRunner(song, app, live, data, working, self.library, log=lambda m: None)
        ticks = 0
        for _ in runner.steps():
            ticks += 1
            self.assertLess(ticks, 1000)
            if on_tick:
                on_tick()
        runner.succeed()
        return song, runner

    def test_creates_three_simpler_tracks_with_clips(self):
        song, runner = self._run()
        names = [t.name for t in song.tracks]
        self.assertEqual(names, ["Dovaky Beat", "Kick", "Clap", "Hat", "Bass"])

        for track in song.tracks[1:4]:
            clip = track.clip_slots[1].clip  # scene selectionnee
            self.assertIsNotNone(clip)
            self.assertEqual(clip.length, 16.0)
            self.assertEqual(clip.notes[0], (60, 0.0, 0.25, 127, False))
            self.assertEqual(len(track.devices), 1)
            self.assertEqual(track.devices[0].playback_mode, jobs.SIMPLER_ONE_SHOT)
            self.assertTrue(track.devices[0].sample.file_path.startswith(os.path.join(self.library, "Dovaky Beat", "Beat 1")))
            # Le fader reste a 0 dB : le volume du plugin est dans le Simpler (gain unite a 0 dB, pas -12 dB)
            self.assertAlmostEqual(jobs._parse_db(track.mixer_device.volume.str_for_value(
                track.mixer_device.volume.value)), 0.0, places=1)

        self.assertAlmostEqual(song.tracks[1].devices[0].param("Volume").value, 0.0, places=1)
        self.assertAlmostEqual(song.tracks[2].devices[0].param("Volume").value, -6.0, places=1)
        self.assertEqual(runner.instruments_loaded, 3)

        with open(os.path.join(self.jobs_dir, "123-abc.result.json")) as handle:
            result = json.load(handle)
        self.assertTrue(result["ok"])
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "123-abc.working")))

    def test_volume_and_normalization_go_to_the_simpler(self):
        """Meme volume que le plugin : volume de la piste + normalisation dans le Simpler, le fader a 0 dB
        (il ne prend que ce qui depasse le maximum du Simpler, +6 dB)."""
        self._write_job()
        path = os.path.join(self.jobs_dir, "123-abc.json")
        with open(path) as handle:
            job = json.load(handle)
        job["tracks"][0]["gainDb"] = -9.0     # Kick : 0 dB - 9 dB de normalisation
        job["tracks"][1]["gainDb"] = 4.0      # Clap : -6 dB + 4 dB
        job["tracks"][2]["gainDb"] = 10.0     # Hat : +10 dB -> +6 dans le Simpler (maximum), +4 sur le fader
        with open(path, "w") as handle:
            json.dump(job, handle)
        data, working = jobs.pick_next_job(self.jobs_dir)
        song = FakeSong()
        app = types.SimpleNamespace(browser=FakeBrowser(self.library, 5, song))
        runner = jobs.JobRunner(song, app, types.SimpleNamespace(Clip=types.SimpleNamespace()), data, working,
                                self.library, log=lambda m: None)
        for _ in runner.steps():
            pass
        kick, clap, hat = song.tracks[1:4]
        fader = lambda t: jobs._parse_db(t.mixer_device.volume.str_for_value(t.mixer_device.volume.value))
        self.assertAlmostEqual(kick.devices[0].param("Volume").value, -9.0, places=1)
        self.assertAlmostEqual(fader(kick), 0.0, places=1)
        self.assertAlmostEqual(clap.devices[0].param("Volume").value, -2.0, places=1)
        self.assertAlmostEqual(fader(clap), 0.0, places=1)
        self.assertAlmostEqual(hat.devices[0].param("Volume").value, 6.0, places=1)
        self.assertAlmostEqual(fader(hat), 4.0, delta=0.6)
        self.assertEqual(runner.warnings, [])

    def test_an_error_on_one_track_does_not_stop_the_others(self):
        """Live refuse un reglage du Simpler du kick : les autres pistes ont quand meme leur Simpler et leur volume."""
        class Refusing(object):
            def __init__(self, inner):
                object.__setattr__(self, "_inner", inner)

            def __getattr__(self, name):
                return getattr(self._inner, name)

            def __setattr__(self, name, value):
                if name == "playback_mode":
                    raise RuntimeError("boom")
                setattr(self._inner, name, value)

        class Track12Faulty(FakeTrack12):
            def insert_device(self, name):
                device = FakeTrack12.insert_device(self, name)
                if self.name == "Kick":
                    self.devices[-1] = Refusing(device)
                    device = self.devices[-1]
                return device

        original = jobs.JobRunner._set_transpose

        def exploding(runner, simpler, semitones):
            if getattr(simpler, "_inner", None) is not None:
                raise RuntimeError("Live a refuse")
            return original(runner, simpler, semitones)

        jobs.JobRunner._set_transpose = exploding
        try:
            song, runner = self._run(song=FakeSong(Track12Faulty))
        finally:
            jobs.JobRunner._set_transpose = original
        kick, clap, hat = song.tracks[1:4]
        for track in (clap, hat):
            self.assertEqual(len(track.devices), 1)
            self.assertIsNotNone(track.devices[0].sample)
        self.assertAlmostEqual(clap.devices[0].param("Volume").value, -6.0, places=1)
        self.assertAlmostEqual(kick.devices[0].param("Volume").value, 0.0, places=1)   # niveaux quand meme poses
        self.assertTrue(any(w.startswith("Kick: Live a refuse") for w in runner.warnings), runner.warnings)
        self.assertEqual(runner.instruments_loaded, 2)

    def test_simpler_appearing_one_tick_later(self):
        """insert_device peut rendre None et le Simpler n'apparaitre qu'un peu plus tard."""
        class LateTrack(FakeTrack12):
            def insert_device(self, name):
                FakeTrack12.insert_device(self, name)
                return None

        song, runner = self._run(song=FakeSong(LateTrack))
        for track in song.tracks[1:4]:
            self.assertEqual(len(track.devices), 1)
            self.assertIsNotNone(track.devices[0].sample)
        self.assertEqual(runner.instruments_loaded, 3)

    def test_shape_and_tuning_go_to_the_simpler(self):
        shaped = {"mode": "one-shot", "transpose": -2.3, "start": 480, "end": 12480, "attackMs": 5.0, "fadeOutMs": 60.0}
        song, runner = self._run(song=FakeSong(FakeTrack12), simpler={"Kick": shaped})
        kick, clap = song.tracks[1], song.tracks[2]
        simpler = kick.devices[0]
        self.assertEqual(simpler.playback_mode, jobs.SIMPLER_ONE_SHOT)
        self.assertEqual((simpler.sample.start_marker, simpler.sample.end_marker), (480, 12480))
        self.assertFalse(simpler.sample.warping)
        self.assertEqual(simpler.param("Transpose").value, -2.0)
        self.assertAlmostEqual(simpler.param("Detune").value, -30.0, places=3)
        self.assertAlmostEqual(simpler.param("Fade In").value, 5.0, delta=0.05)
        self.assertAlmostEqual(simpler.param("Fade Out").value, 60.0, delta=0.05)
        self.assertEqual(simpler.param("Trigger Mode").value, 0)
        self.assertTrue(simpler.retrigger)
        # piste sans forme : sample entier, sans fondu
        plain = clap.devices[0]
        self.assertEqual((plain.sample.start_marker, plain.sample.end_marker), (0, plain.sample.length - 1))
        self.assertEqual(plain.param("Fade Out").value, 0.0)
        self.assertEqual(runner.warnings, [])

    def test_classic_mode_when_notes_hold_the_sound(self):
        """Piste "notes = shape" : Simpler en Classic, la note tient le son, le fondu devient le Release."""
        held = {"mode": "classic", "transpose": 0.0, "start": 240, "end": -1, "attackMs": 2.0, "fadeOutMs": 0.0,
                "releaseMs": 40.0}
        song, runner = self._run(song=FakeSong(FakeTrack12), simpler={"Kick": held},
                                 notes={"Kick": [[60, 0.0, 0.5, 127], [60, 1.0, 0.5, 127]]})
        simpler = song.tracks[1].devices[0]
        self.assertEqual(simpler.playback_mode, jobs.SIMPLER_CLASSIC)
        self.assertEqual((simpler.sample.start_marker, simpler.sample.end_marker), (240, simpler.sample.length - 1))
        self.assertAlmostEqual(simpler.param("Ve Attack").value, 2.0, delta=0.05)
        self.assertAlmostEqual(simpler.param("Ve Release").value, 40.0, delta=0.05)
        self.assertEqual(simpler.param("Ve Sustain").value, 1.0)
        self.assertEqual(simpler.param("S Loop On").value, 0)
        self.assertEqual(simpler.param("Trigger Mode").value, 1, "Gate : la fin de la note coupe le son")
        clip = song.tracks[1].clip_slots[1].clip
        self.assertEqual([n[2] for n in clip.notes], [0.5, 0.5])
        self.assertEqual(runner.warnings, [])

    def test_markers_are_bounded_and_set_in_a_valid_order(self):
        runner = jobs.JobRunner(FakeSong(), None, None, {"id": "x", "tracks": []}, "", self.library, log=lambda m: None)
        sample = FakeSample("k.wav", length=48000)
        self.assertTrue(runner._set_markers(sample, {"start": 0, "end": 12000}))
        self.assertEqual((sample.start_marker, sample.end_marker), (0, 12000))
        # nouveau debut apres l'ancienne fin (piste liee mise a jour) : la fin d'abord
        self.assertTrue(runner._set_markers(sample, {"start": 20000, "end": 30000}))
        self.assertEqual((sample.start_marker, sample.end_marker), (20000, 30000))
        # pas de fin demandee / fin trop loin : derniere image du sample
        self.assertTrue(runner._set_markers(sample, {"start": 100}))
        self.assertEqual((sample.start_marker, sample.end_marker), (100, 47999))
        self.assertTrue(runner._set_markers(sample, {"start": 0, "end": 90000}))
        self.assertEqual(sample.end_marker, 47999)

    def test_continuous_parameters_are_skipped_when_looking_for_a_choice(self):
        device = FakeDevice("k.wav")
        self.assertTrue(jobs._set_choice(device, "gate"))   # Volume, Detune... levent une erreur sur value_items
        self.assertEqual(device.param("Trigger Mode").value, 1)

    def test_soft_notes_make_the_simpler_follow_velocity(self):
        song, runner = self._run(notes={"Kick": [[60, 0.0, 0.25, 127]], "Clap": [[60, 0.0, 0.25, 48]]})
        kick, clap = song.tracks[1], song.tracks[2]
        self.assertEqual(clap.devices[0].param("Vol < Vel").value, 1.0)            # ghost note : volume suit la velocite
        self.assertEqual(clap.clip_slots[1].clip.notes[0][3], 48)
        self.assertEqual(kick.devices[0].param("Vol < Vel").value, 0.35)           # tout a 127 : reglage de Live garde
        self.assertEqual(runner.warnings, [])

    def test_browser_never_indexes_reports_warning(self):
        song, runner = self._run(delay_calls=10 ** 9)
        self.assertEqual(runner.instruments_loaded, 0)
        self.assertEqual(len(runner.warnings), 3)
        self.assertIsNotNone(song.tracks[1].clip_slots[1].clip)

    def test_arrangement_falls_back_to_session_on_old_live(self):
        song, runner = self._run(target="arrangement")
        self.assertIsNotNone(song.tracks[1].clip_slots[1].clip)
        self.assertTrue(any("Arrangement" in w for w in runner.warnings))

    def _beat_then_buildup(self, track_class, bars=8):
        song = FakeSong(track_class)
        self._run(song=song)                                   # le beat : Kick, Clap, Hat
        song, runner = self._run(song=song, buildup=bars, job_id="456-def", folder="Build-up 1",
                                 names=("Kick", "Snare", "Hat"))
        return song, runner

    def _check_buildup(self, song, runner, bars):
        length = bars * 4.0
        names = [t.name for t in song.tracks]
        # Kick et Hat sont repris, la caisse claire (pas dans le beat) est creee apres la piste selectionnee
        self.assertEqual(names, ["Dovaky Beat", "Kick", "Snare", "Clap", "Hat", "Bass"])
        self.assertEqual(len(runner.reused), 2)
        self.assertEqual(len(runner.created), 1)

        # nouvelle scene juste apres la scene selectionnee ; les clips du beat sont intacts
        self.assertEqual(song.scenes[2].name, "Build-up %d bars" % bars)
        kick = song.tracks[1]
        self.assertIsNotNone(kick.clip_slots[1].clip)
        clip = kick.clip_slots[2].clip
        self.assertEqual(clip.length, length)
        self.assertIn("build-up", clip.name)

        # Kick : filtre seulement (pas de reverb sur ce qui se coupe avant le drop)
        self.assertEqual([d.name for d in kick.devices], ["Simpler", jobs.FILTER_DEVICE])
        auto_filter = kick.devices[1]
        kind, freq = auto_filter.parameters[1], auto_filter.parameters[2]
        self.assertEqual(kind.value, 1)                        # Highpass
        self.assertEqual(freq.value, freq.min)                 # transparent hors du build-up
        envelope = clip.envelope_for(freq)
        self.assertIsNotNone(envelope)
        start, peak, end = envelope.value_at(0.0), envelope.value_at(length - 0.2), envelope.value_at(length - 0.01)
        self.assertLess(start, 0.1)
        self.assertIn("kHz", freq.str_for_value(peak))
        self.assertAlmostEqual(jobs._parse_hz(freq.str_for_value(peak)), jobs.FILTER_PEAK_HZ, delta=150)
        self.assertEqual(end, freq.min)                        # tout revient au neutre pour le drop

        # Hat : filtre + reverb qui grossit
        hat = song.tracks[4]
        self.assertEqual([d.name for d in hat.devices], ["Simpler", jobs.FILTER_DEVICE, jobs.REVERB_DEVICE])
        reverb = hat.devices[2]
        decay, wet = reverb.parameters[1], reverb.parameters[2]
        self.assertEqual(wet.value, wet.min)
        hat_clip = hat.clip_slots[2].clip
        wet_env = hat_clip.envelope_for(wet)
        values = [wet_env.value_at(t) for t in (0.0, length / 2, length - 0.2)]
        self.assertTrue(values[0] < values[1] < values[2])
        self.assertAlmostEqual(values[2], jobs.REVERB_WET_PEAK, delta=0.05)
        decay_env = hat_clip.envelope_for(decay)
        self.assertAlmostEqual(jobs._parse_seconds(decay.str_for_value(decay_env.value_at(0.0))), 2.0, delta=0.3)
        self.assertGreater(jobs._parse_seconds(decay.str_for_value(decay_env.value_at(length - 0.2))), 6.0)

        # Snare : roulement dont le pitch monte d'une octave (seconde moitie sur 8 / 16 mesures)
        snare = song.tracks[2]
        transpose = snare.devices[0].parameters[1]
        pitch = snare.clip_slots[2].clip.envelope_for(transpose)
        if bars >= 8:
            self.assertEqual(pitch.value_at(length / 2 - 1.0), 0.0)
        else:
            self.assertLess(pitch.value_at(1.0), 1.5)
        self.assertAlmostEqual(pitch.value_at(length - 0.2), 12.0, delta=0.5)
        self.assertEqual(pitch.value_at(length - 0.01), 0.0)

        self.assertEqual(runner.buildup_tracks, 3)
        self.assertIn("%d-bar build-up" % bars, runner.summary())
        self.assertEqual(runner.warnings, [])

    def test_buildup_with_browser_effects(self):
        song, runner = self._beat_then_buildup(FakeTrack, bars=8)
        self._check_buildup(song, runner, 8)

    def test_buildup_with_insert_device(self):
        song, runner = self._beat_then_buildup(FakeTrack12, bars=4)
        self._check_buildup(song, runner, 4)

    def test_second_buildup_reuses_effects(self):
        song, _ = self._beat_then_buildup(FakeTrack12, bars=16)
        song.view.selected_scene = song.scenes[2]
        song, runner = self._run(song=song, buildup=16, job_id="789-ghi", folder="Build-up 2",
                                 names=("Kick", "Snare", "Hat"))
        self.assertEqual(len(runner.created), 0)
        self.assertEqual(song.scenes[3].name, "Build-up 16 bars")
        hat = song.tracks[4]
        self.assertEqual([d.name for d in hat.devices], ["Simpler", jobs.FILTER_DEVICE, jobs.REVERB_DEVICE])

    def _result(self, job_id):
        with open(os.path.join(self.jobs_dir, "%s.result.json" % job_id)) as handle:
            return json.load(handle)

    def _update_after_beat(self, track_class, links):
        song = FakeSong(track_class)
        self._run(song=song)                                     # beat 1 : Kick, Clap, Hat
        first = self._result("123-abc")
        self.assertEqual([t["name"] for t in first["tracks"]], ["Kick", "Clap", "Hat"])
        self.assertEqual(first["tracks"][0], {"lane": 0, "name": "Kick", "sample": "Kick - test.wav"})
        song, runner = self._run(song=song, job_id="456-def", folder="Beat 2", names=("Kick", "Clap", "Hat", "Perc"),
                                 mode="update", links=links, samples={"Kick": "Kick - new.wav"},
                                 notes={"Kick": [[60, 0.0, 0.25, 127], [60, 2.0, 0.25, 127], [60, 3.0, 0.25, 127]]})
        return song, runner

    def _check_update(self, song, runner):
        names = [t.name for t in song.tracks]
        # pas de nouvelles pistes Kick / Clap / Hat : seule la Perc (sans lien) est creee
        self.assertEqual(names.count("Kick"), 1)
        self.assertEqual(names.count("Perc"), 1)
        self.assertEqual(len(runner.updated), 3)
        self.assertEqual(len(runner.created), 1)
        kick = song.tracks[names.index("Kick")]
        simplers = [d for d in kick.devices if d.class_name == "OriginalSimpler"]
        self.assertEqual(len(simplers), 1)
        self.assertTrue(simplers[0].sample.file_path.endswith("Kick - new.wav"))
        # clip remplace a la meme place (scene 1), avec les nouvelles notes
        clip = kick.clip_slots[1].clip
        self.assertEqual(len(clip.notes), 3)
        self.assertEqual(sum(1 for slot in kick.clip_slots if slot.has_clip), 1)
        result = self._result("456-def")
        self.assertTrue(result["ok"])
        self.assertEqual(result["tracks"][0], {"lane": 0, "name": "Kick", "sample": "Kick - new.wav"})
        self.assertIn("track(s) updated", result["message"])
        self.assertEqual(runner.warnings, [])

    LINKS = {"Kick": {"track": "Kick", "sample": "Kick - test.wav"},
             "Clap": {"track": "Clap", "sample": "Clap - test.wav"},
             "Hat": {"track": "Hat", "sample": "Hat - test.wav"}}

    def test_update_linked_tracks_old_live(self):
        song, runner = self._update_after_beat(FakeTrack, self.LINKS)
        self._check_update(song, runner)

    def test_update_linked_tracks_live12(self):
        song, runner = self._update_after_beat(FakeTrack12, self.LINKS)
        self._check_update(song, runner)
        kick = song.tracks[[t.name for t in song.tracks].index("Kick")]
        self.assertEqual(len(kick.devices), 1)     # replace_sample : meme Simpler

    def test_renamed_linked_track_is_recreated_with_warning(self):
        links = dict(self.LINKS)
        links["Kick"] = {"track": "Kick renomme", "sample": "Kick - test.wav"}
        song, runner = self._update_after_beat(FakeTrack, links)
        self.assertEqual([t.name for t in song.tracks].count("Kick"), 2)
        self.assertTrue(any("not found" in w for w in runner.warnings))

    def test_loop_lane_becomes_slicing_simpler(self):
        song = FakeSong(FakeTrack12)
        song, runner = self._run(song=song, names=("Kick", "Drums"))
        drums = song.tracks[2]
        self.assertEqual(drums.name, "Drums")
        simpler = drums.devices[0]
        self.assertEqual(simpler.playback_mode, jobs.SIMPLER_SLICING)
        self.assertTrue(simpler.sample.file_path.endswith("Drums - test.wav"))   # la boucle d'origine
        self.assertEqual(simpler.sample.slicing_style, jobs.SLICING_MANUAL)
        self.assertEqual(simpler.sample.slices, [k * 3000 for k in range(16)])
        self.assertEqual(simpler.param("Trigger Mode").value, 1)                 # Gate : un 1/16 mute coupe le son
        self.assertEqual(simpler.slicing_playback_mode, jobs.SLICING_THRU)
        self.assertLess(simpler.param("Ve Release").value, 10.0)
        clip = drums.clip_slots[1].clip
        self.assertEqual(len(clip.notes), 12)                                    # 4 tranches mutees
        self.assertEqual(clip.notes[0][:2], (37, 0.25))
        self.assertEqual(runner.warnings, [])

        links = {"Kick": {"track": "Kick", "sample": "Kick - test.wav"},
                 "Drums": {"track": "Drums", "sample": "Drums - test.wav"}}
        song, runner = self._run(song=song, job_id="456-def", folder="Beat 2", names=("Kick", "Drums"),
                                 mode="update", links=links)
        self.assertEqual([t.name for t in song.tracks].count("Drums"), 1)
        self.assertEqual(len(runner.updated), 2)
        self.assertIn("Beat 2", drums.devices[0].sample.file_path)
        self.assertEqual(runner.warnings, [])

    def _loop_job_with_audio(self):
        self._write_job(names=("Kick", "Drums"))
        path = os.path.join(self.jobs_dir, "123-abc.json")
        with open(path) as handle:
            job = json.load(handle)
        job["tracks"][1]["lengthBeats"] = 4.0
        job["tracks"][1]["audio"] = {"loopBeats": 4.0, "seconds": 2.0, "gainDb": -3.0, "pitch": 2,
                                     "mutes": [[1.0, 0.25], [3.0, 0.5]]}
        with open(path, "w") as handle:
            json.dump(job, handle)
        return jobs.pick_next_job(self.jobs_dir)

    def test_loop_lane_becomes_original_audio_clip_live12(self):
        data, working = self._loop_job_with_audio()
        song = FakeSong(FakeTrack12)
        app = types.SimpleNamespace(browser=FakeBrowser(self.library, 5, song))
        runner = jobs.JobRunner(song, app, types.SimpleNamespace(Clip=types.SimpleNamespace()), data, working,
                                self.library, log=lambda m: None)
        for _ in runner.steps():
            pass
        drums = song.tracks[2]
        self.assertEqual(drums.name, "Drums")
        self.assertFalse(drums.has_midi_input)                  # piste audio, pas de Simpler
        clip = drums.clip_slots[1].clip
        self.assertTrue(clip.file_path.endswith("Drums - test.wav"))
        self.assertEqual(clip.name, "Drums")
        self.assertTrue(clip.warping)
        self.assertEqual(clip.warp_mode, jobs.WARP_BEATS)
        self.assertAlmostEqual(clip.end_marker, 4.0)            # warp corrige : 1 mesure, pas 2
        self.assertEqual(clip.loop_end, 4.0)
        self.assertEqual(clip.pitch_coarse, 2)
        self.assertAlmostEqual(jobs._parse_db(clip.gain_display_string), -3.0, places=1)
        utility = [d for d in drums.devices if d.name == jobs.MUTES_DEVICE][0]
        mute = [p for p in utility.parameters if p.name == "Mute"][0]
        envelope = clip.envelope_for(mute) if hasattr(clip, "envelope_for") else clip.envelopes[id(mute)]
        self.assertEqual(envelope.value_at(1.1), mute.max)      # 1/16 mute
        self.assertIsNone(envelope.value_at(2.0))
        self.assertEqual(envelope.value_at(3.4), mute.max)
        self.assertEqual(mute.value, mute.min)                  # hors des mutes, le son passe
        self.assertEqual(runner.warnings, [])
        self.assertEqual(song.tracks[1].devices[0].class_name, "OriginalSimpler")   # le kick garde son Simpler

    def test_loop_lane_stays_in_simpler_on_old_live(self):
        data, working = self._loop_job_with_audio()
        song = FakeSong()
        app = types.SimpleNamespace(browser=FakeBrowser(self.library, 5, song))
        runner = jobs.JobRunner(song, app, types.SimpleNamespace(Clip=types.SimpleNamespace()), data, working,
                                self.library, log=lambda m: None)
        for _ in runner.steps():
            pass
        drums = song.tracks[2]
        self.assertEqual(drums.devices[0].playback_mode, jobs.SIMPLER_SLICING)
        self.assertTrue(any("Live 12" in w for w in runner.warnings))

    # ---- piste glissee depuis le plugin

    def _drop_job(self, names, token="dk1a2b3c", created=None, audio=None):
        self._write_job(names=names, job_id="drop-1")
        path = os.path.join(self.jobs_dir, "drop-1.json")
        with open(path) as handle:
            job = json.load(handle)
        job["mode"] = "drop"
        job["token"] = token
        job["created"] = time.time() if created is None else created
        if audio:
            job["tracks"][0]["audio"] = audio
            job["tracks"][0]["lengthBeats"] = audio["loopBeats"]
        os.remove(path)
        drop = os.path.join(self.jobs_dir, "drop-1.drop")
        with open(drop, "w") as handle:
            json.dump(job, handle)
        return drop

    def _run_picked(self, song):
        data, working = jobs.pick_next_job(self.jobs_dir)
        app = types.SimpleNamespace(browser=FakeBrowser(self.library, 5, song))
        runner = jobs.JobRunner(song, app, types.SimpleNamespace(Clip=types.SimpleNamespace()), data, working,
                                self.library, log=lambda m: None)
        for _ in runner.steps():
            pass
        runner.succeed()
        return runner

    def test_dropped_midi_clip_becomes_a_dovaky_track(self):
        drop = self._drop_job(("Bass",))
        song = FakeSong(FakeTrack12)
        self.assertEqual(jobs.promote_drops(self.jobs_dir, song), 0)   # rien de depose pour l'instant
        self.assertIsNone(jobs.pick_next_job(self.jobs_dir))
        self.assertTrue(os.path.exists(drop))

        # Live cree une piste MIDI avec le clip du fichier glisse ("Bass dk1a2b3c.mid")
        dropped = FakeTrack12("2-MIDI")
        song.tracks.append(dropped)
        dropped.clip_slots[2].clip = FakeClip(16.0)
        dropped.clip_slots[2].clip.name = "Bass dk1a2b3c"
        dropped.clip_slots[2].clip.notes = [(72, 0.0, 0.25, 127, False)]
        self.assertEqual(jobs.promote_drops(self.jobs_dir, song), 1)
        self.assertFalse(os.path.exists(drop))

        runner = self._run_picked(song)
        self.assertEqual(len(song.tracks), 3, "pas de nouvelle piste : celle du depot est reglee")
        self.assertEqual(dropped.name, "Bass")
        self.assertEqual(dropped.color, 0xff5a36)
        clip = dropped.clip_slots[2].clip
        self.assertEqual(clip.name, "Bass")
        self.assertEqual(clip.notes, [(60, 0.0, 0.25, 127, False), (60, 1.0, 0.25, 100, False)])
        self.assertEqual(dropped.devices[0].class_name, "OriginalSimpler")
        self.assertEqual(runner.instruments_loaded, 1)
        self.assertIs(song.view.selected_track, dropped)
        with open(os.path.join(self.jobs_dir, "drop-1.result.json")) as handle:
            result = json.load(handle)
        self.assertTrue(result["ok"])
        self.assertEqual(result["tracks"], [{"lane": 0, "name": "Bass", "sample": "Bass - test.wav"}])

    def test_dropped_track_gets_its_sample_even_if_replace_sample_is_ignored(self):
        class LazyTrack(FakeTrack12):   # Simpler tout juste insere : replace_sample ne fait rien
            def insert_device(self, name):
                device = FakeTrack12.insert_device(self, name)
                if name == "Simpler":
                    device.replace_sample = lambda path: None
                return device

        self._drop_job(("Kick",), token="dkfeed01")
        song = FakeSong(LazyTrack)
        dropped = LazyTrack("1-MIDI")
        song.tracks.append(dropped)
        dropped.clip_slots[0].clip = FakeClip(16.0)
        dropped.clip_slots[0].clip.name = "Kick dkfeed01"
        self.assertEqual(jobs.promote_drops(self.jobs_dir, song), 1)
        runner = self._run_picked(song)
        simplers = [d for d in dropped.devices if d.class_name == "OriginalSimpler"]
        self.assertEqual(len(simplers), 1, "pas de Simpler vide en plus")
        self.assertIsNotNone(simplers[0].sample, "le sample arrive par le navigateur")
        self.assertTrue(simplers[0].sample.file_path.endswith("test.wav"))
        self.assertEqual(runner.instruments_loaded, 1)
        self.assertEqual(runner.warnings, [])

    def test_dropped_loop_becomes_a_warped_audio_track(self):
        self._drop_job(("Drums",), token="dk00ff00",
                       audio={"loopBeats": 4.0, "seconds": 2.0, "gainDb": -3.0, "pitch": 0, "mutes": [[1.0, 0.25]]})
        song = FakeSong(FakeTrack12)
        dropped = FakeAudioTrack("3-Audio")
        song.tracks.append(dropped)
        dropped.clip_slots[0].clip = FakeAudioClip("/x/Drums dk00ff00.wav")
        self.assertEqual(jobs.promote_drops(self.jobs_dir, song), 1)
        runner = self._run_picked(song)
        clip = dropped.clip_slots[0].clip
        self.assertEqual(dropped.name, "Drums")
        self.assertEqual(clip.name, "Drums")
        self.assertEqual(clip.warp_mode, jobs.WARP_BEATS)
        self.assertAlmostEqual(clip.end_marker, 4.0)
        self.assertAlmostEqual(jobs._parse_db(clip.gain_display_string), -3.0, places=1)
        self.assertTrue(any(d.name == jobs.MUTES_DEVICE for d in dropped.devices))
        self.assertEqual(runner.warnings, [])

    def test_abandoned_drop_expires(self):
        drop = self._drop_job(("Kick",), created=time.time() - jobs.DROP_TIMEOUT_S - 5)
        self.assertEqual(jobs.promote_drops(self.jobs_dir, FakeSong()), 0)
        self.assertFalse(os.path.exists(drop))

    def _grab(self, clip):
        with open(os.path.join(self.jobs_dir, "grab-1.json"), "w") as handle:
            json.dump({"version": 1, "id": "grab-1", "mode": "grab", "lane": 3, "tracks": []}, handle)
        song = FakeSong(FakeTrack12)
        song.view.detail_clip = clip
        data, working = jobs.pick_next_job(self.jobs_dir)
        runner = jobs.JobRunner(song, types.SimpleNamespace(), types.SimpleNamespace(), data, working,
                                self.library, log=lambda m: None)
        try:
            for _ in runner.steps():
                pass
            runner.succeed()
        except Exception as error:
            runner.fail(str(error))
        with open(os.path.join(self.jobs_dir, "grab-1.result.json")) as handle:
            return json.load(handle), song

    def test_grab_sends_the_selected_midi_clip(self):
        class Note(object):
            def __init__(self, pitch, start, duration, velocity, mute=False):
                self.pitch, self.start_time, self.duration, self.velocity, self.mute = pitch, start, duration, velocity, mute

        class LiveClip(object):
            is_midi_clip = True
            name = "Reese"
            looping = True
            loop_start, loop_end, length = 4.0, 12.0, 8.0

            def get_notes_extended(self, from_pitch, pitch_span, from_time, time_span):
                assert (from_time, time_span) == (4.0, 8.0)
                return [Note(40, 6.0, 1.0, 90.0), Note(36, 4.0, 0.5, 127.0), Note(50, 11.5, 2.0, 64.0),
                        Note(60, 5.0, 1.0, 100.0, mute=True)]

        result, song = self._grab(LiveClip())
        self.assertTrue(result["ok"], result)
        self.assertEqual(result["clip"]["name"], "Reese")
        self.assertAlmostEqual(result["clip"]["length"], 8.0)
        self.assertEqual(result["clip"]["notes"], [[36, 0.0, 0.5, 127], [40, 2.0, 1.0, 90], [50, 7.5, 0.5, 64]])
        self.assertEqual(len(song.tracks), 2)   # rien n'est cree dans Live
        self.assertIn("Reese", result["message"])

    def test_grab_with_old_live_note_api(self):
        class OldClip(object):
            is_midi_clip = True
            name = ""
            looping = False
            start_marker, end_marker, length = 0.0, 4.0, 4.0

            def get_notes(self, start, pitch, span, pitch_span):
                return ((48, 1.0, 0.25, 100, False), (49, 2.0, 0.25, 100, True))

        result, _ = self._grab(OldClip())
        self.assertEqual(result["clip"]["notes"], [[48, 1.0, 0.25, 100]])

    def test_grab_without_midi_clip_fails_clearly(self):
        result, _ = self._grab(None)
        self.assertFalse(result["ok"])
        self.assertIn("select a MIDI clip", result["message"])
        audio = types.SimpleNamespace(is_midi_clip=False)
        result, _ = self._grab(audio)
        self.assertFalse(result["ok"])

    def test_missing_simpler_controls_are_reported(self):
        class OldSimplerTrack(FakeTrack12):   # un Simpler sans "Fade Out"
            def insert_device(self, name):
                device = FakeTrack12.insert_device(self, name)
                device.parameters = [p for p in device.parameters if p.name != "Fade Out"]
                return device

        shaped = {"mode": "one-shot", "transpose": 0, "start": 0, "end": -1, "attackMs": 0, "fadeOutMs": 80.0}
        song, runner = self._run(song=FakeSong(OldSimplerTrack), simpler={"Kick": shaped})
        self.assertEqual(len(runner.warnings), 1)
        self.assertIn("Kick: set by hand in Simpler: Fade Out 80 ms", runner.warnings[0])

    # ---- Dovaky Sampler

    SAMPLER_PATCH = {"name": "Bass", "colour": "ff3366ff",
                     "params": {"start": 12.0, "attack": 3.0, "len": 9, "lenms": 180.0, "mode": 1, "volume": -4.5}}

    def _sampler_tracks(self, song):
        return [t for t in song.tracks if t.name == "Bass" and t.devices]

    def test_track_gets_a_dovaky_sampler_with_its_patch(self):
        song, runner = self._run(song=FakeSong(FakeTrack12), browser=FakeSamplerBrowser,
                                 names=("Kick", "Bass"), sampler={"Bass": self.SAMPLER_PATCH})
        bass = self._sampler_tracks(song)[0]
        self.assertEqual([d.class_name for d in bass.devices], ["PluginDevice"])
        self.assertEqual(bass.devices[0].name, "Dovaky Sampler")
        patch = self.browser.patches[0]
        self.assertEqual(patch["params"], self.SAMPLER_PATCH["params"])
        self.assertTrue(patch["sample"].endswith("Bass - test.wav"))
        # Volume dans le plugin : fader a 0 dB ; le Kick garde son Simpler
        self.assertAlmostEqual(jobs._parse_db(bass.mixer_device.volume.str_for_value(bass.mixer_device.volume.value)), 0.0, places=1)
        kick = [t for t in song.tracks if t.name == "Kick"][0]
        self.assertEqual(kick.devices[0].class_name, "OriginalSimpler")
        self.assertEqual(runner.instruments_loaded, 2)
        self.assertEqual(runner.warnings, [])
        for leftover in ("sampler.claim", "sampler.answer"):
            self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, leftover)))

    def test_missing_dovaky_sampler_falls_back_to_simpler(self):
        class NotInstalled(FakeSamplerBrowser):
            installed = False
        song, runner = self._run(song=FakeSong(FakeTrack12), browser=NotInstalled, names=("Bass",),
                                 sampler={"Bass": self.SAMPLER_PATCH})
        bass = self._sampler_tracks(song)[0]
        self.assertEqual([d.class_name for d in bass.devices], ["OriginalSimpler"])
        self.assertTrue(any("not found in Live's plug-ins" in w for w in runner.warnings))
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "sampler.claim")))

    def test_sampler_that_does_not_take_its_patch_is_replaced_by_a_simpler(self):
        class Silent(FakeSamplerBrowser):
            claims = False
        song, runner = self._run(song=FakeSong(FakeTrack12), browser=Silent, names=("Bass",),
                                 sampler={"Bass": self.SAMPLER_PATCH})
        bass = self._sampler_tracks(song)[0]
        self.assertEqual([d.class_name for d in bass.devices], ["OriginalSimpler"])
        self.assertTrue(any("did not load its sound" in w for w in runner.warnings))
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "sampler.claim")))

    def test_linked_track_switches_between_simpler_and_sampler(self):
        song = FakeSong(FakeTrack12)
        self._run(song=song, browser=FakeSamplerBrowser, names=("Bass",))
        self.assertEqual([d.class_name for d in self._sampler_tracks(song)[0].devices], ["OriginalSimpler"])
        links = {"Bass": {"track": "Bass", "sample": "Bass - test.wav"}}
        song, runner = self._run(song=song, browser=FakeSamplerBrowser, job_id="456-def", folder="Beat 2", names=("Bass",),
                                 mode="update", links=links, sampler={"Bass": self.SAMPLER_PATCH})
        bass = self._sampler_tracks(song)
        self.assertEqual(len(bass), 1, "meme piste, pas de nouvelle")
        self.assertEqual([d.class_name for d in bass[0].devices], ["PluginDevice"])
        song, runner = self._run(song=song, browser=FakeSamplerBrowser, job_id="789-ghi", folder="Beat 3", names=("Bass",),
                                 mode="update", links=links)
        self.assertEqual([d.class_name for d in self._sampler_tracks(song)[0].devices], ["OriginalSimpler"])

    # Update d'une piste qui a deja son Dovaky Sampler : il reste en place, on ne lui envoie que ce qui a change

    STATE = {"source": "/lib/test.wav", "tune": 0.0, "volume": -4.5}

    def _sampler_song(self):
        song, runner = self._run(song=FakeSong(FakeTrack12), browser=FakeSamplerBrowser, names=("Bass",),
                                 sampler={"Bass": self.SAMPLER_PATCH}, states={"Bass": self.STATE})
        self.assertEqual(runner.links[0]["sampler"], "uid-new")
        self.assertEqual(runner.links[0]["state"], self.STATE)
        track = self._sampler_tracks(song)[0]
        jobs._set_param_db(track.mixer_device.volume, -7.0)   # le fader de l'utilisateur
        link = runner.links[0]
        return song, track, {"Bass": {"track": link["name"], "sample": link["sample"], "sampler": link["sampler"],
                                      "state": link["state"]}}

    def _update(self, song, links, state, reply=None, **more):
        requests = []

        def sampler():
            path = os.path.join(self.jobs_dir, "sampler.update")
            if os.path.exists(path):
                with open(path) as handle:
                    request = json.load(handle)
                if reply is None:
                    requests[:] = [request]
                    return
                requests.append(request)
                os.remove(path)
                with open(os.path.join(self.jobs_dir, "sampler.updated"), "w") as handle:
                    json.dump(reply, handle)
        song, runner = self._run(song=song, browser=FakeSamplerBrowser, on_tick=sampler, job_id="456-def", folder="Beat 2",
                                 names=("Bass",), mode="update", links=links, sampler={"Bass": self.SAMPLER_PATCH},
                                 states={"Bass": state}, **more)
        for leftover in ("sampler.claim", "sampler.update", "sampler.updated"):
            self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, leftover)))
        return requests, runner

    def _assert_kept(self, song, track, device):
        self.assertEqual(self._sampler_tracks(song), [track])
        self.assertEqual(len(track.devices), 1)
        self.assertIs(track.devices[0], device, "le meme plugin, jamais retire")
        self.assertAlmostEqual(jobs._parse_db(track.mixer_device.volume.str_for_value(track.mixer_device.volume.value)), -7.0, places=1)

    def test_update_keeps_the_sampler_when_only_the_notes_changed(self):
        song, track, links = self._sampler_song()
        device = track.devices[0]
        requests, runner = self._update(song, links, dict(self.STATE), reply={"ok": True, "uid": "uid-new"},
                                        notes={"Bass": [[48, 2.0, 0.5, 90]]})
        self._assert_kept(song, track, device)
        self.assertEqual(requests, [])
        self.assertEqual(self.browser.patches, [])
        self.assertEqual(runner.warnings, [])
        clip = [s.clip for s in track.clip_slots if s.has_clip][0]
        self.assertEqual(clip.notes, [(48, 2.0, 0.5, 90, False)])
        self.assertEqual(runner.links[0]["sampler"], "uid-new")

    def test_update_sends_only_the_change_to_the_sampler(self):
        for change in ({"source": "/lib/other.wav"}, {"tune": 2.0}, {"volume": -9.0}):
            self.tearDown()
            self.setUp()
            song, track, links = self._sampler_song()
            device = track.devices[0]
            state = dict(self.STATE, **change)
            requests, runner = self._update(song, links, state, reply={"ok": True, "uid": "uid-new"})
            self._assert_kept(song, track, device)
            self.assertEqual(len(requests), 1)
            self.assertEqual(requests[0]["uid"], "uid-new")
            self.assertEqual(requests[0]["old"], self.STATE)
            self.assertEqual(requests[0]["new"], state)
            self.assertTrue(requests[0]["patch"]["sample"].endswith("Bass - test.wav"))
            self.assertEqual(runner.warnings, [])
            self.assertEqual(runner.links[0]["state"], state)

    def test_update_without_an_answer_keeps_the_sampler_and_retries_next_time(self):
        for reply in (None, {"ok": False, "message": "Sample not found", "uid": "uid-new"}):
            self.tearDown()
            self.setUp()
            song, track, links = self._sampler_song()
            device = track.devices[0]
            requests, runner = self._update(song, links, dict(self.STATE, source="/lib/other.wav"), reply=reply,
                                            samples={"Bass": "Bass - other.wav"})
            self._assert_kept(song, track, device)
            self.assertEqual(len(requests), 1)
            self.assertEqual(len(runner.warnings), 1)
            self.assertIn("kept as it is", runner.warnings[0])
            self.assertEqual(runner.links[0]["state"], self.STATE, "le prochain Update verra encore le changement")
            self.assertEqual(runner.links[0]["sample"], "Bass - test.wav")

    def test_update_of_a_link_from_an_older_version(self):
        song, track, links = self._sampler_song()
        device = track.devices[0]
        old = {"Bass": {"track": "Bass", "sample": links["Bass"]["sample"]}}
        requests, runner = self._update(song, old, dict(self.STATE), reply={"ok": True, "uid": "uid-new"})
        self._assert_kept(song, track, device)
        self.assertEqual(requests, [], "meme son")
        self.tearDown()
        self.setUp()
        song, track, links = self._sampler_song()
        device = track.devices[0]
        requests, runner = self._update(song, old, dict(self.STATE), reply={"ok": True, "uid": "uid-new"},
                                        samples={"Bass": "Bass - other.wav"})
        self._assert_kept(song, track, device)
        self.assertEqual((requests[0]["uid"], requests[0]["oldSample"], requests[0]["old"]), ("", "Bass - test.wav", {}))
        self.assertEqual(runner.links[0]["sampler"], "uid-new", "connu pour la suite")

    def test_update_finds_the_sampler_inside_a_rack(self):
        song, track, links = self._sampler_song()
        rack = types.SimpleNamespace(name="My Rack", class_name="InstrumentGroupDevice", parameters=[],
                                     chains=[types.SimpleNamespace(devices=[track.devices[0]])])
        track.devices[:] = [rack]
        requests, runner = self._update(song, links, dict(self.STATE, tune=1.0), reply={"ok": True, "uid": "uid-new"})
        self.assertEqual(track.devices, [rack])
        self.assertEqual(len(requests), 1)
        self.assertEqual(runner.warnings, [])

    def test_no_job(self):
        self.assertIsNone(jobs.pick_next_job(self.jobs_dir))


class HeartbeatTests(unittest.TestCase):
    def test_heartbeat_written_and_removed(self):
        folder = tempfile.mkdtemp()
        try:
            jobs_dir = os.path.join(folder, "Jobs")
            self.assertTrue(jobs.write_heartbeat(jobs_dir, "12.1.0"))
            path = os.path.join(jobs_dir, jobs.HEARTBEAT_FILE)
            with open(path) as handle:
                self.assertEqual(json.loads(handle.read())["live"], "12.1.0")
            # le temoin n'est pas pris pour une demande
            self.assertIsNone(jobs.pick_next_job(jobs_dir))
            jobs.remove_heartbeat(jobs_dir)
            self.assertFalse(os.path.exists(path))
        finally:
            shutil.rmtree(folder)

    def test_heartbeat_carries_song_key(self):
        class Song(object):
            root_note = 9
            scale_name = "Minor"

        class OldSong(object):
            pass

        self.assertEqual(jobs.song_key(Song()), (9, "Minor"))
        self.assertEqual(jobs.song_key(OldSong()), (None, None))
        folder = tempfile.mkdtemp()
        try:
            self.assertTrue(jobs.write_heartbeat(folder, "12.1.0", 9, "Minor"))
            self.assertTrue(jobs.write_heartbeat(folder, "12.1.0", 9, "Minor"))   # remplace le fichier existant
            with open(os.path.join(folder, jobs.HEARTBEAT_FILE)) as handle:
                data = json.loads(handle.read())
            self.assertEqual(data["root_note"], 9)
            self.assertEqual(data["scale_name"], "Minor")
        finally:
            shutil.rmtree(folder)


if __name__ == "__main__":
    unittest.main()
