#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Common.h"
#include "SampleData.h"
#include "SampleDatabase.h"
#include "BeatExporter.h"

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
        void preview (int lane) { lanes[(size_t) lane].previewRequest = true; }

        int getCategory (int lane) const { return lanes[(size_t) lane].category; }
        /** Change le type de son d'une piste et pioche un son de ce type. */
        void setCategory (int lane, int category);
        juce::String getStyle (int lane) const { return lanes[(size_t) lane].style; }
        void setStyle (int lane, const juce::String& style) { lanes[(size_t) lane].style = style; }
        juce::String getLaneName (int lane) const { return categoryInfo (lanes[(size_t) lane].category).name; }

        juce::String getFilter (int lane) const { return lanes[(size_t) lane].filter; }
        void setFilter (int lane, const juce::String& f) { lanes[(size_t) lane].filter = f; }
        /** "Meme pack" : fleches et hasard ne choisissent que dans le pack du son en cours. */
        bool isSamePack (int lane) const { return lanes[(size_t) lane].samePack; }
        void setSamePack (int lane, bool b) { lanes[(size_t) lane].samePack = b; sendChangeMessage(); }
        /** Pack du son en cours (vide si le son n'est pas dans la bibliotheque). */
        juce::String getLanePack (int lane) const;
        bool isLocked (int lane) const { return lanes[(size_t) lane].locked; }
        void setLocked (int lane, bool l) { lanes[(size_t) lane].locked = l; }
        int getLibraryPosition (int lane, int& total) const;

        SampleDatabase& getDatabase() { return *database; }

        //== Transport ============================================================
        double getHostBpm() const { return hostBpm.load(); }
        /** Longueur du motif joue et exporte : 1, 2 ou 4 mesures. */
        int getPatternBars() const { return barsForLengthChoice ((int) std::round (lengthParam->load())); }
        bool isHostPlaying() const { return hostPlaying.load(); }
        int getPlayStep() const { return playStep.load(); }

        //== Export vers Ableton ==================================================
        ExportResult exportToAbleton();
        juce::String getExportStatus() const { return exportStatus; }
        bool isWaitingForAbleton() const { return pendingJob != juce::File(); }
        const ExportResult& getLastExport() const { return lastExport; }
        juce::String getExportTarget();
        void setExportTarget (const juce::String& target);

        juce::AudioProcessorValueTreeState apvts;

        static juce::String paramId (int lane, const char* suffix) { return "l" + juce::String (lane + 1) + "_" + suffix; }

    private:
        static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
        void timerCallback() override;
        void setStatus (const juce::String& s);
        /** Sons proposes pour une piste (categorie, style, filtre, et pack si "meme pack"). */
        juce::Array<juce::File> candidatesFor (int lane, bool& restrictedToPack) const;

        struct Lane
        {
            mutable juce::SpinLock lock;    // protege uniquement "current"
            SampleData::Ptr current;
            LaneEngine engine;              // thread audio uniquement
            std::atomic<bool> previewRequest { false };

            // thread message uniquement
            juce::File file;
            juce::String filter, style;
            int category = catKick;
            bool locked = false;
            bool samePack = false;
        };

        std::array<std::array<std::atomic<uint8_t>, numSteps>, numLanes> steps;
        std::array<Lane, numLanes> lanes;
        juce::ReferenceCountedArray<SampleData> pool;   // garde les samples en vie, nettoye par le timer

        juce::SharedResourcePointer<SampleDatabase> database;
        juce::AudioFormatManager formats;
        juce::Random random;

        std::array<std::atomic<float>*, numLanes> volumeParams {}, pitchParams {}, muteParams {}, lenParams {}, fadeParams {},
                                                   lenMsParams {}, startParams {}, curveParams {};
        std::atomic<float>* swingParam = nullptr;
        std::atomic<float>* lengthParam = nullptr;

        double currentSampleRate = 44100.0;
        std::atomic<double> hostBpm { 120.0 };
        std::atomic<bool> hostPlaying { false };
        std::atomic<int> playStep { -1 };
        long long lastTriggeredStep = std::numeric_limits<long long>::min();

        juce::String exportStatus;
        ExportResult lastExport;
        juce::File pendingJob;
        bool autoKitDone = false;
        bool jobPickedUp = false;
        juce::Time pendingDeadline;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DovakyBeatProcessor)
    };
}
