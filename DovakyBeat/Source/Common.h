#pragma once

#include <juce_core/juce_core.h>
#include <juce_graphics/juce_graphics.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dovaky
{
    /** Texte UTF-8 (accents) -> juce::String. */
    inline juce::String fr (const char* utf8) { return juce::String::fromUTF8 (utf8); }

    constexpr int numLanes     = 7;                       // 3 pistes Kick / Clap / Hat + 3 libres + Basse
    constexpr int stepsPerBar  = 16;
    constexpr int numBars      = 4;
    constexpr int numSteps     = stepsPerBar * numBars;   // 64 pas = 4 mesures de 4/4 (longueur maximale)
    constexpr double beatsPerStep = 0.25;                 // double-croches
    constexpr double patternBeats = numSteps * beatsPerStep;

    /** Mode d'une piste : one-shot (le motif declenche un son), loop (une boucle calee au tempo, grille de mutes)
        ou MIDI (un fichier MIDI glisse sur la piste joue son sample a la hauteur des notes). */
    enum LaneMode { modeShot = 0, modeLoop, modeMidi, numLaneModes };
    inline const char* laneModeName (int mode)
    {
        static const char* names[numLaneModes] = { "SHOT", "LOOP", "MIDI" };
        return names[juce::jlimit (0, numLaneModes - 1, mode)];
    }
    /** Une piste loop ou MIDI peut etre plus longue que le motif : jusqu'a 32 mesures. */
    constexpr int maxLaneBars = 32;
    constexpr int maxLaneSteps = maxLaneBars * 16;

    /** Longueurs de motif proposees (parametre "length") : 1, 2 ou 4 mesures. */
    inline int barsForLengthChoice (int choice) { return choice <= 0 ? 1 : (choice == 1 ? 2 : 4); }
    inline int stepsForBars (int bars) { return juce::jlimit (1, numBars, bars) * stepsPerBar; }
    inline double beatsForBars (int bars) { return stepsForBars (bars) * beatsPerStep; }

    /** Duree d'un son (parametre "len" de chaque piste) : valeurs de notes calees sur le tempo (1/32 = 1/8 de temps),
        sample entier, ou duree libre en millisecondes (parametre "lenms"). */
    constexpr int numLengthChoices = 10;
    constexpr int fullLengthChoice = 8;
    constexpr int freeLengthChoice = 9;
    constexpr int numTempoLengthChoices = 8;   // indices 0..7 : durees en temps
    inline double lengthChoiceBeats (int choice)    // 0 = pas une duree en temps (entier ou libre)
    {
        static const double beats[numLengthChoices] = { 1.0 / 8, 1.0 / 4, 1.0 / 3, 1.0 / 2, 3.0 / 4, 1.0, 2.0, 4.0, 0.0, 0.0 };
        return beats[juce::jlimit (0, numLengthChoices - 1, choice)];
    }
    inline const char* lengthChoiceName (int choice)
    {
        static const char* names[numLengthChoices] = { "1/32", "1/16", "1/8T", "1/8", "1/8.", "1/4", "1/2", "1 bar", "Full", "Free" };
        return names[juce::jlimit (0, numLengthChoices - 1, choice)];
    }

    /** Note jouee dans Simpler : C3 = 60 = hauteur d'origine du sample. */
    constexpr int simplerRootNote = 60;
    constexpr int normalVelocity  = 127;   // vélocité d'un pas pose d'un clic (MIDI exporté et lecture)
    /** Note MIDI d'entree de la premiere piste (C1) ; les suivantes montent d'un demi-ton. */
    constexpr int firstLaneMidiNote = 36;

    /** Courbe du fondu de sortie, reglable en continu de -1 (chute vite, longue queue discrete)
        a +1 (tient, puis tombe a la fin) ; 0 = lineaire. */
    constexpr float curveLinear = 0.0f, curveFast = -1.0f, curveSlow = 1.0f;
    /** Gain pendant le fondu ; x = part du fondu qui reste (1 = debut du fondu, 0 = fin). */
    inline float fadeCurveGain (float curve, float x)
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        curve = juce::jlimit (-1.0f, 1.0f, curve);
        if (curve < 0.0f)
            return std::pow (x, 1.0f - 2.0f * curve);                       // -1 : x^3
        if (curve > 0.0f)
            return 1.0f - std::pow (1.0f - x, 1.0f + 2.0f * curve);         // +1 : 1 - (1 - x)^3
        return x;
    }

    /** Reglages de forme d'une piste (editeur visuel + boutons DUREE / FONDU). */
    struct ShapeSettings
    {
        double startMs = 0.0;       // debut du son, en ms du sample d'origine
        double lengthBeats = 0.0;   // > 0 : duree calee sur le tempo
        double lengthMs = 0.0;      // > 0 (si lengthBeats == 0) : duree libre
        float fadePercent = 0.0f;   // part de la duree occupee par le fondu
        float curve = curveLinear;  // -1 .. +1
        double attackMs = 0.0;      // montee du son (fondu d'entree), en ms entendues

        bool isNeutral() const
        {
            return startMs <= 0.0 && lengthBeats <= 0.0 && lengthMs <= 0.0 && fadePercent <= 0.0f && attackMs <= 0.0;
        }
    };

    /** Un pas = sa velocite : 0 = vide, 1..127 = coup (127 par defaut, clic droit + glisser pour la changer). */
    enum StepState : uint8_t { stepOff = 0, stepOn = 127 };
    constexpr int velocitySnapSteps = 8;   // Maj + glisser : 8 crans (16, 32, 48, 64, 79, 95, 111, 127)

    /** Velocite la plus proche parmi les 8 crans. */
    inline int snapVelocity (int velocity)
    {
        const int notch = juce::jlimit (1, velocitySnapSteps, juce::roundToInt (velocity * velocitySnapSteps / 127.0));
        return juce::roundToInt (notch * 127.0 / velocitySnapSteps);
    }

    using Pattern = std::array<std::array<uint8_t, numSteps>, numLanes>;

    /** Types de one-shots reconnus par la bibliotheque (batterie, 808, basse, voix, FX). */
    enum Category
    {
        catKick = 0, catClap, catSnare, catRim, catHat, catOpenHat,
        catHats,          // regroupement : hats fermes + ouverts (jamais attribue a un son)
        catShaker,
        catPerc, catTom, catCymbal, cat808, catFx, catVocal,
        catBass,          // one-shots de basse (synthe, reese, sub...) hors 808
        catDrums,         // boucles de batterie completes (mode loop)
        catTops,          // top loops : batterie sans kick (mode loop)
        numCategories
    };

    struct CategoryInfo
    {
        const char* id;     // identifiant stocke (base, etat du projet)
        const char* name;   // nom de la piste Ableton
        const char* label;  // nom affiche dans le menu
    };

    inline const CategoryInfo& categoryInfo (int category)
    {
        static const CategoryInfo infos[numCategories] = {
            { "kick", "Kick", "Kick" }, { "clap", "Clap", "Clap" }, { "snare", "Snare", "Snare" }, { "rim", "Rim", "Rim" },
            { "hat", "Hat", "Closed Hat" }, { "openhat", "Open Hat", "Open Hat" },
            { "hats", "Hats", "All Hats" },
            { "shaker", "Shaker", "Shaker" }, { "perc", "Perc", "Perc" },
            { "tom", "Tom", "Tom" }, { "cymbal", "Cymbal", "Cymbal" }, { "808", "808", "808" }, { "fx", "FX", "FX" },
            { "vocal", "Vocal", "Vocal" }, { "bass", "Bass", "Bass" }, { "drums", "Drums", "Drums (loops)" }, { "tops", "Tops", "Tops (loops)" },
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

    /** Un son de la categorie "sampleCategory" convient-il a une piste reglee sur "laneCategory" ? */
    /** Section FX : les trois emplacements, chacun cale sur la grille. */
    enum FxType { fxRiser = 0, fxDownlifter, fxImpact, numFxTypes };
    inline const char* fxTypeName (int type)
    {
        static const char* names[numFxTypes] = { "Riser", "Downlifter", "Impact" };
        return names[juce::jlimit (0, numFxTypes - 1, type)];
    }
    /** Le riser se cale par sa fin (il arrive sur la position choisie) ; downlifter et impact par leur debut. */
    inline bool fxAlignsOnEnd (int type) { return type == fxRiser; }

    /** Emplacements FX : deux par type (Riser 1, Riser 2, Downlifter 1...). */
    constexpr int fxSlotsPerType = 2;
    constexpr int numFxSlots = numFxTypes * fxSlotsPerType;
    inline int fxSlotType (int slot) { return juce::jlimit (0, numFxTypes - 1, slot / fxSlotsPerType); }
    inline int fxSlotFor (int type, int index) { return type * fxSlotsPerType + index; }
    /** "Riser 1", "Impact 2"... */
    inline juce::String fxSlotName (int slot) { return juce::String (fxTypeName (fxSlotType (slot))) + " " + juce::String (slot % fxSlotsPerType + 1); }

    /** Calage d'un FX sur la grille, en temps (beats). Le FX revient a chaque cycle : le motif repete
        autant de fois qu'il faut (1, 2, 4, 8...) pour que le FX tienne sans se chevaucher.
        - riser : arrive pile sur le pas "positionStep" du cycle (il commence avant, quitte a deborder sur
          le cycle precedent) ;
        - downlifter, impact : commencent sur ce pas.
        Le pas est pris modulo la longueur du cycle (un son plus court raccourcit le cycle). */
    struct FxTiming
    {
        double start = 0.0;    // debut dans le cycle, [0, cycle)
        double length = 0.0;   // duree du FX
        double cycle = 0.0;    // longueur du cycle
        int repeats = 1;       // repetitions du motif par cycle
    };

    inline FxTiming fxTiming (int type, int positionStep, double fxBeats, int patternSteps)
    {
        FxTiming t;
        const double pattern = juce::jmax (1, patternSteps) * beatsPerStep;
        while (t.repeats < 64 && t.repeats * pattern < fxBeats - 1.0e-6)
            t.repeats *= 2;
        t.cycle = t.repeats * pattern;
        t.length = fxBeats;
        const int cycleSteps = t.repeats * juce::jmax (1, patternSteps);
        const double at = ((positionStep % cycleSteps) + cycleSteps) % cycleSteps * beatsPerStep;
        double start = fxAlignsOnEnd (type) ? at - fxBeats : at;
        start = std::fmod (start, t.cycle);
        if (start < 0.0)
            start += t.cycle;
        t.start = start;
        return t;
    }

    /** Plus grand pas ou placer un FX (cycle de 64 motifs de 4 mesures). */
    constexpr int maxFxPositionSteps = 64 * 64;

    /** Filtre de duree des FX, en mesures (0 = toutes) ; un FX y entre si sa duree au tempo du projet est
        la plus proche de ce choix (bornes a mi-chemin, en echelle log). */
    constexpr int numFxLengthChoices = 6;
    inline int fxLengthBarsForChoice (int choice)
    {
        static const int bars[numFxLengthChoices] = { 0, 1, 2, 4, 8, 16 };
        return bars[juce::jlimit (0, numFxLengthChoices - 1, choice)];
    }
    inline void fxSecondsRange (int bars, double bpm, double& minSeconds, double& maxSeconds)
    {
        minSeconds = maxSeconds = 0.0;
        if (bars <= 0 || bpm <= 0.0)
            return;
        const double seconds = bars * 4.0 * 60.0 / bpm;
        minSeconds = bars == 1 ? 0.0 : seconds / std::sqrt (2.0);
        maxSeconds = seconds * std::sqrt (2.0);
    }

    /** "Tous les types" (panneau des styles de toutes les pistes) : tous les sons sauf les FX. */
    constexpr int anyCategory = -1;

    inline bool categoryMatches (int laneCategory, int sampleCategory)
    {
        if (laneCategory == anyCategory)
            return sampleCategory != catFx;
        if (laneCategory == catHats)
            return sampleCategory == catHat || sampleCategory == catOpenHat;
        return laneCategory == sampleCategory;
    }

    /** Categorie par defaut de chaque piste. */
    inline int defaultLaneCategory (int lane)
    {
        static const int defaults[numLanes] = { catKick, catClap, catHat, catOpenHat, catSnare, catPerc, catBass };
        return defaults[juce::jlimit (0, numLanes - 1, lane)];
    }

    /** Volume de depart de chaque piste (dB) : kick et clap -3, hats -6, le reste a 0. */
    inline float defaultLaneVolumeDb (int lane)
    {
        static const float volumes[numLanes] = { -3.0f, -3.0f, -6.0f, -6.0f, 0.0f, 0.0f, 0.0f };
        return volumes[juce::jlimit (0, numLanes - 1, lane)];
    }

    //== Sons recents et sons similaires ==========================================
    /** Choix du filtre "recent" (parametre global) : sons telecharges depuis ... */
    inline juce::StringArray recentChoiceNames() { return { "All", "7 days", "30 days", "6 months" }; }
    inline int recentChoiceDays (int choice)
    {
        static const int days[] = { 0, 7, 30, 182 };
        return days[juce::jlimit (0, 3, choice)];
    }

    /** Poids d'un son dans le tirage au hasard : 1 aujourd'hui, ~0.6 a 1 mois, ~0.3 a 6 mois, ~0.2 a 1 an. */
    inline double recencyWeight (juce::int64 nowMs, juce::int64 addedMs)
    {
        if (addedMs <= 0)
            return 0.15;
        const double days = juce::jmax (0.0, (double) (nowMs - addedMs) / (24.0 * 3600.0 * 1000.0));
        return std::pow (1.0 + days / 30.0, -0.6);
    }

    /** Index tire selon les poids (sans "exclude" s'il reste un autre choix), -1 si tous les poids sont nuls. */
    inline int pickWeighted (const std::vector<double>& weights, int exclude, juce::Random& random)
    {
        double total = 0.0;
        for (size_t i = 0; i < weights.size(); ++i)
            if ((int) i != exclude)
                total += weights[i];
        if (total <= 0.0)
            return -1;
        double r = random.nextDouble() * total;
        int last = -1;
        for (size_t i = 0; i < weights.size(); ++i)
        {
            if ((int) i == exclude || weights[i] <= 0.0)
                continue;
            last = (int) i;
            r -= weights[i];
            if (r < 0.0)
                return (int) i;
        }
        return last;
    }

    constexpr int similarListSize = 40;     // sons proposes par les fleches en mode similaire
    constexpr int similarRandomPool = 12;   // le de choisit parmi les 12 plus proches

    /** Export Ableton d'une piste one-shot : notes MIDI de la duree du son (Simpler en Classic, la fin de la note coupe
        le son) ; par defaut sur le kick et les basses. */
    inline bool defaultGateNotes (int category) { return category == catKick || category == catBass || category == cat808; }
    /** Export Ableton : Simpler transpose pour que le son soit sur C, notes MIDI = notes reelles ; par defaut sur la basse. */
    inline bool defaultRootOnC (int category) { return category == catBass; }

    /** Types qui n'existent qu'en boucle (caches en mode one-shot). */
    inline bool isLoopOnlyCategory (int category) { return category == catDrums || category == catTops; }
    /** Types proposes pour une piste : les FX (risers, impacts...) n'en font pas partie. */
    inline bool isLaneCategory (int category) { return category >= 0 && category < numCategories && category != catFx; }

    inline int velocityForStep (uint8_t state)
    {
        return juce::jlimit (1, 127, (int) state);
    }

    /** Decalage (en temps) d'un pas, swing compris. swing : 0..1, 1 = triolet (2/3 - 1/3). */
    inline double stepStartBeats (long long stepIndex, double swing)
    {
        const bool offbeat = ((stepIndex % 2) + 2) % 2 == 1;
        return (double) stepIndex * beatsPerStep + (offbeat ? swing * beatsPerStep / 3.0 : 0.0);
    }

    // Normalisation : chaque sample est ramene au meme volume percu (sonie "momentanee" sur 100 ms,
    // ponderation K de la norme EBU R128), sans depasser -1 dBFS en crete.
    constexpr float normalizeTargetLufs = -14.0f;
    constexpr float normalizeMaxBoostDb = 24.0f;
    constexpr float normalizeMaxCutDb = 24.0f;
    constexpr float normalizePeakCeilingDb = -1.0f;

    inline float decibelsToGain (float db) { return db <= -60.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

    inline float pitchToRatio (float semitones) { return std::pow (2.0f, semitones / 12.0f); }
}
