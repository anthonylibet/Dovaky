#pragma once

#include "../Common.h"

namespace dovaky::fxp
{
    constexpr int numTracks = 6;

    /** Type de depart des pistes : un riser, un downlifter, un impact ; les autres sans type (tous les FX). */
    inline int defaultType (int track) { return track == 0 ? (int) fxRiser : track == 1 ? (int) fxDownlifter : track == 2 ? (int) fxImpact : fxAnyType; }

    /** Le riser se cale par sa fin (il arrive sur la position choisie) ; tous les autres par leur debut. */
    inline bool alignsOnEnd (int type) { return type == fxRiser; }

    /** Tous les combien les FX reviennent (parametre "loop"). */
    constexpr int numLoopChoices = 6;
    constexpr int defaultLoopChoice = 3;   // 8 mesures
    inline int barsForLoopChoice (int choice) { return 1 << juce::jlimit (0, numLoopChoices - 1, choice); }

    /** Grille de la frise : pas en temps (0 = libre). */
    constexpr int numGridChoices = 5;
    constexpr int defaultGridChoice = 3;   // au temps
    inline double gridBeats (int choice)
    {
        static const double beats[numGridChoices] = { 0.0, 0.25, 0.5, 1.0, 4.0 };
        return beats[juce::jlimit (0, numGridChoices - 1, choice)];
    }

    /** Longueur calee sur le tempo (parametre "fit") : libre, la plus proche en mesures, ou une longueur choisie. */
    constexpr int numFitChoices = 8;
    constexpr int fitNearest = 1;
    inline const char* fitName (int choice)
    {
        static const char* names[numFitChoices] = { "Free length", "Nearest bars", "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" };
        return names[juce::jlimit (0, numFitChoices - 1, choice)];
    }
    /** Longueur voulue en temps (0 = libre). naturalBeats : le son d'origine, sans pitch. */
    inline double fitBeats (int choice, double naturalBeats)
    {
        static const double beats[numFitChoices] = { 0.0, 0.0, 2.0, 4.0, 8.0, 16.0, 32.0, 64.0 };
        if (choice != fitNearest)
            return beats[juce::jlimit (0, numFitChoices - 1, choice)];
        if (naturalBeats <= 0.0)
            return 0.0;
        double best = beats[2];
        for (int c = 3; c < numFitChoices; ++c)
            if (std::abs (std::log (beats[c] / naturalBeats)) < std::abs (std::log (best / naturalBeats)))
                best = beats[c];
        return best;
    }

    /** Reste de la division, toujours dans [0, cycle). */
    inline double wrapBeat (double beat, double cycle)
    {
        if (cycle <= 0.0)
            return 0.0;
        beat = std::fmod (beat, cycle);
        if (beat < 0.0)
            beat += cycle;
        return beat >= cycle - 1.0e-9 ? 0.0 : beat;   // un arrondi pres de la fin = le debut du cycle suivant
    }

    /** Calage d'un FX, en temps (beats). Il revient a chaque cycle : la longueur choisie, doublee autant de fois
        qu'il faut pour qu'il tienne sans se chevaucher.
        - riser : arrive pile sur "position" (il commence avant, quitte a deborder sur le cycle precedent) ;
        - les autres : commencent sur "position". */
    struct Timing
    {
        double start = 0.0;    // debut dans le cycle, [0, cycle)
        double length = 0.0;   // duree entendue (pitch compris)
        double cycle = 4.0;
    };

    inline Timing makeTiming (bool onEnd, double position, double fxBeats, double loopBeats)
    {
        Timing t;
        t.cycle = juce::jmax (1.0, loopBeats);
        while (t.cycle < 4096.0 && t.cycle < fxBeats - 1.0e-6)
            t.cycle *= 2.0;
        t.length = fxBeats;
        t.start = wrapBeat (onEnd ? position - fxBeats : position, t.cycle);
        return t;
    }

    /** Durees proposees (secondes entendues) : 0 en bas = pas de minimum, tout en haut = pas de maximum. */
    constexpr double maxRangeSeconds = 30.0;
}
