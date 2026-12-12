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


class FakeClip(object):
    def __init__(self, length):
        self.length = length
        self.name = ""
        self.notes = None

    def set_notes(self, notes):
        self.notes = list(notes)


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


class FakeDevice(object):
    def __init__(self, sample):
        self.class_name = "OriginalSimpler"
        self.sample = sample
        self.playback_mode = 0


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


class FakeSong(object):
    def __init__(self):
        self.tracks = [FakeTrack("Dovaky Beat"), FakeTrack("Bass")]
        self.scenes = ["s0", "s1", "s2"]
        self.view = types.SimpleNamespace(selected_track=self.tracks[0], selected_scene="s1")
        self.signature_numerator = 4
        self.signature_denominator = 4
        self.current_song_time = 0.0

    def create_midi_track(self, index):
        self.tracks.insert(index, FakeTrack())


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

    def load_item(self, item):
        self.song.view.selected_track.devices.append(FakeDevice(item.path))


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

    def _write_job(self, target="session"):
        tracks = []
        for name, volume in (("Kick", 0.0), ("Clap", -6.0), ("Hat", 0.0)):
            sample = os.path.join(self.export, "%s - test.wav" % name)
            with open(sample, "wb") as handle:
                handle.write(b"RIFF")
            tracks.append({"name": name, "color": 0xff5a36, "sample": sample, "sampleName": os.path.basename(sample),
                           "volumeDb": volume, "notes": [[60, 0.0, 0.25, 127], [60, 1.0, 0.25, 100]]})
        job = {"version": 1, "id": "123-abc", "folderName": "Beat 1", "bpm": 128, "lengthBeats": 16.0,
               "target": target, "tracks": tracks}
        with open(os.path.join(self.jobs_dir, "123-abc.json"), "w") as handle:
            json.dump(job, handle)

    def _run(self, delay_calls=5, target="session"):
        self._write_job(target)
        data, working = jobs.pick_next_job(self.jobs_dir)
        self.assertTrue(working.endswith(".working"))
        self.assertFalse(os.path.exists(os.path.join(self.jobs_dir, "123-abc.json")))

        song = FakeSong()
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

    def test_browser_never_indexes_reports_warning(self):
        song, runner = self._run(delay_calls=10 ** 9)
        self.assertEqual(runner.instruments_loaded, 0)
        self.assertEqual(len(runner.warnings), 3)
        self.assertIsNotNone(song.tracks[1].clip_slots[1].clip)

    def test_arrangement_falls_back_to_session_on_old_live(self):
        song, runner = self._run(target="arrangement")
        self.assertIsNotNone(song.tracks[1].clip_slots[1].clip)
        self.assertTrue(any("Arrangement" in w for w in runner.warnings))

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
