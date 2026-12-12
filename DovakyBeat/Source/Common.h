#pragma once

#include <juce_core/juce_core.h>
#include <array>
#include <cstdint>

namespace dovaky
{
    /** Texte UTF-8 (accents) -> juce::String. */
    inline juce::String fr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    constexpr int numLanes     = 3;
    constexpr int stepsPerBar  = 16;
    constexpr int numBars      = 4;
    constexpr int numSteps     = stepsPerBar * numBars;   // 64 pas = 4 mesures de 4/4
    constexpr double beatsPerStep = 0.25;                 // double-croches
    constexpr double patternBeats = numSteps * beatsPerStep;

    /** Note jouee dans Simpler : C3 = 60 = hauteur d'origine du sample. */
    constexpr int simplerRootNote = 60;
    constexpr int normalVelocity  = 100;
    constexpr int accentVelocity  = 127;

    enum StepState : uint8_t { stepOff = 0, stepOn = 1, stepAccent = 2 };

    using Pattern = std::array<std::array<uint8_t, numSteps>, numLanes>;

    struct LaneInfo
    {
        const char* id;        // identifiant des parametres
        const char* name;      // nom affiche / nom de la piste Ableton
        juce::uint32 colour;   // couleur ARGB
        int midiNote;          // note MIDI d'entree qui declenche la piste (General MIDI)
    };

    inline const LaneInfo& laneInfo (int lane)
    {
        static const LaneInfo infos[numLanes] = {
            { "kick", "Kick", 0xffff5a36, 36 },
            { "clap", "Clap", 0xffffc23d, 39 },
            { "hat",  "Hat",  0xff3dd6ff, 42 },
        };
        return infos[juce::jlimit (0, numLanes - 1, lane)];
    }

    inline int velocityForStep (uint8_t state)
    {
        return state == stepAccent ? accentVelocity : normalVelocity;
    }

    /** Decalage (en temps) d'un pas, swing compris. swing : 0..1, 1 = triolet (2/3 - 1/3). */
    inline double stepStartBeats (long long stepIndex, double swing)
    {
        const bool offbeat = ((stepIndex % 2) + 2) % 2 == 1;
        return (double) stepIndex * beatsPerStep + (offbeat ? swing * beatsPerStep / 3.0 : 0.0);
    }

    inline float decibelsToGain (float db) { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

    inline float pitchToRatio (float semitones) { return std::pow (2.0f, semitones / 12.0f); }
}
