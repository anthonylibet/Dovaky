#pragma once

#include "../SampleData.h"
#include <complex>

namespace dovaky::sampler
{
    /** FFT complexe en place (taille puissance de 2). inverse : sans la division par n. */
    void fft (std::vector<std::complex<float>>& a, bool inverse);

    /** Partie tonale (les notes, les resonances) et partie bruit (souffle, timbres, transitoires) d'un son.
        La somme des deux redonne exactement le son. */
    struct SeparatedParts
    {
        SampleData::Ptr tonal, noise;
    };

    /** Separe un son : transformee de Fourier a court terme ; un pic qui depasse nettement le spectre autour de lui
        (et qui dure plus d'une trame) est tonal, le reste est du bruit. Bruit = son - tonal. */
    SeparatedParts separateParts (const SampleData& sample);

    /** Volume et egaliseur (graves 200 Hz, mediums 1,5 kHz, aigus 6 kHz) de chaque partie. */
    struct PartsSettings
    {
        bool on = false;
        float tonalDb = 0.0f, noiseDb = 0.0f;       // -60 : coupe
        float tonalEq[3] { 0.0f, 0.0f, 0.0f };       // dB : graves, mediums, aigus
        float noiseEq[3] { 0.0f, 0.0f, 0.0f };
        bool tonalSolo = false, noiseSolo = false;   // n'entendre qu'une partie (les deux : comme sans solo)

        static constexpr float muteDb = -60.0f;
        /** Tout a 0 dB (a l'arrondi pres) : le son d'origine, sans rien calculer. */
        bool isNeutral() const;
        bool operator== (const PartsSettings& o) const;
        bool operator!= (const PartsSettings& o) const { return ! (*this == o); }
    };

    /** Le son rejoue avec le volume et l'egaliseur de chaque partie. Tout a 0 dB : le son d'origine. */
    SampleData::Ptr mixParts (const SeparatedParts& parts, const PartsSettings& settings);
}
