#include "BeatExporter.h"

namespace dovaky
{
    bool LaneExport::hasHits (int bars) const
    {
        for (int i = 0; i < stepsForBars (bars); ++i)
            if (steps[(size_t) i] != stepOff)
                return true;
        return false;
    }

    bool LaneExport::isShaped (double bpm) const
    {
        return ! loop && sample != nullptr && laneShape (*this, bpm, sample->sampleRate).changesSound();
    }

    VoiceShape laneShape (const LaneExport& lane, double bpm, double sampleRate)
    {
        if (lane.sample == nullptr)
            return {};
        const double increment = lane.sample->sampleRate / sampleRate * pitchToRatio ((float) lane.pitchSemitones);
        return makeVoiceShape (lane.shape, bpm, sampleRate, lane.sample->sampleRate,
                               lane.sample->buffer.getNumSamples(), increment);
    }

    juce::AudioBuffer<float> renderShapedSample (const LaneExport& lane, double bpm)
    {
        if (lane.sample == nullptr)
            return {};
        const auto& src = lane.sample->buffer;
        const double sr = lane.sample->sampleRate;
        // Forme calculee a la frequence du sample : Simpler rejouera la transposition, donc
        // un echantillon "de sortie" correspond ici a "ratio" echantillons sources.
        const double ratio = pitchToRatio ((float) lane.pitchSemitones);
        const auto shape = makeVoiceShape (lane.shape, bpm, sr, sr, src.getNumSamples(), ratio);
        if (! shape.changesSound())
        {
            juce::AudioBuffer<float> copy (src);
            return copy;
        }

        const int available = src.getNumSamples() - shape.start;
        const int length = shape.isActive() ? juce::jlimit (1, available, (int) std::round (shape.length * ratio)) : available;
        const int fade = shape.isActive() ? juce::jlimit (1, length, (int) std::round (shape.fade * ratio)) : 0;
        const int attack = juce::jlimit (0, length, (int) std::round (shape.fadeIn * ratio));
        juce::AudioBuffer<float> out (src.getNumChannels(), juce::jmax (1, length));
        for (int ch = 0; ch < src.getNumChannels(); ++ch)
        {
            out.copyFrom (ch, 0, src, ch, shape.start, length);
            auto* d = out.getWritePointer (ch);
            for (int i = length - fade; i < length; ++i)
                d[i] *= fadeCurveGain (shape.curve, (float) (length - i) / (float) fade);
            for (int i = 0; i < attack; ++i)
                d[i] *= (float) (i + 1) / (float) (attack + 1);
        }
        return out;
    }

    int pickRollLane (const ExportRequest& request)
    {
        for (int wanted : { (int) catSnare, (int) catClap })
            for (int l = 0; l < numLanes; ++l)
            {
                const auto& lane = request.lanes[(size_t) l];
                if (lane.category == wanted && ! lane.muted && lane.sample != nullptr)
                    return l;
            }
        return -1;
    }

    BuildUpRole buildUpRole (const ExportRequest& request, int lane)
    {
        if (lane == pickRollLane (request))
            return BuildUpRole::roll;
        const int c = request.lanes[(size_t) lane].category;
        return (c == catKick || c == cat808 || c == catBass) ? BuildUpRole::cut : BuildUpRole::keep;
    }

    std::vector<NoteEvent> buildUpNotes (const LaneExport& lane, BuildUpRole role, float swing, int loopBars, int buildupBars)
    {
        std::vector<NoteEvent> notes;
        const double total = buildupBars * stepsPerBar * beatsPerStep;

        if (role == BuildUpRole::roll)
        {
            // Noires, croches, doubles, triples croches : un quart du build-up chacune, de plus en plus fort.
            const double divisions[] = { 1.0, 0.5, 0.25, 0.125 };
            const double segment = total / 4.0;
            for (int s = 0; s < 4; ++s)
                for (double t = s * segment; t < (s + 1) * segment - 1.0e-9; t += divisions[s])
                {
                    NoteEvent n;
                    n.pitch = simplerRootNote + lane.pitchSemitones;
                    n.startBeats = t;
                    n.durationBeats = divisions[s] * 0.5;
                    n.velocity = juce::jlimit (1, 127, juce::roundToInt (45.0 + 82.0 * std::pow (t / total, 1.3)));
                    notes.push_back (n);
                }
            return notes;
        }

        const auto base = buildNotes (lane.steps, lane.pitchSemitones, swing, loopBars);
        const double loopBeats = beatsForBars (loopBars);
        const double cutFrom = total - (buildupBars >= 8 ? 4.0 : 2.0);   // kick / basse se taisent juste avant le drop
        for (double offset = 0.0; offset < total - 1.0e-9; offset += loopBeats)
            for (auto n : base)
            {
                n.startBeats += offset;
                if (n.startBeats >= total - 1.0e-9 || (role == BuildUpRole::cut && n.startBeats >= cutFrom - 1.0e-9))
                    continue;
                n.durationBeats = juce::jmin (n.durationBeats, total - n.startBeats);
                notes.push_back (n);
            }
        return notes;
    }

