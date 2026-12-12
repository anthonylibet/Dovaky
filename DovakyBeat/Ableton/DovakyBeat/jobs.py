# -*- coding: utf-8 -*-
"""Logique du pont Dovaky Beat, independante de l'API de Live (testable hors de Live)."""
from __future__ import absolute_import, print_function, unicode_literals

import glob
import json
import math
import os
import re
import shutil
import sys
import time

BROWSER_WAIT_TICKS = 150   # ~15 s pour que Live indexe les samples copies
DEVICE_WAIT_TICKS = 30     # ~3 s pour que le Simpler apparaisse
SIMPLER_ONE_SHOT = 1       # SimplerDevice.playback_mode : 0 classic, 1 one-shot, 2 slicing


# --------------------------------------------------------------------------- chemins

def jobs_directory():
    """Meme dossier que celui utilise par le plugin (BeatExporter.cpp : jobsDirectory)."""
    home = os.path.expanduser("~")
    if sys.platform == "darwin":
        base = os.path.join(home, "Library", "Application Support")
    elif sys.platform.startswith("win"):
        base = os.environ.get("APPDATA") or os.path.join(home, "AppData", "Roaming")
    else:
        base = os.path.join(home, ".config")
    return os.path.join(base, "Dovaky Beat", "Jobs")


def user_library_directory(script_file):
    """Le script est installe dans "<User Library>/Remote Scripts/DovakyBeat/"."""
    here = os.path.dirname(os.path.abspath(script_file))
    remote_scripts = os.path.dirname(here)
    if os.path.basename(remote_scripts).lower() == "remote scripts":
        return os.path.dirname(remote_scripts)

    home = os.path.expanduser("~")
    for candidate in (os.path.join(home, "Music", "Ableton", "User Library"),
                      os.path.join(home, "Documents", "Ableton", "User Library")):
        if os.path.isdir(candidate):
            return candidate
    return None


def ensure_directory(path):
    if path and not os.path.isdir(path):
        os.makedirs(path)


def pick_next_job(jobs_dir):
    """Prend la plus ancienne demande complete (.json) et la renomme en .working.
    Le plugin voit ainsi que la demande a ete prise en charge."""
    if not os.path.isdir(jobs_dir):
        return None
    candidates = [p for p in glob.glob(os.path.join(jobs_dir, "*.json")) if not p.endswith(".result.json")]
    for path in sorted(candidates, key=os.path.getmtime):
        working = path[:-len(".json")] + ".working"
        try:
            os.rename(path, working)
        except OSError:
            continue  # deja prise, ou encore en cours d'ecriture
        try:
            with open(working, "rb") as handle:
                data = json.loads(handle.read().decode("utf-8"))
            data["_jobs_dir"] = jobs_dir
            return data, working
        except Exception as error:
            write_result(jobs_dir, os.path.basename(path)[:-len(".json")], False, "demande illisible : %s" % error, [])
            _remove(working)
    return None


def write_result(jobs_dir, job_id, ok, message, warnings):
    payload = {"ok": bool(ok), "message": message, "warnings": list(warnings)}
    final = os.path.join(jobs_dir, "%s.result.json" % job_id)
    tmp = final + ".tmp"
    with open(tmp, "wb") as handle:
        handle.write(json.dumps(payload, ensure_ascii=False).encode("utf-8"))
    if os.path.exists(final):
        os.remove(final)
    os.rename(tmp, final)


HEARTBEAT_FILE = "bridge.alive"


def song_key(song):
    """Tonalite du projet Live (Live 11 et plus) : (note de base 0-11, nom de la gamme), ou (None, None)."""
    try:
        root = int(song.root_note)
        scale = str(song.scale_name)
        if 0 <= root <= 11:
            return root, scale
    except Exception:
        pass
    return None, None


def write_heartbeat(jobs_dir, live_version="", root_note=None, scale_name=None):
    """Fichier temoin mis a jour chaque seconde : le plugin affiche alors "Ableton connecte"
    et lit la tonalite du projet (pour accorder kicks et voix)."""
    try:
        ensure_directory(jobs_dir)
        data = {"time": time.time(), "live": live_version}
        if root_note is not None:
            data["root_note"] = root_note
            data["scale_name"] = scale_name or ""
        path = os.path.join(jobs_dir, HEARTBEAT_FILE)
        tmp = path + ".tmp"
        with open(tmp, "w") as handle:
            handle.write(json.dumps(data))
        replace = getattr(os, "replace", None)   # Python 3 : remplacement atomique, meme sous Windows
        if replace is not None:
            replace(tmp, path)
        else:
            if os.path.exists(path):
                os.remove(path)
            os.rename(tmp, path)
        return True
    except Exception:
        return False


