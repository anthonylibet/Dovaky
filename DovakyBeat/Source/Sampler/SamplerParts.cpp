#include "SamplerParts.h"

#include <complex>

namespace dovaky::sampler
{
    namespace
    {
        using Complex = std::complex<float>;

        /** FFT complexe en place (taille puissance de 2). inverse : sans la division par n. */
        void fft (std::vector<Complex>& a, bool inverse)
        {
            const size_t n = a.size();
            for (size_t i = 1, j = 0; i < n; ++i)
            {
                size_t bit = n >> 1;
                for (; (j & bit) != 0; bit >>= 1)
                    j ^= bit;
                j ^= bit;
                if (i < j)
                    std::swap (a[i], a[j]);
            }
            for (size_t len = 2; len <= n; len <<= 1)
            {
                const double angle = (inverse ? 2.0 : -2.0) * juce::MathConstants<double>::pi / (double) len;
                const Complex step ((float) std::cos (angle), (float) std::sin (angle));
                for (size_t i = 0; i < n; i += len)
                {
                    Complex w (1.0f, 0.0f);
                    for (size_t k = 0; k < len / 2; ++k)
                    {
                        const Complex u = a[i + k], v = a[i + k + len / 2] * w;
                        a[i + k] = u + v;
                        a[i + k + len / 2] = u - v;
                        w *= step;
                    }
                }
            }
        }

        float smoothStep (float lo, float hi, float x)
        {
            const float t = juce::jlimit (0.0f, 1.0f, (x - lo) / (hi - lo));
            return t * t * (3.0f - 2.0f * t);
        }

        /** Filtre biquad (RBJ), calcule en double. */
        struct Biquad
        {
            double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
            double z1 = 0.0, z2 = 0.0;

            void set (double c0, double c1, double c2, double d0, double d1, double d2)
            {
                b0 = c0 / d0; b1 = c1 / d0; b2 = c2 / d0; a1 = d1 / d0; a2 = d2 / d0;
            }
            double process (double x)
            {
                const double y = b0 * x + z1;
                z1 = b1 * x - a1 * y + z2;
                z2 = b2 * x - a2 * y;
                return y;
            }
        };

        enum class Band { low, mid, high };

        Biquad makeBand (Band band, float gainDb, double rate)
        {
            Biquad f;
            const double freq = band == Band::low ? 200.0 : band == Band::mid ? 1500.0 : 6000.0;
            const double w0 = juce::MathConstants<double>::twoPi * juce::jmin (freq, rate * 0.45) / rate;
            const double cosW = std::cos (w0), sinW = std::sin (w0);
            const double A = std::pow (10.0, gainDb / 40.0);
            if (band == Band::mid)
            {
                const double alpha = sinW / (2.0 * 0.8);
                f.set (1.0 + alpha * A, -2.0 * cosW, 1.0 - alpha * A, 1.0 + alpha / A, -2.0 * cosW, 1.0 - alpha / A);
                return f;
            }
            const double alpha = sinW / 2.0 * std::sqrt (2.0), sq = 2.0 * std::sqrt (A) * alpha;
            if (band == Band::low)
                f.set (A * ((A + 1) - (A - 1) * cosW + sq), 2 * A * ((A - 1) - (A + 1) * cosW), A * ((A + 1) - (A - 1) * cosW - sq),
                       (A + 1) + (A - 1) * cosW + sq, -2 * ((A - 1) + (A + 1) * cosW), (A + 1) + (A - 1) * cosW - sq);
            else
                f.set (A * ((A + 1) + (A - 1) * cosW + sq), -2 * A * ((A - 1) + (A + 1) * cosW), A * ((A + 1) + (A - 1) * cosW - sq),
                       (A + 1) - (A - 1) * cosW + sq, 2 * ((A - 1) - (A + 1) * cosW), (A + 1) - (A - 1) * cosW - sq);
            return f;
        }

        bool isZero (float v) { return std::abs (v) < 0.01f; }
    }

    bool PartsSettings::operator== (const PartsSettings& o) const
    {
        auto same = [] (float a, float b) { return std::abs (a - b) < 1.0e-6f; };
        for (int i = 0; i < 3; ++i)
            if (! same (tonalEq[i], o.tonalEq[i]) || ! same (noiseEq[i], o.noiseEq[i]))
                return false;
        return on == o.on && tonalSolo == o.tonalSolo && noiseSolo == o.noiseSolo && same (tonalDb, o.tonalDb) && same (noiseDb, o.noiseDb);
    }