    LaneExport applyTuning (const LaneExport& lane)
    {
        LaneExport out = lane;
        out.tuneSemitones = 0.0f;
        if (lane.sample == nullptr || std::abs (lane.tuneSemitones) < 0.005f)
            return out;

        const double ratio = pitchToRatio (lane.tuneSemitones);   // > 1 : plus aigu, donc plus court
        const auto& src = lane.sample->buffer;
        const int length = juce::jmax (1, (int) std::ceil (src.getNumSamples() / ratio));
        SampleData::Ptr tuned = new SampleData();
        tuned->file = lane.sample->file;
        tuned->sampleRate = lane.sample->sampleRate;
        tuned->buffer.setSize (src.getNumChannels(), length);
        tuned->buffer.clear();

        // On ajoute quelques zeros a la fin pour que l'interpolateur ne lise pas hors du sample.
        juce::AudioBuffer<float> padded (src.getNumChannels(), src.getNumSamples() + 8);
        padded.clear();
        for (int ch = 0; ch < src.getNumChannels(); ++ch)
        {
            padded.copyFrom (ch, 0, src, ch, 0, src.getNumSamples());
            juce::LagrangeInterpolator interpolator;
            interpolator.process (ratio, padded.getReadPointer (ch), tuned->buffer.getWritePointer (ch), length);
        }

        out.sample = tuned;
        out.shape.startMs /= ratio;   // le debut etait en temps du sample d'origine
        return out;
    }

    std::vector<NoteEvent> buildNotes (const std::array<uint8_t, numSteps>& steps, int pitchSemitones, float swing, int bars)
    {
        std::vector<NoteEvent> notes;
        for (int i = 0; i < stepsForBars (bars); ++i)
        {
            const auto s = steps[(size_t) i];
            if (s == stepOff)
                continue;

            NoteEvent n;
            n.pitch = juce::jlimit (0, 127, simplerRootNote + pitchSemitones);
            n.startBeats = stepStartBeats (i, swing);
            n.durationBeats = beatsPerStep;
            n.velocity = velocityForStep (s);
            notes.push_back (n);
        }
        return notes;
    }

    bool writeMidiFile (const juce::File& file, const std::vector<NoteEvent>& notes, double bpm, const juce::String& trackName,
                        double lengthBeats)
    {
        constexpr int ticksPerBeat = 960;
        juce::MidiMessageSequence seq;

        auto name = juce::MidiMessage::textMetaEvent (3, trackName);
        name.setTimeStamp (0);
        seq.addEvent (name);

        auto tempo = juce::MidiMessage::tempoMetaEvent ((int) std::round (60000000.0 / juce::jmax (1.0, bpm)));
        tempo.setTimeStamp (0);
        seq.addEvent (tempo);

        auto timeSig = juce::MidiMessage::timeSignatureMetaEvent (4, 4);
        timeSig.setTimeStamp (0);
        seq.addEvent (timeSig);

        for (const auto& n : notes)
        {
            const auto on  = std::round (n.startBeats * ticksPerBeat);
            const auto off = std::round ((n.startBeats + n.durationBeats) * ticksPerBeat) - 1.0;
            seq.addEvent (juce::MidiMessage::noteOn (1, n.pitch, (juce::uint8) n.velocity), on);
            seq.addEvent (juce::MidiMessage::noteOff (1, n.pitch), off);
        }

        auto end = juce::MidiMessage::endOfTrack();
        end.setTimeStamp (lengthBeats * ticksPerBeat);
        seq.addEvent (end);
        seq.sort();
        seq.updateMatchedPairs();

        juce::MidiFile midi;
        midi.setTicksPerQuarterNote (ticksPerBeat);
        midi.addTrack (seq);

        file.deleteFile();
        juce::FileOutputStream out (file);
        if (! out.openedOk())
            return false;
        return midi.writeTo (out, 1);
    }

