#pragma once

#include <cstring>
#include <juce_audio_basics/juce_audio_basics.h>
#include "Common.h"

namespace dovaky
{
    /** Note d'un clip MIDI glisse sur une piste (temps en beats depuis le debut du clip). */
    struct MidiNote
    {
        double start = 0.0, length = 0.25;
        int note = 60;
        int velocity = 127;
    };

    /** Clip MIDI d'une piste en mode MIDI : partage entre l'interface et le thread audio (lecture seule une fois cree). */
    struct MidiClip : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<MidiClip>;

        juce::String name;              // nom du fichier, sans extension
        double lengthBeats = 16.0;      // longueur du clip : mesures entieres (4/4), de 1 a maxLaneBars
        std::vector<MidiNote> notes;    // triees par debut

        int bars() const { return juce::jmax (1, (int) std::round (lengthBeats / 4.0)); }
        int lowestNote() const;
        int highestNote() const;

        /** "debut:duree:note:velocite;..." (etat du projet). */
        juce::String notesToString() const;
        static Ptr fromString (const juce::String& notes, const juce::String& name, double lengthBeats);

        /** Lit un fichier .mid (toutes les pistes et tous les canaux). nullptr + error si rien a jouer. */
        static Ptr load (const juce::File& file, juce::String& error);
        static Ptr fromMidiFile (const juce::MidiFile& midi, const juce::String& name, juce::String& error);

        /** Clip fait de ces notes (triees ; celles qui commencent apres la fin sont ignorees, les autres coupees a la fin). */
        static Ptr fromNotes (std::vector<MidiNote> notes, const juce::String& name, double lengthBeats);

        /** Longueur en mesures entieres qui contient "endBeats" (au moins 1, au plus maxLaneBars). */
        static double roundUpToBars (double endBeats);
    };

    inline bool isMidiFileName (const juce::String& path)
    {
        return path.endsWithIgnoreCase (".mid") || path.endsWithIgnoreCase (".midi");
    }

    /** Fichier MIDI, quel que soit son nom (en-tete "MThd") : un clip exporte par Ableton n'a pas toujours la bonne extension. */
    inline bool isMidiFile (const juce::File& file)
    {
        if (isMidiFileName (file.getFullPathName()))
            return true;
        if (! file.existsAsFile() || file.getSize() < 14)
            return false;
        juce::FileInputStream in (file);
        char header[4] = {};
        return in.openedOk() && in.read (header, 4) == 4 && std::memcmp (header, "MThd", 4) == 0;
    }
}
