#include "FxRender.h"

#include <complex>

namespace dovaky::fxp
{
    namespace
    {
        using Complex = std::complex<float>;

        /** FFT complexe en place ; coefficients (ranges etage par etage) et permutation calcules une seule fois. */
        struct Fft
        {
            explicit Fft (size_t size) : n (size), swapped (size)
            {
                for (size_t half = 1; half < n; half *= 2)
                    for (size_t k = 0; k < half; ++k)
                    {
                        const double angle = -juce::MathConstants<double>::pi * (double) k / (double) half;
                        cosines.push_back ((float) std::cos (angle));
                        sines.push_back ((float) std::sin (angle));
                    }
                for (size_t i = 1, j = 0; i < n; ++i)
                {
                    size_t bit = n >> 1;
                    for (; (j & bit) != 0; bit >>= 1)
                        j ^= bit;
                    j ^= bit;
                    swapped[i] = j;
                }
            }

            /** inverse : sans la division par n. */
            void run (std::vector<Complex>& data, bool inverse) const
            {
                for (size_t i = 0; i < n; ++i)
                    if (i < swapped[i])
                        std::swap (data[i], data[swapped[i]]);
                auto* a = reinterpret_cast<float*> (data.data());   // re, im, re, im... (garanti par std::complex)
                const float sign = inverse ? -1.0f : 1.0f;
                size_t stage = 0;
                for (size_t half = 1; half < n; stage += half, half *= 2)
                {
                    const float* c = cosines.data() + stage;
                    const float* s = sines.data() + stage;
                    for (size_t i = 0; i < n; i += 2 * half)
                    {
                        float* x = a + 2 * i;
                        float* y = x + 2 * half;
                        for (size_t k = 0; k < half; ++k)
                        {
                            const float wr = c[k], wi = sign * s[k];
                            const float yr = y[2 * k] * wr - y[2 * k + 1] * wi, yi = y[2 * k] * wi + y[2 * k + 1] * wr;
                            const float xr = x[2 * k], xi = x[2 * k + 1];
                            x[2 * k] = xr + yr;
                            x[2 * k + 1] = xi + yi;
                            y[2 * k] = xr - yr;
                            y[2 * k + 1] = xi - yi;
                        }
                    }
                }
            }

            const size_t n;
            std::vector<size_t> swapped;
            std::vector<float> cosines, sines;
        };

        Complex times (Complex a, Complex b)
        {
            return { a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real() };
        }
    }

