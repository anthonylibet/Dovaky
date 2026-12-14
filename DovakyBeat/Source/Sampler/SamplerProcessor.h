#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SamplerEngine.h"

namespace dovaky::sampler
{
    /** Fichier depose par le script Ableton juste avant de charger un Dovaky Sampler sur une piste :
        le nouveau plugin (sans etat) le prend et y lit son son et ses reglages. */
    juce::File claimFile();
    /** Dossier des demandes Dovaky Beat <-> Ableton (le meme que Dovaky Beat). */
    juce::File jobsFolder();
    constexpr double claimMaxAgeSeconds = 60.0;

    /** Identifiants des parametres (aussi les cles de "params" dans un reglage envoye par Dovaky Beat). */
    namespace ids
    {
        inline constexpr const char* start = "start";
        inline constexpr const char* attack = "attack";
        inline constexpr const char* attackCurve = "acurve";
        inline constexpr const char* decay = "decay";
        inline constexpr const char* decayCurve = "dcurve";
        inline constexpr const char* sustain = "sustain";
        inline constexpr const char* length = "len";
        inline constexpr const char* lengthMs = "lenms";
        inline constexpr const char* fade = "fade";
        inline constexpr const char* fadeCurve = "fcurve";
        inline constexpr const char* release = "release";
        inline constexpr const char* releaseCurve = "rcurve";
        inline constexpr const char* mode = "mode";        // 0 One-shot, 1 Gate
        inline constexpr const char* voices = "voices";    // 0 Mono, 1 Poly
        inline constexpr const char* root = "root";
        inline constexpr const char* transpose = "transpose";
        inline constexpr const char* fine = "fine";
        inline constexpr const char* volume = "volume";
        inline constexpr const char* velocity = "velocity";
    }

    class SamplerProcessor : public juce::AudioProcessor, private juce::Timer
    {
    public:
        SamplerProcessor();
        ~SamplerProcessor() override;

        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override {}
        bool isBusesLayoutSupported (const BusesLayout&) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }

        const juce::String getName() const override { return "Dovaky Sampler"; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return false; }
        bool isMidiEffect() const override { return false; }
        double getTailLengthSeconds() const override { return 0.0; }

        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}

        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

        // ---- son
        bool loadSampleFile (const juce::File& file);
        SampleData::Ptr getSample() const;
        juce::String getSoundName() const { return soundName; }
        juce::File getSampleFile() const { return sampleFile; }
        juce::Colour getColour() const { return colour; }
        juce::String getStatus() const { return status; }

        /** Reglage envoye par Dovaky Beat : {"name", "sample", "colour" ("ff9b87ff"), "params": {id: valeur}}.
            Les valeurs sont celles des parametres (ms, %, index pour Length / Mode / Voices). */
        bool applyPatch (const juce::var& patch);
        /** Prend le reglage depose par le script (s'il est recent et que ce plugin vient d'etre cree). */
        bool tryClaimPatch (const juce::File& claim = claimFile());

        Settings currentSettings() const;
        double getBpm() const { return bpm.load(); }
        void previewNote (int note) { previewRequest = note; }
        /** Positions de lecture (echantillons du sample) des voix qui jouent, pour l'affichage. */
        std::vector<double> playPositions() const;

        juce::AudioProcessorValueTreeState apvts;
        juce::MidiKeyboardState keyboard;   // clavier de l'interface
        static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    private:
        void timerCallback() override;
        void setSample (SampleData::Ptr s, const juce::File& file, const juce::String& name);

        Engine engine;
        juce::AudioFormatManager formats;
        mutable juce::SpinLock sampleLock;
        SampleData::Ptr sample;
        juce::File sampleFile;
        juce::String soundName, status;
        juce::Colour colour { 0xff9b87ff };
        juce::MemoryBlock encodedAudio;   // le son en FLAC dans l'etat du projet (le set reste complet)

        std::atomic<double> bpm { 120.0 };
        std::atomic<int> previewRequest { -1 };
        int previewNoteOn = -1, previewLeft = 0;
        std::array<std::atomic<double>, Engine::numVoices> positions;
        bool stateRestored = false;
        int claimTicks = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
    };

    /** Le son d'un sample en FLAC (24 bits), et retour. */
    juce::MemoryBlock encodeAudio (const SampleData& s);
    SampleData::Ptr decodeAudio (const juce::MemoryBlock& block, juce::AudioFormatManager& formats);
}
