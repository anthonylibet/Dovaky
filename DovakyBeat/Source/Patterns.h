#pragma once

#include "Common.h"

namespace dovaky
{
    struct PatternPreset
    {
        const char* name;
        const char* kick;   // 16 caracteres : 'x' = coup, 'X' = accent, '.' = rien
        const char* clap;
        const char* hat;
        float swing;        // 0..1
    };

    const std::vector<PatternPreset>& patternPresets();

    /** Applique un style aux pistes Kick / Clap / Hat (pistes 1 a 3), recopie sur les 4 mesures.
        Les pistes libres (4 a 6) gardent leur motif. */
    void applyPreset (Pattern& pattern, const PatternPreset& preset);

    /** Motif par defaut : electro classique (kick sur chaque temps, clap sur 2 et 4, hat a contretemps). */
    Pattern defaultPattern();

    /** Motif aleatoire mais musical pour une piste, selon sa categorie (kick sur le 1, clap sur 2 et 4...). */
    std::array<uint8_t, numSteps> randomLane (int category, juce::Random& random);

    /** Convertit une piste du motif en texte ("x.X.") et inversement, pour la sauvegarde. */
    juce::String laneToString (const std::array<uint8_t, numSteps>& steps);
    void laneFromString (const juce::String& text, std::array<uint8_t, numSteps>& steps);
}
