#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SamplerEngine.h"
#include "SamplerParts.h"
#include "../SoundBrowser.h"
#include "../TypeColours.h"
#include "../UndoHistory.h"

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
        // Filtre (suit les notes)
        inline constexpr const char* hpf = "hpf";              // Hz, 20 : pas de filtre
        inline constexpr const char* hpfRes = "hpres";         // %
        inline constexpr const char* lpf = "lpf";              // Hz, 20000 : pas de filtre
        inline constexpr const char* lpfRes = "lpres";
        inline constexpr const char* keyTrack = "keytrack";    // %
        inline constexpr const char* filterOn = "filteron";    // le filtre allume (sinon : aucun filtre, reglages gardes)
        // Bruit qui suit l'amplitude du son
        inline constexpr const char* noise = "noise";          // %
        inline constexpr const char* noiseColour = "ncolour";  // -100 sombre .. +100 brillant
        inline constexpr const char* noiseBass = "nbass";      // % : part des basses dans l'amplitude suivie
        inline constexpr const char* noiseRoute = "nroute";    // 0 avant le filtre, 1 apres
        inline constexpr const char* noiseOn = "noiseon";      // le bruit allume (sinon : pas de bruit, reglages gardes)
        // Parties tonale / bruit (separees a la demande)
        inline constexpr const char* parts = "parts";
        inline constexpr const char* tonalLevel = "tlevel";
        inline constexpr const char* tonalLow = "tlow";
        inline constexpr const char* tonalMid = "tmid";
        inline constexpr const char* tonalHigh = "thigh";
        inline constexpr const char* noiseLevel = "nlevel";
        inline constexpr const char* noiseLow = "nlow";
        inline constexpr const char* noiseMid = "nmid";
        inline constexpr const char* noiseHigh = "nhigh";
        inline constexpr const char* tonalSolo = "tsolo";
        inline constexpr const char* noiseSolo = "nsolo";
        // Resynthese : harmoniques + bruit, rejoues par des oscillateurs
        inline constexpr const char* resynth = "rsyn";
        inline constexpr const char* rsTime = "rstime";        // % : 200 = deux fois plus long
        inline constexpr const char* rsFormant = "rsform";      // demi-tons
        inline constexpr const char* rsBright = "rsbright";    // -100 .. +100
        inline constexpr const char* rsOddEven = "rsodd";      // -100 paires .. +100 impaires
        inline constexpr const char* rsStabilize = "rsstab";   // %
        inline constexpr const char* rsTransient = "rstrans";  // ms joues par le sample d'origine
        inline constexpr const char* rsFreeze = "rsfreeze";
        inline constexpr const char* rsFreezePos = "rsfpos";   // ms depuis le debut du sample
        inline constexpr const char* rsHarmonics = "rsharm";   // dB
        inline constexpr const char* rsNoise = "rsnoise";      // dB
        // Layer : un deuxieme son complet (parametres "b_..."), joue par les memes notes
        inline constexpr const char* layer = "layer";
    }

    /** Nombre de sons : A (toujours) et B (le layer). */
    constexpr int numLayers = 2;
    /** Identifiant d'un parametre pour un son : A garde les identifiants d'origine, B les prefixe de "b_". */
    juce::String paramId (const char* id, int layer);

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

        // ---- les deux sons : tout ce qui suit (son, recherche, reglages) concerne le son edite
        int getEditLayer() const { return editLayer; }
        /** Changer de son edite ; B sans son en tire un du meme type et du meme style que A. */
        void setEditLayer (int layer);
        juce::String pid (const char* id) const { return paramId (id, editLayer); }
        bool isLayerOn() const { return apvts.getRawParameterValue (ids::layer)->load() > 0.5f; }
        juce::Colour getLayerColour (int layer) const;
        bool hasLayerSound (int layer) const;

        // ---- son
        bool loadSampleFile (const juce::File& file);
        SampleData::Ptr getSample() const;
        /** Le son joue : avec le volume et l'egaliseur des parties tonale / bruit s'ils sont regles. */
        SampleData::Ptr getPlayedSample() const;
        juce::String getSoundName() const { return L().soundName; }
        juce::File getSampleFile() const { return L().sampleFile; }
        /** Couleur du type de son (Settings > Track colours de Dovaky Beat) ; celle du reglage s'il n'a pas de type. */
        juce::Colour getColour() const { return getLayerColour (editLayer); }
        SamplerLibrary* getLibrary() { return library != nullptr ? &(library->get()) : nullptr; }
        juce::String getStatus() const { return status; }

        /** Reglage envoye par Dovaky Beat (pour le son A) : {"name", "sample", "colour" ("ff9b87ff"), "params": {id: valeur}}.
            Les valeurs sont celles des parametres (ms, %, index pour Length / Mode / Voices). */
        bool applyPatch (const juce::var& patch);
        /** Prend le reglage depose par le script (s'il est recent et que ce plugin vient d'etre cree). */
        bool tryClaimPatch (const juce::File& claim = claimFile());

        // ---- choix du son dans la bibliotheque, comme une piste de Dovaky Beat
        /** La bibliotheque (creee au premier usage). Les tests en donnent une autre. */
        SampleDatabase& getDatabase();
        void setDatabase (SampleDatabase* testDatabase) { database = testDatabase; }

        int getCategory() const { return L().category; }
        void setCategory (int newCategory);            // garde le style s'il a des sons de ce type, puis tire un son
        juce::String getStyle() const { return L().style; }
        void setStyle (const juce::String& s) { L().style = s; changed(); }
        juce::String getFilter() const { return L().filter; }
        void setFilter (const juce::String& f) { L().filter = f; changed(); }
        bool isSamePack() const { return L().samePack; }
        void setSamePack (bool on) { L().samePack = on; changed(); }
        bool isFavouritesOnly() const { return L().favouritesOnly; }
        void setFavouritesOnly (bool on) { L().favouritesOnly = on; changed(); }
        juce::File getSimilarReference() const { return L().similarRef; }
        bool setSimilar (bool on);                     // false : son pas encore analyse
        int getRecentChoice() const { return L().recentChoice; }
        void setRecentChoice (int choice) { L().recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, choice); changed(); }
        bool isFavourite() const { return L().sampleFile != juce::File() && favourites.contains (L().sampleFile); }
        void toggleFavourite();
        int favouriteCount() { return favourites.forLane (L().category, false).size(); }
        /** "On C" : Transpose / Fine calent la hauteur detectee du son sur la note racine (C3 joue un C). */
        bool isRootOnC() const { return L().rootOnC; }
        void setRootOnC (bool on);
        float getDetectedPitch() const { return L().detectedPitch; }
        /** Aimant : le debut et la fin se posent sur le passage a zero le plus proche (pas de clic). */
        bool isZeroSnap() const { return zeroSnap; }
        void setZeroSnap (bool on) { zeroSnap = on; changed(); }
        /** Interface : section ouverte sous les potards (-1 aucune, sinon Section) et clavier affiche. */
        /** Onglet affiche sous la courbe (toujours un) : filtre, bruit, parties tonale / bruit ou clavier. */
        enum Section { filterSection = 0, noiseSection, partsSection, resynthSection, keysSection, numSections };
        int getShownSection() const { return shownSection; }
        void setShownSection (int s) { shownSection = juce::jlimit (0, numSections - 1, s); }

        // ---- annuler / retablir (reglages, sons, recherche ; pas les favoris ni l'affichage)
        bool canUndo() const { return history.canUndo(); }
        bool canRedo() const { return history.canRedo(); }
        void undo();
        void redo();
        /** Note l'etat dans l'historique (minuteur ; busy : souris enfoncee, le geste n'est pas fini). */
        void pollHistory (bool busy);

        SoundQuery currentQuery() const;
        juce::String getPack();
        int getLibraryPosition (int& total);
        void stepSample (int delta);
        void randomSample();
        /** Son de la bibliotheque, pris comme par ◀ ▶ (nom, hauteur, "On C"). */
        bool loadLibrarySample (const juce::File& file);

        Settings currentSettings() const { return settingsFor (editLayer); }
        Settings settingsFor (int layer) const;
        PartsSettings partsFor (int layer) const;
        /** Parties tonale / bruit : separe le son (une fois) et le rejoue avec leurs reglages, si besoin.
            Appele par le minuteur ; true si le son joue a change. */
        bool updateParts();
        /** Les parties separees du son edite (nullptr tant qu'elles ne sont pas demandees). */
        SeparatedParts getParts() const;
        /** Resynthese : analyse le son (en arriere-plan, une fois par son) des qu'elle est allumee.
            Appele par le minuteur ; synchronous : tout de suite (tests). true si un modele vient d'arriver. */
        bool updateResynth (bool synchronous = false);
        enum class ResynthState { off, analysing, ready, noPitch, unavailable };
        ResynthState getResynthState() const;
        /** Le modele du son edite (nullptr tant qu'il n'est pas analyse). */
        ResynthModel::Ptr getResynthModel() const;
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

        /** Un son : sample, recherche dans la bibliotheque, moteur. */
        struct Layer
        {
            Engine engine;
            SampleData::Ptr sample;            // le son d'origine (sampleLock)
            SampleData::Ptr played;            // avec les reglages des parties ; nullptr : le son d'origine (sampleLock)
            SeparatedParts parts;              // separees a la demande (thread message)
            const SampleData* partsOf = nullptr;
            PartsSettings renderedParts;
            juce::File sampleFile;
            juce::String soundName;
            juce::Colour colour { 0xff9b87ff };
            bool colourFromPatch = false;
            juce::MemoryBlock encodedAudio;    // le son en FLAC dans l'etat du projet (le set reste complet)
            int category = catKick;
            juce::String style, filter;
            bool samePack = false, favouritesOnly = false, rootOnC = false;
            juce::File similarRef;
            int recentChoice = 0;
            float detectedPitch = -1.0f;
            std::array<std::atomic<double>, Engine::numVoices> positions;
            // Resynthese : le modele du son (sampleLock) et l'analyse en cours
            struct Analysis
            {
                std::atomic<bool> cancel { false }, done { false };
                SampleData::Ptr sample;
                ResynthModel::Ptr result;
                juce::MemoryBlock encoded;   // le modele pour le projet (compresse dans le meme thread)
            };
            ResynthModel::Ptr model;
            juce::MemoryBlock encodedModel;   // l'analyse enregistree dans le projet (pas de calcul a la reouverture)
            const SampleData* modelOf = nullptr;
            std::shared_ptr<Analysis> analysis;
        };
        Layer& L() { return layers[(size_t) editLayer]; }
        const Layer& L() const { return layers[(size_t) editLayer]; }
        void saveLayer (juce::ValueTree& state, const Layer&) const;
        void loadLayer (const juce::ValueTree& state, int layer);
        void setParam (const char* id, float value);
        bool applyPatchToA (const juce::var& patch);

        /** Ce qu'Annuler remet : les parametres et, pour chaque son, le sample et sa recherche. */
        struct LayerSnapshot
        {
            SampleData::Ptr sample;
            juce::File sampleFile, similarRef;
            juce::String soundName, style, filter;
            juce::Colour colour;
            bool colourFromPatch = false, samePack = false, favouritesOnly = false, rootOnC = false;
            int category = 0, recentChoice = 0;
            float detectedPitch = -1.0f;
            bool operator== (const LayerSnapshot&) const;
        };
        struct Snapshot
        {
            juce::ValueTree params;
            std::array<LayerSnapshot, numLayers> layers;
            bool zeroSnap = true;
            bool operator== (const Snapshot& o) const
            {
                return zeroSnap == o.zeroSnap && layers == o.layers && params.isEquivalentTo (o.params);
            }
        };
        Snapshot captureSnapshot();
        void restoreSnapshot (const Snapshot&);

        std::array<Layer, numLayers> layers;
        UndoHistory<Snapshot> history;
        int editLayer = 0;
        bool layerWasOn = false;
        juce::AudioFormatManager formats;
        mutable juce::SpinLock sampleLock;
        juce::String status;

        std::atomic<double> bpm { 120.0 };
        std::atomic<int> previewRequest { -1 };
        int previewNoteOn = -1, previewLeft = 0;
        bool stateRestored = false;
        int claimTicks = 0;

        juce::ThreadPool analysisPool { 1 };
        std::unique_ptr<juce::SharedResourcePointer<SamplerLibrary>> library;
        SampleDatabase* database = nullptr;
        bool zeroSnap = true;
        int shownSection = filterSection;
        FavouriteList favourites;
        juce::Random random;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
    };

    /** Le son d'un sample en FLAC (24 bits), et retour. */
    juce::MemoryBlock encodeAudio (const SampleData& s);
    SampleData::Ptr decodeAudio (const juce::MemoryBlock& block, juce::AudioFormatManager& formats);
}
