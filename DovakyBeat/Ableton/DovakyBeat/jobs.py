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
import traceback

BROWSER_WAIT_TICKS = 150   # ~15 s pour que Live indexe les samples copies
DEVICE_WAIT_TICKS = 30     # ~3 s pour que le Simpler apparaisse
SAMPLE_ATTEMPTS = 3        # replace_sample reessaye si le Simpler reste vide
SAMPLER_NAME = "Dovaky Sampler"   # plugin instrument : une piste de Dovaky Beat en sampler (a la place du Simpler)
SAMPLER_CLAIM = "sampler.claim"   # reglage depose pour le Dovaky Sampler qui va etre charge (il le prend et l'efface)
SAMPLER_ANSWER = "sampler.answer"
SAMPLER_WAIT_TICKS = 100   # ~10 s pour que le plugin apparaisse et prenne son reglage
SAMPLER_UPDATE = "sampler.update"   # nouveau son pour un Dovaky Sampler deja sur sa piste (il se reconnait a son "uid")
SAMPLER_UPDATE_ANSWER = "sampler.updated"
SAMPLER_UPDATE_TICKS = 60  # ~6 s pour qu'il reponde
SIMPLER_CLASSIC = 0        # SimplerDevice.playback_mode : 0 classic, 1 one-shot, 2 slicing
SIMPLER_ONE_SHOT = 1
SIMPLER_SLICING = 2
SLICING_MANUAL = 3         # Sample.slicing_style : 0 transient, 1 beat, 2 region, 3 manual
SLICING_THRU = 2           # SimplerDevice.slicing_playback_mode : 0 mono, 1 poly, 2 thru
SLICE_RELEASE_S = 0.003    # comme le plugin : 3 ms pour couper une tranche
WARP_BEATS = 0             # Clip.warp_mode : 0 beats, 1 tones, 2 texture, 3 re-pitch, 4 complex, 6 complex pro
MUTES_DEVICE = "Dovaky Mutes"   # Utility dont le clip automatise le gain : les 1/16 mutes d'une boucle
DROP_TIMEOUT_S = 180       # piste glissee depuis le plugin : le clip depose doit apparaitre dans ce delai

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
            write_result(jobs_dir, os.path.basename(path)[:-len(".json")], False, "unreadable request: %s" % error, [])
            _remove(working)
    return None


def find_token_clip(song, token):
    """Clip dont le nom porte le jeton d'une piste glissee depuis le plugin (Session ou Arrangement) :
    renvoie (piste, clip) ou None."""
    if not token:
        return None
    for track in list(getattr(song, "tracks", [])):
        for slot in list(getattr(track, "clip_slots", [])):
            try:
                if slot.has_clip and token in (slot.clip.name or ""):
                    return track, slot.clip
            except Exception:
                continue
        for clip in list(getattr(track, "arrangement_clips", []) or []):
            try:
                if token in (clip.name or ""):
                    return track, clip
            except Exception:
                continue
    return None


def grab_detail_clip(song):
    """Le clip MIDI selectionne dans Live (vue de detail) : nom, longueur et notes, temps depuis le debut de
    sa boucle (ou de son marqueur de debut s'il ne boucle pas)."""
    clip = getattr(song.view, "detail_clip", None)
    if clip is None:
        slot = getattr(song.view, "highlighted_clip_slot", None)
        clip = slot.clip if slot is not None and getattr(slot, "has_clip", False) else None
    if clip is None or not getattr(clip, "is_midi_clip", False):
        raise RuntimeError("select a MIDI clip in Live first (click it), then import again")
    looping = bool(getattr(clip, "looping", True))
    start = float(clip.loop_start if looping else getattr(clip, "start_marker", 0.0))
    end = float(clip.loop_end if looping else getattr(clip, "end_marker", clip.length))
    span = max(end - start, 0.0)
    raw = []
    if hasattr(clip, "get_notes_extended"):   # Live 11+
        for n in clip.get_notes_extended(0, 128, start, span):
            if not getattr(n, "mute", False):
                raw.append((n.pitch, n.start_time, n.duration, n.velocity))
    else:
        for n in clip.get_notes(start, 0, span, 128):
            if not n[4]:
                raw.append((n[0], n[1], n[2], n[3]))
    notes = []
    for pitch, time_, duration, velocity in sorted(raw, key=lambda n: (n[1], n[0])):
        if start - 1e-9 <= time_ < end:
            notes.append([int(pitch), round(time_ - start, 6), round(min(duration, end - time_), 6), int(round(velocity))])
    return {"name": clip.name or "", "length": span, "notes": notes}


def promote_drops(jobs_dir, song, now=None):
    """Pistes glissees depuis le plugin : la demande attend en .drop que le clip depose apparaisse dans Live,
    puis devient un .json ordinaire (pris par pick_next_job). Renvoie le nombre de demandes pretes."""
    if not os.path.isdir(jobs_dir):
        return 0
    paths = glob.glob(os.path.join(jobs_dir, "*.drop"))
    if not paths:
        return 0
    now = time.time() if now is None else now
    ready = 0
    for path in paths:
        try:
            with open(path, "rb") as handle:
                data = json.loads(handle.read().decode("utf-8"))
            created = float(data.get("created", os.path.getmtime(path)))
        except Exception:
            _remove(path)
            continue
        if now - created > DROP_TIMEOUT_S:
            _remove(path)   # glisser abandonne
            continue
        if find_token_clip(song, data.get("token")) is not None:
            try:
                os.rename(path, path[:-len(".drop")] + ".json")
                ready += 1
            except OSError:
                pass
    return ready


