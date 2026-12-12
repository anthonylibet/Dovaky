#pragma once

#include "Common.h"
#include <juce_audio_basics/juce_audio_basics.h>

namespace dovaky
{
    /** Une tonalite : note de base (0 = C ... 11 = B) et mode. */
    struct MusicalKey
    {
        int pitchClass = -1;
        bool minor = false;
        bool modeKnown = false;    // faux si on ne connait que la note ("C" sans majeur / mineur)

        bool valid() const { return pitchClass >= 0 && pitchClass < 12; }
        /** "A mineur", "C majeur", ou juste "F#" si le mode est inconnu. */
        juce::String name() const;
        bool operator== (const MusicalKey& o) const { return pitchClass == o.pitchClass && minor == o.minor && modeKnown == o.modeKnown; }
    };

    const char* pitchClassName (int pitchClass);   // "C", "C#", ... "B"
    juce::String midiNoteName (float midi);        // "A1 -12 cents"

    /** Parametre global "key" : 0 = Auto (tonalite lue dans Ableton), puis C, Cm, C#, C#m ... Bm. */
    constexpr int numKeyChoices = 25;
    juce::StringArray keyChoiceNames();
    MusicalKey keyForChoice (int choice);          // invalide pour Auto

    /** "C#", "c#", "Db", "Am", "A min", "Bb minor", "F#maj"... (texte de tonalite seul). */
    MusicalKey parseKey (const juce::String& text);
    /** Tonalite ecrite dans un nom de fichier : "Vox_Am_120", "Kick - F#", "Bass in G minor"... */
    MusicalKey keyFromFileName (const juce::String& fileName);
    /** Tonalite de Live (song.root_note / song.scale_name). */
    MusicalKey keyFromLive (int rootNote, const juce::String& scaleName);

    /** Pistes qu'on peut accorder : sons avec une vraie hauteur. */
    inline bool isTunableCategory (int category)
    {
        return category == catKick || category == cat808 || category == catTom || category == catBass || category == catVocal;
    }
    /** Kick / 808 / tom / basse : on cherche la fondamentale grave et on l'accorde sur la tonique. */
    inline bool isBassTuningCategory (int category) { return category == catKick || category == cat808 || category == catTom || category == catBass; }

    /** Hauteur dominante d'un son, en note MIDI (fractionnaire), ou -1 si on ne trouve rien de stable.
        bass = vrai : 28..300 Hz, apres l'attaque (kick, 808, tom, basse) ; sinon 70..1000 Hz (voix). */
    float detectPitch (const juce::AudioBuffer<float>& buffer, double sampleRate, bool bass);

    /** Ce qu'on sait de la hauteur d'un sample. */
    struct SamplePitchInfo
    {
        MusicalKey key;            // donne par Splice ou ecrit dans le nom
        float detectedMidi = -1;   // detection (-1 = rien trouve)
    };

    /** Decalage a appliquer (demi-tons, -6..+6) pour accorder le son sur la tonalite du projet.
        reason recoit une explication courte. Renvoie 0 et ok = faux si on ne peut pas. */
    float tuningShift (const SamplePitchInfo& info, int category, const MusicalKey& project, bool& ok, juce::String& reason);
}
