// Tests du moteur Dovaky Beat (sans hote) : lancer ./DovakyBeatTests, code de sortie 0 = tout est vert.

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"
#include "SampleClassifier.h"
#include "BeatExporter.h"
#include "Patterns.h"

using namespace dovaky;

namespace
{
    juce::File writeTestSample (const juce::File& dir, const juce::String& name, int length, float value, bool impulse, double sr = 48000.0)
    {
        juce::AudioBuffer<float> b (1, length);
        b.clear();
        if (impulse)
            b.setSample (0, 0, value);
        else
            for (int i = 0; i < length; ++i)
                b.setSample (0, i, value);

        auto f = dir.getChildFile (name);
        writeWav (f, b, sr);
        return f;
    }

    struct FakeHead : public juce::AudioPlayHead
    {
        double ppq = 0.0, bpm = 120.0;
        bool playing = true;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setBpm (bpm);
            info.setPpqPosition (ppq);
            info.setIsPlaying (playing);
            return info;
        }
    };

    /** Positions (en echantillons) des fronts montants au-dessus de 0.05. */
    std::vector<std::pair<int, float>> onsets (const juce::AudioBuffer<float>& b)
    {
        std::vector<std::pair<int, float>> result;
        const float* d = b.getReadPointer (0);
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (std::abs (d[i]) > 0.05f && (i == 0 || std::abs (d[i - 1]) <= 0.05f))
                result.push_back ({ i, d[i] });
        return result;
    }
}

//==============================================================================
class ClassifierTests : public juce::UnitTest
{
public:
    ClassifierTests() : juce::UnitTest ("Classement des samples") {}

    void runTest() override
    {
        beginTest ("noms Splice typiques");
        expectEquals (classifySamplePath ("/Users/a/Splice/sounds/packs/Trap Essentials/Drums/TE_Kick_Hard_01.wav"), 0);
        expectEquals (classifySamplePath ("/Users/a/Splice/sounds/packs/X/one_shots/kicks/punchy 03.wav"), 0);
        expectEquals (classifySamplePath ("C:\\Users\\a\\Documents\\Splice\\sounds\\packs\\Y\\HandClap_Tight.wav"), 1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/drums/ClosedHat_04.aif"), 2);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/drums/KSHMR_HH_Closed_12.wav"), 2);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/hi_hat_open.wav"), 2);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/BD_909.wav"), 0);
        expectEquals (classifySamplePath ("/x/Splice/packs/Hats/shaker_tick.wav"), 2);

        beginTest ("boucles et autres sons exclus");
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/Kick_Loop_120bpm.wav"), -1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/Drum Loops/hat groove.wav"), -1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/hat_120_bpm.wav"), -1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/snare_tight.wav"), -1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Z/what_the_bass.wav"), -1);
        expectEquals (classifySamplePath ("/x/Splice/packs/Beats Vol 2/Kick_01.wav"), 0);
    }
};

class PatternTests : public juce::UnitTest
{
public:
    PatternTests() : juce::UnitTest ("Motifs et notes") {}

    void runTest() override
    {
        beginTest ("preset recopie sur 4 mesures, aller-retour texte");
        const auto p = patternFromPreset (patternPresets()[0]);
        expect (p[0][0] == stepAccent && p[0][16] == stepAccent && p[0][4] == stepOn);
        std::array<uint8_t, numSteps> back {};
        laneFromString (laneToString (p[2]), back);
        expect (back == p[2]);

        beginTest ("notes MIDI : hauteur, swing, velocite");
        std::array<uint8_t, numSteps> steps {};
        steps[0] = stepAccent;
        steps[1] = stepOn;
        const auto notes = buildNotes (steps, -2, 1.0f);
        expectEquals ((int) notes.size(), 2);
        expectEquals (notes[0].pitch, 58);
        expectEquals (notes[0].velocity, 127);
        expectWithinAbsoluteError (notes[1].startBeats, 0.25 + 0.25 / 3.0, 1e-9);
        expectEquals (notes[1].velocity, 100);

        beginTest ("motif aleatoire : kick sur le 1, clap sur 2 et 4");
        juce::Random r (42);
        for (int i = 0; i < 20; ++i)
        {
            const auto rp = randomPattern (r);
            expect (rp[0][0] != stepOff);
            expect (rp[1][4] != stepOff && rp[1][12] != stepOff);
        }
    }
};

