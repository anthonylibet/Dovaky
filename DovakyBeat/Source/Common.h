#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <cstdint>

namespace dovaky
{
    /** Texte UTF-8 (accents) -> juce::String. */
    inline juce::String fr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    constexpr int numLanes     = 6;                       // 3 pistes Kick / Clap / Hat + 3 libres
    constexpr int stepsPerBar  = 16;
    constexpr int numBars      = 4;
    constexpr int numSteps     = stepsPerBar * numBars;   // 64 pas = 4 mesures de 4/4
    constexpr double beatsPerStep = 0.25;                 // double-croches
    constexpr double patternBeats = numSteps * beatsPerStep;

    /** Note jouee dans Simpler : C3 = 60 = hauteur d'origine du sample. */
    constexpr int simplerRootNote = 60;
    constexpr int normalVelocity  = 100;
    constexpr int accentVelocity  = 127;
    /** Note MIDI d'entree de la premiere piste (C1) ; les suivantes montent d'un demi-ton. */
    constexpr int firstLaneMidiNote = 36;

    enum StepState : uint8_t { stepOff = 0, stepOn = 1, stepAccent = 2 };

    using Pattern = std::array<std::array<uint8_t, numSteps>, numLanes>;

    /** Types de one-shots de batterie reconnus par la bibliotheque. */
    enum Category
    {
        catKick = 0, catClap, catSnare, catRim, catHat, catOpenHat, catShaker,
        catPerc, catTom, catCymbal, cat808, catFx, catVocal,
        numCategories
    };

    struct CategoryInfo
    {
        const char* id;     // identifiant stocke (base, etat du projet)
        const char* name;   // nom affiche / nom de la piste Ableton
    };

    inline const CategoryInfo& categoryInfo (int category)
    {
        static const CategoryInfo infos[numCategories] = {
            { "kick", "Kick" }, { "clap", "Clap" }, { "snare", "Snare" }, { "rim", "Rim" },
            { "hat", "Hat" }, { "openhat", "Open Hat" }, { "shaker", "Shaker" }, { "perc", "Perc" },
            { "tom", "Tom" }, { "cymbal", "Cymbale" }, { "808", "808" }, { "fx", "FX" }, { "vocal", "Voix" },
        };
        return infos[juce::jlimit (0, numCategories - 1, category)];
    }

    inline int categoryFromId (const juce::String& id)
    {
        for (int c = 0; c < numCategories; ++c)
            if (id == categoryInfo (c).id)
                return c;
        return -1;
    }

    /** Categorie par defaut de chaque piste. */
    inline int defaultLaneCategory (int lane)
    {
        static const int defaults[numLanes] = { catKick, catClap, catHat, catOpenHat, catSnare, catPerc };
        return defaults[juce::jlimit (0, numLanes - 1, lane)];
    }

    inline juce::Colour laneColour (int lane)
    {
        static const juce::uint32 colours[numLanes] = { 0xffff5a36, 0xffffc23d, 0xff3dd6ff, 0xff7be38a, 0xffc77dff, 0xffff7eb6 };
        return juce::Colour (colours[juce::jlimit (0, numLanes - 1, lane)]);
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
