#include "SampleData.h"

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

    void DrumVoice::start (SampleData::Ptr s, double inc, float g)
    {
        sample = (s != nullptr && s->buffer.getNumSamples() > 0) ? s : nullptr;
        position = 0.0;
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

    void LaneEngine::trigger (SampleData::Ptr s, double increment, float gain, double outputSampleRate)
    {
        const int fade = (int) (outputSampleRate * 0.003);
        for (auto& v : voices)
            v.fadeOut (fade);

        current = (current + 1) % numVoices;
        voices[(size_t) current].stop();
        voices[(size_t) current].start (s, increment, gain);
    }

    void LaneEngine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (numSamples <= 0)
            return;

        for (auto& v : voices)
            v.render (out, startSample, numSamples);
    }
}
