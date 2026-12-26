#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "SamplerEngine.h"
#include "SamplerParts.h"
#include "SamplerLink.h"
#include "../SoundBrowser.h"
#include "../UndoHistory.h"

namespace dovaky::sampler
{
    /** Fichier depose par le script Ableton juste avant de charger un Dovaky Sampler sur une piste :
        le nouveau plugin (sans etat) le prend et y lit son son et ses reglages. */
    juce::File claimFile();
    juce::File updateFile();
    /** Dossier des demandes Dovaky Beat <-> Ableton (le meme que Dovaky Beat). */
    juce::File jobsFolder();
    constexpr double claimMaxAgeSeconds = 60.0;

    /** Identifiants des parametres (aussi les cles de "params" dans un reglage envoye par Dovaky Beat). */
    namespace ids
    {
        inline constexpr const char* start = "start";
        // Anciens parametres de l'enveloppe (remplaces par les enveloppes libres) : encore lus dans les reglages
        // envoyes par Dovaky Beat et dans les anciens projets, convertis en points.
        inline constexpr const char* attack = "attack";
        inline constexpr const char* attackCurve = "acurve";
        inline constexpr const char* decay = "decay";
        inline constexpr const char* decayCurve = "dcurve";
        inline constexpr const char* sustain = "sustain";
        inline constexpr const char* pitchEnv = "penv";
        inline constexpr const char* pitchTime = "ptime";
        inline constexpr const char* pitchCurve = "pcurve";
        inline constexpr const char* length = "len";
        inline constexpr const char* lengthMs = "lenms";
        inline constexpr const char* release = "release";
        inline constexpr const char* releaseCurve = "rcurve";
        inline constexpr const char* glide = "glide";
        // Mix (part de l'enveloppe) et Time (temps des points multiplies) des enveloppes Amp et Pitch
        inline constexpr const char* ampMix = "amix";          // % 0..100
        inline constexpr const char* ampTime = "atime";        // x0.25 .. x4
        inline constexpr const char* pitchMix = "pmix";        // % -100..100 (negatif : inversee)
        inline constexpr const char* pitchTimeScale = "ptscale";   // x0.25 .. x4 ("ptime" : l'ancien parametre)
        // Decalage du son (ms) : positif plus tard, negatif plus tot (le plugin annonce alors une latence a l'hote)
        inline constexpr const char* offset = "offset";
        // Rotation de phase du son (degres, -180..180) : la forme d'onde change, le spectre d'amplitude reste
        inline constexpr const char* phase = "phase";
        // Offset et Phase coupes (le reglage d'Align garde, pour comparer)
        inline constexpr const char* alignBypass = "abypass";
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
        inline constexpr const char* hpfSlope = "hpslope";     // 0..3 : 12, 24, 36, 48 dB / octave
        inline constexpr const char* lpfSlope = "lpslope";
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
        // Couper un son, ou n'entendre que lui (les notes continuent de jouer en silence)
        inline constexpr const char* mute = "mute";
        inline constexpr const char* solo = "solo";
        // Layer : un deuxieme son complet (parametres "b_..."), joue par les memes notes
        inline constexpr const char* layer = "layer";
        // Lien avec un autre Dovaky Sampler : corrige le son A (pas de "b_")
        inline constexpr const char* linkOn = "lkon";          // tout le lien, ou rien (avant / apres)
        inline constexpr const char* linkPhase = "lkphase";    // la phase de chaque note
        inline constexpr const char* linkCut = "lkcut";        // le relais
        inline constexpr const char* linkAt = "lkat";          // ms apres la note de l'autre
        inline constexpr const char* linkFade = "lkfade";      // ms
        inline constexpr const char* linkLow = "lklow";        // seulement les graves
        inline constexpr const char* linkTail = "lktail";      // couper la queue de l'autre apres le relais
        inline constexpr const char* linkPitch = "lkpitch";    // suivre la descente de l'autre
        inline constexpr const char* linkAmount = "lkamount";  // %
    }

