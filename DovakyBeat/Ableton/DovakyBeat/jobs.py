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

# Build-up : effets ajoutes sur les pistes et automations dessinees dans le clip.
BUILDUP_STEP = 0.25        # une marche d'automation par double croche
BUILDUP_RESET = 1.0 / 16   # derniere petite marche : tout revient au neutre pour le drop
FILTER_DEVICE = "Dovaky Filtre"
REVERB_DEVICE = "Dovaky Reverb"
FILTER_PEAK_HZ = 1800.0    # le passe-haut monte jusqu'a ~1,8 kHz
REVERB_WET_PEAK = 0.55     # fraction de la course du Dry/Wet atteinte a la fin
REVERB_DECAY_START = 2.0   # secondes
REVERB_DECAY_END = 7.0
PITCH_RISE = 12.0          # le roulement monte d'une octave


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


def write_result(jobs_dir, job_id, ok, message, warnings, tracks=None):
    payload = {"ok": bool(ok), "message": message, "warnings": list(warnings)}
    if tracks is not None:
        payload["tracks"] = list(tracks)   # piste du plugin -> piste Ableton (lien pour les mises a jour)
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
        self.reused = []
        self.updated = []
        self.links = []
        self.instruments_loaded = 0
        self.buildup_tracks = 0
        self.scene_name = None

    # ---- resultat

    def summary(self):
        text = "%d piste(s) creee(s), %d sample(s) charge(s)" % (len(self.created), self.instruments_loaded)
        if self.updated:
            text = "%d piste(s) mise(s) a jour, %s" % (len(self.updated), text)
        if self.job.get("buildup"):
            text = "Build-up %d mesures dans la scene \"%s\" : %d piste(s) reprise(s), %s" % (
                int(self.job["buildup"].get("bars", 0)), self.scene_name or "?", len(self.reused), text)
        if self.warnings:
            text += " - " + " / ".join(self.warnings)
        return text

    def succeed(self):
        write_result(self.job["_jobs_dir"], self.job["id"], True, self.summary(), self.warnings, self.links)
        _remove(self.working_path)

    def fail(self, message):
        write_result(self.job["_jobs_dir"], self.job["id"], False, message, self.warnings)
        _remove(self.working_path)

    # ---- etapes

    def steps(self):
        specs = list(self.job.get("tracks", []))
        if not specs:
            return

        buildup = self.job.get("buildup") or None
        library_folder = self._copy_samples_to_user_library(specs)
        song = self.song

        # 1. Pistes : un build-up reprend les pistes deja creees par Dovaky (meme nom, meme sample),
        #    les autres sont creees juste apres la piste selectionnee (celle du plugin, en general).
        track_for = [None] * len(specs)
        if buildup:
            track_for = self._match_existing_tracks(specs)
            self.reused = [t for t in track_for if t is not None]
        elif self.job.get("mode") == "update":
            track_for = self._find_linked_tracks(specs)
            self.updated = [t for t in track_for if t is not None]
            for spec, track in zip(specs, track_for):
                if spec.get("link") and track is None:
                    self.warnings.append("%s : piste liee \"%s\" introuvable, nouvelle piste creee"
                                         % (spec.get("name"), spec["link"].get("track")))
                elif track is not None:
                    self._rename_track(track, spec)

        tracks = list(song.tracks)
        selected = song.view.selected_track
        index = tracks.index(selected) + 1 if selected in tracks else len(tracks)
        new_specs = []
        for i, spec in enumerate(specs):
            if track_for[i] is not None:
                continue
            if _is_audio(spec):
                song.create_audio_track(index)
            else:
                song.create_midi_track(index)
            track = song.tracks[index]
            index += 1
            self._rename_track(track, spec)
            track_for[i] = track
            self.created.append(track)
            new_specs.append((track, spec))
        yield

        # 2. Clips MIDI (le build-up va dans une nouvelle scene : l'automation n'existe que dans les clips Session)
        scene_index = self._create_buildup_scene(track_for) if buildup else None
        if buildup and scene_index is None:
            raise RuntimeError("impossible de creer une scene pour le build-up")
        clips = []
        for track, spec in zip(track_for, specs):
            if _is_audio(spec):
                clips.append(self._audio_clip(track, spec, replace=track in self.updated))
            elif track in self.updated:
                clips.append(self._replace_clip(track, spec))
            else:
                clips.append(self._create_clip(track, spec, scene_index))
        yield

        # 3. Un Simpler avec le sample sur chaque nouvelle piste ; nouveau sample dans le Simpler des pistes liees
        self._browser_wait = BROWSER_WAIT_TICKS
        for track, spec in zip(track_for, specs):
            is_new = track in self.created
            if not is_new and track not in self.updated:
                continue
            if _is_audio(spec):   # piste audio (mode loop) : le fichier est dans le clip, on regle juste le fader
                self._set_volume_db(track, float(spec.get("volumeDb", 0.0)))
                continue
            sample = spec.get("sample") or ""
            if not sample:
                continue
            outcome = []
            loader = self._load_sample(track, spec, library_folder, outcome) if is_new \
                else self._update_sample(track, spec, library_folder, outcome)
            for _ in loader:
                yield
            if not outcome:
                self.warnings.append("%s : sample a glisser a la main (%s)" % (spec.get("name"), sample))
                continue
            if self._configure_simpler(track):
                self.instruments_loaded += 1
            else:
                self.warnings.append("%s : instrument non trouve" % spec.get("name"))
            self._apply_levels(track, spec)

        for track, spec in zip(track_for, specs):
            if spec.get("lane") is not None:
                self.links.append({"lane": spec.get("lane"), "name": track.name,
                                   "sample": spec.get("sampleName") or os.path.basename(spec.get("sample") or "")})

        # 4. Build-up : effets + automations
        if buildup:
            for track, spec, clip in zip(track_for, specs, clips):
                for _ in self._apply_buildup(track, spec, clip, buildup):
                    yield
                yield

        if self.created:
            song.view.selected_track = self.created[0]
        elif self.reused:
            song.view.selected_track = self.reused[0]

    # ---- details

    def _rename_track(self, track, spec):
        track.name = spec.get("name", "Drum")
        if spec.get("color") is not None:
            try:
                track.color = int(spec["color"])
            except Exception:
                pass

    def _load_sample(self, track, spec, library_folder, outcome):
        """Charge le sample dans un nouveau Simpler (insertion directe, sinon par le navigateur)."""
        sample = spec.get("sample") or ""
        if self._load_sample_direct(track, sample):
            outcome.append(True)
        elif library_folder is not None:
            item = None
            path = ["Dovaky Beat", self.job.get("folderName", ""), spec.get("sampleName", os.path.basename(sample))]
            for _ in range(self._browser_wait):
                item = self._find_browser_item(path)
                if item is not None:
                    break
                yield
            if item is None:
                self._browser_wait = 10  # inutile d'attendre encore 15 s pour les suivants
                return
            before = len(list(track.devices))
            self.song.view.selected_track = track
            self.app.browser.load_item(item)
            outcome.append(True)
            for _ in range(DEVICE_WAIT_TICKS):
                if len(list(track.devices)) > before:
                    break
                yield

    def _update_sample(self, track, spec, library_folder, outcome):
        """Piste liee : remplace le sample du Simpler (Live 12), sinon remplace le Simpler lui-meme."""
        sample = spec.get("sample") or ""
        devices = list(track.devices)
        simpler = None
        for device in devices:
            if getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
                simpler = device
                break
        if simpler is not None and hasattr(simpler, "replace_sample"):
            try:
                simpler.replace_sample(sample)
                outcome.append(True)
                return
            except Exception as error:
                self.log("Dovaky Beat: replace_sample a echoue (%s)" % error)
        if simpler is not None:
            try:
                track.delete_device(devices.index(simpler))
            except Exception as error:
                self.log("Dovaky Beat: ancien Simpler non supprime (%s)" % error)
                self.warnings.append("%s : ancien Simpler a remplacer a la main" % spec.get("name"))
                return
        for _ in self._load_sample(track, spec, library_folder, outcome):
            yield

    def _find_linked_tracks(self, specs):
        """Pistes liees : meme nom que lors du dernier export ; a nom egal, celle qui joue le sample d'alors."""
        result = [None] * len(specs)
        taken = []
        for i, spec in enumerate(specs):
            link = spec.get("link") or {}
            if not link.get("track"):
                continue
            want_midi = not _is_audio(spec)
            candidates = [t for t in self.song.tracks
                          if t.name == link["track"] and t not in taken
                          and bool(getattr(t, "has_midi_input", want_midi)) == want_midi]
            if not candidates:
                continue
            wanted = _normalise(link.get("sample"))
            exact = [t for t in candidates if _normalise(_simpler_sample_name(t)) == wanted]
            result[i] = (exact or candidates)[0]
            taken.append(result[i])
        return result

    def _audio_clip(self, track, spec, replace=False):
        """Mode loop : clip audio avec la boucle rendue par le plugin (Live 12 et plus)."""
        path = spec.get("sample") or ""
        name = spec.get("name", "Loop")
        names = (name, (spec.get("link") or {}).get("track"))
        clip = None
        try:
            if self.job.get("target") == "arrangement" and hasattr(track, "create_audio_clip"):
                bar = self._bar_length()
                start = math.floor(self.song.current_song_time / bar) * bar
                if replace:
                    for old in list(getattr(track, "arrangement_clips", [])):
                        if old.name in names and old.start_time <= start + 1e-6 < old.end_time:
                            start = old.start_time
                            track.delete_clip(old)
                            break
                clip = track.create_audio_clip(path, start)
            else:
                slot = None
                if replace:
                    for candidate in track.clip_slots:
                        if candidate.has_clip and candidate.clip.name in names:
                            slot = candidate
                            break
                if slot is None:
                    scenes = list(self.song.scenes)
                    selected = self.song.view.selected_scene
                    slot = track.clip_slots[scenes.index(selected) if selected in scenes else 0]
                if hasattr(slot, "create_audio_clip"):
                    if slot.has_clip:
                        slot.delete_clip()
                    slot.create_audio_clip(path)
                    clip = slot.clip
        except Exception as error:
            self.log("Dovaky Beat: clip audio non cree (%s)" % error)
            clip = None
        if clip is None:
            self.warnings.append("%s : loop a glisser a la main (Live 12 requis) : %s" % (name, os.path.basename(path)))
            return None
        try:
            clip.name = name
            clip.looping = True
        except Exception:
            pass
        return clip

    def _replace_clip(self, track, spec):
        """Piste liee : remplace le clip Dovaky existant (meme nom) a sa place, sinon en cree un."""
        names = (spec.get("name"), (spec.get("link") or {}).get("track"))
        length = float(self.job.get("lengthBeats", 16.0))
        if self.job.get("target") == "arrangement" and hasattr(track, "create_midi_clip"):
            bar = self._bar_length()
            cursor = math.floor(self.song.current_song_time / bar) * bar
            for old in list(getattr(track, "arrangement_clips", [])):
                if old.name in names and old.start_time <= cursor + 1e-6 < old.end_time:
                    start = old.start_time
                    try:
                        track.delete_clip(old)
                        clip = track.create_midi_clip(start, length)
                        clip.name = spec.get("name", "Drum")
                        self._add_notes(clip, spec.get("notes", []))
                        return clip
                    except Exception as error:
                        self.log("Dovaky Beat: clip Arrangement non remplace (%s)" % error)
                    break
            return self._create_clip(track, spec)
        for slot in track.clip_slots:
            if slot.has_clip and slot.clip.name in names:
                slot.delete_clip()
                slot.create_clip(length)
                clip = slot.clip
                clip.name = spec.get("name", "Drum")
                self._add_notes(clip, spec.get("notes", []))
                return clip
        return self._create_clip(track, spec)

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

    def _create_clip(self, track, spec, scene_index=None):
        length = float(self.job.get("lengthBeats", 16.0))
        clip = None

        if scene_index is None and self.job.get("target") == "arrangement":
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
            if scene_index is None:
                scenes = list(self.song.scenes)
                selected_scene = self.song.view.selected_scene
                scene_index = scenes.index(selected_scene) if selected_scene in scenes else 0
            slot = track.clip_slots[scene_index]
            if slot.has_clip:
                slot.delete_clip()
            slot.create_clip(length)
            clip = slot.clip

        clip.name = spec.get("name", "Drum")
        if self.job.get("buildup"):
            clip.name = "%s - build-up" % spec.get("name", "Drum")
        self._add_notes(clip, spec.get("notes", []))
        return clip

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

    def _apply_levels(self, track, spec):
        """Normalisation : gain du Simpler (le sample reste d'origine) ; ce qui depasse ses limites va sur le fader."""
        gain = float(spec.get("gainDb", 0.0))
        remainder = gain
        if "gainDb" in spec:   # meme a 0 dB : une mise a jour remet le gain precedent a zero
            remainder = self._set_simpler_gain(track, gain)
        self._set_volume_db(track, float(spec.get("volumeDb", 0.0)) + remainder)

    def _set_simpler_gain(self, track, gain_db):
        """Met le gain du Simpler a sa valeur par defaut + gain_db. Renvoie ce qui n'a pas pu y etre mis."""
        simpler = None
        for device in track.devices:
            if getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
                simpler = device
                break
        if simpler is None:
            return gain_db
        for name in ("gain", "sample gain", "volume"):
            param = _find_param(simpler, (name,))
            if param is None:
                continue
            try:
                default = getattr(param, "default_value", None)
                base = _parse_db(param.str_for_value(default)) if default is not None else 0.0
                if base <= -999.0:
                    continue
                achieved = _set_param_db(param, base + gain_db)
                return (base + gain_db) - achieved
            except Exception as error:
                self.log("Dovaky Beat: gain du Simpler non regle (%s)" % error)
        self.warnings.append("%s : gain du Simpler introuvable, normalisation sur le fader" % track.name)
        return gain_db

    def _set_volume_db(self, track, db):
        """Regle le fader en dB en cherchant la valeur dont l'affichage correspond (meme a 0 dB : mise a jour)."""
        try:
            achieved = _set_param_db(track.mixer_device.volume, db)
            if db - achieved > 0.5:
                self.warnings.append("%s : %+.1f dB manquants (fader au maximum)" % (track.name, db - achieved))
        except Exception as error:
            self.log("Dovaky Beat: volume non regle (%s)" % error)

    # ---- build-up

    def _match_existing_tracks(self, specs):
        """Pour chaque piste du build-up, une piste existante du meme nom dont le Simpler joue le meme sample."""
        result = [None] * len(specs)
        taken = []
        for i, spec in enumerate(specs):
            wanted_sample = _normalise(spec.get("sampleName") or os.path.basename(spec.get("sample") or ""))
            for track in self.song.tracks:
                if track in taken or track.name != spec.get("name"):
                    continue
                if not getattr(track, "has_midi_input", True):
                    continue
                sample = _simpler_sample_name(track)
                if sample is None and not list(track.devices):
                    continue
                if sample is not None and _normalise(sample) != wanted_sample:
                    continue   # (sample illisible sur les vieux Live : on se fie au nom)
                result[i] = track
                taken.append(track)
                break
        return result

    def _create_buildup_scene(self, tracks):
        """Nouvelle scene "Build-up N mesures" juste apres la scene selectionnee."""
        song = self.song
        scenes = list(song.scenes)
        selected = song.view.selected_scene
        index = scenes.index(selected) + 1 if selected in scenes else len(scenes)
        bars = int(self.job["buildup"].get("bars", 0))
        try:
            song.create_scene(index)
            scene = song.scenes[index]
        except Exception as error:
            self.log("Dovaky Beat: create_scene a echoue (%s)" % error)
            # Repli : premiere scene dont les cases sont libres sur toutes les pistes
            for i in range(len(scenes)):
                if all(not t.clip_slots[i].has_clip for t in tracks):
                    index, scene = i, scenes[i]
                    break
            else:
                return None
        self.scene_name = "Build-up %d mesures" % bars
        try:
            scene.name = self.scene_name
        except Exception:
            pass
        try:
            song.view.selected_scene = scene
        except Exception:
            pass
        return index

    def _apply_buildup(self, track, spec, clip, buildup):
        effects = buildup.get("effects", ["filter", "reverb", "pitch", "roll"])
        role = spec.get("buildupRole", "keep")
        length = float(self.job.get("lengthBeats", 16.0))
        name = spec.get("name", "?")
        done = False

        if "filter" in effects:
            holder = []
            for _ in self._ensure_effect(track, "Auto Filter", FILTER_DEVICE, holder):
                yield
            if holder:
                done = self._automate_filter(clip, holder[0], length, name) or done
            else:
                self.warnings.append("%s : Auto Filter non ajoute" % name)

        if "reverb" in effects and role != "cut":   # pas de reverb sur kick / 808 / basse : le drop reste net
            holder = []
            for _ in self._ensure_effect(track, "Reverb", REVERB_DEVICE, holder):
                yield
            if holder:
                done = self._automate_reverb(clip, holder[0], length, name) or done
            else:
                self.warnings.append("%s : Reverb non ajoutee" % name)

        if "pitch" in effects and role == "roll":
            done = self._automate_pitch(clip, track, length, int(buildup.get("bars", 8)), name) or done

        if done:
            self.buildup_tracks += 1

    def _ensure_effect(self, track, browser_name, our_name, holder):
        """Reprend l'effet deja pose par un build-up precedent, sinon l'ajoute en fin de chaine."""
        for device in track.devices:
            if getattr(device, "name", "") == our_name:
                holder.append(device)
                return
        before = list(track.devices)
        device = None
        if hasattr(track, "insert_device"):   # Live 12.1 et plus
            try:
                device = track.insert_device(browser_name)
            except Exception as error:
                self.log("Dovaky Beat: insert_device(%s) a echoue (%s)" % (browser_name, error))
            if device is None:
                added = [d for d in track.devices if d not in before]
                device = added[-1] if added else None
        if device is None:
            item = self._find_effect_item(browser_name)
            if item is not None:
                self.song.view.selected_track = track
                try:
                    self.app.browser.load_item(item)
                except Exception as error:
                    self.log("Dovaky Beat: chargement de %s impossible (%s)" % (browser_name, error))
                    item = None
            if item is not None:
                for _ in range(DEVICE_WAIT_TICKS):
                    added = [d for d in track.devices if d not in before]
                    if added:
                        device = added[-1]
                        break
                    yield
        if device is not None:
            try:
                device.name = our_name
            except Exception:
                pass
            holder.append(device)

    def _find_effect_item(self, name):
        try:
            root = self.app.browser.audio_effects
        except Exception:
            return None
        queue = [(root, 0)]
        while queue:
            item, depth = queue.pop(0)
            for child in item.children:
                if child.name == name and getattr(child, "is_loadable", True):
                    return child
                if depth < 2 and getattr(child, "is_folder", True):
                    queue.append((child, depth + 1))
        return None

    def _envelope(self, clip, param):
        envelope = None
        try:
            envelope = clip.automation_envelope(param)
        except Exception:
            envelope = None
        if envelope is None:
            try:
                envelope = clip.create_automation_envelope(param)
            except Exception as error:
                self.log("Dovaky Beat: automation impossible (%s)" % error)
                return None
        return envelope

    def _ramp(self, clip, param, start, end, length, curve=1.0, from_beat=0.0, neutral=None):
        """Dessine une montee de start a end (marches de 1/16), puis remet "neutral" juste avant le drop."""
        envelope = self._envelope(clip, param)
        if envelope is None:
            return False
        low, high = min(param.min, param.max), max(param.min, param.max)
        span = max(1.0e-9, length - from_beat)
        t = 0.0
        while t < length - 1.0e-9:
            x = 0.0 if t < from_beat else min(1.0, (t + BUILDUP_STEP - from_beat) / span)
            value = start + (end - start) * (x ** curve)
            envelope.insert_step(t, BUILDUP_STEP, max(low, min(high, value)))
            t += BUILDUP_STEP
        if neutral is not None:
            envelope.insert_step(length - BUILDUP_RESET, BUILDUP_RESET, max(low, min(high, neutral)))
        return True

    def _automate_filter(self, clip, device, length, name):
        freq = _find_param(device, ("frequency", "filter freq", "freq"))
        if freq is None:
            self.warnings.append("%s : frequence de l'Auto Filter introuvable" % name)
            return False
        kind = _find_param(device, ("filter type", "type"))
        if kind is not None:
            items = [str(i).lower() for i in (getattr(kind, "value_items", None) or [])]
            highpass = [i for i, label in enumerate(items) if "high" in label or label in ("hp", "hpf")]
            if highpass:
                kind.value = highpass[0]
            else:
                self.warnings.append("%s : passe-haut introuvable dans l'Auto Filter" % name)
        # Hors du build-up, le filtre reste ouvert (passe-haut tout en bas = transparent).
        freq.value = freq.min
        peak = _value_for_display(freq, FILTER_PEAK_HZ, _parse_hz)
        if peak is None:
            peak = freq.min + 0.62 * (freq.max - freq.min)
        return self._ramp(clip, freq, freq.min, peak, length, curve=1.6, neutral=freq.min)

    def _automate_reverb(self, clip, device, length, name):
        wet = _find_param(device, ("dry/wet", "dry wet", "mix"))
        if wet is None:
            self.warnings.append("%s : Dry/Wet de la Reverb introuvable" % name)
            return False
        wet.value = wet.min   # sans effet hors du build-up
        ok = self._ramp(clip, wet, wet.min, wet.min + REVERB_WET_PEAK * (wet.max - wet.min), length,
                        curve=2.0, neutral=wet.min)
        decay = _find_param(device, ("decay time", "decay"))
        if decay is not None:
            start = _value_for_display(decay, REVERB_DECAY_START, _parse_seconds)
            end = _value_for_display(decay, REVERB_DECAY_END, _parse_seconds)
            if start is not None and end is not None:
                decay.value = start
                self._ramp(clip, decay, start, end, length, curve=1.0, neutral=start)
        return ok

    def _automate_pitch(self, clip, track, length, bars, name):
        simpler = None
        for device in track.devices:
            if getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
                simpler = device
                break
        transpose = _find_param(simpler, ("transpose",)) if simpler is not None else None
        if transpose is None:
            self.warnings.append("%s : transposition du Simpler introuvable" % name)
            return False
        base = transpose.value
        top = min(transpose.max, base + PITCH_RISE)
        # Sur 8 et 16 mesures le roulement ne monte que dans la seconde moitie.
        return self._ramp(clip, transpose, base, top, length, from_beat=length / 2.0 if bars >= 8 else 0.0,
                          neutral=base)


