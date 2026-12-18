#include "SamplerResynth.h"
#include "SamplerEngine.h"
#include "SamplerParts.h"

namespace dovaky::sampler
{
    namespace
    {
        constexpr double twoPi = juce::MathConstants<double>::twoPi;
        constexpr int periodPoints = 1024;               // points par periode, une fois le son "deroule"
        constexpr int windowPoints = 2 * periodPoints;   // fenetre d'analyse : deux periodes
        constexpr size_t maxModelValues = 2500000;       // tranches x harmoniques (memoire du modele)

        double wrapPhase (double x)
        {
            x = std::fmod (x, twoPi);
            if (x > juce::MathConstants<double>::pi)
                x -= twoPi;
            else if (x < -juce::MathConstants<double>::pi)
                x += twoPi;
            return x;
        }

        /** Interpolation cubique (Catmull-Rom) ; 0 en dehors du son. */
        float cubicAt (const std::vector<float>& x, int i, float t)
        {
            const int n = (int) x.size();
            auto at = [&] (int k) { return k >= 0 && k < n ? x[(size_t) k] : 0.0f; };
            const float y0 = at (i - 1), y1 = at (i), y2 = at (i + 1), y3 = at (i + 2);
            const float c1 = 0.5f * (y2 - y0);
            const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
            const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
            return ((c3 * t + c2) * t + c1) * t + y1;
        }

        std::vector<float> monoOf (const SampleData* s, int frames)
        {
            std::vector<float> x ((size_t) frames, 0.0f);
            if (s == nullptr)
                return x;
            const auto& b = s->buffer;
            const int channels = b.getNumChannels(), n = juce::jmin (frames, b.getNumSamples());
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* p = b.getReadPointer (ch);
                for (int i = 0; i < n; ++i)
                    x[(size_t) i] += p[i] / (float) channels;
            }
            return x;
        }

