#include "SamplerProcessor.h"

namespace dovaky::sampler
{
    // ---------------------------------------------------------------- hauteur au fil du son
    float NoteTable::at (double position) const
    {
        if (notes.empty())
            return -1.0f;
        const double f = juce::jlimit (0.0, (double) (notes.size() - 1), position / step);
        const auto i = juce::jmin (notes.size() - 1, (size_t) f), j = juce::jmin (notes.size() - 1, i + 1);
        return notes[i] + (float) (f - (double) i) * (notes[j] - notes[i]);
    }

    NoteTable::Ptr NoteTable::make (const SampleData& sample, double from, double seconds)
    {
        const int first = juce::jlimit (0, juce::jmax (0, sample.buffer.getNumSamples() - 1), (int) from);
        const int frames = juce::jmin (sample.buffer.getNumSamples() - first, (int) (seconds * sample.sampleRate));
        if (frames < 64)
            return nullptr;
        SampleData piece;
        piece.sampleRate = sample.sampleRate;
        piece.buffer.setSize (1, frames);
        piece.buffer.clear();
        for (int ch = 0; ch < sample.buffer.getNumChannels(); ++ch)
            piece.buffer.addFrom (0, 0, sample.buffer, ch, first, frames, 1.0f / (float) sample.buffer.getNumChannels());
        const float peak = piece.buffer.getMagnitude (0, 0, frames);
        if (peak < 1.0e-5f)
            return nullptr;
        // Jusqu'ou le son compte : apres, la hauteur ne veut plus rien dire
        int until = frames;
        const float floorLevel = peak * 0.05f;
        while (until > 1 && std::abs (piece.buffer.getSample (0, until - 1)) < floorLevel)
            --until;

        // Une descente nette : jamais de remontee (blocs de moyennes, regression isotone), donc pas de sauts d'octave
        struct Block { double sum = 0.0, weight = 0.0; int count = 0; };
        std::vector<Block> blocks;
        std::vector<double> positions;
        for (auto& p : trackPitch (piece))
        {
            if (p.note < 0.0f || p.position > (double) until)
                continue;
            positions.push_back (p.position);
            blocks.push_back ({ (double) p.note, 1.0, 1 });
            while (blocks.size() > 1 && blocks[blocks.size() - 2].sum / blocks[blocks.size() - 2].weight < blocks.back().sum / blocks.back().weight)
            {
                const auto b = blocks.back();
                blocks.pop_back();
                blocks.back().sum += b.sum;
                blocks.back().weight += b.weight;
                blocks.back().count += b.count;
            }
        }
        if (positions.size() < 3)
            return nullptr;
        std::vector<float> fitted;
        for (auto& b : blocks)
            fitted.insert (fitted.end(), (size_t) b.count, (float) (b.sum / b.weight));

        Ptr table = new NoteTable();
        table->step = sample.sampleRate * 0.001;
        size_t k = 0;
        for (double at = 0.0; at < (double) until; at += table->step)
        {
            while (k + 1 < positions.size() && positions[k + 1] < at)
                ++k;
            float v = fitted[k];
            if (k + 1 < positions.size() && at > positions[k])
                v += (float) ((at - positions[k]) / juce::jmax (1.0, positions[k + 1] - positions[k])) * (fitted[k + 1] - fitted[k]);
            table->notes.push_back (v);
        }
        table->settled = table->notes.back();
        size_t s = 0;
        while (s + 1 < table->notes.size() && table->notes[s] > table->settled + 0.75f)
            ++s;
        table->settle = (double) s * table->step;
        return table;
    }

    // ---------------------------------------------------------------- l'autre son
    void LinkSound::analyse()
    {
        low = wave;
        // Dans les deux sens : pas de decalage de phase
        for (int pass = 0; pass < 2; ++pass)
        {
            StateVariableFilter f;
            f.setup (200.0, 0.7071, rate, false);
            for (auto& v : low)
                v = f.process (v, 0);
            std::reverse (low.begin(), low.end());
        }
        SampleData s;
        s.sampleRate = rate;
        s.buffer.setSize (1, (int) wave.size());
        std::copy (wave.begin(), wave.end(), s.buffer.getWritePointer (0));
        notes = wave.empty() ? nullptr : NoteTable::make (s, pre, seconds);
    }

    // ---------------------------------------------------------------- notes d'un sampler a l'autre
    void LinkPort::push (juce::int64 song, double wallMs)
    {
        const int n = written.load (std::memory_order_relaxed);
        auto& e = events[(size_t) (n % numEvents)];
        e.song.store (song, std::memory_order_relaxed);
        e.wall.store (wallMs, std::memory_order_relaxed);
        written.store (n + 1, std::memory_order_release);
    }

