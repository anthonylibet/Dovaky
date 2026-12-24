#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

namespace dovaky::fxp
{
    /** Allonge ou raccourcit un son sans changer sa hauteur (vocodeur de phase, phases verrouillees sur les pics,
        meme rotation a gauche et a droite), puis le transpose : il fait exactement outLength echantillons.
        ratio : vitesse de lecture de la source (2 = une octave plus haut).
        Renvoie un buffer vide si cancel passe a vrai en cours de route. */
    juce::AudioBuffer<float> stretchToLength (const juce::AudioBuffer<float>& source, double ratio, int outLength,
                                              const std::atomic<bool>* cancel = nullptr);

    /** WAV 32 bits flottant : un volume au-dessus de 0 dB n'est pas ecrete. */
    bool writeFloatWav (const juce::File&, const juce::AudioBuffer<float>&, double sampleRate);
}
