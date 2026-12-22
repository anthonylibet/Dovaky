#include "SamplerEngine.h"

namespace dovaky::sampler
{
    namespace
    {
        /** Passe-bas de Butterworth (2 poles) a l'aller puis au retour : aucun retard. */
        void smoothBothWays (std::vector<float>& x, double cutoff, double rate)
        {
            const double k = std::tan (juce::MathConstants<double>::pi * juce::jmin (cutoff, rate * 0.45) / rate);
            const double q = juce::MathConstants<double>::sqrt2, n = 1.0 / (1.0 + q * k + k * k);
            const double b0 = k * k * n, b1 = 2.0 * b0, a1 = 2.0 * (k * k - 1.0) * n, a2 = (1.0 - q * k + k * k) * n;
            for (int pass = 0; pass < 2; ++pass)
            {
                double z1 = 0.0, z2 = 0.0;
                for (auto& v : x)
                {
                    const double in = v, y = b0 * in + z1;
                    z1 = b1 * in - a1 * y + z2;
                    z2 = b0 * in - a2 * y;
                    v = (float) y;
                }
                std::reverse (x.begin(), x.end());
            }
        }

        double dot (const float* a, const float* b, int n)
        {
            float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
            int j = 0;
            for (; j + 4 <= n; j += 4)
            {
                s0 += a[j] * b[j];
                s1 += a[j + 1] * b[j + 1];
                s2 += a[j + 2] * b[j + 2];
                s3 += a[j + 3] * b[j + 3];
            }
            for (; j < n; ++j)
                s0 += a[j] * b[j];
            return (double) s0 + s1 + s2 + s3;
        }

        /** Sommet d'une parabole par trois points espaces de 1 : decalage depuis celui du milieu. */
        double peakOffset (double y0, double y1, double y2)
        {
            const double den = y0 - 2.0 * y1 + y2;
            return std::abs (den) > 1.0e-14 ? juce::jlimit (-1.0, 1.0, 0.5 * (y0 - y2) / den) : 0.0;
        }

        // Reglages mesures sur des sons dont la hauteur est connue (sinus, basses, 808, kicks, toms, snares, voix, bruit)
        constexpr double lowestHz = 25.0, highestHz = 1600.0;
        constexpr double windowPeriods = 1.2, minWindowSeconds = 0.010;   // la fenetre suit la periode : les chutes rapides restent nettes
        constexpr double unvoicedCost = 0.5, switchCost = 0.15;           // rien plutot qu'une hauteur douteuse
        constexpr double semitoneCost = 0.012, maxJumpCost = 0.5;         // par 4 ms : la courbe prefere rester continue
        constexpr double longPeriodCost = 0.02;                           // par octave : a egalite, la periode la plus courte
        constexpr int maxCandidates = 10;
    }

