#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <vector>

namespace dovaky
{
    /** Empreinte d'un son pour trouver des sons similaires :
        - 9 bandes d'une octave (60 Hz .. 16 kHz), energie relative (la forme du spectre, pas le niveau) ;
        - part de bruit (passages par zero), attaque, longueur de la queue, duree totale.
        Toutes les valeurs sont des logarithmes : une meme difference veut dire "x fois plus". */
    constexpr int numSoundFeatures = 13;

    /** "numSamples" premiers echantillons de "buffer" (le debut du son), "totalSeconds" = duree du fichier. */
    std::vector<float> computeSoundFeatures (const juce::AudioBuffer<float>& buffer, int numSamples, double sampleRate,
                                             double totalSeconds);

    /** Poids de chaque caracteristique dans la distance (le timbre et l'enveloppe comptent autant). */
    float soundFeatureWeight (int index);

    /** Distance entre deux empreintes ; "scale" = ecart type de chaque caracteristique dans la bibliotheque. */
    float soundFeatureDistance (const std::vector<float>& a, const std::vector<float>& b, const std::vector<float>& scale);
}
