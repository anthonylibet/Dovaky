# -*- coding: utf-8 -*-
"""Dovaky Beat - pont pour Ableton Live 11 / 12.

Ce Remote Script surveille le dossier ou le plugin Dovaky Beat depose ses demandes.
Pour chaque demande il cree une piste MIDI par son (Kick, Clap, Hat), y charge le
sample dans un Simpler et ajoute un clip MIDI de 4 mesures.

Installation : copier ce dossier "DovakyBeat" dans "User Library/Remote Scripts",
redemarrer Live, puis Preferences > Link, Tempo & MIDI > Control Surface : DovakyBeat.
"""
from __future__ import absolute_import, print_function, unicode_literals


def create_instance(c_instance):
    from .bridge import DovakyBeatBridge
    return DovakyBeatBridge(c_instance)
