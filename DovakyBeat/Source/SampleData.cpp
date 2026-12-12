#include "SampleData.h"
#include "Tuning.h"

namespace dovaky
{
    SampleData::Ptr SampleData::load (const juce::File& file, juce::AudioFormatManager& formats)
    {
        if (! file.existsAsFile())
            return nullptr;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
            return nullptr;

        const auto maxSamples = (juce::int64) (reader->sampleRate * 20.0);
        const auto length = (int) juce::jmin (reader->lengthInSamples, maxSamples);
        const auto channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

        Ptr data = new SampleData();
        data->file = file;
        data->sampleRate = reader->sampleRate;
        data->buffer.setSize (channels, length);
        data->buffer.clear();

        if (! reader->read (&data->buffer, 0, length, 0, true, channels > 1))
            return nullptr;

        return data;
    }

    float SampleData::detectedPitch (bool bass)
    {
        auto& cached = bass ? bassPitch : voicePitch;
        if (cached.load() < -1.5f)
            cached = dovaky::detectPitch (buffer, sampleRate, bass);
        return cached.load();
    }

    VoiceShape makeVoiceShape (const ShapeSettings& settings, double bpm, double outputSampleRate,
                               double sourceSampleRate, int sourceLength, double increment)
    {
        VoiceShape shape;
        shape.curve = settings.curve;
        increment = juce::jmax (1.0e-6, increment);
        shape.start = juce::jlimit (0, juce::jmax (0, sourceLength - 1), (int) std::round (settings.startMs * 0.001 * sourceSampleRate));

        const double remainingOut = (sourceLength - shape.start) / increment;   // ce qui reste a jouer, en sortie
        const double fadeFraction = juce::jlimit (0.0, 1.0, (double) settings.fadePercent / 100.0);

        double length = -1.0;
        if (settings.lengthBeats > 0.0)
            length = settings.lengthBeats * 60.0 / juce::jmax (1.0, bpm) * outputSampleRate;
        else if (settings.lengthMs > 0.0)
            length = settings.lengthMs * 0.001 * outputSampleRate;

        if (length < 0.0 || length >= remainingOut)
        {
            // Jusqu'a la fin du sample : seul le fondu (s'il y en a un) ajoute une enveloppe.
            if (fadeFraction <= 0.0 || remainingOut <= 0.0)
                return shape;
            shape.length = juce::jmax (1, (int) std::round (remainingOut));
            shape.fade = juce::jlimit (1, shape.length, (int) std::round (fadeFraction * remainingOut));
            return shape;
        }

        // Son raccourci : 3 ms de fondu minimum pour ne pas faire de clic.
        shape.length = juce::jmax (1, (int) std::round (length));
        const double fade = juce::jmax (outputSampleRate * 0.003, fadeFraction * length);
        shape.fade = juce::jlimit (1, shape.length, (int) std::round (fade));
        return shape;
    }

    void DrumVoice::start (SampleData::Ptr s, double inc, float g, VoiceShape sh)
    {
        shape = sh;
        elapsed = 0;
        sample = (s != nullptr && s->buffer.getNumSamples() > 0) ? s : nullptr;
        position = (double) sh.start;
        increment = juce::jmax (0.01, inc);
        gain = g;
        fadeLeft = -1;
        fadeLength = 0;
    }

    void DrumVoice::fadeOut (int numSamples)
    {
        if (sample != nullptr && fadeLeft < 0)
        {
            fadeLength = juce::jmax (1, numSamples);
            fadeLeft = fadeLength;
        }
    }

    void DrumVoice::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (sample == nullptr || out.getNumChannels() == 0)
            return;

        const auto& b = sample->buffer;
        const int length = b.getNumSamples();
        const float* left  = b.getReadPointer (0);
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

            const int i1 = juce::jmin (i0 + 1, length - 1);
            const float frac = (float) (position - (double) i0);
            const float l = left[i0]  + frac * (left[i1]  - left[i0]);
            const float r = right[i0] + frac * (right[i1] - right[i0]);

            float g = gain;
            if (shape.length >= 0)
            {
                const int left = shape.length - elapsed;
                if (left <= 0)
                {
                    stop();
                    return;
                }
                if (left < shape.fade)
                    g *= fadeCurveGain (shape.curve, (float) left / (float) shape.fade);
            }
            ++elapsed;

            if (fadeLeft >= 0)
            {
                g *= (float) fadeLeft / (float) fadeLength;
                if (--fadeLeft < 0)
                {
                    stop();
                    return;
                }
            }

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

    void LaneEngine::trigger (SampleData::Ptr s, double increment, float gain, double outputSampleRate, VoiceShape shape)
    {
        const int fade = (int) (outputSampleRate * 0.003);
        for (auto& v : voices)
            v.fadeOut (fade);

        current = (current + 1) % numVoices;
        voices[(size_t) current].stop();
        voices[(size_t) current].start (s, increment, gain, shape);
    }

    void LaneEngine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (numSamples <= 0)
            return;

        for (auto& v : voices)
            v.render (out, startSample, numSamples);
    }
}
