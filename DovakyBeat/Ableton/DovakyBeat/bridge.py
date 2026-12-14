# -*- coding: utf-8 -*-
from __future__ import absolute_import, print_function, unicode_literals

import traceback

import Live
from _Framework.ControlSurface import ControlSurface

from . import jobs


class DovakyBeatBridge(ControlSurface):
    """Control Surface sans materiel : sert uniquement a executer les demandes du plugin."""

    POLL_EVERY_TICKS = 3        # update_display est appele ~10 fois par seconde
    HEARTBEAT_EVERY_TICKS = 10  # ~1 s

    def __init__(self, c_instance):
        ControlSurface.__init__(self, c_instance)
        self._ticks = 0
        self._job = None
        self._steps = None
        self._jobs_dir = jobs.jobs_directory()
        self._user_library = jobs.user_library_directory(__file__)
        jobs.ensure_directory(self._jobs_dir)
        self._live_version = self._version_text()
        self._heartbeat()
        self.log_message("Dovaky Beat: surveille %s (User Library : %s)" % (self._jobs_dir, self._user_library))
        self.show_message("Dovaky Beat: bridge active")

    def disconnect(self):
        self._steps = None
        self._job = None
        jobs.remove_heartbeat(self._jobs_dir)
        ControlSurface.disconnect(self)

    def _heartbeat(self):
        root, scale = jobs.song_key(self.song())
        jobs.write_heartbeat(self._jobs_dir, self._live_version, root, scale)

    @staticmethod
    def _version_text():
        try:
            app = Live.Application.get_application()
            return "%d.%d.%d" % (app.get_major_version(), app.get_minor_version(), app.get_bugfix_version())
        except Exception:
            return ""

    def update_display(self):
        ControlSurface.update_display(self)
        self._ticks += 1
        if self._ticks % self.HEARTBEAT_EVERY_TICKS == 0:
            self._heartbeat()
        try:
            if self._steps is None:
                if self._ticks % self.POLL_EVERY_TICKS == 0:
                    self._start_next_job()
            else:
                try:
                    next(self._steps)
                except StopIteration:
                    self._finish()
        except Exception as error:  # ne jamais faire planter Live
            self.log_message("Dovaky Beat: erreur\n" + traceback.format_exc())
            if self._job is not None:
                self._job.fail("%s" % error)
            self._job = None
            self._steps = None

    def _start_next_job(self):
        jobs.promote_drops(self._jobs_dir, self.song())   # pistes glissees depuis le plugin
        picked = jobs.pick_next_job(self._jobs_dir)
        if picked is None:
            return
        job_data, working_path = picked
        self.log_message("Dovaky Beat: nouvelle demande %s" % job_data.get("id"))
        mode = job_data.get("mode")
        self.show_message("Dovaky Beat: setting up the dropped track..." if mode == "drop"
                          else "Dovaky Beat: sending the selected clip..." if mode == "grab"
                          else "Dovaky Beat: creating tracks...")
        self._job = jobs.JobRunner(
            song=self.song(),
            application=Live.Application.get_application(),
            live=Live,
            job=job_data,
            working_path=working_path,
            user_library=self._user_library,
            log=self.log_message,
        )
        self._steps = self._job.steps()

    def _finish(self):
        job = self._job
        self._job = None
        self._steps = None
        if job is not None:
            job.succeed()
            self.show_message("Dovaky Beat: " + job.summary())