    juce::AudioBuffer<float> stretchToLength (const juce::AudioBuffer<float>& source, double ratio, int outLength,
                                              const std::atomic<bool>* cancel)
    {
        const int channels = juce::jlimit (1, 2, source.getNumChannels()), length = source.getNumSamples();
        juce::AudioBuffer<float> out (channels, juce::jmax (1, outLength));
        out.clear();
        if (length <= 0 || outLength <= 0 || ratio <= 0.0)
            return out;

        constexpr int size = 4096, hop = size / 4, bins = size / 2 + 1;
        const Fft fft ((size_t) size);
        std::vector<float> window ((size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        // Hann a l'analyse et a la synthese, recouvrement de 4 : la somme des carres vaut 1,5
        const float scale = 1.0f / (1.5f * (float) size);

        const float* in[2] = { source.getReadPointer (0), source.getReadPointer (channels - 1) };
        using Spectrum = std::array<std::vector<Complex>, 2>;
        Spectrum now, before, previousOut;
        for (auto* s : { &now, &before, &previousOut })
            for (auto& c : *s)
                c.assign ((size_t) bins, {});
        std::vector<Complex> work ((size_t) size);
        std::vector<float> magnitude ((size_t) bins);
        std::vector<int> peaks;

        // Les deux canaux dans une seule FFT ; "centre" est en echantillons du son deja transpose
        auto analyse = [&] (double centre, Spectrum& result)
        {
            for (int i = 0; i < size; ++i)
            {
                const double p = (centre + i - size / 2) * ratio;
                float v[2] = { 0.0f, 0.0f };
                if (p > -1.0 && p < (double) length)
                {
                    const int i0 = (int) (p + 1.0) - 1;   // arrondi vers le bas, meme juste avant le debut
                    const float frac = (float) (p - i0);
                    for (int ch = 0; ch < channels; ++ch)
                    {
                        const float a = i0 >= 0 ? in[ch][i0] : 0.0f, b = i0 + 1 < length ? in[ch][i0 + 1] : 0.0f;
                        v[ch] = a + frac * (b - a);
                    }
                }
                work[(size_t) i] = { v[0] * window[(size_t) i], v[1] * window[(size_t) i] };
            }
            fft.run (work, false);
            for (int k = 0; k < bins; ++k)
            {
                const auto a = work[(size_t) k], b = std::conj (work[(size_t) ((size - k) % size)]);
                const auto d = a - b;
                result[0][(size_t) k] = 0.5f * (a + b);
                result[1][(size_t) k] = { 0.5f * d.imag(), -0.5f * d.real() };
            }
        };

        const double speed = (double) length / ratio / (double) outLength;   // avance dans la source par echantillon de sortie
        for (int frame = -1; (frame * hop) - size / 2 < outLength; ++frame)
        {
            if (cancel != nullptr && cancel->load())
                return {};
            const double centre = frame * hop * speed;
            analyse (centre, now);
            const bool first = frame == -1;
            if (! first)
                analyse (centre - hop, before);

            for (int k = 0; k < bins; ++k)
                magnitude[(size_t) k] = std::norm (now[0][(size_t) k]) + std::norm (now[1][(size_t) k]);
            peaks.clear();
            for (int k = 0; k < bins; ++k)
            {
                bool top = magnitude[(size_t) k] > 0.0f;
                for (int d = 1; d <= 2 && top; ++d)
                    top = (k - d < 0 || magnitude[(size_t) k] > magnitude[(size_t) (k - d)])
                       && (k + d >= bins || magnitude[(size_t) k] >= magnitude[(size_t) (k + d)]);
                if (top)
                    peaks.push_back (k);
            }
            if (peaks.empty())
                peaks.push_back (0);

            // Chaque pic prolonge sa phase de la trame precedente ; les bandes autour tournent avec lui
            for (size_t p = 0; p < peaks.size(); ++p)
            {
                const auto peak = (size_t) peaks[p];
                Complex turn (1.0f, 0.0f);
                if (! first)
                {
                    const auto sum = times (previousOut[0][peak], std::conj (before[0][peak]))
                                   + times (previousOut[1][peak], std::conj (before[1][peak]));
                    if (const float size2 = std::sqrt (std::norm (sum)); size2 > 1.0e-15f)
                        turn = sum / size2;
                }
                const int from = p == 0 ? 0 : (peaks[p - 1] + peaks[p]) / 2 + 1;
                const int to = p + 1 == peaks.size() ? bins : (peaks[p] + peaks[p + 1]) / 2 + 1;
                for (int k = from; k < to; ++k)
                    for (auto& channel : now)
                        channel[(size_t) k] = times (channel[(size_t) k], turn);
            }
            for (size_t ch = 0; ch < 2; ++ch)
                std::copy (now[ch].begin(), now[ch].end(), previousOut[ch].begin());

            for (int k = 0; k < bins; ++k)
            {
                auto left = now[0][(size_t) k], right = now[1][(size_t) k];
                if (k == 0 || k == size / 2)
                {
                    work[(size_t) k] = { left.real(), right.real() };
                    continue;
                }
                work[(size_t) k] = { left.real() - right.imag(), left.imag() + right.real() };
                work[(size_t) (size - k)] = { left.real() + right.imag(), right.real() - left.imag() };
            }
            fft.run (work, true);
            const int at = frame * hop - size / 2;
            for (int i = juce::jmax (0, -at); i < size && at + i < outLength; ++i)
            {
                const float w = window[(size_t) i] * scale;
                out.addSample (0, at + i, work[(size_t) i].real() * w);
                if (channels > 1)
                    out.addSample (1, at + i, work[(size_t) i].imag() * w);
            }
        }
        return out;
    }

    bool writeFloatWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate)
    {
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        if (! stream->openedOk())
            return false;
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate,
                                                                              (unsigned int) buffer.getNumChannels(), 32, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release();   // le writer possede maintenant le flux
        return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()) && writer->flush();
    }
}