    std::vector<PitchPoint> trackPitch (const SampleData& sample, int maxPoints)
    {
        std::vector<PitchPoint> points;
        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        if (frames < 64 || channels == 0 || sample.sampleRate <= 0.0)
            return points;

        // Mono, sans les aigus ; "x" : une valeur sur factor (~8 kHz), pour chercher ; "full" : pour affiner
        std::vector<float> full ((size_t) frames, 0.0f);
        for (int ch = 0; ch < channels; ++ch)
        {
            const float* d = b.getReadPointer (ch);
            for (int i = 0; i < frames; ++i)
                full[(size_t) i] += d[i] / (float) channels;
        }
        smoothBothWays (full, 1800.0, sample.sampleRate);
        const int factor = juce::jmax (1, (int) (sample.sampleRate / 8000.0));
        const double rate = sample.sampleRate / factor;
        std::vector<float> x;
        x.reserve ((size_t) (frames / factor + 1));
        for (int i = 0; i < frames; i += factor)
            x.push_back (full[(size_t) i]);
        const int n = (int) x.size();
        std::vector<double> energy ((size_t) n + 1, 0.0);   // somme des carres jusqu'a chaque echantillon
        for (int i = 0; i < n; ++i)
            energy[(size_t) i + 1] = energy[(size_t) i] + (double) x[(size_t) i] * x[(size_t) i];
        auto energyOf = [&] (int from, int length) { return energy[(size_t) (from + length)] - energy[(size_t) from]; };

        const int tauMin = juce::jmax (3, (int) (rate / highestHz)), tauMax = (int) (rate / lowestHz);
        const int minWindow = (int) (rate * minWindowSeconds);
        const double hop = juce::jmax (rate * 0.004, (double) n / juce::jmax (1, maxPoints));
        const int levelWindow = juce::jmin (n, juce::jmax (4, minWindow));
        double loudest = 0.0;
        for (int i = 0; i + levelWindow <= n; i += juce::jmax (1, levelWindow / 2))
            loudest = juce::jmax (loudest, energyOf (i, levelWindow));
        if (loudest / levelWindow < 1.0e-10)
            return points;

        // 1. A chaque instant, les periodes possibles : les sommets de l'autocorrelation normalisee, sur une fenetre
        //    centree sur l'instant et longue d'a peu pres une periode (elle glisse aux bords du son)
        struct Candidate { double tau, cost; };
        std::vector<std::vector<Candidate>> candidates;
        std::vector<double> times;
        std::vector<float> r ((size_t) tauMax + 2, 0.0f);
        for (double t = 0.0; t < n && (int) times.size() < maxPoints; t += hop)
        {
            std::vector<Candidate> found;
            const int at = (int) t;
            if (energyOf (juce::jlimit (0, n - levelWindow, at - levelWindow / 2), levelWindow) > loudest * 1.0e-5)   // -50 dB
            {
                int last = 0;
                for (int tau = tauMin - 1; tau <= tauMax + 1; ++tau)
                {
                    const int w = juce::jmin (n - tau, juce::jmax (minWindow, (int) (windowPeriods * tau)));
                    if (w < tau || w < 8)
                        break;
                    const int from = juce::jlimit (0, n - w - tau, at - (w + tau) / 2);
                    const double both = energyOf (from, w) + energyOf (from + tau, w);
                    r[(size_t) tau] = both > 1.0e-15 ? (float) (2.0 * dot (x.data() + from, x.data() + from + tau, w) / both) : 0.0f;
                    last = tau;
                }
                for (int tau = tauMin; tau < last; ++tau)
                {
                    const double y0 = r[(size_t) tau - 1], y1 = r[(size_t) tau], y2 = r[(size_t) tau + 1];
                    if (y1 <= 0.3 || y1 < y0 || y1 <= y2)
                        continue;
                    const double d = peakOffset (y0, y1, y2), height = juce::jmin (1.0, y1 - 0.25 * (y0 - y2) * d);
                    found.push_back ({ tau + d, 1.0 - height + longPeriodCost * std::log2 ((double) tau / tauMin) });
                }
                std::sort (found.begin(), found.end(), [] (const Candidate& a, const Candidate& c) { return a.cost < c.cost; });
                if (found.size() > (size_t) maxCandidates)
                    found.resize ((size_t) maxCandidates);
            }
            candidates.push_back (std::move (found));
            times.push_back (t);
        }
        if (candidates.empty())
            return points;

        // 2. Le meilleur chemin a travers tout le son (Viterbi ; etat 0 : pas de hauteur), pour ne pas sauter d'octave
        const double hopMs = hop / rate * 1000.0, perSemitone = semitoneCost * 4.0 / hopMs;
        std::vector<std::vector<double>> cost (candidates.size());
        std::vector<std::vector<int>> back (candidates.size());
        for (size_t f = 0; f < candidates.size(); ++f)
        {
            const auto& now = candidates[f];
            cost[f].assign (now.size() + 1, 0.0);
            back[f].assign (now.size() + 1, 0);
            for (size_t i = 0; i <= now.size(); ++i)
            {
                double best = 0.0;
                if (f > 0)
                {
                    const auto& before = candidates[f - 1];
                    best = std::numeric_limits<double>::max();
                    for (size_t k = 0; k <= before.size(); ++k)
                    {
                        const double step = (i == 0) != (k == 0) ? switchCost
                                          : i == 0 ? 0.0
                                          : juce::jmin (maxJumpCost, perSemitone * std::abs (12.0 * std::log2 (now[i - 1].tau / before[k - 1].tau)));
                        if (cost[f - 1][k] + step < best)
                        {
                            best = cost[f - 1][k] + step;
                            back[f][i] = (int) k;
                        }
                    }
                }
                cost[f][i] = best + (i == 0 ? unvoicedCost : now[i - 1].cost);
            }
        }
        std::vector<int> path (candidates.size(), 0);
        path.back() = (int) (std::min_element (cost.back().begin(), cost.back().end()) - cost.back().begin());
        for (size_t f = candidates.size() - 1; f > 0; --f)
            path[f - 1] = back[f][(size_t) path[f]];

        // 3. La periode choisie, affinee a la frequence d'origine
        const int span = factor + 1;
        std::vector<double> close ((size_t) (2 * span + 1), 0.0);
        for (size_t f = 0; f < candidates.size(); ++f)
        {
            PitchPoint p;
            p.position = times[f] * factor;
            if (path[f] > 0)
            {
                double tau = candidates[f][(size_t) path[f] - 1].tau * factor;
                const int centre = juce::roundToInt (tau);
                const int w = juce::jmin (frames - centre - span - 1, juce::jmax (minWindow * factor, (int) (windowPeriods * centre)));
                if (w > centre / 2)
                {
                    for (int d = -span; d <= span; ++d)
                    {
                        const int lag = juce::jmax (1, centre + d);
                        const int from = juce::jlimit (0, frames - w - lag, (int) p.position - (w + lag) / 2);
                        const float* a = full.data() + from;
                        const double both = dot (a, a, w) + dot (a + lag, a + lag, w);
                        close[(size_t) (d + span)] = both > 1.0e-15 ? 2.0 * dot (a, a + lag, w) / both : 0.0;
                    }
                    const auto top = (int) (std::max_element (close.begin(), close.end()) - close.begin());
                    if (top > 0 && top < 2 * span)
                        tau = centre - span + top + peakOffset (close[(size_t) top - 1], close[(size_t) top], close[(size_t) top + 1]);
                }
                p.note = (float) (69.0 + 12.0 * std::log2 (sample.sampleRate / tau / 440.0));
            }
            points.push_back (p);
        }

        // 4. Moins de 20 ms de hauteur entre deux silences : un hasard
        const size_t shortest = (size_t) juce::jmax (3, (int) std::ceil (20.0 / hopMs));
        for (size_t i = 0; i < points.size();)
        {
            size_t j = i;
            while (j < points.size() && (points[j].note >= 0.0f) == (points[i].note >= 0.0f))
                ++j;
            if (points[i].note >= 0.0f && j - i < shortest)
                for (size_t k = i; k < j; ++k)
                    points[k].note = -1.0f;
            i = j;
        }

        // 5. Sur un son grave qui glisse, la periode mesuree change d'un coup a chaque cycle : la droite qui passe au
        //    mieux par les points a moins d'une periode efface ces marches (sans traverser un silence ni un saut)
        const auto measured = points;
        for (int i = 0; i < (int) points.size(); ++i)
        {
            const auto& p = measured[(size_t) i];
            if (p.note < 0.0f)
                continue;
            const double reach = sample.sampleRate / (440.0 * std::exp2 ((p.note - 69.0) / 12.0));
            double sw = 1.0, st = 0.0, stt = 0.0, sy = p.note, sty = 0.0;
            for (int direction : { -1, 1 })
                for (int k = i + direction; k >= 0 && k < (int) measured.size(); k += direction)
                {
                    const auto& q = measured[(size_t) k];
                    const double t = (q.position - p.position) / reach, weight = 1.0 - std::abs (t);
                    if (weight <= 0.0 || q.note < 0.0f || std::abs (q.note - measured[(size_t) (k - direction)].note) > 4.0f)
                        break;
                    sw += weight;
                    st += weight * t;
                    stt += weight * t * t;
                    sy += weight * q.note;
                    sty += weight * t * q.note;
                }
            const double den = sw * stt - st * st;
            points[(size_t) i].note = (float) (den > 1.0e-9 ? (stt * sy - st * sty) / den : sy / sw);
        }
        if (std::none_of (points.begin(), points.end(), [] (const PitchPoint& p) { return p.note >= 0.0f; }))
            points.clear();
        return points;
    }
}