def _is_audio(spec):
    return spec.get("type") == "audio"


def _simpler_sample_name(track):
    """Nom du fichier joue par le premier Simpler de la piste, ou None si Live ne le dit pas."""
    for device in track.devices:
        if getattr(device, "class_name", "") not in ("OriginalSimpler", "Simpler"):
            continue
        sample = getattr(device, "sample", None)
        path = getattr(sample, "file_path", None) if sample is not None else None
        if path is None and isinstance(sample, str):
            path = sample
        if path:
            return os.path.basename(path)
    return None


def _find_param(device, names):
    params = list(getattr(device, "parameters", []) or [])
    for wanted in names:
        for param in params:
            if (getattr(param, "name", "") or "").strip().lower() == wanted:
                return param
    for wanted in names:
        for param in params:
            if wanted in (getattr(param, "name", "") or "").strip().lower():
                return param
    return None


def _parse_number_unit(text):
    match = re.search(r"(-?\d+(?:[.,]\d+)?)\s*([a-zA-Z]*)", text or "")
    if not match:
        return None, ""
    return float(match.group(1).replace(",", ".")), match.group(2).lower()


def _parse_hz(text):
    number, unit = _parse_number_unit(text)
    if number is None:
        return None
    return number * 1000.0 if unit.startswith("k") else number


