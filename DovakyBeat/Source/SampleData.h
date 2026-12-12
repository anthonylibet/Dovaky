#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include "Common.h"

namespace dovaky
{
    /** Un one-shot charge en memoire. Partage entre le thread audio et l'interface par comptage de references. */
    struct SampleData : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;

        juce::File file;
        juce::AudioBuffer<float> buffer;   // 1 ou 2 canaux
        double sampleRate = 44100.0;

        double lengthSeconds() const { return sampleRate > 0 ? buffer.getNumSamples() / sampleRate : 0.0; }

        /** Hauteur detectee (note MIDI, -1 = rien trouve), calculee a la premiere demande (thread message). */
        float detectedPitch (bool bass);
        std::atomic<float> bassPitch { -2.0f }, voicePitch { -2.0f };   // -2 = pas encore calcule

        /** Volume percu (LUFS sur la fenetre de 100 ms la plus forte) et crete (dBFS), calcules au chargement. */
        float loudnessLufs = -100.0f;
        float peakDb = -100.0f;
        void analyseLevel();

        /** Gain (dB) qui amene ce sample a normalizeTargetLufs, limite pour ne pas saturer. */
        float normalizeGainDb() const;

        /** Charge un fichier audio (20 s max). Renvoie nullptr en cas d'echec. */
        static Ptr load (const juce::File& file, juce::AudioFormatManager& formats);
    };

    /** Sonie d'un son court : ponderation K (EBU R128 / ITU BS.1770) puis energie maximale sur une
        fenetre glissante de 100 ms. Un son plus court que la fenetre compte comme moins fort, comme a l'oreille. */
    float measureLoudness (const juce::AudioBuffer<float>& buffer, double sampleRate);
    float measurePeakDb (const juce::AudioBuffer<float>& buffer);
    float normalizeGainFor (float loudnessLufs, float peakDb);

    /** Forme d'un son prete pour la lecture.
        start : premier echantillon lu dans le sample (echantillons sources).
        length / fade : en echantillons de sortie ; length < 0 = jusqu'a la fin du sample, sans enveloppe. */
    struct VoiceShape
    {
        int start = 0;
        int length = -1;
        int fade = 0;
        int curve = curveLinear;
        bool isActive() const { return length >= 0; }
        bool changesSound() const { return start > 0 || length >= 0; }
    };

    /** Calcule la forme d'un son. increment = echantillons sources lus par echantillon de sortie (pitch compris). */
    VoiceShape makeVoiceShape (const ShapeSettings& settings, double bpm, double outputSampleRate,
                               double sourceSampleRate, int sourceLength, double increment);

    /** Une voix de lecture : lit un sample a une vitesse donnee, avec un fondu de sortie quand on la coupe. */
    struct DrumVoice
    {
        SampleData::Ptr sample;
        double position = 0.0, increment = 1.0;
        float gain = 1.0f;
        int fadeLeft = -1, fadeLength = 0;
        VoiceShape shape;
        int elapsed = 0;

        bool isActive() const { return sample != nullptr; }
        void start (SampleData::Ptr s, double inc, float g, VoiceShape sh = {});
        void fadeOut (int numSamples);
        void stop() { sample = nullptr; fadeLeft = -1; }
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
    };

    /** Moteur d'une piste : monophonique (chaque coup coupe le precedent avec un fondu de 3 ms). */
    struct LaneEngine
    {
        static constexpr int numVoices = 4;
        std::array<DrumVoice, numVoices> voices;
        int current = 0;

        void trigger (SampleData::Ptr s, double increment, float gain, double outputSampleRate, VoiceShape shape = {});
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
        void reset() { for (auto& v : voices) v.stop(); }
    };
}