    bool PartsSettings::isNeutral() const
    {
        for (int i = 0; i < 3; ++i)
            if (! isZero (tonalEq[i]) || ! isZero (noiseEq[i]))
                return false;
        return tonalSolo == noiseSolo && std::abs (tonalDb) < 0.01f && std::abs (noiseDb) < 0.01f;
    }

    SeparatedParts separateParts (const SampleData& sample)
    {
        SeparatedParts parts;
        const auto& in = sample.buffer;
        const int frames = in.getNumSamples(), channels = juce::jmin (2, in.getNumChannels());
        if (frames == 0 || channels == 0)
            return parts;

        // ~46 ms par trame (2048 a 44,1 kHz), recouvrement de 3/4
        int n = 256;
        while (n < sample.sampleRate * 0.046)
            n <<= 1;
        const int hop = n / 4, bins = n / 2 + 1;
        std::vector<float> window ((size_t) n);
        for (int i = 0; i < n; ++i)
            window[(size_t) i] = 0.5f - 0.5f * (float) std::cos (juce::MathConstants<double>::twoPi * i / n);

        // Trames depuis -n + hop : chaque echantillon est couvert par 4 trames
        const int firstStart = -n + hop;
        const int numFrames = (frames - firstStart + hop - 1) / hop;

        // Spectre d'une trame d'un canal (calcule deux fois : on ne garde pas tous les spectres en memoire)
        std::vector<Complex> X ((size_t) n);
        auto spectrum = [&] (int t, int ch)
        {
            const int start = firstStart + t * hop;
            const float* x = in.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const int at = start + i;
                X[(size_t) i] = Complex (at >= 0 && at < frames ? x[at] * window[(size_t) i] : 0.0f, 0.0f);
            }
            fft (X, false);
        };

        // 1. Magnitudes du son mono
        std::vector<float> magnitude ((size_t) numFrames * (size_t) bins, 0.0f);
        for (int t = 0; t < numFrames; ++t)
        {
            for (int ch = 0; ch < channels; ++ch)
            {
                spectrum (t, ch);
                for (int k = 0; k < bins; ++k)
                    magnitude[(size_t) t * (size_t) bins + (size_t) k] += std::abs (X[(size_t) k]) / (float) channels;
            }
        }

        // 2. Saillance : magnitude / mediane des 15 cases voisines. Un bruit depasse rarement 2x sa mediane,
        //    un pic tonal la depasse largement. Le masque couvre le lobe de la fenetre (+-2 cases).
        std::vector<float> raw ((size_t) numFrames * (size_t) bins, 0.0f);
        std::array<float, 15> around {};
        for (int t = 0; t < numFrames; ++t)
        {
            const float* m = magnitude.data() + (size_t) t * (size_t) bins;
            float* r = raw.data() + (size_t) t * (size_t) bins;
            float peak = 0.0f;
            for (int k = 0; k < bins; ++k)
                peak = juce::jmax (peak, m[k]);
            if (peak <= 1.0e-9f)
                continue;
            for (int k = 1; k + 1 < bins; ++k)
            {
                if (m[k] < m[k - 1] || m[k] < m[k + 1] || m[k] < peak * 1.0e-4f)
                    continue;   // seulement les pics (au-dessus de -80 dB sous le maximum de la trame)
                int count = 0;
                for (int j = k - 7; j <= k + 7; ++j)
                    around[(size_t) count++] = m[juce::jlimit (0, bins - 1, j)];
                std::nth_element (around.begin(), around.begin() + 7, around.begin() + count);
                const float median = juce::jmax (around[7], 1.0e-12f);
                const float weight = smoothStep (1.0f, 2.0f, std::log2 (m[k] / median));
                for (int j = juce::jmax (0, k - 2); j <= juce::jmin (bins - 1, k + 2); ++j)
                    r[j] = juce::jmax (r[j], weight);
            }
        }
        // Un pic de bruit ne dure qu'une trame : mediane sur 3 trames (le pic d'une note qui glisse reste dans le lobe)
        auto& mask = magnitude;   // les magnitudes ne servent plus
        for (int t = 0; t < numFrames; ++t)
            for (int k = 0; k < bins; ++k)
            {
                const auto at = [&] (int tt) { return raw[(size_t) juce::jlimit (0, numFrames - 1, tt) * (size_t) bins + (size_t) k]; };
                const float a = at (t - 1), b = at (t), c = at (t + 1);
                mask[(size_t) t * (size_t) bins + (size_t) k] = juce::jmax (juce::jmin (a, b), juce::jmin (juce::jmax (a, b), c));
            }

