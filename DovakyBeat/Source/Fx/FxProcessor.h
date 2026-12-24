#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "FxTiming.h"
#include "../SampleData.h"
#include "../SampleDatabase.h"
#include "../UndoHistory.h"

namespace dovaky::fxp
{
    /** Dovaky FX : six pistes de FX (riser, downlifter, impact, sub, transition...) pris dans la bibliotheque de
        Dovaky Beat, cales sur le tempo et joues avec le morceau. */
    class FxProcessor : public juce::AudioProcessor,
                        public juce::ChangeBroadcaster,
                        private juce::Timer
    {
    public:
        FxProcessor();
        ~FxProcessor() override;

        //== AudioProcessor =======================================================
        void prepareToPlay (double sampleRate, int samplesPerBlock) override;
        void releaseResources() override {}
        bool isBusesLayoutSupported (const BusesLayout&) const override;
        void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
        juce::AudioProcessorEditor* createEditor() override;
        bool hasEditor() const override { return true; }
        const juce::String getName() const override { return "Dovaky FX"; }
        bool acceptsMidi() const override { return true; }
        bool producesMidi() const override { return false; }
        double getTailLengthSeconds() const override { return 0.0; }
        int getNumPrograms() override { return 1; }
        int getCurrentProgram() override { return 0; }
        void setCurrentProgram (int) override {}
        const juce::String getProgramName (int) override { return {}; }
        void changeProgramName (int, const juce::String&) override {}
        void getStateInformation (juce::MemoryBlock&) override;
        void setStateInformation (const void* data, int sizeInBytes) override;

        //== Pistes (thread message) ==============================================
        int getType (int track) const { return tracks[(size_t) track].type.load(); }
        /** Change le type. Le son en place est garde (et ne bouge pas) s'il est aussi de ce type, sinon un autre est tire. */
        void setType (int track, int type);

        juce::File getFile (int track) const { return tracks[(size_t) track].file; }
        SampleData::Ptr getSample (int track) const;
        bool loadSound (int track, const juce::File&);

        juce::String getStyle (int track) const { return tracks[(size_t) track].style; }
        void setStyle (int track, const juce::String& style) { tracks[(size_t) track].style = style; sendChangeMessage(); }
        void setStyleForAll (const juce::String& style);
        /** Le style de toutes les pistes ; mixed : elles n'ont pas toutes le meme. */
        juce::String getStyleForAll (bool& mixed) const;

        /** Duree mini et maxi des sons proposes, en secondes entendues (0 = sans limite). */
        double getMinSeconds (int track) const { return tracks[(size_t) track].minSeconds; }
        double getMaxSeconds (int track) const { return tracks[(size_t) track].maxSeconds; }
        void setSecondsRange (int track, double minimum, double maximum);
        void setSecondsRangeForAll (double minimum, double maximum);
        void getSecondsRangeForAll (double& minimum, double& maximum, bool& mixed) const;

        juce::Array<juce::File> candidates (int track) const;
        /** Le son en place correspond-il encore au type, au style et a la duree de la piste ? (sans son : oui) */
        bool soundFits (int track) const;
        void stepSound (int track, int delta);
        void randomSound (int track);

        void preview (int track) { tracks[(size_t) track].previewRequest = true; }
        void stopPreview (int track) { tracks[(size_t) track].stopRequest = true; }
        bool isPreviewing (int track) const { return tracks[(size_t) track].previewing.load(); }

        /** Position dans le cycle, en temps : la ou le riser arrive, la ou les autres commencent. */
        double getPosition (int track) const { return tracks[(size_t) track].position.load(); }
        void setPosition (int track, double beats);
        Timing getTiming (int track) const { return timingAt (track, getPosition (track)); }
        Timing timingAt (int track, double position) const;

        bool isEnabled (int track) const { return tracks[(size_t) track].on->load() > 0.5f; }
        /** Longueur calee sur le tempo (voir fitBeats) ; le son est allonge ou raccourci sans changer de hauteur. */
        int getFit (int track) const { return juce::roundToInt (tracks[(size_t) track].fit->load()); }
        /** Le son cale est en cours de calcul (l'ecoute attend qu'il soit pret). */
        bool isStretching (int track) const { return tracks[(size_t) track].pending.load(); }

        //== Glisser vers Ableton =================================================
        /** false : un nouveau fichier, tel qu'on l'entend (position, pitch, longueur, volume) ; true : le sample d'origine.
            Commun a tous les Dovaky FX. */
        bool isDraggingOriginal() const { return getDatabase().getSettings().getBoolValue ("fxDragOriginal", false); }
        void setDraggingOriginal (bool);
        bool isNormalizing() const { return normalizeParam->load() > 0.5f; }
        /** Le fichier a deposer dans Ableton, selon ce reglage (il est fabrique si besoin). */
        juce::File fileToDrag (int track);
        /** Recalcule les sons cales dont le tempo, le pitch ou la longueur a change (appele par le timer). */
        void pollStretch() { for (int i = 0; i < numTracks; ++i) updateStretch (i, false); }
        void setRenderFolder (const juce::File& folder) { renderFolder = folder; }

        int getPitch (int track) const { return juce::roundToInt (tracks[(size_t) track].pitch->load()); }
        double getLoopBeats() const { return barsForLoopChoice (juce::roundToInt (loopParam->load())) * 4.0; }

        /** Grille de la frise (reglage d'ecran, garde avec le projet). */
        int getGridChoice() const { return gridChoice; }
        void setGridChoice (int c) { gridChoice = juce::jlimit (0, numGridChoices - 1, c); }

        //== Annuler / retablir ===================================================
        bool canUndo() const { return history.canUndo(); }
        bool canRedo() const { return history.canRedo(); }
        void undo();
        void redo();
        void pollHistory (bool busy) { history.poll (captureSnapshot(), busy); }

        //== Transport, divers ====================================================
        double getHostBpm() const { return hostBpm.load(); }
        bool isHostPlaying() const { return hostPlaying.load(); }
        double getPlayPosition() const { return playPpq.load(); }
        juce::String getStatus() const { return status; }

        /** Bibliotheque commune a tous les Dovaky (les tests en donnent une autre). */
        SampleDatabase& getDatabase() const;
        void setDatabase (SampleDatabase* testDatabase) { database = testDatabase; }

        static juce::String paramId (int track, const char* suffix) { return "f" + juce::String (track + 1) + "_" + suffix; }
        juce::AudioProcessorValueTreeState apvts;

    private:
        static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
        void timerCallback() override;
        void setStatus (const juce::String&);
        juce::Array<juce::File> filesFor (int track, bool recentOnly) const;

        /** Un son cale sur le tempo : quelle source, quel pitch, combien d'echantillons (0 = la source suffit). */
        struct Stretch
        {
            const SampleData* source = nullptr;
            int semitones = 0, length = 0;
            bool sameAs (const Stretch& o) const
            {
                return source == o.source && semitones == o.semitones && std::abs (length - o.length) <= o.length / 1000;
            }
        };
        Stretch wantedStretch (int track) const;
        /** Lance le calcul du son cale s'il a change ; now : tout de suite, sinon une fois le reglage pose. */
        void updateStretch (int track, bool now);
        /** Un autre son arrive sur la piste (ou plus aucun) : sa version calee est oubliee. */
        void setCurrentSample (int track, SampleData::Ptr);
        juce::AudioBuffer<float> renderAsHeard (int track, double& sampleRate);

        std::unique_ptr<juce::XmlElement> createStateXml (bool withUi);
        void applyStateXml (const juce::XmlElement&, bool undoing);
        juce::String captureSnapshot();
        void restoreSnapshot (const std::optional<juce::String>&, const char* message);

        struct Track
        {
            mutable juce::SpinLock lock;          // protege "current"
            SampleData::Ptr current;
            SampleData::Ptr stretched;            // "current" cale sur le tempo (pitch compris), nullptr si inutile ou pas pret
            int wantedId = 0;                     // le dernier calcul demande : les autres sont ignores
            std::atomic<int> type { fxAnyType };
            std::atomic<double> position { 0.0 };
            std::atomic<float>* on = nullptr;
            std::atomic<float>* volume = nullptr;
            std::atomic<float>* pitch = nullptr;
            std::atomic<float>* fit = nullptr;
            std::atomic<bool> pending { false };  // son cale en cours de calcul
            std::atomic<bool> previewRequest { false }, stopRequest { false }, previewing { false };
            std::atomic<bool> resync { false };   // deplace, repitche... : le son repart au bon endroit

            // thread message
            juce::File file;
            juce::String style;
            double minSeconds = 0.0, maxSeconds = 0.0;
            Stretch wanted, seen;
            std::shared_ptr<std::atomic<bool>> cancel;
            juce::String renderKey;
            juce::File renderFile;

            // thread audio
            LaneEngine engine;
            long long lastCycle = std::numeric_limits<long long>::min();
            bool wasActive = false;
            int lastPitch = 0;
            double lastFit = 0.0;
        };
        std::array<Track, numTracks> tracks;

        std::atomic<float>* normalizeParam = nullptr;
        std::atomic<float>* recentParam = nullptr;
        std::atomic<float>* loopParam = nullptr;

        mutable std::unique_ptr<juce::SharedResourcePointer<SampleDatabase>> library;
        mutable SampleDatabase* database = nullptr;
        juce::AudioFormatManager formats;
        juce::ReferenceCountedArray<SampleData, juce::CriticalSection> pool;   // garde les sons tant que le thread audio s'en sert
        juce::File renderFolder;
        juce::Random random;
        juce::String status;
        int gridChoice = defaultGridChoice;
        UndoHistory<juce::String> history;

        double currentSampleRate = 44100.0;
        double lastBlockEndPpq = -1.0;            // thread audio : saut de la tete de lecture
        double lastLoopBeats = 0.0;               // thread audio
        std::atomic<double> hostBpm { 120.0 }, playPpq { 0.0 };
        std::atomic<bool> hostPlaying { false };
        juce::ThreadPool jobs { 2 };              // en dernier : arrete avant que le reste ne disparaisse

        JUCE_DECLARE_WEAK_REFERENCEABLE (FxProcessor)
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxProcessor)
    };
}