    juce::AudioBuffer<float> renderLoop (const LaneExport& lane, float swing, double bpm, double sampleRate, int bars,
                                         bool withVolume)
    {
        const double samplesPerBeat = sampleRate * 60.0 / juce::jmax (1.0, bpm);
        const int loopLength = (int) std::round (beatsForBars (bars) * samplesPerBeat);

        juce::AudioBuffer<float> loop (2, juce::jmax (1, loopLength));
        loop.clear();

        if (lane.sample == nullptr || ! lane.hasHits (bars))
            return loop;

        const auto shape = laneShape (lane, bpm, sampleRate);

        const double increment = lane.sample->sampleRate / sampleRate * pitchToRatio ((float) lane.pitchSemitones);
        const int tail = (int) std::ceil (lane.sample->buffer.getNumSamples() / increment) + 16;

        juce::AudioBuffer<float> work (2, loopLength + tail);
        work.clear();

        LaneEngine engine;
        int cursor = 0;
        const float levelGain = (withVolume ? decibelsToGain (lane.volumeDb) : 1.0f) * std::pow (10.0f, lane.gainDb / 20.0f);
        if (lane.loop && lane.sample->isLoop())
        {
            // Mode loop : la tranche k de la boucle sur chaque pas joue, coupure sur chaque pas mute,
            // exactement comme dans le plugin.
            for (int k = 0; k < stepsForBars (bars); ++k)
            {
                const int at = juce::jlimit (0, loopLength - 1, (int) std::round (stepStartBeats (k, swing) * samplesPerBeat));
                engine.render (work, cursor, at - cursor);
                cursor = at;
                if (lane.steps[(size_t) k] != stepOff)
                    engine.trigger (lane.sample, increment, levelGain, sampleRate, loopSliceShape (*lane.sample, k, sampleRate));
                else
                    engine.release (sampleRate);
            }
            // Au tour suivant, la tranche 0 coupe ce qui joue encore : seul le fondu deborde.
            engine.render (work, cursor, loopLength - cursor);
            cursor = loopLength;
            engine.release (sampleRate);
        }
        else
        {
            for (const auto& n : buildNotes (lane.steps, lane.pitchSemitones, swing, bars))
            {
                const int at = juce::jlimit (0, loopLength - 1, (int) std::round (n.startBeats * samplesPerBeat));
                engine.render (work, cursor, at - cursor);
                cursor = at;
                engine.trigger (lane.sample, increment, levelGain * (float) n.velocity / 127.0f, sampleRate, shape);
            }
        }
        engine.render (work, cursor, work.getNumSamples() - cursor);

        // Boucle sans coupure : ce qui depasse la fin revient au debut.
        for (int ch = 0; ch < 2; ++ch)
        {
            loop.copyFrom (ch, 0, work, ch, 0, loopLength);
            for (int offset = loopLength; offset < work.getNumSamples(); offset += loopLength)
            {
                const int n = juce::jmin (loopLength, work.getNumSamples() - offset);
                loop.addFrom (ch, 0, work, ch, offset, n);
            }
        }
        return loop;
    }

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate)
    {
        file.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        if (! stream->openedOk())
            return false;

        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), sampleRate,
                                                                              (unsigned int) buffer.getNumChannels(),
                                                                              24, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release(); // le writer possede maintenant le flux

        return writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    }

    namespace
    {
        juce::String safeFileName (const juce::String& s)
        {
            return juce::File::createLegalFileName (s).trim();
        }

        juce::var notesToVar (const std::vector<NoteEvent>& notes)
        {
            juce::Array<juce::var> arr;
            for (const auto& n : notes)
                arr.add (juce::Array<juce::var> { n.pitch, n.startBeats, n.durationBeats, n.velocity });
            return arr;
        }
    }

    ExportResult exportBeat (const ExportRequest& request)
    {
        ExportResult result;

        const auto now = juce::Time::getCurrentTime();
        const auto bpmText = juce::String (request.bpm, std::abs (request.bpm - std::round (request.bpm)) < 0.01 ? 0 : 1);
        const bool buildup = request.buildupBars > 0;
        const auto folderName = (buildup ? "Build-up " : "Beat ") + now.formatted ("%Y-%m-%d %Hh%Mm%S") + " - "
                              + (buildup ? juce::String (request.buildupBars) + " mesures - " : juce::String()) + bpmText + " BPM";
        const double clipBeats = buildup ? request.buildupBars * stepsPerBar * beatsPerStep : beatsForBars (request.bars);
        const int rollLane = buildup ? pickRollLane (request) : -1;

        result.folder = request.exportRoot.getChildFile (safeFileName (folderName));
        if (! result.folder.createDirectory())
        {
            result.error = juce::String ("Cannot create folder ") + result.folder.getFullPathName();
            return result;
        }

        juce::Array<juce::var> tracks;

        for (int laneIndex = 0; laneIndex < numLanes; ++laneIndex)
        {
            const auto& original = request.lanes[(size_t) laneIndex];
            if (original.muted || (! original.hasHits (request.bars) && laneIndex != rollLane))
                continue;
            if (buildup && original.loop)
                continue;   // le build-up ne concerne que les pistes one-shot
            const auto role = buildup ? buildUpRole (request, laneIndex) : BuildUpRole::keep;

            const bool tuned = original.sample != nullptr && std::abs (original.tuneSemitones) >= 0.005f;
            const auto lane = applyTuning (original);

            const auto notes = buildup ? buildUpNotes (lane, role, request.swing, request.bars, request.buildupBars)
                                       : buildNotes (lane.steps, lane.pitchSemitones, request.swing, request.bars);

            juce::File sampleCopy;
            if (lane.loop && lane.sample != nullptr)
            {
                // Mode loop : piste audio dans Ableton, avec la boucle rendue au tempo du projet (tranches mutees comprises).
                sampleCopy = result.folder.getChildFile (safeFileName (lane.name + " - " + lane.sample->file.getFileNameWithoutExtension()
                                                                       + " (loop).wav"));
                if (! writeWav (sampleCopy, renderLoop (lane, request.swing, request.bpm, request.sampleRate, request.bars, false),
                                request.sampleRate))
                {
                    result.error = juce::String ("Cannot write ") + sampleCopy.getFullPathName();
                    return result;
                }
                result.sampleFiles.add (sampleCopy);
            }
            else if (lane.sample != nullptr && lane.sample->file.existsAsFile())
            {
                const auto& src = lane.sample->file;
                const bool shaped = lane.isShaped (request.bpm);
                if (shaped || tuned)
                {
                    // Son faconne et/ou accorde : on exporte le sample modifie, pour qu'il sonne pareil dans Ableton.
                    // (La normalisation, elle, passe par le gain du Simpler : le niveau du fichier ne change pas.)
                    juce::StringArray changes;
                    if (shaped) changes.add ("shaped");
                    if (tuned)  changes.add ("tuned");
                    const auto suffix = " (" + changes.joinIntoString (", ") + ").wav";
                    sampleCopy = result.folder.getChildFile (safeFileName (lane.name + " - " + src.getFileNameWithoutExtension() + suffix));
                    if (! writeWav (sampleCopy, renderShapedSample (lane, request.bpm), lane.sample->sampleRate))
                    {
                        result.error = juce::String ("Cannot write ") + sampleCopy.getFullPathName();
                        return result;
                    }
                }
                else
                {
                    sampleCopy = result.folder.getChildFile (safeFileName (lane.name + " - " + src.getFileName()));
                    if (! src.copyFileTo (sampleCopy))
                    {
                        result.error = juce::String ("Cannot copy ") + src.getFullPathName();
                        return result;
                    }
                }
                result.sampleFiles.add (sampleCopy);
            }

            if (lane.sample != nullptr && lane.sample->file.existsAsFile() && ! buildup)
            {
                const auto loopFile = result.folder.getChildFile (safeFileName (lane.name + " (boucle " + bpmText + " BPM).wav"));
                if (! writeWav (loopFile, renderLoop (lane, request.swing, request.bpm, request.sampleRate, request.bars), request.sampleRate))
                {
                    result.error = juce::String ("Cannot write ") + loopFile.getFullPathName();
                    return result;
                }
                result.loopFiles.add (loopFile);
            }

            if (! lane.loop)
            {
                const auto midiFile = result.folder.getChildFile (safeFileName (lane.name + (buildup ? " (build-up).mid" : ".mid")));
                if (! writeMidiFile (midiFile, notes, request.bpm, lane.name, clipBeats))
                {
                    result.error = juce::String ("Cannot write ") + midiFile.getFullPathName();
                    return result;
                }
                result.midiFiles.add (midiFile);
            }

            auto* t = new juce::DynamicObject();
            t->setProperty ("name", lane.name);
            t->setProperty ("color", (int) (lane.colour & 0x00ffffff));
            t->setProperty ("sample", sampleCopy.getFullPathName());
            t->setProperty ("sampleName", sampleCopy.getFileName());
            t->setProperty ("lane", laneIndex);
            if (request.updateLinked && ! buildup && lane.linkTrack.isNotEmpty())
            {
                auto* link = new juce::DynamicObject();
                link->setProperty ("track", lane.linkTrack);
                link->setProperty ("sample", lane.linkSample);
                t->setProperty ("link", juce::var (link));
            }
            t->setProperty ("volumeDb", lane.volumeDb);
            if (lane.loop)
            {
                t->setProperty ("type", "audio");   // gain de normalisation deja dans le fichier
                t->setProperty ("notes", juce::Array<juce::var>());
            }
            else
            {
                t->setProperty ("gainDb", lane.gainDb);
                t->setProperty ("notes", notesToVar (notes));
            }
            if (buildup)
                t->setProperty ("buildupRole", role == BuildUpRole::roll ? "roll" : (role == BuildUpRole::cut ? "cut" : "keep"));
            tracks.add (juce::var (t));
        }

        result.numTracks = tracks.size();
        if (result.numTracks == 0)
        {
            result.folder.deleteRecursively();
            result.error = juce::String ("Nothing to export: add some steps (and check the mutes).");
            return result;
        }

        if (request.jobsDir != juce::File())
        {
            result.jobId = juce::String (now.toMilliseconds()) + "-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt());

            auto* job = new juce::DynamicObject();
            job->setProperty ("version", 1);
            job->setProperty ("id", result.jobId);
            job->setProperty ("name", folderName);
            job->setProperty ("folderName", result.folder.getFileName());
            job->setProperty ("bpm", request.bpm);
            job->setProperty ("lengthBeats", clipBeats);
            if (buildup)
            {
                auto* b = new juce::DynamicObject();
                b->setProperty ("bars", request.buildupBars);
                b->setProperty ("effects", juce::Array<juce::var> { "filter", "reverb", "pitch", "roll" });
                job->setProperty ("buildup", juce::var (b));
            }
            job->setProperty ("target", request.target);
            if (! buildup)
                job->setProperty ("mode", request.updateLinked ? "update" : "new");
            job->setProperty ("tracks", tracks);

            if (! request.jobsDir.createDirectory())
            {
                result.error = juce::String ("Cannot create ") + request.jobsDir.getFullPathName();
                return result;
            }

            // Ecriture atomique : le script Ableton ne lit que les .json complets.
            const auto tmp = request.jobsDir.getChildFile (result.jobId + ".tmp");
            result.jobFile = request.jobsDir.getChildFile (result.jobId + ".json");
            if (! tmp.replaceWithText (juce::JSON::toString (juce::var (job))) || ! tmp.moveFileTo (result.jobFile))
            {
                result.error = juce::String ("Cannot write the Ableton request in ") + request.jobsDir.getFullPathName();
                return result;
            }
        }

        result.ok = true;
        return result;
    }

    juce::File defaultExportRoot()
    {
        return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
            .getChildFile ("Dovaky Beat").getChildFile ("Exports");
    }

    juce::File jobsDirectory()
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support");   // ~/Library/Application Support
       #endif
        return base.getChildFile ("Dovaky Beat").getChildFile ("Jobs");
    }

    bool isAbletonBridgeAlive (const juce::File& jobsDir)
    {
        const auto alive = jobsDir.getChildFile ("bridge.alive");
        if (! alive.existsAsFile())
            return false;
        const auto age = juce::Time::getCurrentTime() - alive.getLastModificationTime();
        return std::abs (age.inSeconds()) < 10.0;
    }
}
