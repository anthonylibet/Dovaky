#include "SampleData.h"
#include "Tuning.h"

namespace dovaky
{
    SampleData::Ptr SampleData::load (const juce::File& file, juce::AudioFormatManager& formats, double maxSeconds)
    {
        if (! file.existsAsFile())
            return nullptr;

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
            return nullptr;

        const auto maxSamples = (juce::int64) (reader->sampleRate * maxSeconds);
        const auto length = (int) juce::jmin (reader->lengthInSamples, maxSamples);
        const auto channels = (int) juce::jlimit (1u, 2u, reader->numChannels);

        Ptr data = new SampleData();
        data->file = file;
        data->sampleRate = reader->sampleRate;
        data->buffer.setSize (channels, length);
        data->buffer.clear();

        if (! reader->read (&data->buffer, 0, length, 0, true, channels > 1))
            return nullptr;

        data->analyseLevel();
        return data;
    }

    void SampleData::analyseLevel()
    {
        loudnessLufs = measureLoudness (buffer, sampleRate);
        peakDb = measurePeakDb (buffer);
    }

    float SampleData::normalizeGainDb() const { return normalizeGainFor (loudnessLufs, peakDb); }

    int SampleData::sliceStart (long long slice) const
    {
        if (! isLoop())
            return 0;
        const long long n = numSlices();
        const long long index = ((slice % n) + n) % n;
        const double samplesPerSlice = sampleRate * 60.0 / loopBpm / 4.0;
        return juce::jlimit (0, juce::jmax (0, buffer.getNumSamples() - 1), (int) std::round ((double) index * samplesPerSlice));
    }

    const std::vector<float>& SampleData::overview()
    {
        const juce::SpinLock::ScopedLockType sl (overviewLock);
        if (overviewPeaks.empty() && buffer.getNumSamples() > 0)
        {
            constexpr int points = 2048;
            overviewPeaks.assign (points, 0.0f);
            const int n = buffer.getNumSamples();
            for (int p = 0; p < points; ++p)
            {
                const int from = (int) ((juce::int64) p * n / points), to = juce::jmax (from + 1, (int) ((juce::int64) (p + 1) * n / points));
                float peak = 0.0f;
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    peak = juce::jmax (peak, buffer.getMagnitude (ch, from, juce::jmin (to, n) - from));
                overviewPeaks[(size_t) p] = peak;
            }
        }
        return overviewPeaks;
    }

    namespace
    {
        /** Biquad (formules RBJ) en forme directe I. */
        struct Biquad
        {
            double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;

            float process (float in)
            {
                const double y = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
                x2 = x1; x1 = in; y2 = y1; y1 = y;
                return (float) y;
            }

            static Biquad highShelf (double sampleRate, double frequency, double gainDb, double q)
            {
                const double a = std::pow (10.0, gainDb / 40.0);
                const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
                const double alpha = std::sin (w) / (2.0 * q), c = std::cos (w), sa = 2.0 * std::sqrt (a) * alpha;
                const double a0 = (a + 1) - (a - 1) * c + sa;
                Biquad f;
                f.b0 = a * ((a + 1) + (a - 1) * c + sa) / a0;
                f.b1 = -2 * a * ((a - 1) + (a + 1) * c) / a0;
                f.b2 = a * ((a + 1) + (a - 1) * c - sa) / a0;
                f.a1 = 2 * ((a - 1) - (a + 1) * c) / a0;
                f.a2 = ((a + 1) - (a - 1) * c - sa) / a0;
                return f;
            }

            static Biquad highPass (double sampleRate, double frequency, double q)
            {
                const double w = juce::MathConstants<double>::twoPi * frequency / sampleRate;
                const double alpha = std::sin (w) / (2.0 * q), c = std::cos (w), a0 = 1 + alpha;
                Biquad f;
                f.b0 = (1 + c) / 2 / a0;
                f.b1 = -(1 + c) / a0;
                f.b2 = (1 + c) / 2 / a0;
                f.a1 = -2 * c / a0;
                f.a2 = (1 - alpha) / a0;
                return f;
            }
        };
    }

