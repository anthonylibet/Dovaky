#include "BeatExporter.h"

namespace dovaky
{
    bool LaneExport::hasHits (int bars) const
    {
        if (midi)
            return ! midiNotes.empty();
        if (loop)
        {
            for (auto v : loopSteps)
                if (v != stepOff)
                    return true;
            return false;
        }
        for (int i = 0; i < stepsForBars (bars); ++i)
            if (steps[(size_t) i] != stepOff)
                return true;
        return false;
    }

    double laneLengthBeats (const LaneExport& lane, int bars)
    {
        if (lane.midi && lane.midiBeats > 0.0)
            return lane.midiBeats;
        if (lane.loop)
            return juce::jmax (beatsForBars (bars), (double) lane.loopSteps.size() * beatsPerStep);
        return beatsForBars (bars);
    }

    std::vector<NoteEvent> buildMidiLaneNotes (const LaneExport& lane)
    {
        std::vector<NoteEvent> notes;
        for (auto n : lane.midiNotes)
        {
            n.pitch = juce::jlimit (0, 127, n.pitch + lane.pitchSemitones);
            notes.push_back (n);
        }
        return notes;
    }

    AudioLoopExport audioLoopFor (const LaneExport& lane, float swing, int bars)
    {
        AudioLoopExport a;
        if (! lane.loop || lane.sample == nullptr || ! lane.sample->isLoop())
            return a;
        const int slices = lane.sample->numSlices();
        const int steps = (int) lane.loopSteps.size();
        if (slices <= 0 || steps <= 0)
            return a;
        // La grille fait la longueur de la boucle, ou du motif s'il est plus long : le clip audio, lui, fait la
        // longueur de la boucle. Les mutes doivent donc se repeter a chaque tour de boucle.
        if (steps > slices)
        {
            if (steps % slices != 0)
                return a;
            for (int k = slices; k < steps; ++k)
                if ((lane.loopSteps[(size_t) k] != stepOff) != (lane.loopSteps[(size_t) (k % slices)] != stepOff))
                    return a;
        }
        const int period = juce::jmin (steps, slices);
        a.ok = true;
        a.clipBeats = lane.sample->loopBeats;
        juce::ignoreUnused (bars);
        for (int k = 0; k < period;)
        {
            if (lane.loopSteps[(size_t) k] != stepOff) { ++k; continue; }
            int e = k;
            while (e < period && lane.loopSteps[(size_t) e] == stepOff)
                ++e;
            const double from = stepStartBeats (k, swing);
            const double to = e < period ? stepStartBeats (e, swing) : a.clipBeats;
            a.mutes.push_back ({ from, to - from });
            k = e;
        }
        return a;
    }

    namespace
    {
        double laneRatio (const LaneExport& lane)
        {
            return pitchToRatio ((float) lane.pitchSemitones + lane.tuneSemitones);
        }
    }

    VoiceShape laneShape (const LaneExport& lane, double bpm, double sampleRate)
    {
        if (lane.sample == nullptr)
            return {};
        const double increment = lane.sample->sampleRate / sampleRate * laneRatio (lane);
        return makeVoiceShape (lane.shape, bpm, sampleRate, lane.sample->sampleRate,
                               lane.sample->buffer.getNumSamples(), increment);
    }

    double linearFadeEquivalent (float curve)
    {
        // Surface sous fadeCurveGain sur [0, 1] ; un fondu lineaire vaut 1/2.
        curve = juce::jlimit (-1.0f, 1.0f, curve);
        const double q = curve < 0.0f ? 1.0 - 2.0 * curve : 1.0 + 2.0 * curve;
        const double area = curve < 0.0f ? 1.0 / (q + 1.0) : (curve > 0.0f ? q / (q + 1.0) : 0.5);
        return 2.0 * area;
    }