    /** Nombre de sons : A (toujours) et B (le layer). */
    constexpr int numLayers = 2;
    /** Identifiant d'un parametre pour un son : A garde les identifiants d'origine, B les prefixe de "b_". */
    juce::String paramId (const char* id, int layer);

    /** Couleur de tous les Dovaky Sampler (Settings du sampler) : une preference de l'utilisateur, pas du projet. Elle a
        son propre fichier : Dovaky Beat, qui garde settings.xml en memoire, l'effacerait en l'enregistrant. */
    juce::Colour samplerColour();
    juce::Colour defaultSamplerColour();
    juce::File samplerPreferencesFile (SampleDatabase&);
    void loadSamplerColour (const juce::File& preferences);
    void saveSamplerColour (const juce::File& preferences, juce::Colour);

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
        juce::Time cacheStamp, preferencesStamp;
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
        /** Ce son s'entend : pas de Mute, et l'autre n'est pas en Solo seul (le Solo de B ne compte que si Layer B est allume). */
        bool isLayerHeard (int layer) const;
        /** (B relie a un autre sampler : il joue la-bas, rien ici.) */
        bool isLayerOn() const { return ! isLinked() && apvts.getRawParameterValue (ids::layer)->load() > 0.5f; }
        bool hasLayerSound (int layer) const;

        // ---- son
        bool loadSampleFile (const juce::File& file);
        SampleData::Ptr getSample() const;
        /** Le son joue : avec le volume et l'egaliseur des parties tonale / bruit s'ils sont regles. */
        SampleData::Ptr getPlayedSample() const;
        juce::String getSoundName() const { return L().soundName; }
        juce::File getSampleFile() const { return L().sampleFile; }
        juce::Colour getColour() const { return samplerColour(); }
        /** Change la couleur de tous les Dovaky Sampler ouverts, et des prochains. */
        void setPreferredColour (juce::Colour);
        /** Les courbes suivent la hauteur (Transpose, Fine, note jouee) au lieu de rester calees sur le temps ; garde
            dans le projet (cela change le son). */
        bool isFollowingPitch() const { return followPitch.load(); }
        void setFollowingPitch (bool on);
        SamplerLibrary* getLibrary() { return library != nullptr ? &(library->get()) : nullptr; }
        juce::String getStatus() const { return status; }

        // ---- enveloppes libres du son edite (volume 0..1, hauteur en demi-tons)
        enum class Env { amp, pitch };
        Envelope getEnvelope (Env which) const { return envelopeFor (editLayer, which); }
        Envelope envelopeFor (int layer, Env which) const;
        /** Remplace l'enveloppe (remise en ordre, valeurs limitees). */
        void setEnvelope (Env which, const Envelope& e);
        static constexpr float maxPitchEnv = 48.0f;

        /** Reglage envoye par Dovaky Beat (pour le son A) : {"name", "sample", "params": {id: valeur}}.
            Les valeurs sont celles des parametres (ms, %, index pour Length / Mode / Voices) ; "attack" (et les anciens
            acurve, decay, dcurve, sustain, penv, ptime, pcurve) deviennent les points des enveloppes. */
        bool applyPatch (const juce::var& patch);
        /** Prend le reglage depose par le script (s'il est recent et que ce plugin vient d'etre cree). */
        bool tryClaimPatch (const juce::File& claim = claimFile());
        /** Update d'une piste liee : ce sampler garde tout ce qu'on y a regle et ne prend que ce qui a change dans
            Dovaky Beat (le son A, l'ecart de hauteur, l'ecart de volume). false : pas de demande, ou pour un autre. */
        bool tryTakeUpdate (const juce::File& update = updateFile());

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
        enum Section { filterSection = 0, noiseSection, partsSection, keysSection, numSections };
        int getShownSection() const { return shownSection; }
        /** L'editeur montre la courbe en grand (Amp et Pitch) ; garde avec le projet. */
        bool isLargeCurve() const { return largeCurve; }
        void setLargeCurve (bool on) { largeCurve = on; }
        void setShownSection (int s) { shownSection = juce::jlimit (0, numSections - 1, s); }