def write_result(jobs_dir, job_id, ok, message, warnings, tracks=None, clip=None):
    payload = {"ok": bool(ok), "message": message, "warnings": list(warnings)}
    if tracks is not None:
        payload["tracks"] = list(tracks)   # piste du plugin -> piste Ableton (lien pour les mises a jour)
    if clip is not None:
        payload["clip"] = clip             # clip MIDI selectionne dans Live, demande par le plugin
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
        self.sampler_uids = {}     # numero de piste du plugin -> identifiant de son Dovaky Sampler
        self.not_applied = set()   # pistes dont le Dovaky Sampler n'a pas pris le nouveau son
        self.instruments_loaded = 0
        self.buildup_tracks = 0
        self.scene_name = None
        self.grabbed = None

    # ---- resultat

    def summary(self):
        if self.grabbed is not None:
            return "MIDI clip \"%s\" sent to Dovaky Beat (%d notes)" % (self.grabbed["name"], len(self.grabbed["notes"]))
        text = "%d track(s) created, %d sample(s) loaded" % (len(self.created), self.instruments_loaded)
        if self.updated:
            text = "%d track(s) updated, %s" % (len(self.updated), text)
        if self.job.get("buildup"):
            text = "%d-bar build-up in scene \"%s\": %d track(s) reused, %s" % (
                int(self.job["buildup"].get("bars", 0)), self.scene_name or "?", len(self.reused), text)
        if self.warnings:
            text += " - " + " / ".join(self.warnings)
        return text

    def succeed(self):
        write_result(self.job["_jobs_dir"], self.job["id"], True, self.summary(), self.warnings, self.links, self.grabbed)
        _remove(self.working_path)

    def fail(self, message):
        write_result(self.job["_jobs_dir"], self.job["id"], False, message, self.warnings)
        _remove(self.working_path)

    # ---- etapes

    def steps(self):
        if self.job.get("mode") == "grab":
            self.grabbed = grab_detail_clip(self.song)
            return
        specs = list(self.job.get("tracks", []))
        if not specs:
            return

        buildup = self.job.get("buildup") or None
        library_folder = self._copy_samples_to_user_library(specs)
        song = self.song
        if self.job.get("mode") == "drop":
            for _ in self._drop_steps(specs[0], library_folder):
                yield
            return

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
                    self.warnings.append("%s: linked track \"%s\" not found, new track created"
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
            if self._wants_audio(spec):
                song.create_audio_track(index)   # boucle : le fichier d'origine dans un clip audio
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
            if self._wants_audio(spec) and not _is_midi_track(track):
                clips.append(self._audio_clip(track, spec, scene_index, replace=track in self.updated))
            elif track in self.updated:
                clips.append(self._replace_clip(track, spec))
            else:
                clips.append(self._create_clip(track, spec, scene_index))
        yield

        # 3. Un Simpler avec le sample d'origine sur chaque nouvelle piste ; nouveau sample dans le Simpler des
        #    pistes liees. Debut, fin, fondus, hauteur et tranches sont des reglages du Simpler.
        self._browser_wait = BROWSER_WAIT_TICKS
        for track, spec, clip in zip(track_for, specs, clips):
            if track not in self.created and track not in self.updated:
                continue
            # Une erreur sur une piste ne doit jamais empecher les suivantes d'avoir leur Simpler.
            try:
                setup = self._setup_audio(track, spec, clip) if not _is_midi_track(track) \
                    else self._setup_instrument(track, spec, library_folder)
                for _ in setup:
                    yield
            except Exception as error:
                self.log("Dovaky Beat: piste %s\n%s" % (spec.get("name"), traceback.format_exc()))
                self.warnings.append("%s: %s (details in Ableton's Log.txt)" % (spec.get("name"), error))

        for track, spec in zip(track_for, specs):
            self._add_link(track, spec)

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

    def _drop_steps(self, spec, library_folder):
        """Piste glissee depuis le plugin : Live a cree la piste (ou pris celle sous la souris) avec le clip
        depose ; on la regle comme a l'export (nom, couleur, Simpler ou boucle audio, niveaux, lien)."""
        found = find_token_clip(self.song, self.job.get("token"))
        if found is None:
            raise RuntimeError("the dropped clip was not found in Live")
        track, clip = found
        self.created.append(track)
        self._rename_track(track, spec)
        clip.name = spec.get("name", "Drum")
        if _is_midi_track(track):
            # Les notes du clip = celles de l'export (dans Ableton la hauteur est dans le Simpler)
            self._replace_notes(clip, spec.get("notes", []), self._length(spec))
            setup = self._setup_instrument(track, spec, library_folder)
        else:
            setup = self._setup_audio(track, spec, clip)
        yield
        self._browser_wait = BROWSER_WAIT_TICKS
        try:
            for _ in setup:
                yield
        except Exception as error:
            self.log("Dovaky Beat: piste %s\n%s" % (spec.get("name"), traceback.format_exc()))
            self.warnings.append("%s: %s (details in Ableton's Log.txt)" % (spec.get("name"), error))
        self._add_link(track, spec)
        try:
            self.song.view.selected_track = track
        except Exception:
            pass

    def _replace_notes(self, clip, notes, length):
        for remove in (lambda: clip.remove_notes_extended(0, 128, -1.0, length + 1024.0),   # Live 11+
                       lambda: clip.remove_notes(-1.0, 0, length + 1024.0, 128)):
            try:
                remove()
                break
            except Exception:
                continue
        self._add_notes(clip, notes)
        for attribute, value in (("loop_end", length), ("end_marker", length), ("loop_start", 0.0), ("start_marker", 0.0)):
            try:
                setattr(clip, attribute, value)
            except Exception:
                pass

    # ---- details

    def _add_link(self, track, spec):
        """Ce que Dovaky Beat retient de la piste, pour le prochain Update."""
        lane = spec.get("lane")
        if lane is None:
            return
        link = {"lane": lane, "name": track.name,
                "sample": spec.get("sampleName") or os.path.basename(spec.get("sample") or "")}
        if spec.get("state"):
            link["state"] = spec["state"]
        if lane in self.not_applied:   # le sampler a garde l'ancien son : le prochain Update reessaie
            old = spec.get("link") or {}
            link["sample"] = old.get("sample") or ""
            link["state"] = old.get("state") or {}
        if self.sampler_uids.get(lane):
            link["sampler"] = self.sampler_uids[lane]
        self.links.append(link)

    def _setup_instrument(self, track, spec, library_folder):
        """Simpler avec le sample d'origine, reglages du plugin, puis niveaux (meme son, meme volume).
        Piste demandee en Dovaky Sampler : le plugin, avec son reglage ; le Simpler reste le repli."""
        sample = spec.get("sample") or ""
        if not sample:
            return
        is_new = track in self.created
        if spec.get("instrument") == "sampler" and spec.get("sampler"):
            if not is_new and _has_dovaky_sampler(track.devices):
                for _ in self._update_dovaky_sampler(spec):
                    yield
                return
            loaded = []
            for _ in self._load_dovaky_sampler(track, spec, loaded):
                yield
            if loaded:
                self.instruments_loaded += 1
                return
            if not is_new:
                self._remove_instruments(track)
            is_new = True   # repli : un Simpler neuf a la place de l'ancien instrument
        elif not is_new:
            self._remove_dovaky_samplers(track)   # piste liee repassee en Simpler
        outcome = []
        loader = self._load_sample(track, spec, library_folder, outcome) if is_new \
            else self._update_sample(track, spec, library_folder, outcome)
        for _ in loader:
            yield
        if not outcome:
            self.warnings.append("%s: drag the sample in by hand (%s)" % (spec.get("name"), sample))
            return
        configured = []
        try:
            for _ in self._configure_simpler(track, spec, configured):
                yield
        finally:
            # Les niveaux d'abord garantis, meme si un reglage du Simpler a echoue
            self._apply_levels(track, spec)
        if configured:
            self.instruments_loaded += 1
        else:
            self.warnings.append("%s: instrument not found" % spec.get("name"))

    # ---- Dovaky Sampler

    def _find_sampler_item(self):
        """Le Dovaky Sampler dans les plug-ins du navigateur (VST3 de preference), ou None s'il n'est pas installe."""
        cached = getattr(self, "_sampler_item", None)
        if cached is not None:
            return cached or None
        found = []

        def walk(item, depth):
            if depth > 5 or len(found) > 4:
                return
            try:
                children = list(item.children)
            except Exception:
                return
            for child in children:
                name = str(getattr(child, "name", ""))
                if _normalise(name) == _normalise(SAMPLER_NAME) and getattr(child, "is_loadable", True):
                    found.append((depth, child))
                else:
                    walk(child, depth + 1)

        try:
            root = self.app.browser.plugins
        except Exception:
            root = None
        if root is not None:
            for child in list(getattr(root, "children", []) or []):
                if "vst3" in str(getattr(child, "name", "")).lower():
                    walk(child, 1)
            if not found:
                walk(root, 0)
        item = found[0][1] if found else None
        self._sampler_item = item if item is not None else False
        return item

    def _remove_dovaky_samplers(self, track):
        for index in reversed(range(len(list(track.devices)))):
            if _is_dovaky_sampler(list(track.devices)[index]):
                try:
                    track.delete_device(index)
                except Exception as error:
                    self.log("Dovaky Beat: Dovaky Sampler non supprime (%s)" % error)

    def _remove_instruments(self, track):
        """Piste liee : retire le Simpler ou le Dovaky Sampler qu'elle avait (un seul instrument par piste)."""
        for index in reversed(range(len(list(track.devices)))):
            device = list(track.devices)[index]
            if _is_dovaky_sampler(device) or getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
                try:
                    track.delete_device(index)
                except Exception as error:
                    self.log("Dovaky Beat: instrument non supprime (%s)" % error)
                    return False
        return True

    def _update_dovaky_sampler(self, spec):
        """Piste liee qui a deja son Dovaky Sampler : il reste en place, avec tout ce qu'on y a regle. Seulement si le
        son, la hauteur ou le volume ont change dans Dovaky Beat, une demande ("sampler.update") le lui dit."""
        name, link = spec.get("name"), spec.get("link") or {}
        uid = link.get("sampler") or ""
        if uid:
            self.sampler_uids[spec.get("lane")] = uid
        if not _sampler_state_changed(spec):
            return
        jobs_dir = self.job["_jobs_dir"]
        update = os.path.join(jobs_dir, SAMPLER_UPDATE)
        answer = os.path.join(jobs_dir, SAMPLER_UPDATE_ANSWER)
        _remove(answer)
        tmp = update + ".tmp"
        with open(tmp, "w") as handle:
            json.dump({"uid": uid, "oldSample": link.get("sample") or "", "old": link.get("state") or {},
                       "new": spec.get("state") or {}, "patch": spec["sampler"]}, handle)
        _replace_file(tmp, update)
        for tick in range(2 * SAMPLER_UPDATE_TICKS):
            if os.path.exists(answer) or (tick >= SAMPLER_UPDATE_TICKS and os.path.exists(update)):
                break   # (prise mais pas encore finie : un long son se charge, on attend encore)
            yield
        _remove(update)
        reply = {}
        try:
            with open(answer) as handle:
                reply = json.load(handle)
        except Exception:
            pass
        _remove(answer)
        if reply.get("uid"):
            self.sampler_uids[spec.get("lane")] = reply["uid"]
        if reply.get("ok"):
            self.instruments_loaded += 1
            return
        self.not_applied.add(spec.get("lane"))
        self.warnings.append("%s: its %s was kept as it is, without the change made here (%s)"
                             % (name, SAMPLER_NAME, reply.get("message") or "it did not answer"))

    def _load_dovaky_sampler(self, track, spec, loaded):
        """Depose le reglage (fichier "sampler.claim"), charge le plugin sur la piste : le nouveau plugin prend
        le reglage (son, forme, enveloppe) et efface le fichier. Sinon : retire le plugin, repli sur le Simpler."""
        name = spec.get("name")
        item = self._find_sampler_item()
        if item is None:
            self.warnings.append("%s: %s not found in Live's plug-ins (install it, turn on VST3 / Audio Units "
                                 "in Live's settings): Simpler used" % (name, SAMPLER_NAME))
            return
        if track not in self.created and not self._remove_instruments(track):
            self.warnings.append("%s: replace the old instrument by hand" % name)
            return

        jobs_dir = self.job["_jobs_dir"]
        claim = os.path.join(jobs_dir, SAMPLER_CLAIM)
        answer = os.path.join(jobs_dir, SAMPLER_ANSWER)
        _remove(answer)
        tmp = claim + ".tmp"
        with open(tmp, "w") as handle:
            json.dump(spec["sampler"], handle)
        _replace_file(tmp, claim)

        before = [d for d in track.devices]
        try:
            self.song.view.selected_track = track
            self.app.browser.load_item(item)
        except Exception as error:
            self.log("Dovaky Beat: chargement du Dovaky Sampler impossible (%s)" % error)
        device = None
        for _ in range(SAMPLER_WAIT_TICKS):
            new = [d for d in track.devices if d not in before and _is_dovaky_sampler(d)]
            device = new[0] if new else None
            if device is not None and not os.path.exists(claim):
                break
            yield

        taken = device is not None and not os.path.exists(claim)
        _remove(claim)
        reply = {}
        if taken:
            for _ in range(10):   # la reponse suit de pres la prise du reglage
                if os.path.exists(answer):
                    break
                yield
            try:
                with open(answer) as handle:
                    reply = json.load(handle)
            except Exception:
                reply = {}
            _remove(answer)
        if not taken:
            if device is not None:
                self._remove_dovaky_samplers(track)
            self.warnings.append("%s: %s did not load its sound: Simpler used" % (name, SAMPLER_NAME))
            return
        if reply.get("ok") is False:
            self.warnings.append("%s: %s" % (name, reply.get("message") or "sound not loaded in the Dovaky Sampler"))
        loaded.append(device)
        if reply.get("uid"):
            self.sampler_uids[spec.get("lane")] = reply["uid"]
        try:   # le volume (et la normalisation) sont dans le plugin : fader a 0 dB
            _set_param_db(track.mixer_device.volume, 0.0)
        except Exception as error:
            self.log("Dovaky Beat: volume non regle (%s)" % error)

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
        direct = []
        for _ in self._load_sample_direct(track, sample, direct):
            yield
        if direct:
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
                self.warnings.append("%s: replace the old Simpler by hand" % spec.get("name"))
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
            wanted_midi = not self._wants_audio(spec)
            candidates = [t for t in self.song.tracks
                          if t.name == link["track"] and t not in taken and _is_midi_track(t) == wanted_midi]
            if not candidates:
                continue
            wanted = _normalise(link.get("sample"))
            exact = [t for t in candidates if _normalise(_simpler_sample_name(t)) == wanted]
            result[i] = (exact or candidates)[0]
            taken.append(result[i])
        return result

    def _replace_clip(self, track, spec):
        """Piste liee : remplace le clip Dovaky existant (meme nom) a sa place, sinon en cree un."""
        names = (spec.get("name"), (spec.get("link") or {}).get("track"))
        length = self._length(spec)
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
            self.warnings.append("User Library not found")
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

    def _length(self, spec):
        """Longueur du clip : celle de la piste (une boucle ou un clip MIDI peut depasser le motif)."""
        return float(spec.get("lengthBeats", self.job.get("lengthBeats", 16.0)))

    def _scene_index(self):
        scenes = list(self.song.scenes)
        selected_scene = self.song.view.selected_scene
        return scenes.index(selected_scene) if selected_scene in scenes else 0

    def _create_clip(self, track, spec, scene_index=None):
        length = self._length(spec)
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
                self.warnings.append("Arrangement not available in this Live version: clips placed in Session")

        if clip is None:
            if scene_index is None:
                scene_index = self._scene_index()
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

    # ---- boucles en clips audio

    def _audio_clips_supported(self):
        """Live 12 : ClipSlot.create_audio_clip / Track.create_audio_clip. Avant, la boucle reste dans un Simpler."""
        cached = getattr(self, "_audio_supported", None)
        if cached is not None:
            return cached
        supported = False
        cls = getattr(getattr(self.live, "ClipSlot", None), "ClipSlot", None)
        if cls is not None:
            supported = hasattr(cls, "create_audio_clip")
        else:
            for track in self.song.tracks:
                for slot in list(getattr(track, "clip_slots", []))[:1]:
                    supported = hasattr(slot, "create_audio_clip")
                break
        self._audio_supported = supported
        return supported

    def _wants_audio(self, spec):
        if not spec.get("audio") or self.job.get("buildup"):
            return False
        if self._audio_clips_supported():
            return True
        note = "Live 12 needed to place loops as audio clips: loops are in a Simpler (Slicing)"
        if note not in self.warnings:
            self.warnings.append(note)
        return False

    def _audio_clip(self, track, spec, scene_index, replace=False):
        """Clip audio du fichier d'origine (Session : case de la scene choisie ; Arrangement : a la tete de lecture)."""
        path = spec.get("sample") or ""
        names = (spec.get("name"), (spec.get("link") or {}).get("track"))
        if self.job.get("target") == "arrangement" and hasattr(track, "create_audio_clip"):
            bar = self._bar_length()
            start = math.floor(self.song.current_song_time / bar) * bar
            if replace:
                for old in list(getattr(track, "arrangement_clips", [])):
                    if old.name in names and old.start_time <= start + 1e-6 < old.end_time:
                        start = old.start_time
                        try:
                            track.delete_clip(old)
                        except Exception as error:
                            self.log("Dovaky Beat: clip Arrangement non remplace (%s)" % error)
                        break
            clip = None
            try:
                clip = track.create_audio_clip(path, start)
            except Exception as error:
                self.log("Dovaky Beat: create_audio_clip (Arrangement) a echoue (%s)" % error)
            if clip is None:
                for candidate in getattr(track, "arrangement_clips", []):
                    if abs(candidate.start_time - start) < 1e-6:
                        clip = candidate
            if clip is not None:
                return clip
        slot = None
        if replace:
            for candidate in track.clip_slots:
                if candidate.has_clip and candidate.clip.name in names:
                    slot = candidate
                    break
        if slot is None:
            slot = track.clip_slots[scene_index if scene_index is not None else self._scene_index()]
        if slot.has_clip:
            slot.delete_clip()
        try:
            slot.create_audio_clip(path)
        except Exception as error:
            self.log("Dovaky Beat: create_audio_clip a echoue (%s)" % error)
            self.warnings.append("%s: drag the loop in by hand (%s)" % (spec.get("name"), os.path.basename(path)))
            return None
        return slot.clip if slot.has_clip else None

    def _setup_audio(self, track, spec, clip):
        """Boucle d'origine : warp au tempo du projet (longueur exacte), volume, hauteur, 1/16 mutes."""
        if clip is None:
            return
        audio = spec.get("audio") or {}
        name = spec.get("name", "?")
        loop_beats = float(audio.get("loopBeats", 4.0))
        clip.name = name
        try:
            clip.warping = True
        except Exception:
            pass
        try:
            clip.warp_mode = WARP_BEATS   # comme le plugin : chaque 1/16 garde son attaque, la hauteur ne bouge pas
        except Exception:
            pass
        if not self._warp_to_length(clip, loop_beats, float(audio.get("seconds", 0.0))):
            self.warnings.append("%s: check the warp (the loop is %g beats long)" % (name, loop_beats))
        for attribute, value in (("loop_end", loop_beats), ("loop_start", 0.0), ("end_marker", loop_beats),
                                 ("start_marker", 0.0), ("looping", True)):
            try:
                setattr(clip, attribute, value)
            except Exception:
                pass
        pitch = int(audio.get("pitch", 0))
        if pitch:
            try:
                clip.pitch_coarse = pitch
            except Exception:
                self.warnings.append("%s: set Transpose %+d st by hand" % (name, pitch))
        yield
        mutes = audio.get("mutes") or []
        if mutes:
            holder = []
            for _ in self._ensure_effect(track, "Utility", MUTES_DEVICE, holder):
                yield
            if not holder or not self._automate_mutes(clip, holder[0], mutes):
                self.warnings.append("%s: %d muted 1/16 not applied" % (name, len(mutes)))
        self._apply_audio_levels(track, clip, float(audio.get("gainDb", 0.0)))
        self.instruments_loaded += 1

    def _warp_to_length(self, clip, beats, seconds):
        """Le clip doit durer "beats" temps : Live devine le tempo a l'import, on corrige ses warp markers."""
        def length():
            try:
                return float(clip.end_marker) - float(clip.start_marker)
            except Exception:
                return None
        current = length()
        if current is not None and abs(current - beats) < 0.02:
            return True
        if seconds <= 0.0:
            return False
        markers = sorted(list(getattr(clip, "warp_markers", None) or []), key=lambda m: m.beat_time)
        try:
            if len(markers) >= 2:
                first = markers[0]
                targets = [(m, first.beat_time + (m.sample_time - first.sample_time) * beats / seconds) for m in markers[1:]]
                growing = targets[-1][1] > targets[-1][0].beat_time
                for marker, target in (reversed(targets) if growing else targets):
                    clip.move_warp_marker(marker.beat_time, target - marker.beat_time)
            else:
                self._add_warp_marker(clip, beats, seconds)
        except Exception as error:
            self.log("Dovaky Beat: warp markers non regles (%s)" % error)
        current = length()
        return current is not None and abs(current - beats) < 0.02

    def _add_warp_marker(self, clip, beat_time, sample_time):
        marker_class = getattr(getattr(self.live, "Clip", None), "WarpMarker", None)
        attempts = [lambda: clip.add_warp_marker({"beat_time": beat_time, "sample_time": sample_time})]
        if marker_class is not None:
            attempts.insert(0, lambda: clip.add_warp_marker(marker_class(beat_time=beat_time, sample_time=sample_time)))
        for attempt in attempts:
            try:
                attempt()
                return True
            except Exception:
                continue
        return False

    def _automate_mutes(self, clip, device, mutes):
        """Un 1/16 mute = une marche de l'automation du clip : Mute de l'Utility (sinon son Gain a -inf)."""
        mute = _find_param(device, ("mute",))
        param = mute if mute is not None else _find_param(device, ("gain",))
        if param is None:
            return False
        if mute is not None:
            _set_value(mute, mute.min)
            silent = mute.max
        else:
            try:
                _set_param_db(param, 0.0)
            except Exception:
                pass
            silent = param.min
        envelope = self._envelope(clip, param)
        if envelope is None:
            return False
        for start, duration in mutes:
            envelope.insert_step(float(start), float(duration), silent)
        return True

    def _apply_audio_levels(self, track, clip, db):
        """Meme volume que le plugin : le Gain du clip (le fader reste a 0 dB), le reste sur le fader."""
        rest = db
        if hasattr(clip, "gain_display_string"):
            try:
                rest = db - _set_clip_gain_db(clip, db)
            except Exception as error:
                self.log("Dovaky Beat: gain du clip non regle (%s)" % error)
        try:
            rest -= _set_param_db(track.mixer_device.volume, rest)
        except Exception as error:
            self.log("Dovaky Beat: volume non regle (%s)" % error)
        if abs(rest) > 0.5:
            self.warnings.append("%s: %+.1f dB missing (volume at maximum)" % (track.name, rest))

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

    def _load_sample_direct(self, track, sample_path, outcome):
        """Versions recentes de Live : insertion directe d'un Simpler puis remplacement du sample.
        Si l'API n'existe pas (ou echoue) on passe par le navigateur, sans laisser de Simpler vide."""
        if not hasattr(track, "insert_device"):
            return
        before = list(track.devices)
        device = None
        try:
            device = track.insert_device("Simpler")
        except Exception as error:
            self.log("Dovaky Beat: insert_device a echoue (%s)" % error)
            return
        for _ in range(DEVICE_WAIT_TICKS):   # le device peut n'apparaitre qu'au tick suivant
            if device is None:
                device = next((d for d in track.devices if d not in before
                               and getattr(d, "class_name", "") in ("OriginalSimpler", "Simpler")), None)
            if device is not None:
                break
            yield
        if device is not None and hasattr(device, "replace_sample"):
            # Un Simpler tout juste insere peut ignorer replace_sample : on verifie que le sample y est
            # (quand Live le dit), on reessaie, sinon on passe par le navigateur.
            for attempt in range(SAMPLE_ATTEMPTS):
                try:
                    device.replace_sample(sample_path)
                except Exception as error:
                    self.log("Dovaky Beat: replace_sample a echoue (%s)" % error)
                    yield
                    continue
                for _ in range(DEVICE_WAIT_TICKS if attempt else 3):
                    if _device_has_sample(device) is not False:
                        outcome.append(True)
                        return
                    yield
            self.log("Dovaky Beat: le Simpler est reste vide (%s), essai par le navigateur" % sample_path)
        try:
            # Le Simpler vide part (le navigateur en chargera un plein)
            devices = list(track.devices)
            for index in reversed(range(len(devices))):
                d = devices[index]
                if (device is not None and (d is device or d == device)) or \
                        (d not in before and getattr(d, "class_name", "") in ("OriginalSimpler", "Simpler")):
                    track.delete_device(index)
                    break
        except Exception:
            pass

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

    def _configure_simpler(self, track, spec, configured):
        """Mode du Simpler (One-Shot ; Classic quand les notes tiennent le son ; Slicing pour une loop),
        marqueurs, fondus ou enveloppe, hauteur, tranches."""
        simpler = _find_simpler(track)
        if simpler is None:
            if list(track.devices):
                configured.append(True)
            return
        configured.append(True)
        settings = spec.get("simpler") or {}
        slicing = settings.get("mode") == "slicing"
        classic = settings.get("mode") == "classic"
        name = spec.get("name", "?")
        missing = []

        try:
            simpler.playback_mode = SIMPLER_SLICING if slicing else (SIMPLER_CLASSIC if classic else SIMPLER_ONE_SHOT)
        except Exception as error:
            self.log("Dovaky Beat: playback_mode non regle (%s)" % error)
            missing.append("Slicing mode" if slicing else ("Classic mode" if classic else "One-Shot mode"))

        # Le sample peut mettre un instant a se charger (navigateur)
        sample = None
        for _ in range(DEVICE_WAIT_TICKS):
            sample = getattr(simpler, "sample", None)
            if sample is not None and not isinstance(sample, str):
                break
            sample = None
            yield
        if sample is not None:
            try:
                sample.warping = False   # comme dans le plugin : pas d'etirement, la hauteur suit la vitesse
            except Exception:
                pass

        if slicing:
            if sample is None or not self._set_slices(sample, settings.get("slices") or []):
                missing.append("slices (Manual, every 1/16)")
            gate = _set_choice(simpler, "gate")
            if gate:
                try:   # "Thru" : la tranche joue jusqu'au 1/16 suivant (ou jusqu'a la fin de la note)
                    simpler.slicing_playback_mode = SLICING_THRU
                except Exception:
                    pass
            release = _find_param(simpler, ("ve release", "release"))
            if release is not None:
                value = _value_for_display(release, SLICE_RELEASE_S, _parse_seconds)
                _set_value(release, value if value is not None else release.min)
        elif classic:
            # La note tient le son : enveloppe Attack / Sustain plein / Release (le fondu du plugin), sans boucle.
            if sample is None or not self._set_markers(sample, settings):
                if settings.get("start"):
                    missing.append("Start")
            loop = _find_param(simpler, ("s loop on", "loop on"))
            if loop is not None:
                _set_value(loop, loop.min)
            sustain = _find_param(simpler, ("ve sustain",))
            if sustain is not None:
                _set_value(sustain, sustain.max)
            try:
                simpler.retrigger = True
            except Exception:
                pass
            # Le relachement de la note doit couper le son (Gate), jamais "Trigger" qui joue tout le sample
            _set_choice(simpler, "gate", ("trigger mode",))
            for names, ms, label in ((("ve attack",), float(settings.get("attackMs", 0.0)), "Attack"),
                                     (("ve release",), float(settings.get("releaseMs", 0.0)), "Release")):
                if not self._set_ms(simpler, names, ms) and ms > 0.0:
                    missing.append("%s %d ms" % (label, int(round(ms))))
        else:
            if sample is None or not self._set_markers(sample, settings):
                if settings.get("start") or int(settings.get("end", -1)) >= 0:
                    missing.append("Start / End")
            _set_choice(simpler, "trigger", ("trigger mode",))
            try:
                simpler.retrigger = True   # chaque coup coupe le precedent, comme dans le plugin
            except Exception:
                pass
            for names, ms, label in ((("fade in",), float(settings.get("attackMs", 0.0)), "Fade In"),
                                     (("fade out",), float(settings.get("fadeOutMs", 0.0)), "Fade Out")):
                if not self._set_ms(simpler, names, ms) and ms > 0.0:
                    missing.append("%s %d ms" % (label, int(round(ms))))

        # Notes plus douces que 127 (clic droit + glisser dans le plugin) : le volume suit toute la velocite,
        # comme dans le plugin (Live ne la suit qu'a 35 % par defaut).
        if any(float(n[3]) < 127 for n in spec.get("notes", []) if len(n) > 3):
            sensitivity = _find_param(simpler, ("vol < vel", "vol<vel", "volume < velocity"))
            if sensitivity is not None:
                try:
                    sensitivity.value = sensitivity.max
                except Exception:
                    sensitivity = None
            if sensitivity is None:
                missing.append("Vol < Vel 100 %")

        if not self._set_transpose(simpler, float(settings.get("transpose", 0.0))):
            missing.append("Transpose %+.2f st" % float(settings.get("transpose", 0.0)))
        if missing:
            self.warnings.append("%s: set by hand in Simpler: %s" % (name, ", ".join(missing)))

    def _set_markers(self, sample, settings):
        """Debut / fin du son, en echantillons du fichier d'origine. Live refuse un marqueur hors du sample
        (la fin vaut au plus length - 1) ou un debut apres la fin : on borne et on pose dans le bon ordre."""
        try:
            length = int(getattr(sample, "length", 0) or 0)
            last = length - 1 if length > 0 else None
            start = max(0, int(settings.get("start", 0)))
            end = int(settings.get("end", -1))
            if last is not None:
                start = min(start, last)
                end = last if end < 0 else min(end, last)
            if end >= 0 and end <= start:
                end = start + 1 if last is None else min(last, start + 1)
            current_end = getattr(sample, "end_marker", None)
            if end < 0:   # longueur inconnue et pas de fin demandee : on ne touche que le debut
                sample.start_marker = start
            elif current_end is not None and start >= int(current_end):
                sample.end_marker = end      # le debut ne peut pas depasser la fin actuelle
                sample.start_marker = start
            else:
                sample.start_marker = start
                sample.end_marker = end
            return True
        except Exception as error:
            self.log("Dovaky Beat: marqueurs non regles (%s)" % error)
            return False

    def _set_slices(self, sample, slices):
        try:
            sample.slicing_style = SLICING_MANUAL
            sample.clear_slices()
            for frame in slices:
                if int(frame) > 0:
                    sample.insert_slice(int(frame))
            return True
        except Exception as error:
            self.log("Dovaky Beat: tranches non posees (%s)" % error)
            return False

    def _set_ms(self, device, names, ms):
        param = _find_param(device, names)
        if param is None:
            return False
        if ms <= 0.0:
            return _set_value(param, param.min)
        value = _value_for_display(param, ms / 1000.0, _parse_seconds)
        return value is not None and _set_value(param, value)

    def _set_transpose(self, simpler, semitones):
        """Demi-tons fractionnaires : Transpose (entier) + Detune (centiemes)."""
        whole = int(round(semitones))
        cents = (semitones - whole) * 100.0
        transpose = _find_param(simpler, ("transpose",))
        detune = _find_param(simpler, ("detune",))
        ok = True
        if transpose is not None:
            ok = _set_value(transpose, max(transpose.min, min(transpose.max, float(whole)))) or whole == 0
        elif whole != 0:
            ok = False
        if detune is not None:
            ok = (_set_value(detune, max(detune.min, min(detune.max, cents))) or abs(cents) < 1.0) and ok
        elif abs(cents) >= 1.0:
            ok = False
        return ok

    def _apply_levels(self, track, spec):
        """Meme volume que dans le plugin : volume de la piste + normalisation, dans le Simpler
        (sample d'origine, Volume a 0 dB = gain unite comme le plugin). Le fader reste a 0 dB ;
        il ne prend que ce que le Simpler ne peut pas donner (au-dela de son maximum)."""
        total = float(spec.get("volumeDb", 0.0)) + float(spec.get("gainDb", 0.0))
        rest = total
        simpler = _find_simpler(track)
        volume = _find_param(simpler, ("volume",)) if simpler is not None else None
        if volume is not None:
            try:
                rest = total - _set_param_db(volume, total)
            except Exception as error:
                self.log("Dovaky Beat: volume du Simpler non regle (%s)" % error)
        elif simpler is not None:
            self.warnings.append("%s: Simpler volume not found, level on the fader" % track.name)
        try:   # aussi pour une piste liee : les anciennes versions mettaient le volume sur le fader
            rest -= _set_param_db(track.mixer_device.volume, rest)
        except Exception as error:
            self.log("Dovaky Beat: volume non regle (%s)" % error)
        if abs(rest) > 0.5:
            self.warnings.append("%s: %+.1f dB missing (volume at maximum)" % (track.name, rest))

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
        self.scene_name = "Build-up %d bars" % bars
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
                self.warnings.append("%s: Auto Filter not added" % name)

        if "reverb" in effects and role != "cut":   # pas de reverb sur kick / 808 / basse : le drop reste net
            holder = []
            for _ in self._ensure_effect(track, "Reverb", REVERB_DEVICE, holder):
                yield
            if holder:
                done = self._automate_reverb(clip, holder[0], length, name) or done
            else:
                self.warnings.append("%s: Reverb not added" % name)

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
            self.warnings.append("%s: Auto Filter frequency not found" % name)
            return False
        kind = _find_param(device, ("filter type", "type"))
        if kind is not None:
            items = [str(i).lower() for i in (getattr(kind, "value_items", None) or [])]
            highpass = [i for i, label in enumerate(items) if "high" in label or label in ("hp", "hpf")]
            if highpass:
                kind.value = highpass[0]
            else:
                self.warnings.append("%s: high-pass not found in Auto Filter" % name)
        # Hors du build-up, le filtre reste ouvert (passe-haut tout en bas = transparent).
        freq.value = freq.min
        peak = _value_for_display(freq, FILTER_PEAK_HZ, _parse_hz)
        if peak is None:
            peak = freq.min + 0.62 * (freq.max - freq.min)
        return self._ramp(clip, freq, freq.min, peak, length, curve=1.6, neutral=freq.min)

    def _automate_reverb(self, clip, device, length, name):
        wet = _find_param(device, ("dry/wet", "dry wet", "mix"))
        if wet is None:
            self.warnings.append("%s: Reverb Dry/Wet not found" % name)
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
            self.warnings.append("%s: Simpler transpose not found" % name)
            return False
        base = transpose.value
        top = min(transpose.max, base + PITCH_RISE)
        # Sur 8 et 16 mesures le roulement ne monte que dans la seconde moitie.
        return self._ramp(clip, transpose, base, top, length, from_beat=length / 2.0 if bars >= 8 else 0.0,
                          neutral=base)


def _is_midi_track(track):
    return bool(getattr(track, "has_midi_input", True))


def _set_clip_gain_db(clip, db):
    """Gain d'un clip audio (0..1, affiche en dB) a la valeur "db" bornee. Renvoie les dB obtenus."""
    def shown(value):
        clip.gain = value
        return _parse_db(clip.gain_display_string)
    low, high = 0.0, 1.0
    if shown(high) <= db:
        return shown(high)
    if shown(low) >= db:
        return shown(low)
    for _ in range(40):
        mid = (low + high) / 2.0
        if shown(mid) < db:
            low = mid
        else:
            high = mid
    return shown(high)


def _is_dovaky_sampler(device):
    return _normalise(getattr(device, "name", "")) == _normalise(SAMPLER_NAME) \
        and getattr(device, "class_name", "") not in ("OriginalSimpler", "Simpler")


def _has_dovaky_sampler(devices, depth=0):
    """Un Dovaky Sampler parmi ces appareils, ou dans un de leurs racks."""
    for device in devices:
        if _is_dovaky_sampler(device):
            return True
        if depth < 4:
            for chain in list(getattr(device, "chains", None) or []):
                if _has_dovaky_sampler(chain.devices, depth + 1):
                    return True
    return False


def _sampler_state_changed(spec):
    """Le son, la hauteur ou le volume de la piste ont-ils change dans Dovaky Beat depuis le dernier export ?"""
    link = spec.get("link") or {}
    old, new = link.get("state") or {}, spec.get("state") or {}
    if old and new:
        return old.get("source") != new.get("source") \
            or any(abs(float(old.get(k) or 0.0) - float(new.get(k) or 0.0)) > 0.004 for k in ("tune", "volume"))

    def sound(sample):   # "Kick - son.wav" : sans le nom de la piste, qui peut changer
        return _normalise((sample or "").split(" - ", 1)[-1])
    return sound(link.get("sample")) != sound(spec.get("sampleName"))   # lien d'une ancienne version


def _replace_file(source, target):
    """Remplacement atomique (le plugin ne lit jamais un fichier a moitie ecrit)."""
    try:
        os.replace(source, target)
    except AttributeError:   # Python 2
        if os.path.exists(target):
            os.remove(target)
        os.rename(source, target)


def _find_simpler(track):
    for device in track.devices:
        if getattr(device, "class_name", "") in ("OriginalSimpler", "Simpler"):
            return device
    return None


def _set_choice(device, wanted, names=None):
    """Met sur "wanted" (ex. "gate") le premier parametre a choix qui le propose (parmi ceux dont le nom
    contient un de "names", si donne). Renvoie True si fait.
    Live leve une erreur si on lit value_items d'un parametre continu : on ne lit que les parametres quantifies."""
    for param in list(getattr(device, "parameters", []) or []):
        if names and not any(n in str(getattr(param, "name", "")).lower() for n in names):
            continue
        try:
            if not getattr(param, "is_quantized", True):
                continue
            items = [str(i).strip().lower() for i in (param.value_items or [])]
        except Exception:
            continue
        if wanted in items:
            return _set_value(param, items.index(wanted))
    return False


def _device_has_sample(device):
    """True / False si le Simpler dit s'il a un sample, None si cette version de Live ne le dit pas."""
    if not hasattr(device, "sample"):
        return None
    try:
        sample = device.sample
    except Exception:
        return None
    if sample is None:
        return False
    path = getattr(sample, "file_path", None)
    return bool(path) if path is not None else True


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


def _set_value(param, value):
    """Ecrit la valeur d'un parametre de Live ; False (sans exception) si Live la refuse."""
    try:
        param.value = value
        return True
    except Exception:
        return False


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