        /** Bandes du bruit : les memes pour l'analyse et pour toutes les frequences de sortie. */
        std::array<float, ResynthModel::numBands + 1> bandEdges()
        {
            std::array<float, ResynthModel::numBands + 1> e {};
            for (int b = 0; b <= ResynthModel::numBands; ++b)
                e[(size_t) b] = (float) (40.0 * std::pow (18000.0 / 40.0, (double) b / ResynthModel::numBands));
            return e;
        }

    }

    //==============================================================================
    ResynthModel::Ptr analyseResynth (const SampleData& sample, const std::atomic<bool>* cancel)
    {
        auto cancelled = [cancel] { return cancel != nullptr && cancel->load(); };
        const int frames = sample.buffer.getNumSamples();
        const double rate = sample.sampleRate;
        if (frames < 512 || sample.buffer.getNumChannels() == 0 || rate <= 0.0)
            return nullptr;

        ResynthModel::Ptr model = new ResynthModel();
        model->sampleRate = rate;
        model->length = frames;
        model->bandEdges = bandEdges();

        const auto original = monoOf (&sample, frames);
        const auto& tonal = original;
        std::vector<float> noisePart = original;   // le reste, une fois les harmoniques retirees

        // Hauteur : points du suivi (YIN), en log2(Hz)
        std::vector<std::pair<double, double>> points;
        for (const auto& p : trackPitch (sample, 1 << 20))
            if (p.note >= 0.0f)
                points.push_back ({ p.position, std::log2 (440.0) + (p.note - 69.0) / 12.0 });
        model->pitched = points.size() >= 3;

        // Hauteur a chaque echantillon : interpolee entre les points, tenue avant le premier et apres le dernier
        std::vector<double> f0 ((size_t) frames, 100.0);
        double lowest = 100.0;
        if (model->pitched)
        {
            size_t j = 0;
            for (int n = 0; n < frames; ++n)
            {
                while (j + 1 < points.size() && points[j + 1].first <= n)
                    ++j;
                double l2 = points[j].second;
                if (n > points[j].first && j + 1 < points.size())
                {
                    const double t = (n - points[j].first) / juce::jmax (1.0, points[j + 1].first - points[j].first);
                    l2 += t * (points[j + 1].second - points[j].second);
                }
                else if (n < points[0].first)
                {
                    l2 = points[0].second;
                }
                f0[(size_t) n] = std::exp2 (l2);
            }
            lowest = 1.0e9;
            for (auto& p : points)
                lowest = juce::jmin (lowest, std::exp2 (p.second));
        }

        // Tranches : toutes les ~4 ms ; moins souvent pour un long son grave (memoire du modele bornee)
        const int maxK = model->pitched ? juce::jlimit (1, ResynthModel::maxHarmonics, (int) (0.47 * rate / lowest)) : 1;
        int hop = juce::jmax (16, (int) std::round (rate * 0.004));
        hop = juce::jmax (hop, (int) (((size_t) frames * (size_t) maxK + maxModelValues - 1) / maxModelValues));
        const int numFrames = frames / hop + 1;
        model->hop = hop;
        model->numFrames = numFrames;
        model->stride = maxK;
        model->f0.assign ((size_t) numFrames, 100.0f);
        model->theta.assign ((size_t) numFrames, 0.0);
        model->harmonics.assign ((size_t) numFrames, 0);
        model->amp.assign ((size_t) numFrames * (size_t) maxK, 0.0f);
        model->phase.assign ((size_t) numFrames * (size_t) maxK, 0.0f);
        model->noise.assign ((size_t) numFrames * (size_t) ResynthModel::numBands, 0.0f);

        if (model->pitched)
        {
            std::vector<double> theta ((size_t) frames + 1, 0.0);
            std::vector<float> hann ((size_t) windowPoints);
            for (int j = 0; j < windowPoints; ++j)
                hann[(size_t) j] = (float) (0.5 - 0.5 * std::cos (twoPi * j / windowPoints));
            std::vector<std::complex<float>> X ((size_t) windowPoints);
            std::vector<float> between ((size_t) windowPoints / 2 + 1, 0.0f);

            auto buildTheta = [&]
            {
                for (int n = 0; n < frames; ++n)
                    theta[(size_t) n + 1] = theta[(size_t) n] + twoPi * f0[(size_t) n] / rate;
            };
            auto countAt = [&] (int i)
            {
                const double hz = f0[(size_t) juce::jmin (i * hop, frames - 1)];
                return juce::jlimit (1, maxK, (int) (0.47 * rate / juce::jmax (1.0, hz)));
            };

            // Une tranche : le son "deroule" (une periode = periodPoints points, quelle que soit la hauteur a cet
            // instant), deux periodes autour du centre, fenetre de Hann : l'harmonique k tombe pile sur la case 2k.
            auto analyseFrame = [&] (int i)
            {
                const int c = juce::jmin (i * hop, frames - 1);
                const double tc = theta[(size_t) c];
                const double th0 = tc - twoPi;
                int n = (int) (std::upper_bound (theta.begin(), theta.end(), th0) - theta.begin()) - 1;
                for (int j = 0; j < windowPoints; ++j)
                {
                    const double th = th0 + twoPi * j / periodPoints;
                    while (n + 1 <= frames && theta[(size_t) n + 1] <= th)
                        ++n;
                    float v = 0.0f;
                    if (n >= 0 && n < frames)
                    {
                        const double span = theta[(size_t) n + 1] - theta[(size_t) n];
                        v = cubicAt (tonal, n, (float) (span > 0.0 ? (th - theta[(size_t) n]) / span : 0.0));
                    }
                    X[(size_t) j] = { v * hann[(size_t) j], 0.0f };
                }
                fft (X, false);
                const int K = countAt (i);
                float* a = model->amp.data() + (size_t) i * (size_t) maxK;
                float* ph = model->phase.data() + (size_t) i * (size_t) maxK;
                // Bruit entre les harmoniques : avec la fenetre de Hann, une harmonique pure donne -1/2 de sa valeur
                // sur les cases voisines ; ce qui reste sur les cases impaires est du bruit (|R|^2 = 1/4 de sa puissance).
                const int bins = windowPoints / 2;
                for (int k = 0; k <= K && 2 * k + 2 < bins; ++k)
                {
                    const auto r = X[(size_t) (2 * k + 1)] + 0.5f * (X[(size_t) (2 * k)] + X[(size_t) (2 * k + 2)]);
                    between[(size_t) k] = 4.0f * std::norm (r);
                }
                for (int k = 1; k <= maxK; ++k)
                {
                    if (k > K || 2 * k >= bins)
                    {
                        a[k - 1] = 0.0f;
                        continue;
                    }
                    double noiseFloor = 0.0;
                    int used = 0;
                    for (int j = juce::jmax (0, k - 3); j <= juce::jmin (K, k + 2); ++j, ++used)
                        noiseFloor += between[(size_t) j];
                    noiseFloor /= juce::jmax (1, used);
                    const auto v = X[(size_t) (2 * k)];
                    const double power = std::norm (v);
                    // Une harmonique nettement au-dessus du bruit qui l'entoure ; sinon c'est du bruit (il ira dans les bandes)
                    const double snr = power / juce::jmax (1.0e-20, noiseFloor);
                    const double keep = snr <= 2.0 ? 0.0 : snr >= 6.0 ? 1.0 : (snr - 2.0) / 4.0;
                    a[k - 1] = (float) (keep * 4.0 * std::sqrt (juce::jmax (0.0, power - noiseFloor)) / windowPoints);
                    ph[k - 1] = (float) wrapPhase ((double) std::arg (v) + juce::MathConstants<double>::halfPi - k * tc);
                }
                model->theta[(size_t) i] = tc;
                model->f0[(size_t) i] = (float) f0[(size_t) c];
            };

            for (int pass = 0; pass < 3; ++pass)
            {
                buildTheta();
                for (int i = 0; i < numFrames; ++i)
                {
                    if ((i & 63) == 0 && cancelled())
                        return nullptr;
                    analyseFrame (i);
                }
                if (pass == 2)
                    break;

                // Affiner la hauteur : si elle est un peu fausse, la phase des premieres harmoniques derive d'une
                // tranche a l'autre ; cette derive donne l'ecart de frequence.
                for (int i = 1; i < numFrames; ++i)
                {
                    const float* a0 = model->ampAt (i - 1);
                    const float* a1 = model->ampAt (i);
                    const float* p0 = model->phaseAt (i - 1);
                    const float* p1 = model->phaseAt (i);
                    double num = 0.0, den = 0.0;
                    for (int k = 1; k <= juce::jmin (6, maxK); ++k)
                    {
                        const double w = juce::jmin (a0[k - 1], a1[k - 1]);
                        if (w < 1.0e-4)
                            continue;
                        num += w * wrapPhase ((double) p1[k - 1] - p0[k - 1]) / k;
                        den += w;
                    }
                    if (den <= 0.0)
                        continue;
                    const int from = (i - 1) * hop, to = juce::jmin (frames, i * hop);
                    const double hz = f0[(size_t) juce::jmin (from, frames - 1)];
                    const double shift = juce::jlimit (-0.1 * hz, 0.1 * hz, num / den * rate / (twoPi * hop));
                    for (int n = from; n < to; ++n)
                        f0[(size_t) n] = juce::jmax (10.0, f0[(size_t) n] + shift);
                }
            }

            // Le bruit : le son moins ses harmoniques, rejouees avec leurs phases (elles s'annulent exactement)
            {
                // Par harmonique : la phase, interpolee d'une tranche a l'autre (au plus court), tourne par pas
                std::vector<double> pr ((size_t) maxK), pi ((size_t) maxK), dr ((size_t) maxK), di ((size_t) maxK);
                for (int i = 0; i + 1 < numFrames; ++i)
                {
                    if ((i & 63) == 0 && cancelled())
                        return nullptr;
                    const float* a0 = model->ampAt (i);
                    const float* a1 = model->ampAt (i + 1);
                    const float* p0 = model->phaseAt (i);
                    const float* p1 = model->phaseAt (i + 1);
                    int K = 0;
                    for (int k = 0; k < maxK; ++k)
                    {
                        const double d = wrapPhase ((double) p1[k] - p0[k]) / hop;
                        pr[(size_t) k] = std::cos ((double) p0[k]);
                        pi[(size_t) k] = std::sin ((double) p0[k]);
                        dr[(size_t) k] = std::cos (d);
                        di[(size_t) k] = std::sin (d);
                        if (a0[k] > 0.0f || a1[k] > 0.0f)
                            K = k + 1;
                    }
                    const int from = i * hop, to = juce::jmin (frames, (i + 1) * hop);
                    for (int n = from; n < to; ++n)
                    {
                        const double u = (double) (n - from) / hop;
                        const double th = theta[(size_t) n];
                        // sin (k th + phase) : recurrence sur k pour k th, rotation pour la phase
                        const double c1 = std::cos (th), s1 = std::sin (th);
                        double cr = 1.0, ci = 0.0, sum = 0.0;
                        for (int k = 0; k < K; ++k)
                        {
                            const double nr = cr * c1 - ci * s1;
                            ci = cr * s1 + ci * c1;
                            cr = nr;
                            const size_t q = (size_t) k;
                            const double av = a0[k] + u * (a1[k] - a0[k]);
                            sum += av * (ci * pr[q] + cr * pi[q]);
                            const double r2 = pr[q] * dr[q] - pi[q] * di[q];
                            pi[q] = pr[q] * di[q] + pi[q] * dr[q];
                            pr[q] = r2;
                        }
                        noisePart[(size_t) n] = original[(size_t) n] - (float) sum;
                    }
                }
            }

            // Harmoniques presentes : jusqu'a la derniere au-dessus de -80 dB sous la plus forte du son
            float peak = 0.0f;
            for (float v : model->amp)
                peak = juce::jmax (peak, v);
            for (int i = 0; i < numFrames; ++i)
            {
                const float* a = model->ampAt (i);
                int last = 0;
                for (int k = 0; k < maxK; ++k)
                    if (a[k] > peak * 1.0e-4f)
                        last = k + 1;
                model->harmonics[(size_t) i] = last;
            }

            // Hauteur de reference (Stabilize) : mediane des hauteurs, ponderee par l'energie de chaque tranche
            std::vector<std::pair<float, double>> weighted;
            double total = 0.0;
            for (int i = 0; i < numFrames; ++i)
            {
                double e = 0.0;
                const float* a = model->ampAt (i);
                for (int k = 0; k < model->harmonics[(size_t) i]; ++k)
                    e += (double) a[k] * a[k];
                if (e > 0.0)
                {
                    weighted.push_back ({ model->f0[(size_t) i], e });
                    total += e;
                }
            }
            std::sort (weighted.begin(), weighted.end());
            double run = 0.0;
            for (auto& [hz, e] : weighted)
                if ((run += e) >= total * 0.5)
                {
                    model->referenceHz = hz;
                    break;
                }
        }

        // Bruit : spectre de ce qui reste (du son entier s'il n'a pas de hauteur), par bandes
        {
            const auto& source = noisePart;
            int n = 256;
            while (n < rate * 0.023)
                n <<= 1;
            std::vector<float> w ((size_t) n);
            double sumW2 = 0.0;
            for (int j = 0; j < n; ++j)
            {
                w[(size_t) j] = (float) (0.5 - 0.5 * std::cos (twoPi * j / n));
                sumW2 += (double) w[(size_t) j] * w[(size_t) j];
            }
            std::vector<int> bandOf ((size_t) n / 2, -1);
            for (int k = 1; k < n / 2; ++k)
            {
                const double hz = k * rate / n;
                for (int b = 0; b < ResynthModel::numBands; ++b)
                    if (hz >= model->bandEdges[(size_t) b] && hz < model->bandEdges[(size_t) b + 1])
                        bandOf[(size_t) k] = b;
                if (hz < model->bandEdges[0])
                    bandOf[(size_t) k] = 0;
            }
            std::vector<std::complex<float>> X ((size_t) n);
            std::array<double, ResynthModel::numBands> power {};
            for (int i = 0; i < numFrames; ++i)
            {
                if ((i & 63) == 0 && cancelled())
                    return nullptr;
                const int start = i * hop - n / 2;
                for (int j = 0; j < n; ++j)
                {
                    const int at = start + j;
                    X[(size_t) j] = { at >= 0 && at < frames ? source[(size_t) at] * w[(size_t) j] : 0.0f, 0.0f };
                }
                fft (X, false);
                power.fill (0.0);
                for (int k = 1; k < n / 2; ++k)
                    if (const int b = bandOf[(size_t) k]; b >= 0)
                        power[(size_t) b] += (double) std::norm (X[(size_t) k]);
                float* out = model->noise.data() + (size_t) i * (size_t) ResynthModel::numBands;
                for (int b = 0; b < ResynthModel::numBands; ++b)
                    out[b] = (float) std::sqrt (2.0 * power[(size_t) b] / (n * sumW2));
            }
        }
        return model;
    }

    //==============================================================================
    void ResynthNoiseBank::setup (double outputRate)
    {
        rate = outputRate;
        edges = bandEdges();
        for (int b = 0; b < ResynthModel::numBands; ++b)
        {
            auto& band = bands[(size_t) b];
            const double lo = edges[(size_t) b], hi = edges[(size_t) b + 1];
            const double fc = std::sqrt (lo * hi);
            band.on = hi < outputRate * 0.49;
            if (! band.on)
                continue;
            // Passe-bande (RBJ, 0 dB au centre), largeur de la bande
            const double w0 = twoPi * fc / outputRate;
            const double q = fc / (hi - lo);
            const double alpha = std::sin (w0) / (2.0 * q);
            const double a0 = 1.0 + alpha;
            band.b0 = (float) (alpha / a0);
            band.b2 = (float) (-alpha / a0);
            band.a1 = (float) (-2.0 * std::cos (w0) / a0);
            band.a2 = (float) ((1.0 - alpha) / a0);
            // Gain de puissance du filtre (somme des carres de sa reponse) : un bruit blanc de variance 1/3 en
            // sort avec un ecart type de sqrt (puissance / 3) ; norm le ramene a 1.
            double s1 = 0.0, s2 = 0.0, energy = 0.0;
            for (int i = 0; i < 1 << 15; ++i)
            {
                const double x = i == 0 ? 1.0 : 0.0;
                const double y = band.b0 * x + s1;
                s1 = -band.a1 * y + s2;
                s2 = band.b2 * x - band.a2 * y;
                energy += y * y;
            }
            band.norm = (float) (1.0 / std::sqrt (juce::jmax (1.0e-12, energy / 3.0)));
        }
    }

    //==============================================================================
    double resynthStabilized (const ResynthModel& m, double hz, float stabilize)
    {
        if (stabilize <= 0.0f || m.referenceHz <= 0.0f || hz <= 0.0)
            return hz;
        const double s = juce::jlimit (0.0, 1.0, (double) stabilize);
        return std::exp (std::log (hz) * (1.0 - s) + std::log ((double) m.referenceHz) * s);
    }

    float resynthHarmonicGain (const ResynthModel&, const float* amps, int count, int n, double playedHz,
                               double sourceHz, const ResynthSettings& s)
    {
        if (count <= 0 || n < 1)
            return 0.0f;
        // Formants : le timbre (l'enveloppe du spectre) reste a ses frequences, decale de "formant" demi-tons
        const double j = n * playedHz / (juce::jmax (1.0, sourceHz) * std::exp2 (s.formant / 12.0));
        float a;
        if (j <= 1.0)
            a = amps[0];
        else if (j >= count)
            return 0.0f;
        else
        {
            const int j0 = (int) j;
            const float t = (float) (j - j0);
            a = amps[j0 - 1] + t * (amps[j0] - amps[j0 - 1]);
        }
        if (std::abs (s.brightness) > 0.001f)
        {
            const double octaves = std::log2 (n * playedHz / 1000.0);
            a *= (float) juce::jlimit (0.0, 16.0, std::exp2 (s.brightness * octaves));
        }
        if ((n & 1) == 1)
            a *= s.oddEven < 0.0f ? 1.0f + s.oddEven : 1.0f;
        else
            a *= s.oddEven > 0.0f ? 1.0f - s.oddEven : 1.0f;
        return a;
    }

    //==============================================================================
    void ResynthVoice::setSettings (const ResynthSettings& s, double sourceRate)
    {
        settings = s;
        step = sourceRate / juce::jmax (1.0, outputRate) / juce::jlimit (0.1, 10.0, (double) s.time);
        if (! s.freeze)
            frozen = false;
    }

    double ResynthVoice::freezePosition() const
    {
        if (model == nullptr || ! settings.freeze)
            return -1.0;
        return juce::jlimit (0.0, (double) juce::jmax (0, model->length - 1), settings.freezeMs * 0.001 * model->sampleRate);
    }

    void ResynthVoice::interpolate (double frameIndex, int& i0, int& i1, float& t) const
    {
        const int last = model->numFrames - 1;
        frameIndex = juce::jlimit (0.0, (double) last, frameIndex);
        i0 = juce::jmin (last, (int) frameIndex);
        i1 = juce::jmin (last, i0 + 1);
        t = (float) (frameIndex - i0);
    }

    void ResynthVoice::start (const ResynthModel::Ptr& m, const ResynthNoiseBank& noiseBank, const ResynthSettings& s,
                              double sourcePosition, double sourceRate, double outputSampleRate, juce::uint32 noiseSeed)
    {
        model = m;
        bank = &noiseBank;
        outputRate = outputSampleRate;
        setSettings (s, sourceRate);
        position = juce::jlimit (0.0, (double) juce::jmax (0, m->length - 1), sourcePosition);
        frozen = false;
        fresh = true;
        active = 0;
        left = 0;
        seed = noiseSeed | 1u;
        amp.fill (0.0f);
        delta.fill (0.0f);
        bandGain.fill (0.0f);
        bandDelta.fill (0.0f);
        for (auto& st : bandState)
            st = { 0.0f, 0.0f };

        // Phases de depart : celles du son a cet endroit (la resynthese prend le relais sans saut)
        const auto& md = *m;
        const int i = juce::jlimit (0, md.numFrames - 1, (int) std::round (position / md.hop));
        const double th = md.theta[(size_t) i] + twoPi * md.f0[(size_t) i] * (position - (double) i * md.hop) / md.sampleRate;
        const float* ph = md.phaseAt (i);
        const double base = wrapPhase (th);
        for (int n = 1; n <= maxHarmonics; ++n)
        {
            const double angle = wrapPhase (n * base) + (n <= md.stride ? (double) ph[n - 1] : 0.0);
            zr[(size_t) n - 1] = (float) std::cos (angle);
            zi[(size_t) n - 1] = (float) std::sin (angle);
        }
    }

    void ResynthVoice::computeBlock (double speedRatio)
    {
        const auto& m = *model;
        int i0, i1;
        float t;
        interpolate (position / m.hop, i0, i1, t);
        const double sourceHz = m.f0[(size_t) i0] + t * (m.f0[(size_t) i1] - m.f0[(size_t) i0]);
        const double playedHz = juce::jmax (1.0, resynthStabilized (m, sourceHz, settings.stabilize) * speedRatio);

        // Volumes de la tranche (interpolee)
        const int count = juce::jmin (m.stride, juce::jmax (m.harmonics[(size_t) i0], m.harmonics[(size_t) i1]));
        std::array<float, maxHarmonics> frame;
        const float* a0 = m.ampAt (i0);
        const float* a1 = m.ampAt (i1);
        for (int k = 0; k < count; ++k)
            frame[(size_t) k] = a0[k] + t * (a1[k] - a0[k]);

        const double formantFactor = std::exp2 (settings.formant / 12.0);
        const int nyquist = (int) (0.45 * outputRate / playedHz);
        const int reach = count > 0 ? (int) (count * sourceHz * formantFactor / playedHz) + 1 : 0;
        const int wanted = m.pitched ? juce::jmin (maxHarmonics, nyquist, reach) : 0;
        const int n = juce::jmax (wanted, active);
        const float level = settings.harmonicsDb <= -59.99f ? 0.0f : juce::Decibels::decibelsToGain (settings.harmonicsDb);

        // Rotation de chaque harmonique pendant ce bloc (recurrence en double : exacte)
        const double w = twoPi * playedHz / outputRate;
        const double c1 = std::cos (w), s1 = std::sin (w);
        double cr = 1.0, ci = 0.0;
        int last = 0;
        for (int k = 0; k < n; ++k)
        {
            const double nr = cr * c1 - ci * s1;
            ci = cr * s1 + ci * c1;
            cr = nr;
            wr[(size_t) k] = (float) cr;
            wi[(size_t) k] = (float) ci;
            // Les sinusoides gardent un module de 1 (les arrondis s'accumulent sinon)
            const float mag = zr[(size_t) k] * zr[(size_t) k] + zi[(size_t) k] * zi[(size_t) k];
            const float fix = 1.5f - 0.5f * mag;
            zr[(size_t) k] *= fix;
            zi[(size_t) k] *= fix;

            float target = 0.0f;
            if (k < wanted)
                target = level * resynthHarmonicGain (m, frame.data(), count, k + 1, playedHz, sourceHz, settings);
            if (k >= nyquist || fresh)
            {
                amp[(size_t) k] = k >= nyquist ? 0.0f : target;
                delta[(size_t) k] = 0.0f;
            }
            else
            {
                delta[(size_t) k] = (target - amp[(size_t) k]) / (float) blockSize;
            }
            if (target > 0.0f || amp[(size_t) k] > 0.0f)
                last = k + 1;
        }
        for (int k = last; k < n; ++k)
            amp[(size_t) k] = delta[(size_t) k] = 0.0f;
        active = juce::jmin (maxHarmonics, (last + 7) & ~7);
        for (int k = last; k < active; ++k)
            amp[(size_t) k] = delta[(size_t) k] = 0.0f;

        // Bruit : chaque bande, decalee avec les formants
        const float noiseLevel = settings.noiseDb <= -59.99f ? 0.0f : juce::Decibels::decibelsToGain (settings.noiseDb);
        const float* b0 = m.noiseAt (i0);
        const float* b1 = m.noiseAt (i1);
        const double bandsPerSemitone = ResynthModel::numBands / (12.0 * std::log2 (18000.0 / 40.0));
        const double shift = settings.formant * bandsPerSemitone;
        for (int b = 0; b < ResynthModel::numBands; ++b)
        {
            float target = 0.0f;
            const auto& band = bank->bands[(size_t) b];
            if (band.on && noiseLevel > 0.0f)
            {
                const double x = b - shift;
                if (x >= 0.0 && x <= ResynthModel::numBands - 1)
                {
                    const int j = juce::jmin (ResynthModel::numBands - 2, (int) x);
                    const float u = (float) (x - j);
                    const float v0 = b0[j] + t * (b1[j] - b0[j]);
                    const float v1 = b0[j + 1] + t * (b1[j + 1] - b0[j + 1]);
                    target = (v0 + u * (v1 - v0)) * band.norm * noiseLevel;
                    if (std::abs (settings.brightness) > 0.001f)
                    {
                        const double octaves = std::log2 (ResynthModel::bandCentre (bank->edges, b) / 1000.0);
                        target *= (float) juce::jlimit (0.0, 16.0, std::exp2 (settings.brightness * octaves));
                    }
                }
            }
            if (fresh)
            {
                bandGain[(size_t) b] = target;
                bandDelta[(size_t) b] = 0.0f;
            }
            else
            {
                bandDelta[(size_t) b] = (target - bandGain[(size_t) b]) / (float) blockSize;
            }
        }
        fresh = false;
    }

    bool ResynthVoice::next (float& out, double speedRatio)
    {
        out = 0.0f;
        if (model == nullptr)
            return false;
        if (left == 0)
        {
            if (! frozen && position >= model->length - 1)
            {
                stop();
                return false;
            }
            computeBlock (speedRatio);
            left = blockSize;
        }
        --left;

        // Harmoniques : chaque sinusoide tourne de sa frequence ; 8 sommes en parallele (vectorisable)
        float sums[8] = {};
        float* r = zr.data();
        float* im = zi.data();
        float* a = amp.data();
        const float* d = delta.data();
        const float* cr = wr.data();
        const float* ci = wi.data();
        for (int k = 0; k < active; k += 8)
            for (int j = 0; j < 8; ++j)
            {
                const int q = k + j;
                const float x = r[q], y = im[q];
                sums[j] += a[q] * y;
                r[q] = x * cr[q] - y * ci[q];
                im[q] = x * ci[q] + y * cr[q];
                a[q] += d[q];
            }
        float value = ((sums[0] + sums[1]) + (sums[2] + sums[3])) + ((sums[4] + sums[5]) + (sums[6] + sums[7]));

        // Bruit : un bruit blanc filtre par chaque bande, a son volume
        seed = seed * 1664525u + 1013904223u;
        const float white = (float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
        for (int b = 0; b < ResynthModel::numBands; ++b)
        {
            const float g = bandGain[(size_t) b];
            bandGain[(size_t) b] += bandDelta[(size_t) b];
            if (g <= 0.0f && bandDelta[(size_t) b] <= 0.0f)
                continue;
            const auto& band = bank->bands[(size_t) b];
            auto& st = bandState[(size_t) b];
            const float y = band.b0 * white + st[0];
            st[0] = -band.a1 * y + st[1];
            st[1] = band.b2 * white - band.a2 * y;
            value += g * y;
        }
        out = value;

        if (! frozen)
        {
            const double before = position;
            position += step;
            const double hold = freezePosition();
            if (hold >= 0.0 && before < hold && position >= hold)
            {
                position = hold;
                frozen = true;
            }
        }
        return true;
    }

    //==============================================================================
    namespace
    {
        constexpr juce::uint32 modelMagic = 0x31535244;   // "DRS1"
        constexpr float ampStepsPerDb = 400.0f, ampFloorDb = -140.0f;   // 1/400 dB, de -140 a +23 dB

        juce::uint16 quantiseAmp (float a)
        {
            if (! (a > 0.0f))
                return 0;
            const float db = 20.0f * std::log10 (a);
            return (juce::uint16) juce::jlimit (1, 65535, (int) std::lround ((db - ampFloorDb) * ampStepsPerDb));
        }

        float unquantiseAmp (juce::uint16 q)
        {
            return q == 0 ? 0.0f : std::pow (10.0f, ((float) q / ampStepsPerDb + ampFloorDb) / 20.0f);
        }

        juce::uint16 quantisePhase (float p)
        {
            const double turns = (double) p / juce::MathConstants<double>::twoPi;
            return (juce::uint16) ((juce::int64) std::llround ((turns - std::floor (turns)) * 65536.0) & 0xffff);
        }

        float unquantisePhase (juce::uint16 q) { return (float) ((double) q / 65536.0 * juce::MathConstants<double>::twoPi); }
    }

    juce::MemoryBlock encodeResynthModel (const ResynthModel& m, size_t maxBytes)
    {
        juce::MemoryBlock block;
        {
            juce::MemoryOutputStream raw (block, false);
            juce::GZIPCompressorOutputStream out (raw, 6);
            out.writeInt ((int) modelMagic);
            out.writeDouble (m.sampleRate);
            out.writeInt (m.length);
            out.writeInt (m.hop);
            out.writeInt (m.numFrames);
            out.writeInt (m.stride);
            out.writeBool (m.pitched);
            out.writeFloat (m.referenceHz);
            for (float e : m.bandEdges)
                out.writeFloat (e);
            std::vector<juce::uint16> lastAmp ((size_t) m.stride, 0), lastPhase ((size_t) m.stride, 0);
            for (int f = 0; f < m.numFrames; ++f)
            {
                out.writeFloat (m.f0[(size_t) f]);
                out.writeDouble (m.theta[(size_t) f]);
                out.writeShort ((short) m.harmonics[(size_t) f]);
                const float* amp = m.ampAt (f);
                const float* phase = m.phaseAt (f);
                int count = 0;   // jusqu'a la derniere harmonique presente
                for (int k = 0; k < m.stride; ++k)
                    if (amp[k] > 0.0f)
                        count = k + 1;
                out.writeShort ((short) count);
                for (int k = 0; k < count; ++k)
                {
                    // En ecart avec la tranche d'avant : les harmoniques stables donnent des petits nombres (gzip)
                    const auto a = quantiseAmp (amp[k]);
                    out.writeShort ((short) (juce::uint16) (a - lastAmp[(size_t) k]));
                    lastAmp[(size_t) k] = a;
                    if (a != 0)
                    {
                        const auto p = quantisePhase (phase[k]);
                        out.writeShort ((short) (juce::uint16) (p - lastPhase[(size_t) k]));
                        lastPhase[(size_t) k] = p;
                    }
                }
                for (int k = count; k < m.stride; ++k)
                    lastAmp[(size_t) k] = 0;
                const float* noise = m.noiseAt (f);
                for (int b = 0; b < ResynthModel::numBands; ++b)
                    out.writeFloat (noise[b]);
                if (raw.getPosition() > (juce::int64) maxBytes)
                    return {};
            }
            out.flush();
        }
        return block.getSize() <= maxBytes ? block : juce::MemoryBlock();
    }

    ResynthModel::Ptr decodeResynthModel (const juce::MemoryBlock& block)
    {
        if (block.getSize() < 16)
            return nullptr;
        juce::MemoryInputStream raw (block, false);
        juce::GZIPDecompressorInputStream in (raw);
        if ((juce::uint32) in.readInt() != modelMagic)
            return nullptr;
        ResynthModel::Ptr m = new ResynthModel();
        m->sampleRate = in.readDouble();
        m->length = in.readInt();
        m->hop = in.readInt();
        m->numFrames = in.readInt();
        m->stride = in.readInt();
        m->pitched = in.readBool();
        m->referenceHz = in.readFloat();
        if (! (m->sampleRate > 0.0) || m->length <= 0 || m->hop < 1 || m->numFrames < 1 || m->stride < 1
            || m->stride > ResynthModel::maxHarmonics || m->numFrames > m->length / m->hop + 2)
            return nullptr;
        for (auto& e : m->bandEdges)
            e = in.readFloat();
        const auto frames = (size_t) m->numFrames, stride = (size_t) m->stride;
        m->f0.assign (frames, 0.0f);
        m->theta.assign (frames, 0.0);
        m->harmonics.assign (frames, 0);
        m->amp.assign (frames * stride, 0.0f);
        m->phase.assign (frames * stride, 0.0f);
        m->noise.assign (frames * (size_t) ResynthModel::numBands, 0.0f);
        std::vector<juce::uint16> lastAmp (stride, 0), lastPhase (stride, 0);
        for (size_t f = 0; f < frames; ++f)
        {
            m->f0[f] = in.readFloat();
            m->theta[f] = in.readDouble();
            m->harmonics[f] = juce::jlimit (0, m->stride, (int) (juce::uint16) in.readShort());
            const int count = (int) (juce::uint16) in.readShort();
            if (count > m->stride || in.isExhausted())
                return nullptr;
            float* amp = m->amp.data() + f * stride;
            float* phase = m->phase.data() + f * stride;
            for (int k = 0; k < count; ++k)
            {
                const auto a = (juce::uint16) (lastAmp[(size_t) k] + (juce::uint16) in.readShort());
                lastAmp[(size_t) k] = a;
                amp[k] = unquantiseAmp (a);
                if (a != 0)
                {
                    const auto p = (juce::uint16) (lastPhase[(size_t) k] + (juce::uint16) in.readShort());
                    lastPhase[(size_t) k] = p;
                    phase[k] = unquantisePhase (p);
                }
            }
            for (size_t k = (size_t) count; k < stride; ++k)
                lastAmp[k] = 0;
            float* noise = m->noise.data() + f * (size_t) ResynthModel::numBands;
            for (int b = 0; b < ResynthModel::numBands; ++b)
                noise[b] = in.readFloat();
        }
        return m;
    }
}