class ExportTests : public juce::UnitTest
{
public:
    ExportTests() : juce::UnitTest ("Export") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-export");
        dir.createDirectory();
        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        beginTest ("boucle audio : longueur exacte et queue rebouclee");
        LaneExport lane;
        lane.name = "Kick";
        lane.sample = SampleData::load (writeTestSample (dir, "long.wav", 12000, 0.5f, false), formats);
        expect (lane.sample != nullptr);
        lane.steps[63] = stepAccent;                  // derniere double-croche : beat 15.75
        const auto loop = renderLoop (lane, 0.0f, 120.0, 48000.0);
        expectEquals (loop.getNumSamples(), 384000);  // 16 temps a 120 BPM, 48 kHz
        expectWithinAbsoluteError (loop.getSample (0, 1000), 0.5f, 1e-4f);   // queue revenue au debut
        expectWithinAbsoluteError (loop.getSample (0, 380000), 0.5f, 1e-4f);
        expectWithinAbsoluteError (loop.getSample (0, 100000), 0.0f, 1e-6f);

        beginTest ("exportBeat : fichiers + demande pour Ableton");
        ExportRequest req;
        req.bpm = 128.0;
        req.sampleRate = 48000.0;
        req.exportRoot = dir.getChildFile ("Exports");
        req.jobsDir = dir.getChildFile ("Jobs");
        const auto preset = patternFromPreset (patternPresets()[0]);
        for (int l = 0; l < numLanes; ++l)
        {
            auto& out = req.lanes[(size_t) l];
            out.name = laneInfo (l).name;
            out.steps = preset[(size_t) l];
            out.sample = SampleData::load (writeTestSample (dir, out.name + "_src.wav", 2000, 1.0f, true), formats);
        }
        req.lanes[2].muted = true;

        const auto res = exportBeat (req);
        expect (res.ok, res.error);
        expectEquals (res.numTracks, 2);
        expectEquals (res.midiFiles.size(), 2);
        expectEquals (res.loopFiles.size(), 2);
        expectEquals (res.sampleFiles.size(), 2);
        expect (res.jobFile.existsAsFile());
        expect (! res.jobFile.withFileExtension ("tmp").exists());

        const auto job = juce::JSON::parse (res.jobFile.loadFileAsString());
        expectEquals ((double) job["bpm"], 128.0);
        expectEquals (job["tracks"].size(), 2);
        expectEquals (job["tracks"][0]["name"].toString(), juce::String ("Kick"));
        expectEquals (job["tracks"][0]["notes"].size(), 16);   // 4 kicks x 4 mesures
        expect (juce::File (job["tracks"][0]["sample"].toString()).existsAsFile());

        beginTest ("fichier MIDI relu");
        juce::MidiFile midi;
        juce::FileInputStream in (res.midiFiles[0]);
        expect (midi.readFrom (in));
        int noteOns = 0;
        double lastBeat = -1.0;
        for (auto* e : *midi.getTrack (0))
            if (e->message.isNoteOn())
            {
                ++noteOns;
                lastBeat = e->message.getTimeStamp() / midi.getTimeFormat();
                expectEquals (e->message.getNoteNumber(), simplerRootNote);
            }
        expectEquals (noteOns, 16);
        expectWithinAbsoluteError (lastBeat, 15.0, 1e-9);

        beginTest ("rien a exporter");
        ExportRequest empty;
        empty.exportRoot = dir.getChildFile ("Exports2");
        const auto none = exportBeat (empty);
        expect (! none.ok);

        dir.deleteRecursively();
    }
};

class SequencerTests : public juce::UnitTest
{
public:
    SequencerTests() : juce::UnitTest ("Sequenceur cale sur l'hote") {}

