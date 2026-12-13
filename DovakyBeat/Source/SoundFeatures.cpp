#include "SoundFeatures.h"
#include <cmath>

namespace dovaky
{
    namespace
    {
        constexpr double bandCentres[] = { 60.0, 120.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0 };
        constexpr int numBands = (int) (sizeof (bandCentres) / sizeof (bandCentres[0]));
        static_assert (numBands + 4 == numSoundFeatures, "9 bandes + bruit, attaque, queue, duree");
    }

    std::vector<float> computeSoundFeatures (const juce::AudioBuffer<float>& buffer, int numSamples, double sampleRate,
                                             double totalSeconds)
    {
        numSamples = juce::jmin (numSamples, buffer.getNumSamples());
        if (numSamples < 16 || sampleRate <= 0.0 || buffer.getNumChannels() == 0)
            return {};

        // Mono
        std::vector<float> mono ((size_t) numSamples, 0.0f);
        const float channelGain = 1.0f / (float) buffer.getNumChannels();
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            const auto* src = buffer.getReadPointer (ch);
            for (int i = 0; i < numSamples; ++i)
                mono[(size_t) i] += src[i] * channelGain;
        }

        std::vector<float> features;
        features.reserve (numSoundFeatures);

        // Bandes d'une octave : energie de chacune, puis on retire la moyenne (seule la forme du spectre compte)
        std::vector<float> bands;
        for (double centre : bandCentres)
        {
            double energy = 0.0;
            if (centre < sampleRate * 0.45)
            {
                juce::IIRFilter filter;
                filter.setCoefficients (juce::IIRCoefficients::makeBandPass (sampleRate, centre, 1.41));
                for (int i = 0; i < numSamples; ++i)
                {
                    const float y = filter.processSingleSampleRaw (mono[(size_t) i]);
                    energy += (double) y * y;
                }
            }
            bands.push_back ((float) std::log10 (energy / numSamples + 1.0e-12));
        }
        float mean = 0.0f;
        for (float b : bands) mean += b;
        mean /= (float) bands.size();
        for (float b : bands)
            features.push_back (b - mean);

        // Part de bruit : passages par zero par seconde
        int crossings = 0;
        for (int i = 1; i < numSamples; ++i)
            crossings += (mono[(size_t) i - 1] < 0.0f) != (mono[(size_t) i] < 0.0f) ? 1 : 0;
        features.push_back ((float) std::log10 (crossings / (numSamples / sampleRate) + 1.0));

        // Enveloppe (crete lissee sur ~5 ms) : attaque (jusqu'a 90 % du maximum) et queue (jusqu'a -20 dB)
        const float release = (float) std::exp (-1.0 / (0.005 * sampleRate));
        std::vector<float> env ((size_t) numSamples);
        float e = 0.0f, peak = 0.0f;
        int peakAt = 0;
        for (int i = 0; i < numSamples; ++i)
        {
            const float a = std::abs (mono[(size_t) i]);
            e = a > e ? a : e * release;
            env[(size_t) i] = e;
            if (e > peak) { peak = e; peakAt = i; }
        }
        int attackAt = peakAt;
        for (int i = 0; i <= peakAt; ++i)
            if (env[(size_t) i] >= peak * 0.9f) { attackAt = i; break; }
        int tailEnd = numSamples;
        for (int i = peakAt; i < numSamples; ++i)
            if (env[(size_t) i] < peak * 0.1f) { tailEnd = i; break; }
        features.push_back ((float) std::log10 (attackAt / sampleRate * 1000.0 + 1.0));
        features.push_back ((float) std::log10 ((tailEnd - peakAt) / sampleRate * 1000.0 + 1.0));
        features.push_back ((float) std::log10 (juce::jmax (0.0, totalSeconds) * 1000.0 + 1.0));
        return features;
    }

    float soundFeatureWeight (int index)
    {
        // 9 bandes (timbre) ~ autant que bruit + attaque + queue + duree (enveloppe)
        if (index < numBands)
            return 0.55f;
        return index == numBands ? 1.0f : 1.2f;
    }

    float soundFeatureDistance (const std::vector<float>& a, const std::vector<float>& b, const std::vector<float>& scale)
    {
        if (a.size() != (size_t) numSoundFeatures || b.size() != a.size())
            return 1.0e9f;
        float sum = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const float s = i < scale.size() ? juce::jmax (1.0e-3f, scale[i]) : 1.0f;
            const float d = (a[i] - b[i]) / s * soundFeatureWeight ((int) i);
            sum += d * d;
        }
        return std::sqrt (sum);
    }
}
