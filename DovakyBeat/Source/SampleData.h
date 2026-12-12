#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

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

        /** Charge un fichier audio (20 s max). Renvoie nullptr en cas d'echec. */
        static Ptr load (const juce::File& file, juce::AudioFormatManager& formats);
    };

    /** Forme d'un son : duree et fondu de sortie, en echantillons de sortie.
        length < 0 : le sample est joue en entier, sans enveloppe. */
    struct VoiceShape
    {
        int length = -1;
        int fade = 0;
        bool isActive() const { return length >= 0; }
    };

    /** lengthBeats = 0 : sample entier. fadePercent : part de la duree occupee par le fondu (0..100).
        sampleLengthOut : duree du sample en echantillons de sortie (pitch compris). */
    VoiceShape makeVoiceShape (double lengthBeats, float fadePercent, double bpm, double outputSampleRate, double sampleLengthOut);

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