    SimplerSettings simplerSettings (const LaneExport& lane, double bpm)
    {
        SimplerSettings st;
        if (lane.sample == nullptr)
            return st;
        const double sr = lane.sample->sampleRate;
        const int frames = lane.sample->buffer.getNumSamples();

        if (lane.loop && lane.sample->isLoop())
        {
            // Mode loop : les notes choisissent les tranches ; la hauteur passe par Transpose.
            st.slicing = true;
            st.transpose = (float) lane.pitchSemitones;
            for (int k = 0; k < lane.sample->numSlices(); ++k)
                st.slices.push_back (lane.sample->sliceStart (k));
            return st;
        }

        if (lane.midi)
        {
            // Mode MIDI : Simpler en Classic cale sur C (la racine du sample joue sur C3), les notes du clip donnent
            // la hauteur ; debut et attaque du shape, relache courte comme dans le plugin.
            st.classic = true;
            double transpose = simplerRootNote - lane.midiRoot;
            while (transpose > 48.0) transpose -= 12.0;
            while (transpose < -48.0) transpose += 12.0;
            st.transpose = (float) transpose;
            const auto shape = makeVoiceShape (lane.shape, bpm, sr, sr, frames, 1.0);
            st.startFrame = shape.start;
            st.attackMs = shape.fadeIn / sr * 1000.0;
            st.releaseMs = midiReleaseMs;
            return st;
        }

        // One-shot : hauteur de la piste (PITCH) + accordage dans le Transpose / Detune du Simpler,
        // les notes restent sur la note de base (le fichier MIDI seul, lui, garde la hauteur dans les notes).
        st.transpose = (float) lane.pitchSemitones + lane.tuneSemitones;
        if (const auto root = rootOnCFor (lane); root.ok)
            st.transpose = root.transpose;
        st.curve = lane.shape.curve;
        // Forme calculee a la frequence du sample : un echantillon "de sortie" y vaut "ratio" echantillons sources.
        const double ratio = laneRatio (lane);
        const auto shape = makeVoiceShape (lane.shape, bpm, sr, sr, frames, ratio);
        st.startFrame = shape.start;
        st.attackMs = shape.fadeIn / sr * 1000.0;
        if (lane.gateNotes)
        {
            // Mode Classic : la note tient le son (sa duree = celle du shape), le fondu devient le Release ;
            // pas de marqueur de fin, pour pouvoir rallonger les notes dans Ableton.
            st.classic = true;
            if (shape.isActive())
                st.releaseMs = shape.fade / sr * 1000.0 * linearFadeEquivalent (lane.shape.curve);
            return st;
        }
        if (shape.isActive())
        {
            const int end = shape.start + (int) std::round (shape.length * ratio);
            if (end < frames)
                st.endFrame = end;
            // Le Fade Out du Simpler est lineaire : on garde l'energie du fondu courbe du plugin
            // (meme surface sous la courbe de gain) en ajustant sa duree.
            st.fadeOutMs = shape.fade / sr * 1000.0 * linearFadeEquivalent (lane.shape.curve);
        }
        return st;
    }

