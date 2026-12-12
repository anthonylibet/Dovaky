# -*- coding: utf-8 -*-
"""Tests du Remote Script avec un faux Live : python3 Tests/test_bridge.py"""
import json
import os
import shutil
import sys
import tempfile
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
        self.value_items = items or []
        self._display = display or (lambda v: "%.2f" % v)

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


class FakeAudioClip(FakeClip):
    def __init__(self, path):
        FakeClip.__init__(self, 0.0)
        self.file_path = path
        self.looping = False


class FakeSlot12(FakeSlot):
    def create_audio_clip(self, path):
        self.clip = FakeAudioClip(path)


class FakeDevice(object):
    def __init__(self, sample):
        self.class_name = "OriginalSimpler"
        self.name = "Simpler"
        self.sample = sample
        self.playback_mode = 0
        # Volume du Simpler : -36 .. +6 dB, 0 dB par defaut
        self.parameters = [FakeLiveParam("Device On", 0, 1, 1), FakeLiveParam("Transpose", -48.0, 48.0, 0.0),
                           FakeLiveParam("Volume", -36.0, 6.0, 0.0, display=lambda v: "%.1f dB" % v)]


class FakeParam(object):
    min, max, value = 0.0, 1.0, 0.85

    def str_for_value(self, v):
        # approximation lineaire suffisante pour le test : 0.85 -> 0 dB
        return "%.1f dB" % ((v - 0.85) * 60.0)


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
            device.replace_sample = lambda path: setattr(device, "sample", path)
        self.devices.append(device)
        return device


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
        track = self.track_class()
        track.has_midi_input = False
        self.tracks.insert(index, track)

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
                   mode=None, links=None, samples=None, notes=None):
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
            if name == "Drums":   # mode loop : piste audio
                spec["type"] = "audio"
                spec["notes"] = []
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

    def _run(self, delay_calls=5, target="session", song=None, **job):
        self._write_job(target, **job)
        job_id = job.get("job_id", "123-abc")
        data, working = jobs.pick_next_job(self.jobs_dir)
        self.assertTrue(working.endswith(".working"))
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "%s.json" % job_id)))

        song = song or FakeSong()
        app = types.SimpleNamespace(browser=FakeBrowser(self.library, delay_calls, song))
        live = types.SimpleNamespace(Clip=types.SimpleNamespace())  # pas de MidiNoteSpecification -> set_notes
        runner = jobs.JobRunner(song, app, live, data, working, self.library, log=lambda m: None)
        ticks = 0
        for _ in runner.steps():
            ticks += 1
            self.assertLess(ticks, 1000)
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
            self.assertTrue(track.devices[0].sample.startswith(os.path.join(self.library, "Dovaky Beat", "Beat 1")))

        self.assertAlmostEqual(jobs._parse_db(song.tracks[2].mixer_device.volume.str_for_value(
            song.tracks[2].mixer_device.volume.value)), -6.0, places=1)
        self.assertEqual(runner.instruments_loaded, 3)

        with open(os.path.join(self.jobs_dir, "123-abc.result.json")) as handle:
            result = json.load(handle)
        self.assertTrue(result["ok"])
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "123-abc.working")))

    def test_normalisation_goes_to_simpler_gain_then_fader(self):
        self._write_job()
        path = os.path.join(self.jobs_dir, "123-abc.json")
        with open(path) as handle:
            job = json.load(handle)
        job["tracks"][0]["gainDb"] = -9.0     # Kick : baisse, tient dans le Simpler
        job["tracks"][2]["gainDb"] = 10.0     # Hat : +6 dans le Simpler, +4 sur le fader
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
        self.assertAlmostEqual(kick.devices[0].parameters[2].value, -9.0, places=1)
        self.assertAlmostEqual(jobs._parse_db(kick.mixer_device.volume.str_for_value(kick.mixer_device.volume.value)), 0.0, places=1)
        self.assertAlmostEqual(hat.devices[0].parameters[2].value, 6.0, places=1)
        self.assertAlmostEqual(jobs._parse_db(hat.mixer_device.volume.str_for_value(hat.mixer_device.volume.value)), 4.0, places=1)
        self.assertAlmostEqual(clap.devices[0].parameters[2].value, 0.0, places=1)   # pas de gain : Clap a -6 sur le fader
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
        self.assertEqual(song.scenes[2].name, "Build-up %d mesures" % bars)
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
        self.assertIn("Build-up %d mesures" % bars, runner.summary())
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
        self.assertEqual(song.scenes[3].name, "Build-up 16 mesures")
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
        self.assertTrue(simplers[0].sample.endswith("Kick - new.wav"))
        # clip remplace a la meme place (scene 1), avec les nouvelles notes
        clip = kick.clip_slots[1].clip
        self.assertEqual(len(clip.notes), 3)
        self.assertEqual(sum(1 for slot in kick.clip_slots if slot.has_clip), 1)
        result = self._result("456-def")
        self.assertTrue(result["ok"])
        self.assertEqual(result["tracks"][0], {"lane": 0, "name": "Kick", "sample": "Kick - new.wav"})
        self.assertIn("mise(s) a jour", result["message"])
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
        self.assertTrue(any("introuvable" in w for w in runner.warnings))

    def test_loop_lane_becomes_audio_track_and_updates_in_place(self):
        song = FakeSong(FakeTrack12)
        song, runner = self._run(song=song, names=("Kick", "Drums"))
        drums = song.tracks[2]
        self.assertEqual(drums.name, "Drums")
        self.assertFalse(drums.has_midi_input)
        self.assertEqual(drums.devices, [])                  # pas de Simpler sur une piste audio
        clip = drums.clip_slots[1].clip
        self.assertTrue(clip.file_path.endswith("Drums - test.wav"))
        self.assertTrue(clip.looping)
        self.assertEqual(runner.warnings, [])
        first = self._result("123-abc")
        self.assertEqual(first["tracks"][1]["name"], "Drums")

        links = {"Kick": {"track": "Kick", "sample": "Kick - test.wav"},
                 "Drums": {"track": "Drums", "sample": "Drums - test.wav"}}
        song, runner = self._run(song=song, job_id="456-def", folder="Beat 2", names=("Kick", "Drums"),
                                 mode="update", links=links)
        self.assertEqual([t.name for t in song.tracks].count("Drums"), 1)
        self.assertEqual(len(runner.updated), 2)
        clip = drums.clip_slots[1].clip
        self.assertIn("Beat 2", clip.file_path)               # nouvelle boucle, meme case
        self.assertEqual(runner.warnings, [])

    def test_loop_lane_on_old_live_warns(self):
        song, runner = self._run(names=("Kick", "Drums"))
        self.assertTrue(any("loop a glisser" in w for w in runner.warnings))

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
