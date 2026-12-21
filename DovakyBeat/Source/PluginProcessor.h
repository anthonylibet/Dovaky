#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Common.h"
#include "SampleData.h"
#include "SampleDatabase.h"
#include "BeatExporter.h"
#include "Tuning.h"
#include "TypeColours.h"
#include "MidiClip.h"
#include "Favourites.h"
#include "SoundBrowser.h"
#include "UndoHistory.h"

namespace dovaky
{
    class DovakyBeatProcessor : public juce::AudioProcessor,
                                public juce::ChangeBroadcaster,
                                private juce::Timer
    {
    public:
        DovakyBeatProcessor();
        ~DovakyBeatProcessor() override;

        //== AudioProcessor =======================================================
        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override {}
        bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        using juce::AudioProcessor::processBlock;

        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }

        const juce::String getName() const override { return "Dovaky Beat"; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return false; }
        bool isMidiEffect() const override { return false; }
        double getTailLengthSeconds() const override { return 2.0; }

        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}

        void getStateInformation (juce::MemoryBlock& destData) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

        //== Motif (thread message <-> thread audio, sans verrou) ====================
        uint8_t getStep (int lane, int step) const { return steps[(size_t) lane][(size_t) step].load(); }
        void setStep (int lane, int step, uint8_t value);
        Pattern getPattern() const;
        void setPattern (const Pattern& p);
        void copyBarToAll (int sourceBar);
        void clearPattern();
        /** Mode loop : la piste joue une boucle decoupee en tranches de 1/16 calees sur le tempo ;
            sa grille sert a muter des tranches (1 = joue, 0 = mute). */
        bool isLoopMode (int lane) const { return lanes[(size_t) lane].isLoop(); }
        void setLoopMode (int lane, bool loop) { setLaneMode (lane, loop ? modeLoop : modeShot); }
        /** Mode de la piste : SHOT, LOOP ou MIDI. Le one-shot est partage par SHOT et MIDI. */
        int getLaneMode (int lane) const { return lanes[(size_t) lane].mode.load(); }
        void setLaneMode (int lane, int mode);
        bool isMidiMode (int lane) const { return getLaneMode (lane) == modeMidi; }
        /** Glisser un fichier .mid sur une piste : elle passe en mode MIDI et joue son sample a la hauteur des notes. */
        bool loadMidi (int lane, const juce::File& file);
        void setMidiClip (int lane, MidiClip::Ptr clip, const juce::File& file = {});
        /** Met ce clip sur la piste et la passe en mode MIDI (son cale sur C). */
        void applyMidiClip (int lane, MidiClip::Ptr clip, const juce::File& file = {});
        /** Fait entendre une note (editeur MIDI) : le son de la piste a cette hauteur, ~0,35 s. */
        void previewNote (int lane, int note) { lanes[(size_t) lane].previewNoteRequest = note; }
        /** Demande au script Ableton le clip MIDI selectionne dans Live ; il arrive sur cette piste. */
        void importAbletonClip (int lane);
        /** Reponse du script a importAbletonClip : {"ok", "message", "clip": {"name", "length", "notes": [[note, debut, duree, velocite]...]}}. */
        bool applyAbletonClipResult (int lane, const juce::var& result);
        MidiClip::Ptr getMidiClip (int lane) const;
        juce::File getMidiFile (int lane) const { return lanes[(size_t) lane].midiFile; }
        /** Hauteur du sample en mode MIDI (note MIDI fractionnaire ; 60 si inconnue) : la note n joue le sample
            transpose de n - racine (+ PITCH), comme un Simpler cale sur C. */
        float getMidiRoot (int lane) const { return lanes[(size_t) lane].midiRoot.load(); }
        bool isMidiRootDetected (int lane) const { return lanes[(size_t) lane].midiRootDetected; }
        /** Longueur de la piste en pas : le motif (SHOT), la boucle si elle est plus longue (LOOP), le clip (MIDI). */
        int getLaneSteps (int lane) const;
        bool getLoopStep (int lane, int step) const { return step >= 0 && step < maxLaneSteps && loopSteps[(size_t) lane][(size_t) step].load() != 0; }
        void setLoopStep (int lane, int step, bool plays);
        /** Tempo d'origine et longueur (temps) de la boucle chargee, 0 si one-shot. */
        double getLoopBpm (int lane) const;
        int getLoopBeats (int lane) const;
        /** Reglages de forme de la piste (debut, duree, fondu, courbe). */
        ShapeSettings getShapeSettings (int lane) const;
        /** Sample charge sur la piste (pour l'editeur de forme). */
        SampleData::Ptr getSample (int lane) const;
        /** Rythme au hasard : pistes 1-3 toujours, pistes libres seulement si elles ont deja des coups. */
        void randomizePattern();

        //== Samples (thread message) =============================================
        bool loadSample (int lane, const juce::File& file);
        juce::File getSampleFile (int lane) const { return lanes[(size_t) lane].file; }
        void stepSample (int lane, int delta);      // precedent / suivant dans la bibliotheque
        void randomSample (int lane);
        void randomKit();                            // nouveaux sons pour les pistes non verrouillees
        /** Kit precedent : chaque Random kit (ou style de toutes les pistes) garde le kit d'avant. */
        // ---- annuler / retablir (pistes, sons, pas, FX, reglages ; pas les liens Ableton ni les favoris)
        bool canUndo() const { return history.canUndo(); }
        bool canRedo() const { return history.canRedo(); }
        void undo();
        void redo();
        /** Note l'etat dans l'historique (minuteur ; busy : souris enfoncee, le geste n'est pas fini). */
        void pollHistory (bool busy);
        void preview (int lane) { lanes[(size_t) lane].previewRequest = true; }

        int getCategory (int lane) const { return lanes[(size_t) lane].category; }
        /** Couleur de la piste : celle de son type de son (reglable dans Settings > Track colours). */
        juce::Colour getLaneColour (int lane) const { return categoryColour (lanes[(size_t) lane].category); }
        /** Change le type de son d'une piste et pioche un son de ce type. */
        void setCategory (int lane, int category);
        juce::String getStyle (int lane) const { return lanes[(size_t) lane].style; }
        void setStyle (int lane, const juce::String& style) { lanes[(size_t) lane].style = style; }
        /** Style de toutes les pistes : chacune le prend (ou sa famille s'il n'a aucun son de ce type). */
        void setStyleForAll (const juce::String& style);
        /** Style commun des pistes pour le selecteur global ; mixed = true si les pistes different. */
        juce::String getStyleForAll (bool& mixed) const;
        juce::String getLaneName (int lane) const { return categoryInfo (lanes[(size_t) lane].category).name; }

        juce::String getFilter (int lane) const { return lanes[(size_t) lane].filter; }
        void setFilter (int lane, const juce::String& f) { lanes[(size_t) lane].filter = f; }
        /** "Meme pack" : fleches et hasard ne choisissent que dans le pack du son en cours. */
        bool isSamePack (int lane) const { return lanes[(size_t) lane].samePack; }
        void setSamePack (int lane, bool b) { lanes[(size_t) lane].samePack = b; sendChangeMessage(); }
        /** "Similaire" : fleches et hasard proposent les sons les plus proches du son en cours a l'activation. */
        bool isSimilar (int lane) const { return lanes[(size_t) lane].similarRef != juce::File(); }
        void setSimilar (int lane, bool on);
        /** Favoris : l'etoile garde le son de cote ; "favoris seulement" fait parcourir les favoris du type de la piste. */
        bool isFavourite (int lane) const { return favouriteList.contains (lanes[(size_t) lane].file); }
        void toggleFavourite (int lane);
        int getFavouritesCount() const { return favouriteList.count(); }
        void clearFavourites();
        bool isFavouritesOnly (int lane) const { return lanes[(size_t) lane].favouritesOnly; }
        void setFavouritesOnly (int lane, bool on) { lanes[(size_t) lane].favouritesOnly = on; sendChangeMessage(); }
        juce::Array<juce::File> getFavourites (int lane) const { return favouriteList.forLane (lanes[(size_t) lane].category, lanes[(size_t) lane].isLoop()); }
        /** Son de reference du mode similaire (vide si le mode est coupe). */
        juce::File getSimilarReference (int lane) const { return lanes[(size_t) lane].similarRef; }
        /** Filtre "recent" : date de telechargement minimale (ms depuis 1970), 0 = tous les sons. */
        juce::int64 getRecentCutoff() const;
        /** Pack du son en cours (vide si le son n'est pas dans la bibliotheque). */
        juce::String getLanePack (int lane) const;
        bool isLocked (int lane) const { return lanes[(size_t) lane].locked; }
        /** Export Ableton : notes MIDI de la duree du shape (Simpler en mode Classic). */
        bool isGateNotes (int lane) const { return lanes[(size_t) lane].gateNotes; }
        void setGateNotes (int lane, bool on) { lanes[(size_t) lane].gateNotes = on; sendChangeMessage(); }
        /** Export Ableton : Simpler transpose pour mettre le son sur C, notes MIDI a la hauteur reelle. */
        bool isRootOnC (int lane) const { return lanes[(size_t) lane].rootOnC; }
        void setRootOnC (int lane, bool on) { lanes[(size_t) lane].rootOnC = on; sendChangeMessage(); }
        /** Export Ableton : un Dovaky Sampler a la place du Simpler (pistes one-shot et MIDI). */
        bool isUseSampler (int lane) const { return lanes[(size_t) lane].useSampler; }
        void setUseSampler (int lane, bool on) { lanes[(size_t) lane].useSampler = on; sendChangeMessage(); }
        void setLocked (int lane, bool l) { lanes[(size_t) lane].locked = l; }
        int getLibraryPosition (int lane, int& total) const;

        SampleDatabase& getDatabase() { return *database; }

        /** Vue de l'interface (reglage de l'ordinateur, pour tous les projets) : compacte (par defaut) ou classique. */
        bool isCompactView() { return getDatabase().getSettings().getValue ("view", "compact") != "classic"; }
        void setCompactView (bool compact) { getDatabase().getSettings().setValue ("view", compact ? "compact" : "classic"); }

        //== Section FX (riser, downlifter, impact), calee sur la grille ===============
        juce::File getFxFile (int slot) const { return fx[(size_t) slot].file; }
        SampleData::Ptr getFxSample (int slot) const;
        bool loadFx (int slot, const juce::File& file);
        /** Sons proposes pour l'emplacement : son type, son style et son filtre de duree (allTypes : tous les FX). */
        juce::Array<juce::File> fxCandidates (int slot, bool allTypes = false) const;
        juce::String getFxStyle (int slot) const { return fx[(size_t) slot].style; }
        void setFxStyle (int slot, const juce::String& style) { fx[(size_t) slot].style = style; sendChangeMessage(); }
        /** Ecoute en cours (bouton play devenu stop) ; stopFx la coupe. */
        bool isFxPreviewing (int slot) const { return fx[(size_t) slot].previewing.load(); }
        void stopFx (int slot) { fx[(size_t) slot].stopRequest = true; }
        void stepFx (int slot, int delta);
        void randomFx (int slot);
        void previewFx (int slot) { fx[(size_t) slot].previewRequest = true; }
        bool isFxEnabled (int slot) const { return fx[(size_t) slot].enabled.load(); }
        void setFxEnabled (int slot, bool on) { fx[(size_t) slot].enabled = on; sendChangeMessage(); }
        float getFxVolumeDb (int slot) const { return fx[(size_t) slot].volumeDb.load(); }
        void setFxVolumeDb (int slot, float db) { fx[(size_t) slot].volumeDb = db; }
        /** Pas de la grille (dans le cycle du FX) ou le riser arrive / ou le downlifter et l'impact commencent. */
        int getFxPosition (int slot) const { return fx[(size_t) slot].position.load(); }
        void setFxPosition (int slot, int step) { fx[(size_t) slot].position = juce::jlimit (0, maxFxPositionSteps - 1, step); sendChangeMessage(); }
        int getFxLengthChoice (int slot) const { return fx[(size_t) slot].lengthChoice; }
        void setFxLengthChoice (int slot, int choice) { fx[(size_t) slot].lengthChoice = juce::jlimit (0, numFxLengthChoices - 1, choice); }
        /** Calage du FX de l'emplacement au tempo et a la longueur de motif actuels. */
        FxTiming getFxTiming (int slot) const;
        /** Position de lecture de l'hote (beats), pour dessiner la tete de lecture. */
        double getPlayPosition() const { return playPpq.load(); }

        //== Accordage sur la tonalite du projet ====================================
        struct TuningInfo
        {
            bool available = false;   // piste accordable (kick, 808, tom, voix avec un son)
            bool enabled = false;     // bouton allume
            bool ok = false;          // on a pu calculer un decalage
            float shift = 0.0f;       // demi-tons
            juce::String description; // infobulle
        };
        bool isTuned (int lane) const { return tuneParams[(size_t) lane]->load() > 0.5f; }
        void setTuned (int lane, bool on);
        TuningInfo getTuningInfo (int lane) const { return tuningInfos[(size_t) lane]; }
        float getTuneShift (int lane) const { return tuneShifts[(size_t) lane].load(); }

        /** Normalisation du volume percu : gain (dB) applique au sample de la piste, 0 si desactivee. */
        bool isNormalizing() const { return normalizeParam->load() > 0.5f; }
        float getNormalizeGainDb (int lane) const;
        /** Tonalite utilisee : reglee dans le plugin, ou lue dans Ableton (Auto). */
        MusicalKey getProjectKey (bool& fromAbleton) const;
        MusicalKey getAbletonKey() const;
        /** Lit la tonalite que le script Ableton ecrit dans son fichier temoin. */
        void readAbletonKey (const juce::File& jobsDir);
        /** Recalcule les decalages d'accordage (thread message ; appele par le timer). */
        void refreshTuning();

        //== Transport ============================================================
        double getHostBpm() const { return hostBpm.load(); }
        /** Longueur du motif joue et exporte : 1, 2 ou 4 mesures. */
        int getPatternBars() const { return barsForLengthChoice ((int) std::round (lengthParam->load())); }
        bool isHostPlaying() const { return hostPlaying.load(); }
        int getPlayStep() const { return playStep.load(); }
        /** Pas en cours sur la longueur propre de la piste (loop ou clip MIDI plus longs que le motif), -1 a l'arret. */
        int getLanePlayStep (int lane) const;

        //== Export vers Ableton ==================================================
        /** buildupBars > 0 : build-up de 4 / 8 / 16 mesures (roulement, filtre, reverb, pitch) au lieu du beat. */
        ExportResult exportToAbleton (int buildupBars = 0, bool updateLinked = false);
        /** Glisser une piste vers Ableton : exporte cette piste seule et renvoie le fichier a glisser (.mid, ou la
            boucle d'origine). Le script Ableton trouve le clip depose et regle sa piste comme "Send to Ableton". */
        juce::File prepareLaneDrag (int lane);
        /** Tout ce que l'export enverrait (pistes, tempo, swing...), sans rien ecrire. */
        ExportRequest makeExportRequest();

        /** Pistes Ableton liees : creees par un export precedent, mises a jour au lieu d'etre recreees. */
        bool hasLinks() const;
        juce::StringArray getLinkedTrackNames() const;
        void unlinkAll();
        /** Lit la reponse du script ("tracks" : piste du plugin -> nom de la piste Ableton). */
        void applyLinksFromResult (const juce::var& result);
        juce::String getExportStatus() const { return exportStatus; }
        bool isWaitingForAbleton() const { return pendingJob != juce::File(); }
        const ExportResult& getLastExport() const { return lastExport; }
        juce::String getExportTarget();
        void setExportTarget (const juce::String& target);

        juce::AudioProcessorValueTreeState apvts;

        void setStatus (const juce::String& s);   // message sous les boutons ("" = aucun)
        static juce::String paramId (int lane, const char* suffix) { return "l" + juce::String (lane + 1) + "_" + suffix; }

    private:
        static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
        void timerCallback() override;
        /** Style a garder quand la piste change de type ou de mode (lui, sa famille, ou "" si aucun son). */
        juce::String styleToKeep (const juce::String& style, int category, bool loops) const;

        struct FxSlot
        {
            mutable juce::SpinLock lock;          // protege "current"
            SampleData::Ptr current;
            LaneEngine engine;                    // thread audio
            std::atomic<bool> enabled { false }, previewRequest { false }, stopRequest { false }, previewing { false };
            std::atomic<float> volumeDb { 0.0f };
            std::atomic<int> position { 0 };
            long long lastCycle = std::numeric_limits<long long>::min();   // thread audio : dernier cycle declenche
            juce::File file;                      // thread message
            juce::String style;                   // filtre de style ("" = tous)
            int lengthChoice = 0;
        };
        std::array<FxSlot, numFxSlots> fx;
        std::atomic<double> playPpq { 0.0 };
        double lastBlockEndPpq = -1.0;            // thread audio : detecte un saut de la tete de lecture
        std::array<bool, numFxSlots> fxWasActive {};   // thread audio

        void processFx (juce::AudioBuffer<float>& buffer, bool playing, double ppq, double bpm, bool muteAll);
        LaneExport makeLaneExport (int lane);
        void updateMidiRoot (int lane);
        double lastLaneBlockEndPpq = -1.0;        // thread audio : saut de la tete de lecture (notes MIDI)

        std::unique_ptr<juce::XmlElement> createStateXml (bool withLinksAndFavourites);
        void applyStateXml (const juce::XmlElement&, bool undoing);
        juce::String captureSnapshot();
        UndoHistory<juce::String> history;
        juce::String allStyle;                               // dernier style choisi pour toutes les pistes
        std::array<juce::String, numLanes> allStyleApplied;  // ce que chaque piste en a garde
        /** Sons proposes pour une piste (categorie, style, filtre, et pack si "meme pack"). */
        juce::Array<juce::File> candidatesFor (int lane, bool& restrictedToPack) const;
        SoundQuery queryFor (int lane) const;

        struct Lane
        {
            mutable juce::SpinLock lock;    // protege uniquement "current"
            SampleData::Ptr current;
            LaneEngine engine;              // thread audio uniquement
            std::atomic<bool> previewRequest { false };
            std::atomic<int> previewNoteRequest { -1 };
            int previewNoteOn = -1, previewNoteSamplesLeft = 0;   // thread audio
            const MidiClip* lastClip = nullptr;                    // thread audio : clip change = notes relachees
            std::atomic<int> mode { modeShot };
            bool isLoop() const { return mode.load() == modeLoop; }
            MidiClip::Ptr midiClip;         // protege par "lock" (mode MIDI)
            std::atomic<float> midiRoot { (float) simplerRootNote };
            bool midiRootDetected = false;
            juce::File midiFile;

            // thread message uniquement
            juce::File file;
            juce::String filter, style;
            int category = catKick;
            bool locked = false;
            bool samePack = false;
            bool favouritesOnly = false;
            bool gateNotes = false, rootOnC = false;   // reglages d'export (par defaut selon le type)
            bool useSampler = true;                    // export : Dovaky Sampler (par defaut) ou Simpler
            juce::File similarRef;                 // mode similaire : son de reference (vide = coupe)
            std::array<juce::File, 2> modeFiles;   // dernier son one-shot / boucle (retrouve en changeant de mode)
        };

        std::array<std::array<std::atomic<uint8_t>, numSteps>, numLanes> steps;
        std::array<std::array<std::atomic<uint8_t>, maxLaneSteps>, numLanes> loopSteps;
        std::array<Lane, numLanes> lanes;
        juce::ReferenceCountedArray<SampleData> pool;   // garde les samples en vie, nettoye par le timer

        juce::SharedResourcePointer<SampleDatabase> database;
        juce::AudioFormatManager formats;
        juce::Random random;

        std::array<std::atomic<float>*, numLanes> volumeParams {}, pitchParams {}, muteParams {}, soloParams {}, lenParams {}, fadeParams {},
                                                   lenMsParams {}, startParams {}, curveParams {}, attackParams {};
        std::atomic<float>* swingParam = nullptr;
        std::atomic<float>* lengthParam = nullptr;
        std::atomic<float>* keyParam = nullptr;
        std::atomic<float>* normalizeParam = nullptr;
        std::atomic<float>* recentParam = nullptr;
        std::array<std::atomic<float>*, numLanes> tuneParams {};
        std::array<std::atomic<float>, numLanes> tuneShifts {};    // lu par le thread audio
        std::array<TuningInfo, numLanes> tuningInfos;              // thread message
        std::atomic<int> abletonKeyCode { -1 };                    // note + 12 si mineur, -1 = inconnue
        int timerTicks = 0;

        double currentSampleRate = 44100.0;
        std::atomic<double> hostBpm { 120.0 };
        std::atomic<bool> hostPlaying { false };
        std::atomic<int> playStep { -1 };
        long long lastTriggeredStep = std::numeric_limits<long long>::min();
        bool wasPlaying = false;

        juce::String exportStatus;
        ExportResult lastExport;
        juce::File pendingJob;
        FavouriteList favouriteList;   // favoris de cette instance (enregistres avec le projet)
        struct PendingDrop { juce::File job; int lane; juce::Time deadline; bool grab = false; };
        std::vector<PendingDrop> pendingDrops;
        void checkPendingDrops();
        bool autoKitDone = false;
        bool jobPickedUp = false;
        bool pendingIsBuildup = false;
        struct LaneLink { juce::String track, sample; };
        std::array<LaneLink, numLanes> links;
        juce::Time pendingDeadline;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DovakyBeatProcessor)
    };
}