    juce::var samplerPatch (const LaneExport& lane, double bpm, const juce::File& sampleFile)
    {
        // Memes ids que le Dovaky Sampler (Sampler/SamplerProcessor.h, namespace ids)
        auto* params = new juce::DynamicObject();
        const auto st = simplerSettings (lane, bpm);
        const int semitones = (int) std::round (st.transpose);
        params->setProperty ("transpose", semitones);
        params->setProperty ("fine", std::round ((st.transpose - (float) semitones) * 1000.0f) / 10.0f);
        params->setProperty ("root", simplerRootNote);
        params->setProperty ("start", lane.shape.startMs);
        params->setProperty ("attack", lane.shape.attackMs);
        params->setProperty ("volume", lane.volumeDb + lane.gainDb);
        params->setProperty ("velocity", 100);
        params->setProperty ("penv", 0);    // pas d'enveloppe de hauteur ni de glide : le son de la piste
        params->setProperty ("glide", 0);

        params->setProperty ("rcurve", 0);
        auto setShape = [&]
        {
            // Le sampler n'a pas de fondu : la fin de sa duree lance le release. Le fondu de la piste devient le
            // release (meme duree, meme courbe) et la duree s'arrete la ou il commence : le son est le meme.
            // La duree est donc en ms (au tempo de l'export).
            params->setProperty ("len", fullLengthChoice);
            params->setProperty ("release", midiReleaseMs);
            if (lane.sample == nullptr)
                return;
            const double sr = lane.sample->sampleRate;
            const auto shape = makeVoiceShape (lane.shape, bpm, sr, sr, lane.sample->buffer.getNumSamples(), laneRatio (lane));
            if (! shape.isActive())
                return;   // tout le son, sans fondu : jusqu'au bout du sample
            params->setProperty ("len", freeLengthChoice);
            params->setProperty ("lenms", (shape.length - shape.fade) / sr * 1000.0);
            params->setProperty ("release", shape.fade / sr * 1000.0);
            params->setProperty ("rcurve", lane.shape.curve * 100.0f);
        };

        if (lane.midi)
        {
            // Mode MIDI : les notes du clip donnent hauteur et duree (comme dans le plugin), plusieurs a la fois.
            params->setProperty ("mode", 1);
            params->setProperty ("voices", 1);
            params->setProperty ("len", fullLengthChoice);
            params->setProperty ("release", midiReleaseMs);
        }
        else if (lane.gateNotes)
        {
            // Notes de la duree du son, en Gate : la forme exacte de la piste ; la fin de la note MIDI (qui tombe
            // a la fin du release) coupe le son. Le son ne deborde pas de la note.
            params->setProperty ("mode", 1);
            params->setProperty ("voices", 0);
            setShape();
        }
        else
        {
            // One-shot : la forme complete, exactement comme la piste.
            params->setProperty ("mode", 0);
            params->setProperty ("voices", 0);
            setShape();
        }

        auto* patch = new juce::DynamicObject();
        patch->setProperty ("name", lane.name);
        patch->setProperty ("sample", sampleFile.getFullPathName());
        patch->setProperty ("colour", juce::Colour (lane.colour).withAlpha (1.0f).toString());
        patch->setProperty ("params", juce::var (params));

        // Recherche du son : le Dovaky Sampler continue comme la piste (type, style, mots, pack, similaires, favoris)
        auto* browse = new juce::DynamicObject();
        if (lane.category >= 0 && lane.category < numCategories)
            browse->setProperty ("category", juce::String (categoryInfo (lane.category).id));
        browse->setProperty ("style", lane.style);
        browse->setProperty ("filter", lane.filter);
        browse->setProperty ("samePack", lane.samePack);
        browse->setProperty ("favouritesOnly", lane.favouritesOnly);
        browse->setProperty ("similar", lane.similarRef != juce::File() ? lane.similarRef.getFullPathName() : juce::String());
        browse->setProperty ("recent", lane.recentChoice);
        browse->setProperty ("favourites", lane.favourites);
        browse->setProperty ("rootOnC", lane.midi || rootOnCFor (lane).ok);   // transpose deja calee sur C
        if (lane.libraryFile != juce::File())
            browse->setProperty ("libraryFile", lane.libraryFile.getFullPathName());
        patch->setProperty ("browse", juce::var (browse));
        return juce::var (patch);
    }

    juce::var samplerState (const LaneExport& lane, double bpm)
    {
        auto cents = [] (double v) { return std::round (v * 100.0) / 100.0; };
        auto* state = new juce::DynamicObject();
        state->setProperty ("source", lane.sample != nullptr ? lane.sample->file.getFullPathName() : juce::String());
        state->setProperty ("tune", cents (simplerSettings (lane, bpm).transpose));
        state->setProperty ("volume", cents (lane.volumeDb + lane.gainDb));
        return juce::var (state);
    }

    double gateLengthBeats (const LaneExport& lane, double bpm)
    {
        if (lane.shape.lengthBeats > 0.0)
            return lane.shape.lengthBeats;
        if (lane.shape.lengthMs > 0.0)
            return lane.shape.lengthMs / 1000.0 * bpm / 60.0;
        if (lane.sample == nullptr)
            return beatsPerStep;
        // Tout le sample depuis son debut, a la vitesse jouee (pitch compris)
        const double sr = lane.sample->sampleRate;
        const int frames = lane.sample->buffer.getNumSamples();
        const auto shape = makeVoiceShape (lane.shape, bpm, sr, sr, frames, laneRatio (lane));
        return juce::jmax (0.0, (frames - shape.start) / sr / laneRatio (lane)) * bpm / 60.0;
    }

    void applyGateLengths (std::vector<NoteEvent>& notes, double lengthBeats, double clipBeats)
    {
        std::sort (notes.begin(), notes.end(), [] (const NoteEvent& a, const NoteEvent& b) { return a.startBeats < b.startBeats; });
        for (size_t i = 0; i < notes.size(); ++i)
        {
            const double limit = i + 1 < notes.size() ? notes[i + 1].startBeats : clipBeats;   // chaque coup coupe le precedent
            notes[i].durationBeats = juce::jmax (1.0e-3, juce::jmin (lengthBeats, limit - notes[i].startBeats));
        }
    }