def remove_heartbeat(jobs_dir):
    _remove(os.path.join(jobs_dir, HEARTBEAT_FILE))


def _remove(path):
    try:
        os.remove(path)
    except OSError:
        pass


def _normalise(name):
    return re.sub(r"\.(wav|aif|aiff|flac|mp3|ogg)$", "", (name or "").strip().lower())


# --------------------------------------------------------------------------- execution

class JobRunner(object):
    """Execute une demande en plusieurs "ticks" (generateur) pour ne jamais bloquer Live."""

    def __init__(self, song, application, live, job, working_path, user_library, log):
        self.song = song
        self.app = application
        self.live = live
        self.job = job
        self.working_path = working_path
        self.user_library = user_library
        self.log = log
        self.warnings = []
        self.created = []
        self.instruments_loaded = 0

    # ---- resultat

    def summary(self):
        text = "%d piste(s) creee(s), %d sample(s) charge(s)" % (len(self.created), self.instruments_loaded)
        if self.warnings:
            text += " - " + " / ".join(self.warnings)
        return text

    def succeed(self):
        write_result(self.job["_jobs_dir"], self.job["id"], True, self.summary(), self.warnings)
        _remove(self.working_path)

    def fail(self, message):
        write_result(self.job["_jobs_dir"], self.job["id"], False, message, self.warnings)
        _remove(self.working_path)

    # ---- etapes

    def steps(self):
        specs = list(self.job.get("tracks", []))
        if not specs:
            return

        library_folder = self._copy_samples_to_user_library(specs)

        # 1. Pistes MIDI, juste apres la piste selectionnee (celle du plugin, en general)
        song = self.song
        tracks = list(song.tracks)
        selected = song.view.selected_track
        index = tracks.index(selected) + 1 if selected in tracks else len(tracks)
        for offset, spec in enumerate(specs):
            song.create_midi_track(index + offset)
            track = song.tracks[index + offset]
            track.name = spec.get("name", "Drum")
            if spec.get("color") is not None:
                try:
                    track.color = int(spec["color"])
                except Exception:
                    pass
            self.created.append(track)
        yield

        # 2. Clips MIDI de 4 mesures
        for track, spec in zip(self.created, specs):
            self._create_clip(track, spec)
        yield

        # 3. Un Simpler avec le sample sur chaque piste
        browser_wait = BROWSER_WAIT_TICKS
        for track, spec in zip(self.created, specs):
            sample = spec.get("sample") or ""
            if not sample:
                continue

            loaded = self._load_sample_direct(track, sample)
            if not loaded and library_folder is not None:
                item = None
                path = ["Dovaky Beat", self.job.get("folderName", ""), spec.get("sampleName", os.path.basename(sample))]
                for _ in range(browser_wait):
                    item = self._find_browser_item(path)
                    if item is not None:
                        break
                    yield
                if item is None:
                    browser_wait = 10  # inutile d'attendre encore 15 s pour les suivants
                else:
                    song.view.selected_track = track
                    self.app.browser.load_item(item)
                    loaded = True
                    yield

            if not loaded:
                self.warnings.append("%s : sample a glisser a la main (%s)" % (spec.get("name"), sample))
                continue

            for _ in range(DEVICE_WAIT_TICKS):
                if len(list(track.devices)) > 0:
                    break
                yield
            if self._configure_simpler(track):
                self.instruments_loaded += 1
            else:
                self.warnings.append("%s : instrument non trouve" % spec.get("name"))

            self._set_volume_db(track, float(spec.get("volumeDb", 0.0)))

        if self.created:
            song.view.selected_track = self.created[0]

    # ---- details

    def _copy_samples_to_user_library(self, specs):
        """Live ne charge dans un Simpler que ce que son navigateur connait : on copie les samples
        dans la User Library ("Dovaky Beat/<nom de l'export>/")."""
        if not self.user_library or not os.path.isdir(self.user_library):
            self.warnings.append("User Library introuvable")
            return None
        folder = os.path.join(self.user_library, "Dovaky Beat", self.job.get("folderName", self.job["id"]))
        ensure_directory(folder)
        for spec in specs:
            source = spec.get("sample") or ""
            if source and os.path.isfile(source):
                target = os.path.join(folder, spec.get("sampleName") or os.path.basename(source))
                if not os.path.isfile(target):
                    shutil.copy2(source, target)
        return folder

    def _bar_length(self):
        song = self.song
        try:
            return song.signature_numerator * 4.0 / song.signature_denominator
        except Exception:
            return 4.0

    def _create_clip(self, track, spec):
        length = float(self.job.get("lengthBeats", 16.0))
        clip = None

        if self.job.get("target") == "arrangement":
            if hasattr(track, "create_midi_clip"):  # Live 12
                bar = self._bar_length()
                start = math.floor(self.song.current_song_time / bar) * bar
                try:
                    clip = track.create_midi_clip(start, length)
                except Exception as error:
                    self.log("Dovaky Beat: create_midi_clip a echoue (%s)" % error)
                    clip = None
                if clip is None:
                    for candidate in getattr(track, "arrangement_clips", []):
                        if abs(candidate.start_time - start) < 1e-6:
                            clip = candidate
            if clip is None and not any("Arrangement" in w for w in self.warnings):
                self.warnings.append("Arrangement non disponible dans cette version de Live : clips en Session")

        if clip is None:
            scenes = list(self.song.scenes)
            selected_scene = self.song.view.selected_scene
            scene_index = scenes.index(selected_scene) if selected_scene in scenes else 0
            slot = track.clip_slots[scene_index]
            if slot.has_clip:
                slot.delete_clip()
            slot.create_clip(length)
            clip = slot.clip

        clip.name = spec.get("name", "Drum")
        self._add_notes(clip, spec.get("notes", []))

    def _add_notes(self, clip, notes):
        clip_module = getattr(self.live, "Clip", None)
        spec_class = getattr(clip_module, "MidiNoteSpecification", None)
        if spec_class is not None and hasattr(clip, "add_new_notes"):  # Live 11+
            clip.add_new_notes(tuple(
                spec_class(pitch=int(n[0]), start_time=float(n[1]), duration=float(n[2]),
                           velocity=float(n[3]), mute=False)
                for n in notes))
        else:
            clip.set_notes(tuple((int(n[0]), float(n[1]), float(n[2]), int(n[3]), False) for n in notes))

    def _load_sample_direct(self, track, sample_path):
        """Versions recentes de Live : insertion directe d'un Simpler puis remplacement du sample.
        Si l'API n'existe pas on passe par le navigateur."""
        if not hasattr(track, "insert_device"):
            return False
        device = None
        try:
            device = track.insert_device("Simpler")
        except Exception:
            return False
        devices = list(track.devices)
        if device is None and devices:
            device = devices[0]
        if device is not None and hasattr(device, "replace_sample"):
            try:
                device.replace_sample(sample_path)
                return True
            except Exception as error:
                self.log("Dovaky Beat: replace_sample a echoue (%s)" % error)
        try:
            if device is not None and device in devices:
                track.delete_device(devices.index(device))
        except Exception:
            pass
        return False

    def _find_browser_item(self, names):
        try:
            item = self.app.browser.user_library
        except Exception:
            return None
        for name in names:
            wanted = _normalise(name)
            found = None
            for child in item.children:
                if child.name == name or _normalise(child.name) == wanted:
                    found = child
                    break
            if found is None:
                return None
            item = found
        return item if getattr(item, "is_loadable", True) else None

    def _configure_simpler(self, track):
        for device in track.devices:
            if getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
                try:
                    device.playback_mode = SIMPLER_ONE_SHOT
                except Exception:
                    pass
                return True
        return len(list(track.devices)) > 0

    def _set_volume_db(self, track, db):
        """Regle le fader en dB en cherchant la valeur dont l'affichage correspond."""
        if abs(db) < 0.05:
            return
        try:
            param = track.mixer_device.volume
            low, high = param.min, param.max
            for _ in range(40):
                mid = (low + high) / 2.0
                if _parse_db(param.str_for_value(mid)) < db:
                    low = mid
                else:
                    high = mid
            param.value = (low + high) / 2.0
        except Exception as error:
            self.log("Dovaky Beat: volume non regle (%s)" % error)


def _parse_db(text):
    text = (text or "").strip().lower()
    if "inf" in text:
        return -1000.0
    match = re.search(r"-?\d+(\.\d+)?", text)
    return float(match.group(0)) if match else -1000.0