def _parse_seconds(text):
    number, unit = _parse_number_unit(text)
    if number is None:
        return None
    return number / 1000.0 if unit == "ms" else number


def _value_for_display(param, target, parse):
    """Valeur du parametre dont l'affichage (ex. "1.80 kHz", "2.00 s") vaut target. None si introuvable."""
    try:
        low, high = param.min, param.max
        at_low, at_high = parse(param.str_for_value(low)), parse(param.str_for_value(high))
        if at_low is None or at_high is None or not (min(at_low, at_high) <= target <= max(at_low, at_high)):
            return None
        rising = at_high >= at_low
        for _ in range(40):
            mid = (low + high) / 2.0
            shown = parse(param.str_for_value(mid))
            if shown is None:
                return None
            if (shown < target) == rising:
                low = mid
            else:
                high = mid
        return (low + high) / 2.0
    except Exception:
        return None


def _set_param_db(param, db):
    """Met le parametre a la valeur affichee "db" (bornee a sa course). Renvoie les dB obtenus."""
    low, high = param.min, param.max
    if _parse_db(param.str_for_value(high)) <= db:
        param.value = high
    elif _parse_db(param.str_for_value(low)) >= db:
        param.value = low
    else:
        for _ in range(40):
            mid = (low + high) / 2.0
            if _parse_db(param.str_for_value(mid)) < db:
                low = mid
            else:
                high = mid
        param.value = high   # premiere valeur qui s'affiche >= db (l'affichage est arrondi)
    return _parse_db(param.str_for_value(param.value))


def _parse_db(text):
    text = (text or "").strip().lower()
    if "inf" in text:
        return -1000.0
    match = re.search(r"-?\d+(\.\d+)?", text)
    return float(match.group(0)) if match else -1000.0