    RootOnC rootOnCFor (const LaneExport& lane)
    {
        RootOnC r;
        if (! lane.rootOnC || lane.loop || lane.midi || lane.sample == nullptr || lane.detectedPitch < 0.0f)
            return r;
        // Hauteur jouee par le plugin : celle du sample + PITCH + accordage. La note MIDI la porte (arrondie),
        // et le Simpler (racine C3) est transpose pour que le sample sonne sur C : note n -> hauteur n.
        const double heard = lane.detectedPitch + lane.pitchSemitones + lane.tuneSemitones;
        int note = (int) std::round (heard);
        double transpose = simplerRootNote - lane.detectedPitch + (heard - note);
        // Transpose du Simpler : +/- 48 demi-tons ; au-dela, on decale la note d'une octave
        while (transpose > 48.0) { transpose -= 12.0; note += 12; }
        while (transpose < -48.0) { transpose += 12.0; note -= 12; }
        if (note < 0 || note > 127)
            return r;
        r.ok = true;
        r.note = note;
        r.transpose = (float) transpose;
        return r;
    }

    std::vector<NoteEvent> buildSliceNotes (const LaneExport& lane, float swing, int bars)
    {
        std::vector<NoteEvent> notes;
        if (lane.sample == nullptr || ! lane.sample->isLoop())
            return notes;
        const int steps = (int) lane.loopSteps.size();
        const int slices = juce::jmax (1, lane.sample->numSlices());
        const double end = laneLengthBeats (lane, bars);
        for (int k = 0; k < steps; ++k)
        {
            if (lane.loopSteps[(size_t) k] == stepOff)
                continue;
            NoteEvent n;
            n.pitch = juce::jlimit (0, 127, firstSliceNote + k % slices);
            n.startBeats = stepStartBeats (k, swing);
            // La tranche joue jusqu'au 1/16 suivant (swing compris) : un 1/16 mute la coupe.
            const double next = k + 1 < steps ? stepStartBeats (k + 1, swing) : end;
            n.durationBeats = juce::jmax (1.0e-3, next - n.startBeats);
            n.velocity = 127;
            notes.push_back (n);
        }
        return notes;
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
        const int loopLength = (int) std::round (laneLengthBeats (lane, bars) * samplesPerBeat);

        juce::AudioBuffer<float> loop (2, juce::jmax (1, loopLength));
        loop.clear();

        if (lane.sample == nullptr || ! lane.hasHits (bars))
            return loop;

        const auto shape = laneShape (lane, bpm, sampleRate);

        const double increment = lane.sample->sampleRate / sampleRate * laneRatio (lane);
        double slowest = increment;   // mode MIDI : la note la plus grave joue le sample le plus lentement
        for (const auto& n : lane.midiNotes)
            slowest = juce::jmin (slowest, lane.sample->sampleRate / sampleRate
                                             * pitchToRatio ((float) n.pitch - lane.midiRoot + (float) lane.pitchSemitones));
        const int tail = (int) std::ceil (lane.sample->buffer.getNumSamples() / juce::jmax (0.01, slowest)) + 16;

        juce::AudioBuffer<float> work (2, loopLength + tail);
        work.clear();

        LaneEngine engine;
        int cursor = 0;
        const float levelGain = (withVolume ? decibelsToGain (lane.volumeDb) : 1.0f) * std::pow (10.0f, lane.gainDb / 20.0f);
        if (lane.loop && lane.sample->isLoop())
        {
            // Mode loop : la tranche k de la boucle sur chaque pas joue, coupure sur chaque pas mute,
            // exactement comme dans le plugin.
            for (int k = 0; k < (int) lane.loopSteps.size(); ++k)
            {
                const int at = juce::jlimit (0, loopLength - 1, (int) std::round (stepStartBeats (k, swing) * samplesPerBeat));
                engine.render (work, cursor, at - cursor);
                cursor = at;
                if (lane.loopSteps[(size_t) k] != stepOff)
                    engine.trigger (lane.sample, increment, levelGain, sampleRate, loopSliceShape (*lane.sample, k, sampleRate));
                else
                    engine.release (sampleRate);
            }
            // Au tour suivant, la tranche 0 coupe ce qui joue encore : seul le fondu deborde.
            engine.render (work, cursor, loopLength - cursor);
            cursor = loopLength;
            engine.release (sampleRate);
        }
        else if (lane.midi)
        {
            // Mode MIDI : polyphonique, chaque note tient jusqu'a sa fin (puis 8 ms de relache)
            struct Ev { int at; bool on; int note; float velocity; };
            std::vector<Ev> evs;
            for (const auto& n : lane.midiNotes)
            {
                evs.push_back ({ (int) std::round (n.startBeats * samplesPerBeat), true, n.pitch, (float) n.velocity / 127.0f });
                evs.push_back ({ (int) std::round ((n.startBeats + n.durationBeats) * samplesPerBeat), false, n.pitch, 0.0f });
            }
            std::stable_sort (evs.begin(), evs.end(), [] (const Ev& a, const Ev& b) { return a.at != b.at ? a.at < b.at : (! a.on && b.on); });
            const auto oneShot = laneShape (lane, bpm, sampleRate);
            for (const auto& ev : evs)
            {
                const int at = juce::jlimit (0, loopLength, ev.at);
                engine.render (work, cursor, at - cursor);
                cursor = at;
                if (! ev.on)
                {
                    engine.releaseNote (ev.note, sampleRate);
                    continue;
                }
                const double inc = lane.sample->sampleRate / sampleRate
                                 * pitchToRatio ((float) ev.note - lane.midiRoot + (float) lane.pitchSemitones);
                VoiceShape held;
                held.start = oneShot.start;
                held.fadeIn = oneShot.fadeIn;
                engine.triggerNote (ev.note, lane.sample, inc, levelGain * ev.velocity, sampleRate, held);
            }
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
            if (buildup && (original.loop || original.midi))
                continue;   // le build-up ne concerne que les pistes one-shot
            const double laneClip = buildup ? clipBeats : laneLengthBeats (original, request.bars);
            const auto role = buildup ? buildUpRole (request, laneIndex) : BuildUpRole::keep;

            const auto& lane = original;
            auto notes = buildup ? buildUpNotes (lane, role, request.swing, request.bars, request.buildupBars)
                       : lane.midi ? buildMidiLaneNotes (lane)
                       : (lane.loop ? buildSliceNotes (lane, request.swing, request.bars)
                                    : buildNotes (lane.steps, lane.pitchSemitones, request.swing, request.bars));
            if (! lane.loop && ! lane.midi && lane.gateNotes && lane.sample != nullptr)
                applyGateLengths (notes, gateLengthBeats (lane, request.bpm), laneClip);
            // Racine sur C : les notes (fichier MIDI et clip) portent la hauteur reelle du son
            const auto root = rootOnCFor (lane);
            if (root.ok)
                for (auto& n : notes)
                    n.pitch = juce::jlimit (0, 127, n.pitch - (simplerRootNote + lane.pitchSemitones) + root.note);

            // Le sample d'origine, jamais modifie : debut, fin, fondus, hauteur et tranches sont des reglages du Simpler.
            juce::File sampleCopy;
            if (lane.sample != nullptr && lane.sample->file.existsAsFile())
            {
                const auto& src = lane.sample->file;
                sampleCopy = result.folder.getChildFile (safeFileName (lane.name + " - " + src.getFileName()));
                if (! src.copyFileTo (sampleCopy))
                {
                    result.error = juce::String ("Cannot copy ") + src.getFullPathName();
                    return result;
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

            const bool drop = request.dropToken.isNotEmpty();
            const auto dragName = lane.name + " " + request.dropToken;   // le clip depose dans Ableton porte ce nom
            {
                const auto midiFile = result.folder.getChildFile (safeFileName (drop ? dragName + ".mid"
                                                                                      : lane.name + (buildup ? " (build-up).mid" : ".mid")));
                if (! writeMidiFile (midiFile, notes, request.bpm, drop ? dragName : lane.name, laneClip))
                {
                    result.error = juce::String ("Cannot write ") + midiFile.getFullPathName();
                    return result;
                }
                result.midiFiles.add (midiFile);
                if (drop)
                    result.dragFile = midiFile;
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
                if (lane.linkSampler.isNotEmpty())
                    link->setProperty ("sampler", lane.linkSampler);
                if (lane.linkState.isObject())
                    link->setProperty ("state", lane.linkState);
                t->setProperty ("link", juce::var (link));
            }
            t->setProperty ("lengthBeats", laneClip);
            t->setProperty ("volumeDb", lane.volumeDb);
            t->setProperty ("gainDb", lane.gainDb);
            auto simplerNotes = notes;   // dans Ableton, la hauteur est dans le Simpler : notes sur la note de base
            if (! lane.loop && ! lane.midi && ! root.ok)
                for (auto& n : simplerNotes)
                    n.pitch = juce::jlimit (0, 127, n.pitch - lane.pitchSemitones);
            t->setProperty ("notes", notesToVar (simplerNotes));
            if (lane.sample != nullptr)
            {
                const auto st = simplerSettings (lane, request.bpm);
                auto* simpler = new juce::DynamicObject();
                simpler->setProperty ("mode", st.slicing ? "slicing" : (st.classic ? "classic" : "one-shot"));
                simpler->setProperty ("transpose", st.transpose);
                if (st.slicing)
                {
                    juce::Array<juce::var> slices;
                    for (int f : st.slices)
                        slices.add (f);
                    simpler->setProperty ("slices", slices);
                    simpler->setProperty ("firstNote", firstSliceNote);
                }
                else
                {
                    simpler->setProperty ("start", st.startFrame);
                    simpler->setProperty ("end", st.endFrame);
                    simpler->setProperty ("attackMs", st.attackMs);
                    simpler->setProperty ("fadeOutMs", st.fadeOutMs);
                    if (st.classic)
                        simpler->setProperty ("releaseMs", st.releaseMs);
                }
                t->setProperty ("simpler", juce::var (simpler));
                // Dovaky Sampler a la place du Simpler (le Simpler reste le repli si le plugin manque)
                if (lane.useSampler && ! lane.loop && sampleCopy.existsAsFile())
                {
                    t->setProperty ("instrument", "sampler");
                    t->setProperty ("sampler", samplerPatch (lane, request.bpm, sampleCopy));
                    t->setProperty ("state", samplerState (lane, request.bpm));
                }
            }
            if (lane.loop && ! buildup)
            {
                // La boucle d'origine en clip audio (le Simpler en Slicing reste le repli des vieilles versions de Live).
                const auto audio = audioLoopFor (lane, request.swing, request.bars);
                if (audio.ok)
                {
                    auto* a = new juce::DynamicObject();
                    a->setProperty ("loopBeats", audio.clipBeats);
                    a->setProperty ("seconds", lane.sample->lengthSeconds());
                    a->setProperty ("gainDb", lane.volumeDb + lane.gainDb);
                    a->setProperty ("pitch", lane.pitchSemitones);
                    juce::Array<juce::var> mutes;
                    for (auto& m : audio.mutes)
                        mutes.add (juce::Array<juce::var> { m.first, m.second });
                    a->setProperty ("mutes", mutes);
                    t->setProperty ("audio", juce::var (a));
                    if (drop)
                    {
                        // La boucle d'origine se glisse telle quelle : Ableton en fait un clip audio
                        const auto loopCopy = result.folder.getChildFile (safeFileName (dragName + lane.sample->file.getFileExtension()));
                        if (lane.sample->file.copyFileTo (loopCopy))
                            result.dragFile = loopCopy;
                    }
                }
                else
                {
                    t->setProperty ("audioNote", "the mutes change from one repeat of the loop to the next: loop kept in a Simpler");
                }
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
            if (request.dropToken.isNotEmpty())
            {
                job->setProperty ("mode", "drop");
                job->setProperty ("token", request.dropToken);
                job->setProperty ("created", now.toMilliseconds() / 1000.0);
            }
            else if (! buildup)
                job->setProperty ("mode", request.updateLinked ? "update" : "new");
            job->setProperty ("tracks", tracks);

            if (! request.jobsDir.createDirectory())
            {
                result.error = juce::String ("Cannot create ") + request.jobsDir.getFullPathName();
                return result;
            }

            // Ecriture atomique : le script Ableton ne lit que les .json complets.
            const auto tmp = request.jobsDir.getChildFile (result.jobId + ".tmp");
            result.jobFile = request.jobsDir.getChildFile (result.jobId + (request.dropToken.isNotEmpty() ? ".drop" : ".json"));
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
