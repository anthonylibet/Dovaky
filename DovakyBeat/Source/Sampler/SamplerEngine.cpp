#include "SamplerEngine.h"

namespace dovaky::sampler
{
    void Voice::release()
    {
        if (sample == nullptr || releaseLeft >= 0)
            return;
        releaseLeft = releaseLength;
        if (releaseLength <= 0)
            stop();
    }

    void Voice::choke (int numSamples)
    {
        if (sample == nullptr || chokeLeft >= 0)
            return;
        chokeLength = juce::jmax (1, numSamples);
        chokeLeft = chokeLength;
    }

    float Voice::shapeGain (int at) const
    {
        // La fin de la duree ne coupe pas ici : elle lance le release (nextEnvelope).
        float g = 1.0f;
        if (at < shape.fadeIn)
        {
            g *= riseGain (attackCurve, (float) (at + 1) / (float) (shape.fadeIn + 1));
        }
        else if (decayLength > 0 || sustain < 1.0f)
        {
            const int d = at - shape.fadeIn;
            if (d < decayLength)
                g *= sustain + (1.0f - sustain) * fadeCurveGain (decayCurve, 1.0f - (float) d / (float) decayLength);
            else if (sustain <= 0.0f)
                return -1.0f;   // plus rien a entendre
            else
                g *= sustain;
        }
        return g;
    }

    float Voice::nextEnvelope()
    {
        float g = shapeGain (elapsed);
        if (g < 0.0f)
            return -1.0f;
        if (shape.length >= 0 && elapsed >= shape.length && releaseLeft < 0)
            releaseLeft = releaseLength;   // fin de la duree : le release commence (One-shot comme Gate)
        if (releaseLeft >= 0)
        {
            if (releaseLeft == 0)
                return -1.0f;
            g *= fadeCurveGain (releaseCurve, (float) releaseLeft / (float) juce::jmax (1, releaseLength));
            --releaseLeft;
        }
        if (chokeLeft >= 0)
        {
            if (chokeLeft == 0)
                return -1.0f;
            g *= (float) chokeLeft / (float) chokeLength;
            --chokeLeft;
        }
        ++elapsed;
        return g;
    }

    void Voice::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (sample == nullptr || out.getNumChannels() == 0)
            return;

        const auto& b = sample->buffer;
        const int length = b.getNumSamples();
        const float* left = b.getReadPointer (0);
        const float* right = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
        float* outL = out.getWritePointer (0);
        float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