        // 3. Partie tonale : spectre masque, trames recollees (fenetre de synthese, normalisee)
        SampleData::Ptr tonal = new SampleData(), noise = new SampleData();
        for (auto* s : { tonal.get(), noise.get() })
        {
            s->sampleRate = sample.sampleRate;
            s->file = sample.file;
            s->buffer.setSize (channels, frames);
            s->buffer.clear();
        }
        std::vector<float> norm ((size_t) frames, 0.0f);
        std::vector<Complex> Y ((size_t) n);
        for (int t = 0; t < numFrames; ++t)
        {
            const int start = firstStart + t * hop;
            const float* mk = mask.data() + (size_t) t * (size_t) bins;
            for (int ch = 0; ch < channels; ++ch)
            {
                spectrum (t, ch);
                for (int k = 0; k < bins; ++k)
                    Y[(size_t) k] = X[(size_t) k] * mk[k];
                for (int k = 1; k < n / 2; ++k)
                    Y[(size_t) (n - k)] = std::conj (Y[(size_t) k]);
                fft (Y, true);
                float* y = tonal->buffer.getWritePointer (ch);
                for (int i = 0; i < n; ++i)
                    if (const int at = start + i; at >= 0 && at < frames)
                        y[at] += Y[(size_t) i].real() / (float) n * window[(size_t) i];
            }
            for (int i = 0; i < n; ++i)
                if (const int at = start + i; at >= 0 && at < frames)
                    norm[(size_t) at] += window[(size_t) i] * window[(size_t) i];
        }
        for (int ch = 0; ch < channels; ++ch)
        {
            float* y = tonal->buffer.getWritePointer (ch);
            float* z = noise->buffer.getWritePointer (ch);
            const float* x = in.getReadPointer (ch);
            for (int i = 0; i < frames; ++i)
            {
                y[i] = norm[(size_t) i] > 1.0e-6f ? y[i] / norm[(size_t) i] : 0.0f;
                z[i] = x[i] - y[i];   // le reste : la somme redonne le son exact
            }
        }
        parts.tonal = tonal;
        parts.noise = noise;
        return parts;
    }

    SampleData::Ptr mixParts (const SeparatedParts& parts, const PartsSettings& settings)
    {
        if (parts.tonal == nullptr || parts.noise == nullptr)
            return nullptr;
        const auto& t = parts.tonal->buffer;
        const auto& z = parts.noise->buffer;
        const int frames = t.getNumSamples(), channels = t.getNumChannels();
        const double rate = parts.tonal->sampleRate;

        SampleData::Ptr out = new SampleData();
        out->sampleRate = rate;
        out->file = parts.tonal->file;
        out->buffer.setSize (channels, frames);

        auto gainOf = [] (float db) { return db <= PartsSettings::muteDb + 0.01f ? 0.0 : std::pow (10.0, db / 20.0); };
        const bool onlyTonal = settings.tonalSolo && ! settings.noiseSolo, onlyNoise = settings.noiseSolo && ! settings.tonalSolo;
        const double gT = onlyNoise ? 0.0 : gainOf (settings.tonalDb), gN = onlyTonal ? 0.0 : gainOf (settings.noiseDb);
        const bool eqT = ! (isZero (settings.tonalEq[0]) && isZero (settings.tonalEq[1]) && isZero (settings.tonalEq[2]));
        const bool eqN = ! (isZero (settings.noiseEq[0]) && isZero (settings.noiseEq[1]) && isZero (settings.noiseEq[2]));
        for (int ch = 0; ch < channels; ++ch)
        {
            std::array<Biquad, 3> fT, fN;
            for (int b = 0; b < 3; ++b)
            {
                fT[(size_t) b] = makeBand ((Band) b, settings.tonalEq[b], rate);
                fN[(size_t) b] = makeBand ((Band) b, settings.noiseEq[b], rate);
            }
            const float* a = t.getReadPointer (ch);
            const float* c = z.getReadPointer (ch);
            float* y = out->buffer.getWritePointer (ch);
            for (int i = 0; i < frames; ++i)
            {
                double vt = a[i], vn = c[i];
                if (eqT)
                    for (auto& f : fT)
                        vt = f.process (vt);
                if (eqN)
                    for (auto& f : fN)
                        vn = f.process (vn);
                y[i] = (float) (vt * gT + vn * gN);
            }
        }
        return out;
    }
}
