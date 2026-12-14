#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SamplerEngine.h"
#include "../SoundBrowser.h"
#include "../TypeColours.h"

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
        inline constexpr const char* release = "release";
        inline constexpr const char* releaseCurve = "rcurve";
        inline constexpr const char* glide = "glide";
        inline constexpr const char* pitchEnv = "penv";
        inline constexpr const char* pitchTime = "ptime";
        inline constexpr const char* pitchCurve = "pcurve";
        inline constexpr const char* mode = "mode";        // 0 One-shot, 1 Gate
        inline constexpr const char* voices = "voices";    // 0 Mono, 1 Poly
        inline constexpr const char* root = "root";
        inline constexpr const char* transpose = "transpose";
        inline constexpr const char* fine = "fine";
        inline constexpr const char* volume = "volume";
        inline constexpr const char* velocity = "velocity";
    }

    /** Bibliotheque de Dovaky Beat, lue par tous les Dovaky Sampler (sans analyse : c'est Dovaky Beat qui la tient
        a jour) ; relue quand library.json ou les reglages changent. */
    class SamplerLibrary : public juce::ChangeBroadcaster, private juce::Timer
    {
    public:
        SamplerLibrary();
        ~SamplerLibrary() override;
        SampleDatabase& database() { return db; }

    private:
        void timerCallback() override;
        SampleDatabase db;
        juce::Time cacheStamp, settingsStamp;
    };

    class SamplerProcessor : public juce::AudioProcessor,
                             public juce::ChangeBroadcaster,
                             private juce::Timer,
                             private juce::ChangeListener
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
        /** Couleur du type de son (Settings > Track colours de Dovaky Beat) ; celle du reglage s'il n'a pas de type. */
        juce::Colour getColour() const { return colourFromPatch ? colour : categoryColour (category); }
        SamplerLibrary* getLibrary() { return library != nullptr ? &(library->get()) : nullptr; }
        juce::String getStatus() const { return status; }

        /** Reglage envoye par Dovaky Beat : {"name", "sample", "colour" ("ff9b87ff"), "params": {id: valeur}}.
            Les valeurs sont celles des parametres (ms, %, index pour Length / Mode / Voices). */
        bool applyPatch (const juce::var& patch);
        /** Prend le reglage depose par le script (s'il est recent et que ce plugin vient d'etre cree). */
        bool tryClaimPatch (const juce::File& claim = claimFile());

        // ---- choix du son dans la bibliotheque, comme une piste de Dovaky Beat
        /** La bibliotheque (creee au premier usage). Les tests en donnent une autre. */
        SampleDatabase& getDatabase();
        void setDatabase (SampleDatabase* testDatabase) { database = testDatabase; }

        int getCategory() const { return category; }
        void setCategory (int newCategory);            // garde le style s'il a des sons de ce type, puis tire un son
        juce::String getStyle() const { return style; }
        void setStyle (const juce::String& s) { style = s; changed(); }
        juce::String getFilter() const { return filter; }
        void setFilter (const juce::String& f) { filter = f; changed(); }
        bool isSamePack() const { return samePack; }
        void setSamePack (bool on) { samePack = on; changed(); }
        bool isFavouritesOnly() const { return favouritesOnly; }
        void setFavouritesOnly (bool on) { favouritesOnly = on; changed(); }
        juce::File getSimilarReference() const { return similarRef; }
        bool setSimilar (bool on);                     // false : son pas encore analyse
        int getRecentChoice() const { return recentChoice; }
        void setRecentChoice (int choice) { recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, choice); changed(); }
        bool isFavourite() const { return sampleFile != juce::File() && favourites.contains (sampleFile); }
        void toggleFavourite();
        int favouriteCount() { return favourites.forLane (category, false).size(); }
        /** "On C" : Transpose / Fine calent la hauteur detectee du son sur la note racine (C3 joue un C). */
        bool isRootOnC() const { return rootOnC; }
        void setRootOnC (bool on);
        float getDetectedPitch() const { return detectedPitch; }
        /** Aimant : le debut et la fin se posent sur le passage a zero le plus proche (pas de clic). */
        bool isZeroSnap() const { return zeroSnap; }
        void setZeroSnap (bool on) { zeroSnap = on; changed(); }

        SoundQuery currentQuery() const;
        juce::String getPack();
        int getLibraryPosition (int& total);
        void stepSample (int delta);
        void randomSample();
        /** Son de la bibliotheque, pris comme par ◀ ▶ (nom, hauteur, "On C"). */
        bool loadLibrarySample (const juce::File& file);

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
        void changeListenerCallback (juce::ChangeBroadcaster*) override { changed(); }
        void setSample (SampleData::Ptr s, const juce::File& file, const juce::String& name);
        void changed() { sendChangeMessage(); }
        void updatePitch();
        void applyRootOnC();
        juce::Array<juce::File> candidates (bool& restrictedToPack);

        Engine engine;
        juce::AudioFormatManager formats;
        mutable juce::SpinLock sampleLock;
        SampleData::Ptr sample;
        juce::File sampleFile;
        juce::String soundName, status;
        juce::Colour colour { 0xff9b87ff };
        bool colourFromPatch = false;
        juce::MemoryBlock encodedAudio;   // le son en FLAC dans l'etat du projet (le set reste complet)

        std::atomic<double> bpm { 120.0 };
        std::atomic<int> previewRequest { -1 };
        int previewNoteOn = -1, previewLeft = 0;
        std::array<std::atomic<double>, Engine::numVoices> positions;
        bool stateRestored = false;
        int claimTicks = 0;

        std::unique_ptr<juce::SharedResourcePointer<SamplerLibrary>> library;
        SampleDatabase* database = nullptr;
        int category = catKick;
        juce::String style, filter;
        bool samePack = false, favouritesOnly = false, rootOnC = false, zeroSnap = true;
        juce::File similarRef;
        int recentChoice = 0;
        FavouriteList favourites;
        float detectedPitch = -1.0f;
        juce::Random random;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
    };

    /** Le son d'un sample en FLAC (24 bits), et retour. */
    juce::MemoryBlock encodeAudio (const SampleData& s);
    SampleData::Ptr decodeAudio (const juce::MemoryBlock& block, juce::AudioFormatManager& formats);
}