        for (int i = startSample; i < startSample + numSamples; ++i)
        {
            const int i0 = (int) position;
            if (i0 >= length)
            {
                stop();
                return;
            }
            const float env = nextEnvelope();
            if (env < 0.0f)
            {
                stop();
                return;
            }
            const int i1 = juce::jmin (i0 + 1, length - 1);
            const float frac = (float) (position - (double) i0);
            const float l = left[i0] + frac * (left[i1] - left[i0]);
            const float r = right[i0] + frac * (right[i1] - right[i0]);
            const float g = gain * env;
            if (outR != nullptr)
            {
                outL[i] += l * g;
                outR[i] += r * g;
            }
            else
            {
                outL[i] += 0.5f * (l + r) * g;
            }
            position += increment;
        }
    }

    double Engine::incrementFor (int note, const Settings& s, double sourceRate, double outputRate)
    {
        const double semitones = (double) (note - s.rootNote) + (double) s.transpose;
        return std::pow (2.0, semitones / 12.0) * sourceRate / juce::jmax (1.0, outputRate);
    }

    float Engine::gainFor (float velocity, const Settings& s)
    {
        const float v = juce::jlimit (0.0f, 1.0f, velocity), sensitivity = juce::jlimit (0.0f, 1.0f, s.velocity);
        return juce::Decibels::decibelsToGain (s.volumeDb, -100.0f) * ((1.0f - sensitivity) + sensitivity * v);
    }

    void Engine::noteOn (int note, float velocity, const SampleData::Ptr& sample, const Settings& s, double bpm)
    {
        if (sample == nullptr || sample->buffer.getNumSamples() == 0)
            return;
        const int choke = chokeSamples (sampleRate);
        for (auto& v : voices)
            if (v.isActive() && (! s.poly || v.note == note))
                v.choke (choke);   // mono : chaque note coupe la precedente ; poly : la meme note rejouee

        int slot = -1;
        for (int i = 1; i <= numVoices && slot < 0; ++i)
        {
            const int candidate = (current + i) % numVoices;
            if (! voices[(size_t) candidate].isActive())
                slot = candidate;
        }
        if (slot < 0)
            slot = (current + 1) % numVoices;   // plus de voix libre : la plus ancienne laisse sa place
        current = slot;

        configure (voices[(size_t) slot], note, velocity, sample, s, bpm, sampleRate);
    }

    void Engine::configure (Voice& v, int note, float velocity, const SampleData::Ptr& sample, const Settings& s,
                            double bpm, double outputRate)
    {
        v.stop();
        const double increment = incrementFor (note, s, sample->sampleRate, outputRate);
        v.shape = makeVoiceShape (s.shape, bpm, outputRate, sample->sampleRate, sample->buffer.getNumSamples(), increment);
        v.sample = sample;
        v.position = (double) v.shape.start;
        v.increment = juce::jmax (0.01, increment);
        v.gain = gainFor (velocity, s);
        v.note = note;
        v.elapsed = 0;
        v.attackCurve = s.attackCurve;
        v.decayLength = juce::jmax (0, (int) std::round (s.decayMs * 0.001 * outputRate));
        v.decayCurve = s.decayCurve;
        v.sustain = juce::jlimit (0.0f, 1.0f, s.sustain);
        v.releaseLength = juce::jmax (1, (int) std::round (s.releaseMs * 0.001 * outputRate));
        v.releaseCurve = s.releaseCurve;
        v.releaseLeft = v.chokeLeft = -1;
    }

    void Engine::noteOff (int note, const Settings& s)
    {
        if (! s.gate)
            return;   // One-shot : le son joue sa forme jusqu'au bout
        for (auto& v : voices)
            if (v.isActive() && v.note == note && ! v.isReleasing())
                v.release();
    }

    void Engine::allNotesOff()
    {
        const int choke = chokeSamples (sampleRate);
        for (auto& v : voices)
            v.choke (choke);
    }

    void Engine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (numSamples <= 0)
            return;
        for (auto& v : voices)
            v.render (out, startSample, numSamples);
    }

    int Engine::activeVoices() const
    {
        int n = 0;
        for (auto& v : voices)
            n += v.isActive() ? 1 : 0;
        return n;
    }

    void Engine::playPositions (std::vector<double>& out) const
    {
        out.clear();
        for (auto& v : voices)
            if (v.isActive())
                out.push_back (v.position);
    }

    double nearestZeroCrossing (const SampleData& sample, double position, double maxDistance)
    {
        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        if (frames < 2 || channels == 0)
            return position;
        auto value = [&] (int i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                v += b.getSample (ch, i);
            return v;
        };
        const int centre = juce::jlimit (0, frames - 1, (int) std::round (position));
        const int reach = juce::jmax (1, (int) maxDistance);
        // Le passage le plus proche : entre i - 1 et i le signe change (ou la valeur est nulle) ;
        // on garde celui des deux echantillons le plus pres de zero.
        for (int d = 0; d <= reach; ++d)
            for (int i : { centre - d, centre + d })
            {
                if (i < 1 || i >= frames)
                    continue;
                const float a = value (i - 1), c = value (i);
                if (std::abs (c) < 1.0e-9f)
                    return (double) i;
                if ((a < 0.0f) != (c < 0.0f))
                    return (double) (std::abs (a) < std::abs (c) ? i - 1 : i);
            }
        return position;
    }
}