    bool LinkPort::read (int index, juce::int64& song, double& wallMs) const
    {
        const auto& e = events[(size_t) (index % numEvents)];
        song = e.song.load (std::memory_order_relaxed);
        wallMs = e.wall.load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);
        return written.load (std::memory_order_relaxed) - index < numEvents;   // la case qu'on ecrit peut etre la plus ancienne
    }

    // ---------------------------------------------------------------- relais
    void LinkDuck::add (juce::int64 time)
    {
        if (numNext >= maxHits)
            return;
        int k = numNext++;
        for (; k > 0 && next[(size_t) k - 1] > time; --k)
            next[(size_t) k] = next[(size_t) k - 1];
        next[(size_t) k] = time;
    }

    void LinkDuck::take()
    {
        if (numNext == 0)
            return;
        last = juce::jmax (last, next[0]);
        silentFrom = noStart;
        for (int k = 1; k < numNext; ++k)
            next[(size_t) k - 1] = next[(size_t) k];
        --numNext;
    }

    float LinkDuck::rise (double t, double at, double fade)
    {
        const double u = juce::jlimit (0.0, 1.0, (t - at) / juce::jmax (1.0, fade) + 0.5);
        return (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * u));
    }

    float LinkDuck::gainAt (juce::int64 time) const
    {
        float g = last == never ? 1.0f : rise ((double) (time - last), at, fade);
        if (numNext > 0)
            g *= (float) juce::jlimit (0.0, 1.0, (double) (juce::jmin (next[0], silentFrom) - time) / juce::jmax (1.0, pre));
        return g;
    }

    float linkRotation (const Voice& v, const LinkSound& other, double age, double from, double to, double rate)
    {
        const auto* h = v.link.hilbert.get();
        if (v.sample == nullptr || h == nullptr || rate <= 0.0)
            return 0.0f;
        const auto& b = v.sample->buffer;
        const int frames = juce::jmin (b.getNumSamples(), h->buffer.getNumSamples()), channels = juce::jmin (b.getNumChannels(), h->buffer.getNumChannels());
        const double perSample = other.rate / rate;
        auto hpf = v.hpf, lpf = v.lpf;
        hpf.reset();
        lpf.reset();
        double position = v.position, speed = v.increment, sumX = 0.0, sumH = 0.0, energy = 0.0;
        float env = 1.0f;
        const int count = (int) std::ceil (to - age);
        for (int j = 0; j < count; ++j)
        {
            const int i = (int) position;
            if (i + 1 >= frames)
                break;
            if (j % 8 == 0)
            {
                // La hauteur et le volume bougent lentement : relus tous les 8 echantillons
                const float semis = v.pitchSemitones (v.elapsed + j, position);
                speed = std::abs (semis) > 0.0f ? v.increment * std::exp2 ((double) semis / 12.0) : v.increment;
                env = v.amp.valueAt (v.elapsed + j, v.samplesPerMs);
            }
            const double t = age + j;
            const bool counts = t >= from;
            if (counts || v.hpfOn || v.lpfOn)
            {
                const float f = (float) (position - (double) i);
                float x = 0.0f, y = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                {
                    const float* a = b.getReadPointer (ch);
                    const float* c = h->buffer.getReadPointer (ch);
                    x += a[i] + f * (a[i + 1] - a[i]);
                    y += c[i] + f * (c[i + 1] - c[i]);
                }
                if (v.hpfOn) { x = hpf.process (x, 0); y = hpf.process (y, 1); }
                if (v.lpfOn) { x = lpf.process (x, 0); y = lpf.process (y, 1); }
                if (counts)
                {
                    const float r = other.lowAt (t * perSample) * env;
                    sumX += r * x;
                    sumH += r * y;
                    energy += r * r;
                }
            }
            position += speed;
        }
        if (energy < 1.0e-9 || (std::abs (sumX) < 1.0e-9 && std::abs (sumH) < 1.0e-9))
            return 0.0f;
        return (float) std::atan2 (-sumH, sumX);
    }

    float lowsTogether (const std::vector<float>& a, const std::vector<float>& b, double rate)
    {
        SlopeFilter fa, fb;
        fa.setup (150.0, 0.0f, 1, rate, false);
        fb.setup (150.0, 0.0f, 1, rate, false);
        double sum = 0.0, apart = 0.0;
        for (size_t i = 0; i < juce::jmax (a.size(), b.size()); ++i)
        {
            const double x = fa.process (i < a.size() ? a[i] : 0.0f, 0), y = fb.process (i < b.size() ? b[i] : 0.0f, 0);
            sum += (x + y) * (x + y);
            apart += x * x + y * y;
        }
        return apart < 1.0e-9 ? 0.0f : (float) juce::jlimit (-24.0, 6.0, 10.0 * std::log10 (juce::jmax (1.0e-12, sum) / apart));
    }

    // ---------------------------------------------------------------- les samplers ouverts
    LinkHub& LinkHub::get()
    {
        static LinkHub hub;
        return hub;
    }

    void LinkHub::add (SamplerProcessor* p)
    {
        const juce::ScopedLock sl (lock);
        samplers.addIfNotAlreadyThere (p);
    }

    void LinkHub::remove (SamplerProcessor* p)
    {
        {
            const juce::ScopedLock sl (lock);
            samplers.removeFirstMatchingValue (p);
        }
        listeners.call ([p] (Listener& l) { l.samplerGone (*p); });
    }

    SamplerProcessor* LinkHub::find (const juce::String& uid, const SamplerProcessor* except) const
    {
        const juce::ScopedLock sl (lock);
        for (auto* p : samplers)
            if (p != except && p->getUid() == uid)
                return p;
        return nullptr;
    }

    bool LinkHub::isTarget (const SamplerProcessor* me) const
    {
        const juce::ScopedLock sl (lock);
        for (auto* p : samplers)
            if (p != me && p->isLinked() && p->getLinkId() == me->getUid())
                return true;
        return false;
    }

    juce::Array<SamplerProcessor*> LinkHub::others (const SamplerProcessor* me) const
    {
        const juce::ScopedLock sl (lock);
        juce::Array<SamplerProcessor*> out;
        for (auto* p : samplers)
            if (p != me && p->hasLayerSound (0))
                out.add (p);
        return out;
    }
}