    void runTest() override
    {
        const auto dir = juce::File::createTempFile ("dovaky-seq");
        dir.createDirectory();
        const auto impulse = writeTestSample (dir, "impulse.wav", 64, 1.0f, true);

        DovakyBeatProcessor proc;
        FakeHead head;
        proc.setPlayHead (&head);
        proc.prepareToPlay (48000.0, 512);
        expect (proc.loadSample (0, impulse));

        auto render = [&] (int totalSamples, int blockSize)
        {
            juce::AudioBuffer<float> out (2, totalSamples), block (2, blockSize);
            out.clear();
            juce::MidiBuffer midi;
            const double samplesPerBeat = 48000.0 * 60.0 / head.bpm;
            for (int pos = 0; pos < totalSamples; pos += blockSize)
            {
                const int n = juce::jmin (blockSize, totalSamples - pos);
                block.setSize (2, n, false, false, true);
                head.ppq = pos / samplesPerBeat;
                proc.processBlock (block, midi);
                for (int ch = 0; ch < 2; ++ch)
                    out.copyFrom (ch, pos, block, ch, 0, n);
            }
            return out;
        };

        Pattern p {};
        for (int s = 0; s < numSteps; s += 4)
            p[0][(size_t) s] = s % 16 == 0 ? stepAccent : stepOn;
        proc.setPattern (p);

        beginTest ("kick sur chaque temps, a l'echantillon pres, blocs de 512");
        auto out = render (96000, 512);              // 1 mesure a 120 BPM
        auto hits = onsets (out);
        expectEquals ((int) hits.size(), 4);
        if (hits.size() == 4)
        {
            const int expected[] = { 0, 24000, 48000, 72000 };
            for (int i = 0; i < 4; ++i)
                expectEquals (hits[(size_t) i].first, expected[i]);
            expectWithinAbsoluteError (hits[0].second, 1.0f, 1e-4f);            // accent
            expectWithinAbsoluteError (hits[1].second, 100.0f / 127.0f, 1e-4f); // normal
        }

        beginTest ("tailles de bloc irregulieres : aucun coup double ni manque");
        head.ppq = 0;
        proc.prepareToPlay (48000.0, 333);
        out = render (96000, 333);
        expectEquals ((int) onsets (out).size(), 4);

        beginTest ("swing a 100 % : double-croche paire en triolet");
        Pattern sw {};
        sw[0][1] = stepOn;
        proc.setPattern (sw);
        auto* swing = proc.apvts.getParameter ("swing");
        swing->setValueNotifyingHost (1.0f);
        proc.prepareToPlay (48000.0, 512);
        out = render (24000, 512);
        hits = onsets (out);
        expectEquals ((int) hits.size(), 1);
        if (! hits.empty())
            expectEquals (hits[0].first, 8000);      // (0.25 + 0.25/3) temps = 1/3 temps
        swing->setValueNotifyingHost (0.0f);

        beginTest ("mute et transport arrete");
        proc.setPattern (p);
        proc.apvts.getParameter ("kick_mute")->setValueNotifyingHost (1.0f);
        proc.prepareToPlay (48000.0, 512);
        expectEquals ((int) onsets (render (48000, 512)).size(), 0);
        proc.apvts.getParameter ("kick_mute")->setValueNotifyingHost (0.0f);
        head.playing = false;
        expectEquals ((int) onsets (render (48000, 512)).size(), 0);
        head.playing = true;

        beginTest ("sauvegarde / rechargement de l'etat");
        juce::MemoryBlock state;
        proc.getStateInformation (state);
        DovakyBeatProcessor other;
        other.setStateInformation (state.getData(), (int) state.getSize());
        expect (other.getPattern() == proc.getPattern());
        expect (other.getSampleFile (0) == impulse);

        proc.setPlayHead (nullptr);
        dir.deleteRecursively();
    }
};

static ClassifierTests classifierTests;
static PatternTests patternTests;
static ExportTests exportTests;
static SequencerTests sequencerTests;

/** --snapshot fichier.png : dessine l'interface hors ecran (pour verifier la mise en page). */
static int snapshot (const juce::File& png)
{
    const auto dir = juce::File::createTempFile ("dovaky-snap");
    dir.createDirectory();
    DovakyBeatProcessor proc;
    const char* names[] = { "TE_Kick_Hard_01.wav", "HandClap_Tight_04.wav", "KSHMR_HH_Closed_12.wav" };
    for (int l = 0; l < numLanes; ++l)
        proc.loadSample (l, writeTestSample (dir, names[l], 1000, 0.5f, false));
    juce::Random r (7);
    proc.setPattern (randomPattern (r));
    proc.setLocked (2, true);

    std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
    juce::Image image (juce::Image::ARGB, editor->getWidth() * 2, editor->getHeight() * 2, true);
    {
        juce::Graphics g (image);
        g.addTransform (juce::AffineTransform::scale (2.0f));
        editor->paintEntireComponent (g, true);
    }
    juce::PNGImageFormat format;
    png.deleteFile();
    juce::FileOutputStream out (png);
    const bool ok = format.writeImageToStream (image, out);
    editor.reset();
    dir.deleteRecursively();
    return ok ? 0 : 1;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI juce;
    if (argc == 3 && juce::String (argv[1]) == "--snapshot")
        return snapshot (juce::File (juce::String (argv[2])));

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);
    runner.runAllTests();

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;

    std::cout << (failures == 0 ? "TOUS LES TESTS PASSENT" : "ECHECS : " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
