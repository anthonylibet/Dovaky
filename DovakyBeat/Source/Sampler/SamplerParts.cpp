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

    SampleData::Ptr hilbert (const SampleData& sample)
    {
        const auto& in = sample.buffer;
        const int frames = in.getNumSamples(), channels = in.getNumChannels();
        SampleData::Ptr out = new SampleData();
        out->sampleRate = sample.sampleRate;
        out->file = sample.file;
        out->buffer.setSize (channels, frames);
        out->buffer.clear();
        if (frames == 0)
            return out;
        size_t n = 1;
        while (n < (size_t) frames * 2)
            n <<= 1;
        std::vector<Complex> a (n);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* x = in.getReadPointer (ch);
            for (size_t i = 0; i < n; ++i)
                a[i] = Complex (i < (size_t) frames ? x[i] : 0.0f, 0.0f);
            fft (a, false);
            // Signal analytique : les frequences positives doublees, les negatives a zero ; sa partie imaginaire est H(x)
            for (size_t k = 1; k < n / 2; ++k)
                a[k] *= 2.0f;
            for (size_t k = n / 2 + 1; k < n; ++k)
                a[k] = 0.0f;
            fft (a, true);
            float* y = out->buffer.getWritePointer (ch);
            const float scale = 1.0f / (float) n;
            for (int i = 0; i < frames; ++i)
                y[i] = a[(size_t) i].imag() * scale;
        }
        return out;
    }

    float wrapDegrees (float degrees)
    {
        float d = std::fmod (degrees + 180.0f, 360.0f);
        if (d < 0.0f)
            d += 360.0f;
        return d - 180.0f;
    }

    SampleData::Ptr rotatePhase (const SampleData& sample, const SampleData& hilbertOfSample, float degrees)
    {
        const auto& x = sample.buffer;
        const auto& h = hilbertOfSample.buffer;
        const int frames = juce::jmin (x.getNumSamples(), h.getNumSamples());
        const int channels = juce::jmin (x.getNumChannels(), h.getNumChannels());
        SampleData::Ptr out = new SampleData();
        out->sampleRate = sample.sampleRate;
        out->file = sample.file;
        out->buffer.setSize (channels, frames);
        const double angle = juce::degreesToRadians ((double) degrees);
        const float c = (float) std::cos (angle), s = (float) std::sin (angle);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* a = x.getReadPointer (ch);
            const float* b = h.getReadPointer (ch);
            float* y = out->buffer.getWritePointer (ch);
            for (int i = 0; i < frames; ++i)
            {
                const float turned = a[i] * c - b[i] * s;
                y[i] = a[i] + rotationWeight (i, sample.sampleRate) * (turned - a[i]);
            }
        }
        return out;
    }

    float rotationWeight (int i, double sampleRate)
    {
        const int fade = juce::jmax (1, (int) std::round (rotationFadeMs * 0.001 * sampleRate));
        if (i >= fade)
            return 1.0f;
        return 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * (float) juce::jmax (0, i) / (float) fade);
    }

    namespace
    {
        /** Le son tourne de a, comme rotatePhase : p + cos(a) q - sin(a) s, avec p = x (1 - w), q = w x, s = w H(x). */
        struct RotationModel
        {
            std::vector<double> p, q, s;
            double pp = 0, qq = 0, ss = 0, pq = 0, ps = 0, qs = 0;

            RotationModel (const std::vector<float>& x, const std::vector<float>& h, size_t length, double rate)
                : p (length), q (length), s (length)
            {
                for (size_t i = 0; i < length; ++i)
                {
                    const double w = rotationWeight ((int) i, rate);
                    p[i] = x[i] * (1.0 - w);
                    q[i] = x[i] * w;
                    s[i] = h[i] * w;
                    pp += p[i] * p[i];
                    qq += q[i] * q[i];
                    ss += s[i] * s[i];
                    pq += p[i] * q[i];
                    ps += p[i] * s[i];
                    qs += q[i] * s[i];
                }
            }

            double energy (double c, double sn) const
            {
                return pp + c * c * qq + sn * sn * ss + 2.0 * c * pq - 2.0 * sn * ps - 2.0 * c * sn * qs;
            }
        };

        /** Correlation de chaque partie du modele avec la reference, a chaque decalage (par Fourier). */
        std::vector<double> correlate (const std::vector<double>& part, const std::vector<Complex>& refSpectrum, int lags)
        {
            std::vector<Complex> a (refSpectrum.size());
            for (size_t i = 0; i < part.size(); ++i)
                a[i] = (float) part[i];
            fft (a, false);
            for (size_t k = 0; k < a.size(); ++k)
                a[k] = std::conj (a[k]) * refSpectrum[k];
            fft (a, true);
            std::vector<double> out ((size_t) lags);
            for (int e = 0; e < lags; ++e)
                out[(size_t) e] = a[(size_t) e].real() / (double) a.size();
            return out;
        }

        float degreesOf (int step, int steps) { return wrapDegrees (360.0f * (float) step / (float) steps); }
    }

    Alignment findAlignment (const std::vector<float>& own, const std::vector<float>& ownTurned,
                             const std::vector<float>& reference, int maxLag, double sampleRate, int keepLag)
    {
        return findAlignment (own, ownTurned, std::vector<std::vector<float>> { reference }, maxLag, sampleRate, keepLag);
    }

    bool needsNewLag (double best, double kept)
    {
        // Mesure, ce qu'on gagne a decaler plutot que tourner seulement : une basse contre elle-meme decalee, 0,14 au
        // plus (la rotation fait presque tout) ; le meme kick 3 ms trop tard, 0,22, et 0,5 a 5 ms. Moins ca se
        // ressemble, plus il en faut (une basse contre un kick : 0,16 pour une ressemblance de 0,2 a 0,5).
        return best >= 0.4 && best - kept >= 0.15 + 0.3 * (1.0 - best);
    }

    Alignment findAlignment (const std::vector<float>& own, const std::vector<float>& ownTurned,
                             const std::vector<std::vector<float>>& references, int maxLag, double sampleRate, int keepLag)
    {
        return findAlignment (std::vector<AlignSound> { { own, ownTurned } }, std::vector<int> (references.size(), 0), references, maxLag, sampleRate, keepLag);
    }

    Alignment findAlignment (const std::vector<AlignSound>& sounds, const std::vector<int>& soundOf,
                             const std::vector<std::vector<float>>& references, int maxLag, double sampleRate, int keepLag)
    {
        Alignment result;
        int length = sounds.empty() ? 0 : std::numeric_limits<int>::max();
        for (const auto& s : sounds)
            length = juce::jmin (length, (int) s.own.size(), (int) s.turned.size());
        if (length == 0 || maxLag < 0 || references.empty() || soundOf.size() != references.size())
            return result;
        for (const auto& reference : references)
            if ((int) reference.size() < length + 2 * maxLag)
                return result;
        const int lags = 2 * maxLag + 1;
        std::vector<RotationModel> models;
        for (const auto& s : sounds)
            models.emplace_back (s.own, s.turned, (size_t) length, sampleRate);
        // Le son edite, une fois par reference (a la note de celle-ci)
        auto energyOf = [&] (double c, double sn)
        {
            double sum = 0.0;
            for (const int k : soundOf)
                sum += models[(size_t) k].energy (c, sn);
            return sum;
        };

        // Correlations et energies de chaque reference, additionnees : le son edite compare a toutes a la fois
        size_t n = 1;
        while (n < (size_t) (2 * length + 2 * maxLag))
            n <<= 1;
        std::vector<double> cp ((size_t) lags, 0.0), cq ((size_t) lags, 0.0), cs ((size_t) lags, 0.0);
        std::vector<double> prefix ((size_t) (length + 2 * maxLag + 1), 0.0);
        for (size_t which = 0; which < references.size(); ++which)
        {
            const auto& reference = references[which];
            const auto& model = models[(size_t) soundOf[which]];
            std::vector<Complex> r (n);
            for (int i = 0; i < length + 2 * maxLag; ++i)
                r[(size_t) i] = reference[(size_t) i];
            fft (r, false);
            const auto p = correlate (model.p, r, lags), q = correlate (model.q, r, lags), z = correlate (model.s, r, lags);
            for (int e = 0; e < lags; ++e)
            {
                cp[(size_t) e] += p[(size_t) e];
                cq[(size_t) e] += q[(size_t) e];
                cs[(size_t) e] += z[(size_t) e];
            }
            double sum = 0.0;
            for (size_t i = 0; i + 1 < prefix.size(); ++i)
            {
                sum += (double) reference[i] * reference[i];
                prefix[i + 1] += sum;
            }
        }

        // Toutes les rotations (par degre) a chaque decalage, puis au dixieme de degre autour de la meilleure
        constexpr int steps = 360;
        std::array<double, steps> cosines {}, sines {}, norms {}, penalties {};
        for (int k = 0; k < steps; ++k)
        {
            const double a = juce::degreesToRadians ((double) degreesOf (k, steps));
            cosines[(size_t) k] = std::cos (a);
            sines[(size_t) k] = std::sin (a);
            norms[(size_t) k] = 1.0 / std::sqrt (juce::jmax (1.0e-20, energyOf (cosines[(size_t) k], sines[(size_t) k])));
            penalties[(size_t) k] = 0.003 * std::abs (degreesOf (k, steps)) / 180.0;
        }
        struct Spot { double score = 0.0; int e = -1, k = 0; };
        // La meilleure rotation a ce decalage, si elle bat `best`
        auto look = [&] (int e, Spot& best)
        {
            // La reference depuis le debut (avant la note compris) jusqu'a la fin du son edite : un son qui
            // demarre apres elle laisse sans reponse ce qu'elle joue avant lui
            const double energy = prefix[(size_t) (e + length)];
            if (energy <= 1.0e-12)
                return;
            const double refNorm = 1.0 / std::sqrt (energy);
            const double lagPenalty = 0.003 * std::abs (e - maxLag) / juce::jmax (1, maxLag);
            for (int k = 0; k < steps; ++k)
            {
                const double dot = cp[(size_t) e] + cosines[(size_t) k] * cq[(size_t) e] - sines[(size_t) k] * cs[(size_t) e];
                const double score = dot * norms[(size_t) k] * refNorm - lagPenalty - penalties[(size_t) k];
                if (score > best.score)
                    best = { score, e, k };
            }
        };
        auto matchAt = [&] (int e, double degrees)
        {
            const double a = juce::degreesToRadians (degrees), c = std::cos (a), sn = std::sin (a);
            const double dot = cp[(size_t) e] + c * cq[(size_t) e] - sn * cs[(size_t) e];
            return dot / std::sqrt (juce::jmax (1.0e-20, energyOf (c, sn)) * prefix[(size_t) (e + length)]);
        };
        Spot best, kept;
        for (int e = 0; e < lags; ++e)
            look (e, best);
        if (best.e < 0 || best.score < 1.0e-3)
            return result;   // rien de ressemblant (silence...)
        // L'Offset ne bouge que si c'est evident : la rotation seule suffit presque toujours
        look (juce::jlimit (-maxLag, maxLag, keepLag) + maxLag, kept);
        result.match = matchAt (best.e, degreesOf (best.k, steps));
        result.keptMatch = kept.e >= 0 ? matchAt (kept.e, degreesOf (kept.k, steps)) : 0.0;
        if (kept.e >= 0 && ! needsNewLag (result.match, result.keptMatch))
        {
            best = kept;
            result.match = result.keptMatch;
        }

        float bestDegrees = degreesOf (best.k, steps);
        double fine = -1.0e300;
        for (int t = -10; t <= 10; ++t)
        {
            const float d = wrapDegrees (degreesOf (best.k, steps) + 0.1f * (float) t);
            if (const double score = matchAt (best.e, d) - 0.003 * std::abs (d) / 180.0; score > fine)
            {
                fine = score;
                bestDegrees = d;
            }
        }
        result.found = true;
        result.lag = best.e - maxLag;
        result.degrees = bestDegrees;
        return result;
    }

    float symmetricRotation (const std::vector<float>& own, const std::vector<float>& ownTurned, double sampleRate)
    {
        const size_t length = juce::jmin (own.size(), ownTurned.size());
        auto peakAt = [&] (double degrees)
        {
            const double a = juce::degreesToRadians (degrees);
            const float c = (float) std::cos (a), s = (float) std::sin (a);
            float peak = 0.0f;
            for (size_t i = 0; i < length; ++i)
            {
                const float w = rotationWeight ((int) i, sampleRate);
                peak = juce::jmax (peak, std::abs (own[i] + w * (own[i] * c - ownTurned[i] * s - own[i])));
            }
            return peak;
        };
        double best = 0.0;
        float bestPeak = peakAt (0.0) * 0.99f;   // moins de 1 % de gagne : on ne tourne pas
        for (int d = -180; d < 180; d += 2)
            if (const float v = peakAt (d); v < bestPeak)
            {
                bestPeak = v;
                best = d;
            }
        const double around = best;
        for (int t = -20; t <= 20; ++t)
            if (const float v = peakAt (around + 0.1 * t); v < bestPeak)
            {
                bestPeak = v;
                best = around + 0.1 * t;
            }
        return wrapDegrees ((float) best);
    }
}
