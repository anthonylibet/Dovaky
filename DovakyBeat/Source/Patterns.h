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

    /** Copie un motif d'une mesure (16 pas) sur les 4 mesures. */
    Pattern patternFromPreset (const PatternPreset& preset);

    /** Motif aleatoire mais musical : kick sur le 1, clap sur les temps 2 et 4, hats reguliers. */
    Pattern randomPattern (juce::Random& random);

    /** Convertit une piste du motif en texte ("x.X.") et inversement, pour la sauvegarde. */
    juce::String laneToString (const std::array<uint8_t, numSteps>& steps);
    void laneFromString (const juce::String& text, std::array<uint8_t, numSteps>& steps);
}