    float measureLoudness (const juce::AudioBuffer<float>& buffer, double sampleRate)
    {
        const int n = buffer.getNumSamples();
        if (n <= 0 || sampleRate <= 0.0)
            return -100.0f;

        // Energie ponderee K, sommee sur les canaux (BS.1770)
        std::vector<double> power ((size_t) n, 0.0);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto shelf = Biquad::highShelf (sampleRate, 1681.97, 4.0, 0.7071);
            auto highPass = Biquad::highPass (sampleRate, 38.135, 0.5003);
            const auto* d = buffer.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const double y = highPass.process (shelf.process (d[i]));
                power[(size_t) i] += y * y;
            }
        }

        // Fenetre glissante de 100 ms : on garde la plus forte.
        const int window = juce::jmax (1, (int) std::round (sampleRate * 0.1));
        double sum = 0.0, best = 0.0;
        for (int i = 0; i < n; ++i)
        {
            sum += power[(size_t) i];
            if (i >= window)
                sum -= power[(size_t) (i - window)];
            best = juce::jmax (best, sum);
        }
        const double meanSquare = best / window;
        return meanSquare > 1.0e-12 ? (float) (-0.691 + 10.0 * std::log10 (meanSquare)) : -100.0f;
    }

    float measurePeakDb (const juce::AudioBuffer<float>& buffer)
    {
        float peak = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            peak = juce::jmax (peak, buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
        return peak > 1.0e-6f ? 20.0f * std::log10 (peak) : -100.0f;
    }

    float normalizeGainFor (float loudnessLufs, float peakDb)
    {
        if (loudnessLufs <= -90.0f || peakDb <= -90.0f)
            return 0.0f;   // silence : on n'y touche pas
        float gain = juce::jlimit (-normalizeMaxCutDb, normalizeMaxBoostDb, normalizeTargetLufs - loudnessLufs);
        return juce::jmin (gain, normalizePeakCeilingDb - peakDb);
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
        shape.fadeIn = juce::jlimit (0, juce::jmax (0, (int) remainingOut), (int) std::round (settings.attackMs * 0.001 * outputSampleRate));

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
        shape.fadeIn = juce::jmin (shape.fadeIn, shape.length);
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
            if (elapsed < shape.fadeIn)
                g *= (float) (elapsed + 1) / (float) (shape.fadeIn + 1);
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
        voices[(size_t) current].note = -1;
    }

    /** Relache d'une note MIDI : 8 ms, sans clic. */
    static int noteReleaseSamples (double outputSampleRate) { return (int) (outputSampleRate * 0.008); }

    void LaneEngine::triggerNote (int note, SampleData::Ptr s, double increment, float gain, double outputSampleRate, VoiceShape shape)
    {
        const int fade = (int) (outputSampleRate * 0.003);
        for (auto& v : voices)
            if (v.isActive() && v.note == note)
                v.fadeOut (fade);   // la meme note rejouee coupe la precedente

        int slot = -1;
        for (int i = 1; i <= numVoices && slot < 0; ++i)
        {
            const int candidate = (current + i) % numVoices;
            if (! voices[(size_t) candidate].isActive())
                slot = candidate;
        }
        if (slot < 0)
        {
            slot = (current + 1) % numVoices;   // plus de voix libre : la plus ancienne laisse sa place
            voices[(size_t) slot].stop();
        }
        current = slot;
        voices[(size_t) slot].start (s, increment, gain, shape);
        voices[(size_t) slot].note = note;
    }

    void LaneEngine::releaseNote (int note, double outputSampleRate)
    {
        for (auto& v : voices)
            if (v.isActive() && v.note == note)
                v.fadeOut (noteReleaseSamples (outputSampleRate));
    }

    void LaneEngine::release (double outputSampleRate)
    {
        const int fade = (int) (outputSampleRate * 0.003);
        for (auto& v : voices)
            v.fadeOut (fade);
    }

    /** Duree du fondu croise entre deux tranches de boucle. */
    int loopCrossfadeSamples (double outputSampleRate) { return (int) (outputSampleRate * 0.003); }

    void LaneEngine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (numSamples <= 0)
            return;

        for (auto& v : voices)
            v.render (out, startSample, numSamples);
    }
}