        // ---- annuler / retablir (reglages, sons, recherche ; pas les favoris ni l'affichage)
        bool canUndo() const { return history.canUndo(); }
        std::uint64_t undoTurn() const { return history.undoTurn(); }
        std::uint64_t redoTurn() const { return history.redoTurn(); }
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
        /** Parties tonale / bruit : separe le son (une fois) et le rejoue avec leurs reglages, si besoin,
            puis la rotation de phase (Phase). Appele par le minuteur ; true si le son joue a change. */
        bool updateParts();
        /** Les parties separees du son edite (nullptr tant qu'elles ne sont pas demandees). */
        SeparatedParts getParts() const;
        double getBpm() const { return bpm.load(); }

        // ---- lien : B est un autre Dovaky Sampler de la session (il joue sur sa piste ; seul le son A d'ici est corrige)
        juce::String getUid() const { return uid; }
        bool isLinked() const { return linked.load(); }
        /** Relie B a ce sampler (nullptr : B redevient un son d'ici). */
        void linkTo (SamplerProcessor* other);
        void unlink() { linkTo (nullptr); }
        /** L'autre sampler ; nullptr s'il n'est plus la (son dernier son sert toujours). */
        SamplerProcessor* linkedSampler() const;
        juce::String getLinkName() const { return linkName; }
        juce::String getLinkId() const { return linkId; }
        /** Son nom dans le menu des autres : le son, et la piste si l'hote la donne. */
        juce::String nameInSet() const;
        void updateTrackProperties (const TrackProperties& p) override { trackName = p.name; }
        /** Suit l'autre sampler et prepare ce que lit le fil audio (minuteur ; now : sans attendre que les reglages se posent). */
        void updateLink (bool now = false);
        LinkSound::Ptr getLinkSound() const;
        /** Le son A sur la note montree, avec et sans le lien (calcules si quelqu'un regarde). */
        LinkSound::Ptr getOwnSound (bool withLink) const { return withLink ? ownLinked : ownPlain; }
        void watchLink (bool on) { linkWatchers += on ? 1 : -1; }
        /** Le son A sur cette note (mono, depuis pre echantillons avant la note). */
        LinkSound::Ptr renderOwn (int note, double rate, bool withLink) const;
        /** Tout ce que ce sampler fait entendre sur sa derniere note. */
        LinkSound::Ptr renderHeard (double rate) const;
        /** La note montree : la derniere jouee, sinon la racine. */
        int shownNote() const;
        /** Rotation du lien pour cette note (degres). */
        float linkDegrees (int note) const;
        /** ... pour la note montree (garde par updateLink). */
        float shownNoteDegrees() const { return noteDegrees; }
        /** Graves gagnes ou perdus avec l'autre (dB), avec ou sans le lien. */
        float lowsWithLink (bool withLink) const { return withLink ? lowsAfter : lowsBefore; }
        /** Le son edite tel qu'on le dessine : tourne par le lien (note racine). */
        SampleData::Ptr getShownSample() const;
        /** Accorde la fin de l'autre son sur la note montree (il change, lui) ; false : hauteur inconnue. */
        bool tuneLinked();
        bool linkParam (const char* id) const { return apvts.getRawParameterValue (id)->load() > 0.5f; }
        float linkValue (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
        /** Le relais tel qu'on l'entend (linkOn compris). */
        bool isRelayOn() const { return isLinked() && linkParam (ids::linkOn) && linkParam (ids::linkCut); }
        bool isLinkTabShown() const { return linkTab; }
        void setLinkTabShown (bool on) { linkTab = on; }
        /** Le sampler qui demande de couper la queue de ce son. */
        void addFollower (LinkPort::Ptr port);
        void removeFollower (LinkPort* port);
        /** counts : devient la note montree (shownNote) ; non pour le bouton d'ecoute, qui joue la racine. */
        void previewNote (int note, bool counts = true) { previewCounts = counts; previewRequest = note; }

        // ---- formes d'onde sous les enveloppes : le son edite seul, ou avec l'autre son, ou avec le sidechain
        enum class WaveSource { own, otherLayer, sidechain };
        WaveSource getWaveSource() const { return waveSource; }
        void setWaveSource (WaveSource w) { waveSource = w; }
        /** Le sample joue par ce son (A ou B), nullptr s'il n'en a pas. */
        SampleData::Ptr getLayerPlayedSample (int layer) const;
        /** Le son d'un layer avant la rotation de phase (avec les reglages des parties). */
        SampleData::Ptr getLayerUnrotatedSample (int layer) const;
        /** L'entree sidechain est branchee (l'hote l'a activee). */
        bool isSidechainConnected() const { return sidechainConnected.load(); }
        /** Le sidechain autour de la derniere note (mono, a rate) : preRoll echantillons avant la note, puis la suite.
            note : son numero (change a chaque note). false : pas encore de note, ou une note arrivee pendant la lecture. */
        struct SidechainTake
        {
            std::vector<float> samples;
            int preRoll = 0;
            double rate = 0.0;
            int note = -1;            // numero de l'enregistrement
            int midi = -1;            // la note MIDI jouee (-1 : inconnue)
            bool played = true;   // false : pas de note, repris au meme endroit de la mesure (voir processBlock)
        };
        bool readSidechainTake (SidechainTake& take) const;
        /** Pareil pour l'affichage, en entier : take garde ce qu'il a deja de la meme note, seule la suite est lue.
            false aussi si rien n'a ete enregistre depuis prepareToPlay. */
        bool followSidechain (SidechainTake& take) const;
        /** La note MIDI du dernier enregistrement (-1 : aucun). */
        int getSidechainMidi() const { return sidechainMidi.load (std::memory_order_relaxed); }
        /** Numero du dernier enregistrement du sidechain (une note ou une reprise ; -1 : aucun). */
        int sidechainNoteCount() const { return sidechainNotes.load (std::memory_order_acquire); }
        static constexpr int sidechainPreRollSamples = 1 << 14;   // jusqu'a 50 ms avant la note, meme a 192 kHz
        static constexpr int sidechainRawSamples = 1 << 20;    // 21 s a 48 kHz : ce qu'on peut afficher
        static constexpr int sidechainTakeSamples = 1 << 18;   // pour Align : plus d'une seconde, meme a 192 kHz

        // ---- decalage des sons (Offset) : un son en avance fait annoncer une latence a l'hote, qui la compense
        static constexpr float maxOffsetMs = 50.0f;
        /** Recalcule la latence annoncee (le plus grand Offset negatif des sons joues) ; thread message. */
        void updateLatency();
        float offsetMs (int layer) const;
        /** Rotation de phase du son (degres). */
        float phaseDegrees (int layer) const;
        /** Offset et Phase coupes pour ce son (bypass) : on entend le son sans eux. */
        bool isAlignBypassed (int layer) const;
        /** Ce qu'on entend : 0 si coupes. */
        float heardOffsetMs (int layer) const { return isAlignBypassed (layer) ? 0.0f : offsetMs (layer); }
        float heardPhaseDegrees (int layer) const { return isAlignBypassed (layer) ? 0.0f : phaseDegrees (layer); }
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

        // Notes en attente de chaque son (Offset et latence) ; temps en echantillons depuis le debut
        struct DelayedEvent
        {
            juce::int64 time = 0;
            int kind = 0;   // 0 note on, 1 note off, 2 tout arreter
            int note = 0;
            float velocity = 0.0f;
        };
        static constexpr int maxPendingEvents = 512;

        /** Un son : sample, recherche dans la bibliotheque, moteur. */
        struct Layer
        {
            Engine engine;
            SampleData::Ptr sample;            // le son d'origine (sampleLock)
            SampleData::Ptr played;            // avec les reglages des parties ; nullptr : le son d'origine (sampleLock)
            SeparatedParts parts;              // separees a la demande (thread message)
            const SampleData* partsOf = nullptr;
            PartsSettings renderedParts;
            SampleData::Ptr mixed;             // le son avec les reglages des parties (thread message)
            SampleData::Ptr hilbertBase, hilbert;   // H(hilbertBase), pour la rotation de phase (thread message)
            float renderedPhase = 0.0f;
            SampleData::Ptr unrotated;         // le son avant la rotation ; nullptr : le son d'origine (sampleLock)
            juce::File sampleFile;
            juce::String soundName;
            juce::MemoryBlock encodedAudio;    // le son en FLAC dans l'etat du projet (le set reste complet)
            int category = catKick;
            juce::String style, filter;
            bool samePack = false, favouritesOnly = false, rootOnC = false;
            juce::File similarRef;
            int recentChoice = 0;
            float detectedPitch = -1.0f;
            Envelope amp = Envelope::flat (1.0f), pitch = Envelope::flat (0.0f);   // envelopeLock
            std::array<std::atomic<double>, Engine::numVoices> positions;
            std::array<DelayedEvent, maxPendingEvents> pending {};   // fil audio
            int pendingCount = 0;
        };
        Layer& L() { return layers[(size_t) editLayer]; }
        const Layer& L() const { return layers[(size_t) editLayer]; }
        void saveLayer (juce::ValueTree& state, const Layer&) const;
        /** params : les parametres du projet (pour convertir les anciennes enveloppes). */
        void loadLayer (const juce::ValueTree& state, int layer, const juce::ValueTree& params);
        void setParam (const char* id, float value);
        bool applyPatchToA (const juce::var& patch);

        /** Ce qu'Annuler remet : les parametres et, pour chaque son, le sample et sa recherche. */
        struct LayerSnapshot
        {
            SampleData::Ptr sample;
            juce::File sampleFile, similarRef;
            juce::String soundName, style, filter;
            bool samePack = false, favouritesOnly = false, rootOnC = false;
            int category = 0, recentChoice = 0;
            float detectedPitch = -1.0f;
            Envelope amp, pitch;
            bool operator== (const LayerSnapshot&) const;
        };
        struct Snapshot
        {
            juce::ValueTree params;
            std::array<LayerSnapshot, numLayers> layers;
            bool zeroSnap = true, followPitch = false;
            juce::String linkId, linkName;
            bool operator== (const Snapshot& o) const
            {
                return linkId == o.linkId && zeroSnap == o.zeroSnap && followPitch == o.followPitch && layers == o.layers && params.isEquivalentTo (o.params);
            }
        };
        Snapshot captureSnapshot();
        void restoreSnapshot (const Snapshot&);

        std::array<Layer, numLayers> layers;
        UndoHistory<Snapshot> history;
        int editLayer = 0;
        bool layerWasOn = false;
        juce::AudioFormatManager formats;
        mutable juce::SpinLock sampleLock, envelopeLock;
        juce::String status;

        std::atomic<double> bpm { 120.0 };

        // Sidechain : enregistre, echantillon par echantillon, a partir de chaque note (affichage et Align)
        void captureSidechain (const juce::AudioBuffer<float>& input, int from, int count);
        WaveSource waveSource = WaveSource::own;
        std::array<float, numLayers> layerGain { -1.0f, -1.0f };   // Mute / Solo, avec un court fondu (< 0 : au debut)
        juce::AudioBuffer<float> layerMix;                         // un son seul, le temps de le baisser
        std::atomic<bool> sidechainConnected { false };
        std::atomic<bool> sidechainRecording { false };   // une note (ou une mesure) est arrivee depuis prepareToPlay
        std::atomic<bool> sidechainPlayed { true };       // l'enregistrement en cours part d'une note jouee
        double sidechainAnchor = 0.0;                     // fil audio : ou tombait la derniere note, en temps de l'hote
        bool soundIdle = true;                            // fil audio : aucun son en cours a la fin du bloc precedent
        bool readSidechain (SidechainTake& take, int from, int limit) const;
        std::atomic<double> sidechainRate { 44100.0 };
        juce::AudioBuffer<float> sidechainCopy;     // l'entree du bloc (le buffer est ensuite efface pour la sortie)
        std::unique_ptr<std::atomic<float>[]> sidechainRaw { new std::atomic<float>[(size_t) sidechainRawSamples] };
        std::atomic<int> sidechainRawWritten { 0 };
        std::atomic<int> sidechainNotes { -1 }, sidechainPre { 0 }, sidechainMidi { -1 };
        std::unique_ptr<float[]> preRollRing { new float[(size_t) sidechainPreRollSamples] () };   // fil audio
        int preRollPos = 0;
        void pushPreRoll (const float* data, int count);

        // Lien
        juce::String uid, linkId, linkName, trackName;
        std::atomic<bool> linked { false };
        LinkPort::Ptr port { new LinkPort() };      // ce que les autres lisent
        mutable juce::SpinLock linkLock;            // linkSound, linkTone, otherPort, followers
        LinkSound::Ptr linkSound;
        LinkTone linkTone;
        LinkPort::Ptr otherPort;
        juce::ReferenceCountedArray<LinkPort> followers;   // les samplers relies a celui-ci qui coupent sa queue
        LinkSound::Ptr retiredSound;                // gardes un tour de plus : jamais liberes par le fil audio
        LinkTone retiredTone;
        juce::String linkKey, linkPendingKey, ownKey, ownPendingKey;   // (fil message) ce qui est calcule, ce qui se pose
        SampleData::Ptr ownNotesOf, hilbertBase;    // gardes : une autre adresse = un autre son
        SampleData::Ptr shownSample, shownBase;
        float shownDegrees = 0.0f, noteDegrees = 0.0f;
        LinkSound::Ptr ownLinked, ownPlain;
        float lowsBefore = 0.0f, lowsAfter = 0.0f;
        int linkWatchers = 0;
        bool linkTab = false;
        std::atomic<int> lastNote { -1 }, maxBlock { 512 };
        std::atomic<bool> previewCounts { true };
        void setLinkId (const juce::String& id, const juce::String& name);
        /** Tout ce qui change le son (reglages, courbes, samples). */
        juce::String soundKey (double rate, bool withLinkSettings) const;
        double linkRate() const { return getSampleRate() > 0.0 ? getSampleRate() : 44100.0; }
        /** Ou la phase compte : autour du relais, sinon le debut (echantillons depuis la note de l'autre). */
        juce::Range<double> linkWindow (double rate) const;
        LinkDuck linkDuckFor (double rate) const;
        // (fil audio)
        LinkDuck duck;
        float duckDepth = 0.0f, duckLow = 0.0f;
        SlopeFilter duckHpf;
        const LinkPort* readingPort = nullptr;
        int nextEvent = 0, eventWait = 0;           // la prochaine note a lire, les blocs passes a l'attendre
        struct SongPart { juce::int64 song = LinkPort::noSong, clock = 0; int length = 0; };
        std::array<SongPart, 16> songParts;
        int songPart = 0;
        void readHits (const LinkPort&, double rate, double wallNow, int numSamples);
        static constexpr double relayPreMs = 3.0, sameHitMs = 12.0;

        juce::int64 sampleClock = 0;
        std::vector<double> positionsNow;   // (fil audio)
        std::atomic<int> latency { 0 };   // echantillons (la meme que setLatencySamples)
        std::atomic<int> previewRequest { -1 };
        int previewNoteOn = -1, previewLeft = 0;
        bool stateRestored = false;
        int claimTicks = 0, updateTicks = 0;
        bool isUpdateForMe (const juce::var& request) const;
        bool applyUpdate (const juce::var& request);

        std::unique_ptr<juce::SharedResourcePointer<SamplerLibrary>> library;
        SampleDatabase* database = nullptr;
        bool zeroSnap = true;
        std::atomic<bool> followPitch { false };
        int shownSection = filterSection;
        bool largeCurve = false;
        FavouriteList favourites;
        juce::Random random;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerProcessor)
    };

    /** Le son d'un sample en FLAC (24 bits), et retour. */
    juce::MemoryBlock encodeAudio (const SampleData& s);
    SampleData::Ptr decodeAudio (const juce::MemoryBlock& block, juce::AudioFormatManager& formats);
}
