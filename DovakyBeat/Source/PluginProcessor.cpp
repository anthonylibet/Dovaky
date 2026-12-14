#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Patterns.h"
#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        /** C1 (36) = piste 1, C#1 = piste 2... F#1 (42) = piste 7. */
        int laneForMidiNote (int note)
        {
            const int lane = note - firstLaneMidiNote;
            return lane >= 0 && lane < numLanes ? lane : -1;
        }

        long long floorDiv (double value, double step) { return (long long) std::floor (value / step); }

        int wrapStep (long long k, int patternSteps) { return (int) (((k % patternSteps) + patternSteps) % patternSteps); }
    }

    DovakyBeatProcessor::DovakyBeatProcessor()
        : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "PARAMS", createLayout())
    {
        formats.registerBasicFormats();

        for (int l = 0; l < numLanes; ++l)
        {
            volumeParams[(size_t) l] = apvts.getRawParameterValue (paramId (l, "vol"));
            pitchParams[(size_t) l]  = apvts.getRawParameterValue (paramId (l, "pitch"));
            muteParams[(size_t) l]   = apvts.getRawParameterValue (paramId (l, "mute"));
            soloParams[(size_t) l]   = apvts.getRawParameterValue (paramId (l, "solo"));
            lenParams[(size_t) l]    = apvts.getRawParameterValue (paramId (l, "len"));
            fadeParams[(size_t) l]   = apvts.getRawParameterValue (paramId (l, "fade"));
            lenMsParams[(size_t) l]  = apvts.getRawParameterValue (paramId (l, "lenms"));
            startParams[(size_t) l]  = apvts.getRawParameterValue (paramId (l, "start"));
            curveParams[(size_t) l]  = apvts.getRawParameterValue (paramId (l, "fcurve"));
            attackParams[(size_t) l] = apvts.getRawParameterValue (paramId (l, "attack"));
            tuneParams[(size_t) l]   = apvts.getRawParameterValue (paramId (l, "tune"));
            tuneShifts[(size_t) l] = 0.0f;
            for (auto& s : loopSteps[(size_t) l])
                s = 1;
        }
        keyParam = apvts.getRawParameterValue ("key");
        normalizeParam = apvts.getRawParameterValue ("normalize");
        recentParam = apvts.getRawParameterValue ("recent");
        swingParam = apvts.getRawParameterValue ("swing");
        lengthParam = apvts.getRawParameterValue ("length");

        static std::once_flag coloursLoaded;   // couleurs des types : une fois pour toutes les instances
        std::call_once (coloursLoaded, [this]
        {
            loadCategoryColours (database->getSettings());
        });

        for (int l = 0; l < numLanes; ++l)
        {
            auto& lane = lanes[(size_t) l];
            lane.category = defaultLaneCategory (l);
            lane.gateNotes = defaultGateNotes (lane.category);
            lane.rootOnC = defaultRootOnC (lane.category);
        }
        setPattern (defaultPattern());
        startTimer (250);
    }

    DovakyBeatProcessor::~DovakyBeatProcessor()
    {
        stopTimer();
    }

    juce::AudioProcessorValueTreeState::ParameterLayout DovakyBeatProcessor::createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;

        for (int l = 0; l < numLanes; ++l)
        {
            const auto name = "Track " + juce::String (l + 1);
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "vol"), 1 }, name + " Volume",
                juce::NormalisableRange<float> (-48.0f, 6.0f, 0.1f, 2.0f), defaultLaneVolumeDb (l),
                juce::AudioParameterFloatAttributes().withLabel ("dB")));
            layout.add (std::make_unique<juce::AudioParameterInt> (
                juce::ParameterID { paramId (l, "pitch"), 1 }, name + " Pitch", -12, 12, 0,
                juce::AudioParameterIntAttributes().withLabel ("st")));
            layout.add (std::make_unique<juce::AudioParameterBool> (
                juce::ParameterID { paramId (l, "mute"), 1 }, name + " Mute", false));
            layout.add (std::make_unique<juce::AudioParameterBool> (
                juce::ParameterID { paramId (l, "solo"), 7 }, name + " Solo", false));

            juce::StringArray lengths;
            for (int c = 0; c < numLengthChoices; ++c)
                lengths.add (juce::String::fromUTF8 (lengthChoiceName (c)));
            layout.add (std::make_unique<juce::AudioParameterChoice> (
                juce::ParameterID { paramId (l, "len"), 2 }, name + " Length", lengths, fullLengthChoice));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "fade"), 2 }, name + " Fade",
                juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("%")));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "lenms"), 3 }, name + " Free length",
                juce::NormalisableRange<float> (5.0f, 4000.0f, 1.0f, 0.35f), 250.0f,
                juce::AudioParameterFloatAttributes().withLabel ("ms")));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "start"), 3 }, name + " Start",
                juce::NormalisableRange<float> (0.0f, 1000.0f, 0.1f, 0.35f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("ms")));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "fcurve"), 6 }, name + " Fade curve",
                juce::NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (l, "attack"), 6 }, name + " Attack",
                juce::NormalisableRange<float> (0.0f, 1000.0f, 0.1f, 0.35f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("ms")));
            layout.add (std::make_unique<juce::AudioParameterBool> (
                juce::ParameterID { paramId (l, "tune"), 4 }, name + " Tune", false));
        }

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "key", 4 }, "Key", keyChoiceNames(), 0));

        layout.add (std::make_unique<juce::AudioParameterBool> (
            juce::ParameterID { "normalize", 5 }, "Normalize", true));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "recent", 7 }, "Recent sounds", recentChoiceNames(), 0));

        layout.add (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID { "length", 2 }, "Pattern length",
            juce::StringArray { "1 bar", "2 bars", "4 bars" }, 0));

        layout.add (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID { "swing", 1 }, "Swing",
            juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f), 0.0f,
            juce::AudioParameterFloatAttributes().withLabel ("%")));

        return layout;
    }

    void DovakyBeatProcessor::prepareToPlay (double sampleRate, int)
    {
        currentSampleRate = sampleRate;
        for (auto& lane : lanes)
            lane.engine.reset();
        for (auto& f : fx)
        {
            f.engine.reset();
            f.lastCycle = std::numeric_limits<long long>::min();
        }
        lastTriggeredStep = std::numeric_limits<long long>::min();
        lastBlockEndPpq = -1.0;
        lastLaneBlockEndPpq = -1.0;
    }

    bool DovakyBeatProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
    }

    void DovakyBeatProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        const int numSamples = buffer.getNumSamples();

        // --- Etat des pistes pour ce bloc
        std::array<SampleData::Ptr, numLanes> samples;
        std::array<double, numLanes> increments {};
        std::array<float, numLanes> gains {};
        std::array<bool, numLanes> muted {};
        std::array<VoiceShape, numLanes> shapes {};
        std::array<bool, numLanes> loops {};
        std::array<MidiClip::Ptr, numLanes> clips;   // mode MIDI
        std::array<int, numLanes> loopLengths {};    // mode loop : longueur de la grille de mutes (pas)
        const double blockBpm = hostBpm.load();

        const bool normalize = normalizeParam->load() > 0.5f;
        bool anySolo = false;   // une piste en solo coupe toutes celles qui ne le sont pas
        for (auto* p : soloParams)
            anySolo = anySolo || p->load() > 0.5f;
        for (int l = 0; l < numLanes; ++l)
        {
            auto& lane = lanes[(size_t) l];
            const int mode = lane.mode.load();
            {
                const juce::SpinLock::ScopedLockType sl (lane.lock);
                samples[(size_t) l] = lane.current;
                if (mode == modeMidi && samples[(size_t) l] != nullptr)
                    clips[(size_t) l] = lane.midiClip;
            }
            if (clips[(size_t) l].get() != lane.lastClip)
            {
                if (lane.lastClip != nullptr)
                    lane.engine.release (currentSampleRate);   // clip edite ou remplace : pas de note qui reste en l'air
                lane.lastClip = clips[(size_t) l].get();
            }
            loops[(size_t) l] = mode == modeLoop && samples[(size_t) l] != nullptr && samples[(size_t) l]->isLoop();
            if (loops[(size_t) l])
                loopLengths[(size_t) l] = juce::jlimit (stepsForBars (getPatternBars()), maxLaneSteps, samples[(size_t) l]->numSlices());
            if (samples[(size_t) l] != nullptr)
                increments[(size_t) l] = samples[(size_t) l]->sampleRate / currentSampleRate
                                         * pitchToRatio (pitchParams[(size_t) l]->load() + tuneShifts[(size_t) l].load());
            if (samples[(size_t) l] != nullptr)
                shapes[(size_t) l] = makeVoiceShape (getShapeSettings (l), blockBpm, currentSampleRate,
                                                     samples[(size_t) l]->sampleRate,
                                                     samples[(size_t) l]->buffer.getNumSamples(), increments[(size_t) l]);
            gains[(size_t) l] = decibelsToGain (volumeParams[(size_t) l]->load());
            if (normalize && samples[(size_t) l] != nullptr)
                gains[(size_t) l] *= std::pow (10.0f, samples[(size_t) l]->normalizeGainDb() / 20.0f);
            muted[(size_t) l] = muteParams[(size_t) l]->load() > 0.5f || (anySolo && soloParams[(size_t) l]->load() < 0.5f);
        }

        // --- Evenements du bloc : (position, piste, velocite)
        // velocity 0 : arret (tranche de boucle mutee, ou note-off en mode MIDI) ; slice : tranche a jouer en mode loop ;
        // note >= 0 : note MIDI (mode MIDI)
        struct Event { int offset; int lane; float velocity; long long slice; int note; };
        std::array<Event, 1024> events;
        int numEvents = 0;
        auto addEvent = [&] (int offset, int lane, float velocity, long long slice = 0, int note = -1)
        {
            if (numEvents < (int) events.size())
                events[(size_t) numEvents++] = { juce::jlimit (0, juce::jmax (0, numSamples - 1), offset), lane, velocity, slice, note };
        };

        for (const auto metadata : midi)
        {
            const auto msg = metadata.getMessage();
            if (msg.isNoteOn())
                if (const auto lane = laneForMidiNote (msg.getNoteNumber()); lane >= 0)
                    addEvent (metadata.samplePosition, lane, msg.getFloatVelocity());
        }
        midi.clear();

        for (int l = 0; l < numLanes; ++l)
        {
            // Editeur MIDI : une note a ecouter, relachee ~0,35 s plus tard
            auto& lane = lanes[(size_t) l];
            if (const int note = lane.previewNoteRequest.exchange (-1); note >= 0)
            {
                if (lane.previewNoteOn >= 0)
                    addEvent (0, l, 0.0f, -1, lane.previewNoteOn);
                addEvent (0, l, (float) normalVelocity / 127.0f, -1, note);
                lane.previewNoteOn = note;
                lane.previewNoteSamplesLeft = (int) (0.35 * currentSampleRate);
            }
            else if (lane.previewNoteOn >= 0)
            {
                if (lane.previewNoteSamplesLeft < numSamples)
                {
                    addEvent (lane.previewNoteSamplesLeft, l, 0.0f, -1, lane.previewNoteOn);
                    lane.previewNoteOn = -1;
                }
                else
                    lane.previewNoteSamplesLeft -= numSamples;
            }
        }

        for (int l = 0; l < numLanes; ++l)
            if (lanes[(size_t) l].previewRequest.exchange (false))
            {
                if (clips[(size_t) l] != nullptr && ! clips[(size_t) l]->notes.empty())
                    addEvent (0, l, (float) normalVelocity / 127.0f, -1, clips[(size_t) l]->notes.front().note);   // 1re note du clip
                else
                    addEvent (0, l, (float) normalVelocity / 127.0f);
            }

        // --- Sequenceur cale sur la tete de lecture de l'hote
        bool playing = false;
        double ppq = 0.0, bpm = hostBpm.load();
        if (auto* head = getPlayHead())
        {
            if (const auto pos = head->getPosition())
            {
                if (const auto b = pos->getBpm())
                    bpm = *b;
                if (const auto p = pos->getPpqPosition())
                {
                    ppq = *p;
                    playing = pos->getIsPlaying();
                }
            }
        }
        hostBpm = bpm;
        hostPlaying = playing;

        // Une boucle joue tant qu'on ne la coupe pas : mute ou arret du transport = fondu de 3 ms tout de suite
        // (un one-shot, lui, finit son son).
        const bool jumped = playing && (lastLaneBlockEndPpq < 0.0 || std::abs (ppq - lastLaneBlockEndPpq) > 1.0e-3);
        for (int l = 0; l < numLanes; ++l)
        {
            const int mode = lanes[(size_t) l].mode.load();
            if (mode != modeShot && (muted[(size_t) l] || (wasPlaying && ! playing) || (mode == modeMidi && jumped && wasPlaying)))
                lanes[(size_t) l].engine.release (currentSampleRate);   // notes MIDI : un saut laisserait des notes sans fin
        }
        wasPlaying = playing;

        if (playing && bpm > 0.0 && numSamples > 0)
        {
            const double samplesPerBeat = currentSampleRate * 60.0 / bpm;
            const double ppqEnd = ppq + numSamples / samplesPerBeat;
            const double swing = swingParam->load() / 100.0;
            const int patternSteps = stepsForBars (getPatternBars());
            constexpr double tolerance = 1.0e-4;

            for (long long k = floorDiv (ppq, beatsPerStep) - 1; k <= floorDiv (ppqEnd, beatsPerStep) + 1; ++k)
            {
                const double t = stepStartBeats (k, swing);
                if (t < ppq - tolerance || t >= ppqEnd - tolerance || k == lastTriggeredStep)
                    continue;

                lastTriggeredStep = k;
                const int offset = (int) std::round (juce::jmax (0.0, t - ppq) * samplesPerBeat);
                const int step = wrapStep (k, patternSteps);

                for (int l = 0; l < numLanes; ++l)
                {
                    if (loops[(size_t) l])
                    {
                        // Tranche k de la boucle (position dans le morceau) ou arret si le pas est mute ; la grille de
                        // mutes fait la longueur de la boucle (ou du motif, s'il est plus long).
                        const int mutes = wrapStep (k, loopLengths[(size_t) l]);
                        addEvent (offset, l, loopSteps[(size_t) l][(size_t) mutes].load() != 0 ? 1.0f : 0.0f, k);
                        continue;
                    }
                    if (clips[(size_t) l] != nullptr)
                        continue;   // mode MIDI : les notes du clip, plus bas
                    const auto s = steps[(size_t) l][(size_t) step].load();
                    if (s != stepOff)
                        addEvent (offset, l, (float) velocityForStep (s) / 127.0f);
                }
            }

            // Mode MIDI : le clip boucle sur sa propre longueur, quel que soit le motif.
            for (int l = 0; l < numLanes; ++l)
            {
                const auto& clip = clips[(size_t) l];
                if (clip == nullptr || clip->lengthBeats <= 0.0)
                    continue;
                const double length = clip->lengthBeats;
                for (long long c = (long long) std::floor (ppq / length); c <= (long long) std::floor (ppqEnd / length); ++c)
                {
                    const double base = (double) c * length;
                    for (const auto& n : clip->notes)
                    {
                        const double on = base + n.start;
                        const double off = base + juce::jmin (n.start + n.length, length);
                        if (off >= ppq - tolerance && off < ppqEnd - tolerance)
                            addEvent ((int) std::round (juce::jmax (0.0, off - ppq) * samplesPerBeat), l, 0.0f, -1, n.note);
                        if (on >= ppq - tolerance && on < ppqEnd - tolerance)
                            addEvent ((int) std::round (juce::jmax (0.0, on - ppq) * samplesPerBeat), l, (float) n.velocity / 127.0f, -1, n.note);
                    }
                }
            }

            playStep = wrapStep (floorDiv (ppq, beatsPerStep), patternSteps);
            lastLaneBlockEndPpq = ppqEnd;
        }
        else
        {
            playStep = -1;
            lastTriggeredStep = std::numeric_limits<long long>::min();
            lastLaneBlockEndPpq = -1.0;
        }

        // --- Rendu, decoupe aux positions des evenements
        // A la meme position, les note-off d'abord (une note rejouee a la suite d'elle-meme)
        std::stable_sort (events.begin(), events.begin() + numEvents,
                          [] (const Event& a, const Event& b) { return a.offset != b.offset ? a.offset < b.offset
                                                                                           : (a.velocity <= 0.0f && b.velocity > 0.0f); });

        int cursor = 0;
        for (int e = 0; e < numEvents; ++e)
        {
            const auto& ev = events[(size_t) e];
            for (auto& lane : lanes)
                lane.engine.render (buffer, cursor, ev.offset - cursor);
            cursor = ev.offset;

            const auto l = (size_t) ev.lane;
            if (ev.note >= 0)
            {
                // Mode MIDI : le sample (cale sur C) joue a la hauteur de la note, polyphonique.
                if (ev.velocity <= 0.0f)
                    lanes[l].engine.releaseNote (ev.note, currentSampleRate);
                else if (! muted[l] && samples[l] != nullptr)
                {
                    const float shift = (float) ev.note - lanes[l].midiRoot.load() + pitchParams[l]->load();
                    const double increment = samples[l]->sampleRate / currentSampleRate * pitchToRatio (shift);
                    auto shape = makeVoiceShape (getShapeSettings (ev.lane), blockBpm, currentSampleRate, samples[l]->sampleRate,
                                                 samples[l]->buffer.getNumSamples(), increment);
                    VoiceShape held;   // la note tient le son : debut et attaque du shape, la fin vient du note-off
                    held.start = shape.start;
                    held.fadeIn = shape.fadeIn;
                    lanes[l].engine.triggerNote (ev.note, samples[l], increment, gains[l] * ev.velocity, currentSampleRate, held);
                }
                continue;
            }
            if (ev.velocity <= 0.0f)
                lanes[l].engine.release (currentSampleRate);
            else if (! muted[l] && samples[l] != nullptr)
                lanes[l].engine.trigger (samples[l], increments[l], gains[l] * ev.velocity, currentSampleRate,
                                         loops[l] ? loopSliceShape (*samples[l], ev.slice, currentSampleRate) : shapes[l]);
        }
        for (auto& lane : lanes)
            lane.engine.render (buffer, cursor, numSamples - cursor);

        processFx (buffer, playing, ppq, bpm, anySolo);
    }

    void DovakyBeatProcessor::processFx (juce::AudioBuffer<float>& buffer, bool playing, double ppq, double bpm, bool muteAll)
    {
        const int numSamples = buffer.getNumSamples();
        const bool normalize = normalizeParam->load() > 0.5f;
        const int patternSteps = stepsForBars (getPatternBars());
        const bool valid = playing && bpm > 0.0 && numSamples > 0;
        const double samplesPerBeat = valid ? currentSampleRate * 60.0 / bpm : 1.0;
        const double ppqEnd = ppq + numSamples / samplesPerBeat;
        // Lecture qui demarre ou saut de la tete de lecture : un FX deja commence repart au bon endroit.
        const bool jumped = valid && (lastBlockEndPpq < 0.0 || std::abs (ppq - lastBlockEndPpq) > 1.0e-3);
        lastBlockEndPpq = valid ? ppqEnd : -1.0;
        playPpq = ppq;

        for (int slot = 0; slot < numFxSlots; ++slot)
        {
            auto& f = fx[(size_t) slot];
            const int type = fxSlotType (slot);
            SampleData::Ptr sample;
            {
                const juce::SpinLock::ScopedLockType sl (f.lock);
                sample = f.current;
            }
            float gain = decibelsToGain (f.volumeDb.load());
            if (normalize && sample != nullptr)
                gain *= std::pow (10.0f, sample->normalizeGainDb() / 20.0f);
            const double increment = sample != nullptr ? sample->sampleRate / currentSampleRate : 1.0;

            int cursor = 0;
            if (f.stopRequest.exchange (false))
            {
                f.engine.release (currentSampleRate);   // bouton stop de l'ecoute
                f.previewing = false;
            }
            if (f.previewRequest.exchange (false) && sample != nullptr)
            {
                f.engine.trigger (sample, increment, gain, currentSampleRate);
                f.previewing = true;
            }

            const bool active = valid && f.enabled.load() && ! muteAll && sample != nullptr;
            if (! active)
            {
                if (fxWasActive[(size_t) slot])
                    f.engine.release (currentSampleRate);   // arret, FX coupe ou solo : fondu de 3 ms
                f.lastCycle = std::numeric_limits<long long>::min();
            }
            else
            {
                const auto t = fxTiming (type, f.position.load(), sample->lengthSeconds() * bpm / 60.0, patternSteps);
                const long long first = (long long) std::floor ((ppq - t.start) / t.cycle);
                if (jumped || ! fxWasActive[(size_t) slot])
                {
                    const double phase = ppq - (first * t.cycle + t.start);   // [0, cycle)
                    if (phase > 1.0e-6 && phase < t.length && f.lastCycle != first)
                    {
                        VoiceShape shape;
                        shape.start = (int) (phase * 60.0 / bpm * sample->sampleRate);
                        f.engine.trigger (sample, increment, gain, currentSampleRate, shape);
                        f.lastCycle = first;
                        f.previewing = false;
                    }
                }
                for (long long c = first; c <= first + 1; ++c)
                {
                    const double at = c * t.cycle + t.start;
                    if (at < ppq - 1.0e-9 || at >= ppqEnd || c == f.lastCycle)
                        continue;
                    const int offset = juce::jlimit (0, numSamples - 1, (int) std::round ((at - ppq) * samplesPerBeat));
                    f.engine.render (buffer, cursor, offset - cursor);
                    cursor = offset;
                    f.engine.trigger (sample, increment, gain, currentSampleRate);
                    f.lastCycle = c;
                    f.previewing = false;
                }
            }
            fxWasActive[(size_t) slot] = active;
            f.engine.render (buffer, cursor, numSamples - cursor);
            if (! f.engine.isPlaying())
                f.previewing = false;
        }
    }

    //== Section FX (thread message) ==============================================
    SampleData::Ptr DovakyBeatProcessor::getFxSample (int slot) const
    {
        const juce::SpinLock::ScopedLockType sl (fx[(size_t) slot].lock);
        return fx[(size_t) slot].current;
    }

    bool DovakyBeatProcessor::loadFx (int slot, const juce::File& file)
    {
        if (slot < 0 || slot >= numFxSlots)
            return false;
        auto data = SampleData::load (file, formats, 40.0);
        if (data == nullptr)
            return false;
        pool.add (data);
        auto& f = fx[(size_t) slot];
        {
            const juce::SpinLock::ScopedLockType sl (f.lock);
            f.current = data;
        }
        const bool first = f.file == juce::File();
        f.file = file;
        if (first)
            f.enabled = true;   // premier son choisi : l'emplacement s'allume
        sendChangeMessage();
        return true;
    }

    juce::Array<juce::File> DovakyBeatProcessor::fxCandidates (int slot, bool allTypes) const
    {
        double minSeconds = 0.0, maxSeconds = 0.0;
        fxSecondsRange (fxLengthBarsForChoice (fx[(size_t) slot].lengthChoice), hostBpm.load(), minSeconds, maxSeconds);
        const int type = allTypes ? -1 : fxSlotType (slot);
        const auto& style = fx[(size_t) slot].style;
        auto list = database->getFxFiles (type, style, minSeconds, maxSeconds, {}, getRecentCutoff());
        if (list.isEmpty() && getRecentCutoff() > 0)   // aucun FX recent : tous
            list = database->getFxFiles (type, style, minSeconds, maxSeconds);
        return list;
    }

    void DovakyBeatProcessor::stepFx (int slot, int delta)
    {
        const auto list = fxCandidates (slot);
        if (list.isEmpty())
        {
            setStatus (juce::String ("No ") + fxTypeName (fxSlotType (slot)) + " found with this length and style.");
            return;
        }
        const int current = list.indexOf (fx[(size_t) slot].file);
        const int next = current < 0 ? (delta >= 0 ? 0 : list.size() - 1)
                                     : ((current + delta) % list.size() + list.size()) % list.size();
        loadFx (slot, list[next]);
    }

    void DovakyBeatProcessor::randomFx (int slot)
    {
        const auto list = fxCandidates (slot);
        if (list.isEmpty())
        {
            setStatus (juce::String ("No ") + fxTypeName (fxSlotType (slot)) + " found with this length and style.");
            return;
        }
        const auto now = juce::Time::currentTimeMillis();
        const auto dates = database->getAddedDates (list);
        std::vector<double> weights (dates.size(), 1.0);
        for (size_t i = 0; i < dates.size(); ++i)
            weights[i] = recencyWeight (now, dates[i]);
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            int index = pickWeighted (weights, list.indexOf (fx[(size_t) slot].file), random);
            if (index < 0)
                index = random.nextInt (list.size());
            if (loadFx (slot, list[index]))
                return;
            weights[(size_t) index] = 0.0;
        }
    }

    FxTiming DovakyBeatProcessor::getFxTiming (int slot) const
    {
        const auto sample = getFxSample (slot);
        const double bpm = juce::jmax (1.0, hostBpm.load());
        return fxTiming (fxSlotType (slot), fx[(size_t) slot].position.load(), sample != nullptr ? sample->lengthSeconds() * bpm / 60.0 : 0.0,
                         stepsForBars (getPatternBars()));
    }

    //==============================================================================
    void DovakyBeatProcessor::setStep (int lane, int step, uint8_t value)
    {
        if (lane >= 0 && lane < numLanes && step >= 0 && step < numSteps)
            steps[(size_t) lane][(size_t) step] = value;
    }

    Pattern DovakyBeatProcessor::getPattern() const
    {
        Pattern p {};
        for (int l = 0; l < numLanes; ++l)
            for (int s = 0; s < numSteps; ++s)
                p[(size_t) l][(size_t) s] = getStep (l, s);
        return p;
    }

    void DovakyBeatProcessor::setPattern (const Pattern& p)
    {
        for (int l = 0; l < numLanes; ++l)
            for (int s = 0; s < numSteps; ++s)
                setStep (l, s, p[(size_t) l][(size_t) s]);
    }

    void DovakyBeatProcessor::copyBarToAll (int sourceBar)
    {
        sourceBar = juce::jlimit (0, numBars - 1, sourceBar);
        for (int l = 0; l < numLanes; ++l)
            for (int bar = 0; bar < numBars; ++bar)
                if (bar != sourceBar)
                    for (int s = 0; s < stepsPerBar; ++s)
                    {
                        setStep (l, bar * stepsPerBar + s, getStep (l, sourceBar * stepsPerBar + s));
                        setLoopStep (l, bar * stepsPerBar + s, getLoopStep (l, sourceBar * stepsPerBar + s));
                    }
    }

    void DovakyBeatProcessor::clearPattern()
    {
        setPattern (Pattern {});
        for (int l = 0; l < numLanes; ++l)   // boucles : plus aucune tranche mutee
            for (int s = 0; s < maxLaneSteps; ++s)
                setLoopStep (l, s, true);
    }

    void DovakyBeatProcessor::setLoopStep (int lane, int step, bool plays)
    {
        if (lane >= 0 && lane < numLanes && step >= 0 && step < maxLaneSteps)
            loopSteps[(size_t) lane][(size_t) step] = plays ? 1 : 0;
    }

    int DovakyBeatProcessor::getLanePlayStep (int lane) const
    {
        if (playStep.load() < 0)
            return -1;
        return wrapStep (floorDiv (playPpq.load(), beatsPerStep), getLaneSteps (lane));
    }

    int DovakyBeatProcessor::getLaneSteps (int lane) const
    {
        const int pattern = stepsForBars (getPatternBars());
        const auto mode = getLaneMode (lane);
        if (mode == modeMidi)
        {
            const auto clip = getMidiClip (lane);
            return clip != nullptr ? juce::jlimit (stepsPerBar, maxLaneSteps, (int) std::round (clip->lengthBeats / beatsPerStep)) : pattern;
        }
        if (mode == modeLoop)
        {
            // La boucle joue en entier, meme plus longue que le motif ; plus courte, elle se repete dans le motif.
            const auto s = getSample (lane);
            if (s != nullptr && s->isLoop())
                return juce::jlimit (pattern, maxLaneSteps, s->numSlices());
        }
        return pattern;
    }

    void DovakyBeatProcessor::setLaneMode (int lane, int mode)
    {
        if (lane < 0 || lane >= numLanes || mode < 0 || mode >= numLaneModes)
            return;
        auto& l = lanes[(size_t) lane];
        const int old = l.mode.load();
        if (old == mode)
            return;
        const bool wasLoop = old == modeLoop, loop = mode == modeLoop;
        l.modeFiles[wasLoop ? 1 : 0] = l.file;
        l.mode = mode;
        if (wasLoop != loop)
        {
            l.similarRef = juce::File();   // la reference etait de l'autre mode
            if (! loop && isLoopOnlyCategory (l.category))
            {
                // Drums / Tops n'existent qu'en boucle ; une piste MIDI devient une basse
                l.category = mode == modeMidi ? (int) catBass : defaultLaneCategory (lane);
                l.gateNotes = defaultGateNotes (l.category);
                l.rootOnC = defaultRootOnC (l.category);
            }
            l.style = styleToKeep (l.style, l.category, loop);
            const auto remembered = l.modeFiles[loop ? 1 : 0];
            if (remembered == juce::File() || ! loadSample (lane, remembered))
            {
                {
                    const juce::SpinLock::ScopedLockType sl (l.lock);
                    l.current = nullptr;   // pas de one-shot joue en boucle (ni l'inverse) en attendant
                }
                l.file = juce::File();
                randomSample (lane);
            }
        }
        updateMidiRoot (lane);
        refreshTuning();
        sendChangeMessage();
    }

    MidiClip::Ptr DovakyBeatProcessor::getMidiClip (int lane) const
    {
        const auto& l = lanes[(size_t) lane];
        const juce::SpinLock::ScopedLockType sl (l.lock);
        return l.midiClip;
    }

    void DovakyBeatProcessor::setMidiClip (int lane, MidiClip::Ptr clip, const juce::File& file)
    {
        if (lane < 0 || lane >= numLanes)
            return;
        auto& l = lanes[(size_t) lane];
        {
            const juce::SpinLock::ScopedLockType sl (l.lock);
            l.midiClip = clip;
        }
        l.midiFile = file;
        sendChangeMessage();
    }

    void DovakyBeatProcessor::applyMidiClip (int lane, MidiClip::Ptr clip, const juce::File& file)
    {
        if (lane < 0 || lane >= numLanes || clip == nullptr)
            return;
        setMidiClip (lane, clip, file);
        setLaneMode (lane, modeMidi);
        updateMidiRoot (lane);
    }

    bool DovakyBeatProcessor::loadMidi (int lane, const juce::File& file)
    {
        if (lane < 0 || lane >= numLanes)
            return false;
        juce::String error;
        auto clip = MidiClip::load (file, error);
        if (clip == nullptr)
        {
            setStatus (error);
            return false;
        }
        setMidiClip (lane, clip, file);
        setLaneMode (lane, modeMidi);
        updateMidiRoot (lane);
        setStatus (getLaneName (lane) + ": MIDI \"" + clip->name + "\" (" + juce::String (clip->bars()) + (clip->bars() > 1 ? " bars, " : " bar, ")
                   + juce::String ((int) clip->notes.size()) + " notes)" + (error.isNotEmpty() ? ". " + error : juce::String()));
        return true;
    }

    void DovakyBeatProcessor::updateMidiRoot (int lane)
    {
        auto& l = lanes[(size_t) lane];
        if (l.mode.load() != modeMidi)
            return;
        float root = -1.0f;
        if (const auto s = getSample (lane); s != nullptr)
            root = s->detectedPitch (isBassTuningCategory (l.category) || ! isTunableCategory (l.category));
        l.midiRootDetected = root >= 0.0f;
        l.midiRoot = l.midiRootDetected ? root : (float) simplerRootNote;
    }

    double DovakyBeatProcessor::getLoopBpm (int lane) const
    {
        const auto s = getSample (lane);
        return s != nullptr && s->isLoop() ? s->loopBpm : 0.0;
    }

    int DovakyBeatProcessor::getLoopBeats (int lane) const
    {
        const auto s = getSample (lane);
        return s != nullptr && s->isLoop() ? s->loopBeats : 0;
    }

    void DovakyBeatProcessor::randomizePattern()
    {
        auto p = getPattern();
        for (int l = 0; l < numLanes; ++l)
        {
            bool used = l < 3;
            for (auto v : p[(size_t) l])
                used = used || v != stepOff;
            if (used)
                p[(size_t) l] = randomLane (lanes[(size_t) l].category, random);
        }
        setPattern (p);
    }

    juce::String DovakyBeatProcessor::styleToKeep (const juce::String& style, int category, bool loops) const
    {
        // Le style suit le changement de type s'il y a des sons de ce style ; sinon sa famille ; sinon tous styles.
        if (style.isEmpty())
            return {};
        if (style.contains ("|"))   // plusieurs styles : on garde chacun (ou sa famille) s'il a des sons
        {
            juce::StringArray kept;
            for (auto& p : styleFilterParts (style))
                kept.add (styleToKeep (p, category, loops));
            return joinStyleFilter (kept);
        }
        if (! database->getFiles (category, style, {}, {}, loops).isEmpty())
            return style;
        if (! style.startsWith ("family:"))
        {
            const auto family = familyFilter (styleFamily (style));
            if (! database->getFiles (category, family, {}, {}, loops).isEmpty())
                return family;
        }
        return {};
    }

    void DovakyBeatProcessor::setCategory (int lane, int category)
    {
        if (lane < 0 || lane >= numLanes || category < 0 || category >= numCategories)
            return;
        auto& l = lanes[(size_t) lane];
        if (l.category == category)
            return;
        l.category = category;
        l.gateNotes = defaultGateNotes (category);   // nouveau type : ses reglages d'export par defaut
        l.rootOnC = defaultRootOnC (category);
        l.similarRef = juce::File();
        l.style = styleToKeep (l.style, category, l.isLoop());
        randomSample (lane);
        updateMidiRoot (lane);
        refreshTuning();
        sendChangeMessage();
    }

    //==============================================================================
    bool DovakyBeatProcessor::loadSample (int lane, const juce::File& file)
    {
        if (lane < 0 || lane >= numLanes)
            return false;

        auto& lc = lanes[(size_t) lane];
        const bool loop = lc.isLoop();
        auto data = SampleData::load (file, formats, loop ? 40.0 : 20.0);
        if (data == nullptr)
            return false;
        if (loop)
        {
            // Tempo : base (Splice / nom / duree), sinon deduit ici (fichier glisse depuis le Finder)
            SampleEntry entry;
            const double seconds = data->lengthSeconds();
            const double hint = database->getEntry (file, entry) && entry.bpm > 0.0f ? (double) entry.bpm
                                                                                      : tempoFromFileName (file.getFileName());
            data->loopBpm = estimateLoopBpm (seconds, hint);
            data->loopBeats = loopBeatsFor (seconds, data->loopBpm);
        }

        pool.add (data);
        auto& l = lanes[(size_t) lane];
        {
            const juce::SpinLock::ScopedLockType sl (l.lock);
            l.current = data;
        }
        l.file = file;
        autoKitDone = true;
        updateMidiRoot (lane);
        refreshTuning();
        sendChangeMessage();
        return true;
    }

    ShapeSettings DovakyBeatProcessor::getShapeSettings (int lane) const
    {
        const auto i = (size_t) lane;
        const int choice = (int) std::round (lenParams[i]->load());
        ShapeSettings s;
        s.startMs = startParams[i]->load();
        s.lengthBeats = lengthChoiceBeats (choice);
        s.lengthMs = choice == freeLengthChoice ? (double) lenMsParams[i]->load() : 0.0;
        s.fadePercent = fadeParams[i]->load();
        s.curve = curveParams[i]->load() / 100.0f;
        s.attackMs = attackParams[i]->load();
        return s;
    }

    SampleData::Ptr DovakyBeatProcessor::getSample (int lane) const
    {
        const auto& l = lanes[(size_t) lane];
        const juce::SpinLock::ScopedLockType sl (l.lock);
        return l.current;
    }

    juce::String DovakyBeatProcessor::getLanePack (int lane) const
    {
        SampleEntry entry;
        const auto& file = lanes[(size_t) lane].file;
        return file != juce::File() && database->getEntry (file, entry) ? entry.pack : juce::String();
    }

    juce::int64 DovakyBeatProcessor::getRecentCutoff() const
    {
        const int days = recentChoiceDays (juce::roundToInt (recentParam->load()));
        return days > 0 ? juce::Time::currentTimeMillis() - (juce::int64) days * 24 * 3600 * 1000 : 0;
    }

    juce::Array<juce::File> DovakyBeatProcessor::candidatesFor (int lane, bool& restrictedToPack) const
    {
        const auto& lc = lanes[(size_t) lane];
        restrictedToPack = false;
        const bool loops = lc.isLoop();

        // Sons recents d'abord ; si aucun son recent ne correspond, tous les sons.
        auto query = [&] (const juce::String& pack)
        {
            if (const auto cutoff = getRecentCutoff(); cutoff > 0)
                if (auto recent = database->getFiles (lc.category, lc.style, lc.filter, pack, loops, cutoff); ! recent.isEmpty())
                    return recent;
            return database->getFiles (lc.category, lc.style, lc.filter, pack, loops);
        };

        if (lc.favouritesOnly)
            return favouriteList.forLane (lc.category, loops);   // les favoris du type, sans autre filtre

        juce::Array<juce::File> list;
        if (lc.samePack)
            if (const auto pack = getLanePack (lane); pack.isNotEmpty())
            {
                list = query (pack);
                restrictedToPack = ! list.isEmpty();
            }
        if (! restrictedToPack)
            list = query ({});

        // Mode similaire : la reference puis les sons les plus proches, du plus au moins ressemblant
        if (lc.similarRef != juce::File())
        {
            auto similar = database->getSimilar (lc.similarRef, list, similarListSize);
            if (! similar.isEmpty())
            {
                similar.insert (0, lc.similarRef);
                return similar;
            }
        }
        return list;
    }

    void DovakyBeatProcessor::clearFavourites()
    {
        favouriteList.clear();
        for (auto& l : lanes)
            l.favouritesOnly = false;
        setStatus (fr ("Favourites cleared."));
        sendChangeMessage();
    }

    void DovakyBeatProcessor::toggleFavourite (int lane)
    {
        auto& l = lanes[(size_t) lane];
        if (l.file == juce::File())
            return;
        const bool now = favouriteList.toggle (l.file, l.category, l.isLoop());
        setStatus ((now ? fr ("\u2605 Kept in favourites: ") : fr ("Removed from favourites: ")) + l.file.getFileNameWithoutExtension());
        sendChangeMessage();
    }

    void DovakyBeatProcessor::setSimilar (int lane, bool on)
    {
        auto& l = lanes[(size_t) lane];
        SampleEntry entry;
        if (on && (l.file == juce::File() || ! database->getEntry (l.file, entry) || entry.features.empty()))
        {
            setStatus ("Similar: this sound is not analysed yet (it must be in the sample library).");
            on = false;
        }
        l.similarRef = on ? l.file : juce::File();
        sendChangeMessage();
    }

    int DovakyBeatProcessor::getLibraryPosition (int lane, int& total) const
    {
        bool inPack = false;
        const auto list = candidatesFor (lane, inPack);
        total = list.size();
        return list.indexOf (lanes[(size_t) lane].file);
    }

    void DovakyBeatProcessor::stepSample (int lane, int delta)
    {
        bool inPack = false;
        const auto list = candidatesFor (lane, inPack);
        if (list.isEmpty())
        {
            setStatus (isFavouritesOnly (lane)
                ? fr ("No favourite ") + getLaneName (lane) + (isLoopMode (lane) ? " loop" : " sound") + fr (" yet: click \u2606 to keep a sound.")
                : juce::String ("No ") + getLaneName (lane) + (isLoopMode (lane) ? " loop" : " sound")
                  + " found with this style / filter. Add your Splice folder in Settings > Sample library, or widen the search.");
            return;
        }

        int index = list.indexOf (lanes[(size_t) lane].file);
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            index = index < 0 ? (delta >= 0 ? 0 : list.size() - 1)
                              : (index + delta + list.size()) % list.size();
            if (loadSample (lane, list[index]))
                return;
        }
    }

    void DovakyBeatProcessor::randomSample (int lane)
    {
        bool inPack = false;
        const auto list = candidatesFor (lane, inPack);
        if (list.isEmpty())
        {
            setStatus (isFavouritesOnly (lane)
                ? fr ("No favourite ") + getLaneName (lane) + (isLoopMode (lane) ? " loop" : " sound") + fr (" yet: click \u2606 to keep a sound.")
                : juce::String ("No ") + getLaneName (lane) + (isLoopMode (lane) ? " loop" : " sound")
                  + " found with this style / filter. Add your Splice folder in Settings > Sample library, or widen the search.");
            return;
        }

        const int current = list.indexOf (lanes[(size_t) lane].file);

        // Mode similaire : un des plus proches. Sinon tirage pondere : un son recent sort plus souvent.
        std::vector<double> weights ((size_t) list.size(), 1.0);
        if (isSimilar (lane) && list[0] == lanes[(size_t) lane].similarRef)
        {
            for (int i = 0; i < list.size(); ++i)
                weights[(size_t) i] = i >= 1 && i <= similarRandomPool ? 1.0 : 0.0;
        }
        else
        {
            const auto now = juce::Time::currentTimeMillis();
            const auto dates = database->getAddedDates (list);
            for (size_t i = 0; i < dates.size(); ++i)
                weights[i] = recencyWeight (now, dates[i]);
        }

        for (int attempt = 0; attempt < 8; ++attempt)
        {
            int index = pickWeighted (weights, current, random);
            if (index < 0)
                index = random.nextInt (list.size());
            if (loadSample (lane, list[index]))
                return;
            weights[(size_t) index] = 0.0;   // illisible : on en tire un autre
        }
    }

    void DovakyBeatProcessor::randomKit()
    {
        KitSnapshot before;
        bool anySound = false;
        for (int l = 0; l < numLanes; ++l)
        {
            before.files[(size_t) l] = lanes[(size_t) l].file;
            before.loops[(size_t) l] = lanes[(size_t) l].isLoop();
            anySound = anySound || before.files[(size_t) l] != juce::File();
        }
        if (anySound)   // premier kit au lancement : rien a retrouver
        {
            kitHistory.push_back (before);
            if (kitHistory.size() > maxKitHistory)
                kitHistory.erase (kitHistory.begin());
        }

        for (int l = 0; l < numLanes; ++l)
        {
            bool used = l < 3;
            for (int st = 0; st < numSteps; ++st)
                used = used || getStep (l, st) != stepOff;
            // Pistes libres vides : on ne change leur son que si elles n'en ont pas encore.
            if (! lanes[(size_t) l].locked && (used || lanes[(size_t) l].file == juce::File()))
                randomSample (l);
        }
    }

    void DovakyBeatProcessor::restorePreviousKit()
    {
        if (kitHistory.empty())
            return;
        const auto kit = kitHistory.back();
        kitHistory.pop_back();
        for (int l = 0; l < numLanes; ++l)
        {
            const auto& file = kit.files[(size_t) l];
            // Une piste passee entre-temps de SHOT a LOOP (ou l'inverse) garde son son actuel.
            if (file == juce::File() || file == lanes[(size_t) l].file || kit.loops[(size_t) l] != lanes[(size_t) l].isLoop())
                continue;
            loadSample (l, file);
        }
        setStatus ("Previous kit restored.");
        sendChangeMessage();
    }

    void DovakyBeatProcessor::setStyleForAll (const juce::String& style)
    {
        allStyle = style;
        for (int l = 0; l < numLanes; ++l)
        {
            auto& lane = lanes[(size_t) l];
            lane.style = styleToKeep (style, lane.category, lane.isLoop());
            allStyleApplied[(size_t) l] = lane.style;
        }
        sendChangeMessage();
    }

    juce::String DovakyBeatProcessor::getStyleForAll (bool& mixed) const
    {
        bool same = true, asApplied = allStyle.isNotEmpty();
        for (int l = 0; l < numLanes; ++l)
        {
            same = same && lanes[(size_t) l].style == lanes[0].style;
            asApplied = asApplied && lanes[(size_t) l].style == allStyleApplied[(size_t) l];
        }
        mixed = ! same && ! asApplied;
        return asApplied ? allStyle : (same ? lanes[0].style : juce::String());
    }

    //==============================================================================
    juce::String DovakyBeatProcessor::getExportTarget()
    {
        return database->getSettings().getValue ("target", "session");
    }

    void DovakyBeatProcessor::setExportTarget (const juce::String& target)
    {
        database->getSettings().setValue ("target", target);
        database->getSettings().saveIfNeeded();
    }

    LaneExport DovakyBeatProcessor::makeLaneExport (int l)
    {
        LaneExport out;
        auto& lane = lanes[(size_t) l];
        out.name = getLaneName (l);
        int sameBefore = 0, sameTotal = 0;
        for (int o = 0; o < numLanes; ++o)
            if (lanes[(size_t) o].category == lanes[(size_t) l].category)
            {
                ++sameTotal;
                if (o < l) ++sameBefore;
            }
        if (sameTotal > 1)
            out.name << " " << (sameBefore + 1);     // deux pistes "Perc" -> "Perc 1", "Perc 2"
        out.colour = getLaneColour (l).getARGB();
        MidiClip::Ptr clip;
        {
            const juce::SpinLock::ScopedLockType sl (lane.lock);
            out.sample = lane.current;
            clip = lane.midiClip;
        }
        const int mode = lane.mode.load();
        out.loop = mode == modeLoop && out.sample != nullptr && out.sample->isLoop();
        out.midi = mode == modeMidi && clip != nullptr;
        for (int s = 0; s < numSteps; ++s)
            out.steps[(size_t) s] = getStep (l, s);
        if (out.loop)
            for (int s = 0; s < getLaneSteps (l); ++s)
                out.loopSteps.push_back (getLoopStep (l, s) ? stepOn : stepOff);
        if (out.midi)
        {
            out.midiBeats = clip->lengthBeats;
            out.midiRoot = lane.midiRoot.load();
            for (auto& n : clip->notes)
            {
                NoteEvent e;
                e.pitch = n.note;
                e.startBeats = n.start;
                e.durationBeats = n.length;
                e.velocity = n.velocity;
                out.midiNotes.push_back (e);
            }
        }
        out.pitchSemitones = (int) std::round (pitchParams[(size_t) l]->load());
        out.volumeDb = volumeParams[(size_t) l]->load();
        out.gainDb = getNormalizeGainDb (l);
        out.muted = muteParams[(size_t) l]->load() > 0.5f;
        out.shape = getShapeSettings (l);
        out.tuneSemitones = mode == modeShot ? tuneShifts[(size_t) l].load() : 0.0f;
        out.category = lane.category;
        out.gateNotes = lane.gateNotes;
        out.rootOnC = lane.rootOnC;
        out.useSampler = lane.useSampler && mode != modeLoop;
        if (lane.rootOnC && out.sample != nullptr && mode == modeShot)
            out.detectedPitch = out.sample->detectedPitch (isBassTuningCategory (lane.category));
        out.linkTrack = links[(size_t) l].track;
        out.linkSample = links[(size_t) l].sample;
        return out;
    }

    ExportRequest DovakyBeatProcessor::makeExportRequest()
    {
        ExportRequest request;
        request.bpm = hostBpm.load();
        request.sampleRate = currentSampleRate;
        request.swing = swingParam->load() / 100.0f;
        request.bars = getPatternBars();
        request.target = getExportTarget();
        request.exportRoot = defaultExportRoot();
        request.jobsDir = jobsDirectory();
        for (int l = 0; l < numLanes; ++l)
            request.lanes[(size_t) l] = makeLaneExport (l);
        return request;
    }

    ExportResult DovakyBeatProcessor::exportToAbleton (int buildupBars, bool updateLinked)
    {
        auto request = makeExportRequest();
        request.buildupBars = buildupBars;
        request.updateLinked = updateLinked && buildupBars <= 0;

        // On abandonne une demande precedente restee sans reponse.
        if (pendingJob != juce::File())
            pendingJob.deleteFile();
        pendingJob = juce::File();

        lastExport = exportBeat (request);
        if (! lastExport.ok)
        {
            setStatus (lastExport.error);
            return lastExport;
        }

        pendingJob = lastExport.jobFile;
        pendingIsBuildup = buildupBars > 0;
        jobPickedUp = false;
        pendingDeadline = juce::Time::getCurrentTime() + juce::RelativeTime::seconds (8.0);
        setStatus (buildupBars > 0
                       ? juce::String (buildupBars) + "-bar build-up ready (" + juce::String (lastExport.numTracks)
                             + juce::String::fromUTF8 (" tracks). Waiting for Ableton\u2026")
                       : "Files ready (" + juce::String (lastExport.numTracks) + juce::String::fromUTF8 (" tracks). Waiting for Ableton\u2026"));
        return lastExport;
    }

    juce::File DovakyBeatProcessor::prepareLaneDrag (int lane)
    {
        if (lane < 0 || lane >= numLanes)
            return {};
        auto request = makeExportRequest();
        for (int l = 0; l < numLanes; ++l)
            request.lanes[(size_t) l].muted = l != lane;   // la piste glissee seule (meme mutee dans le plugin)
        request.dropToken = "dk" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt (0xffffff) + 0x100000);
        const auto result = exportBeat (request);
        if (! result.ok || result.dragFile == juce::File())
        {
            setStatus (result.ok ? juce::String ("Nothing to drag on this track.") : result.error);
            return {};
        }
        pendingDrops.push_back ({ result.jobFile, lane, juce::Time::getCurrentTime() + juce::RelativeTime::seconds (150.0) });
        setStatus (isAbletonBridgeAlive (request.jobsDir)
                       ? getLaneName (lane) + fr (": drop it in Ableton, the track is set up like with Send to Ableton.")
                       : getLaneName (lane) + fr (": drop it in Ableton (without the DovakyBeat script, you only get the clip)."));
        return result.dragFile;
    }

    void DovakyBeatProcessor::importAbletonClip (int lane)
    {
        if (lane < 0 || lane >= numLanes)
            return;
        const auto dir = jobsDirectory();
        if (! isAbletonBridgeAlive (dir))
        {
            setStatus (fr ("Importing a clip from Ableton needs the DovakyBeat script (Settings > Ableton). "
                           "You can also drop a .mid file on the track."));
            return;
        }
        auto* job = new juce::DynamicObject();
        const auto id = juce::String (juce::Time::currentTimeMillis()) + "-grab" + juce::String (lane);
        job->setProperty ("version", 1);
        job->setProperty ("id", id);
        job->setProperty ("mode", "grab");
        job->setProperty ("lane", lane);
        job->setProperty ("tracks", juce::Array<juce::var>());
        dir.createDirectory();
        const auto tmp = dir.getChildFile (id + ".tmp"), file = dir.getChildFile (id + ".json");
        if (! tmp.replaceWithText (juce::JSON::toString (juce::var (job))) || ! tmp.moveFileTo (file))
        {
            setStatus (fr ("Cannot write the Ableton request in ") + dir.getFullPathName());
            return;
        }
        pendingDrops.push_back ({ file, lane, juce::Time::getCurrentTime() + juce::RelativeTime::seconds (10.0), true });
        setStatus (fr ("Asking Ableton for the selected MIDI clip…"));
    }

    bool DovakyBeatProcessor::applyAbletonClipResult (int lane, const juce::var& result)
    {
        const auto clipVar = result.getProperty ("clip", juce::var());
        if (! (bool) result.getProperty ("ok", false) || ! clipVar.isObject())
        {
            setStatus (fr ("Ableton: ") + result.getProperty ("message", "no MIDI clip selected").toString());
            return false;
        }
        std::vector<MidiNote> notes;
        double end = 0.0;
        if (const auto* arr = clipVar.getProperty ("notes", juce::var()).getArray())
            for (auto& n : *arr)
            {
                MidiNote note;
                note.note = juce::jlimit (0, 127, (int) n[0]);
                note.start = (double) n[1];
                note.length = (double) n[2];
                note.velocity = juce::jlimit (1, 127, juce::roundToInt ((double) n[3]));
                notes.push_back (note);
                end = juce::jmax (end, note.start + note.length);
            }
        const double length = MidiClip::roundUpToBars (juce::jmax ((double) clipVar.getProperty ("length", 0.0) - 1.0e-6, end - 1.0e-6));
        auto name = clipVar.getProperty ("name", "").toString();
        auto clip = MidiClip::fromNotes (notes, name.isNotEmpty() ? name : juce::String ("Ableton clip"), length);
        applyMidiClip (lane, clip);
        setStatus (getLaneName (lane) + fr (": clip “") + clip->name + fr ("” from Ableton (") + juce::String (clip->bars())
                   + (clip->bars() > 1 ? " bars, " : " bar, ") + juce::String ((int) clip->notes.size()) + " notes)");
        return true;
    }

    void DovakyBeatProcessor::checkPendingDrops()
    {
        const auto now = juce::Time::getCurrentTime();
        for (auto it = pendingDrops.begin(); it != pendingDrops.end();)
        {
            const auto resultFile = it->job.getSiblingFile (it->job.getFileNameWithoutExtension() + ".result.json");
            if (resultFile.existsAsFile() && it->grab)
            {
                // Clip MIDI selectionne dans Live : ses notes arrivent sur la piste
                const auto result = juce::JSON::parse (resultFile.loadFileAsString());
                resultFile.deleteFile();
                applyAbletonClipResult (it->lane, result);
                it = pendingDrops.erase (it);
            }
            else if (resultFile.existsAsFile())
            {
                const auto result = juce::JSON::parse (resultFile.loadFileAsString());
                resultFile.deleteFile();
                const bool ok = result.getProperty ("ok", false);
                if (ok)
                    applyLinksFromResult (result);   // la piste deposee devient la piste liee
                setStatus (ok ? fr ("✓ ") + getLaneName (it->lane) + fr (" set up in Ableton. ") + result.getProperty ("message", "").toString()
                              : fr ("Ableton reported a problem: ") + result.getProperty ("message", "").toString());
                it = pendingDrops.erase (it);
            }
            else if (it->grab && now > it->deadline && it->job.existsAsFile())
            {
                it->job.deleteFile();
                setStatus (fr ("Ableton did not answer: is \"DovakyBeat\" selected as a Control Surface?"));
                it = pendingDrops.erase (it);
            }
            else if (it->grab && now > it->deadline + juce::RelativeTime::seconds (20.0))
                it = pendingDrops.erase (it);
            else if (! it->grab && now > it->deadline)
            {
                // Glisser abandonne, ou depose sans que le script retrouve le clip
                const bool unseen = it->job.existsAsFile() && isAbletonBridgeAlive (it->job.getParentDirectory());
                it->job.deleteFile();
                if (unseen && it == pendingDrops.end() - 1)
                    setStatus (getLaneName (it->lane) + fr (": if you dropped it in Ableton, the DovakyBeat script did not find its clip "
                                                             "(it must keep its name, e.g. “") + getLaneName (it->lane) + fr (" dk…”), so the track was not set up."));
                it = pendingDrops.erase (it);
            }
            else
                ++it;
        }
    }

    bool DovakyBeatProcessor::hasLinks() const
    {
        for (auto& link : links)
            if (link.track.isNotEmpty())
                return true;
        return false;
    }

    juce::StringArray DovakyBeatProcessor::getLinkedTrackNames() const
    {
        juce::StringArray names;
        for (auto& link : links)
            if (link.track.isNotEmpty())
                names.add (link.track);
        return names;
    }

    void DovakyBeatProcessor::unlinkAll()
    {
        for (auto& link : links)
            link = {};
        setStatus ("Unlinked: the next export will create new tracks in Ableton.");
    }

    void DovakyBeatProcessor::applyLinksFromResult (const juce::var& result)
    {
        const auto tracks = result.getProperty ("tracks", juce::var());
        if (! tracks.isArray())
            return;
        for (auto& t : *tracks.getArray())
        {
            const int l = t.getProperty ("lane", -1);
            if (l >= 0 && l < numLanes)
                links[(size_t) l] = { t.getProperty ("name", "").toString(), t.getProperty ("sample", "").toString() };
        }
    }

    void DovakyBeatProcessor::setStatus (const juce::String& s)
    {
        exportStatus = s;
        sendChangeMessage();
    }

    void DovakyBeatProcessor::setTuned (int lane, bool on)
    {
        if (auto* param = apvts.getParameter (paramId (lane, "tune")))
            param->setValueNotifyingHost (on ? 1.0f : 0.0f);
        refreshTuning();
    }

    MusicalKey DovakyBeatProcessor::getAbletonKey() const
    {
        const int code = abletonKeyCode.load();
        MusicalKey k;
        if (code >= 0)
        {
            k.pitchClass = code % 12;
            k.minor = code >= 12;
            k.modeKnown = true;
        }
        return k;
    }

    MusicalKey DovakyBeatProcessor::getProjectKey (bool& fromAbleton) const
    {
        const int choice = (int) std::round (keyParam->load());
        fromAbleton = choice == 0;
        return fromAbleton ? getAbletonKey() : keyForChoice (choice);
    }

    void DovakyBeatProcessor::readAbletonKey (const juce::File& jobsDir)
    {
        int code = -1;
        if (isAbletonBridgeAlive (jobsDir))
        {
            const auto json = juce::JSON::parse (jobsDir.getChildFile ("bridge.alive").loadFileAsString());
            if (json.hasProperty ("root_note"))
            {
                const auto key = keyFromLive ((int) json["root_note"], json["scale_name"].toString());
                if (key.valid())
                    code = key.pitchClass + (key.minor ? 12 : 0);
            }
        }
        abletonKeyCode = code;
    }

    float DovakyBeatProcessor::getNormalizeGainDb (int lane) const
    {
        if (! isNormalizing())
            return 0.0f;
        auto& l = lanes[(size_t) lane];
        const juce::SpinLock::ScopedLockType sl (l.lock);
        return l.current != nullptr ? l.current->normalizeGainDb() : 0.0f;
    }

    void DovakyBeatProcessor::refreshTuning()
    {
        bool fromAbleton = false;
        const auto project = getProjectKey (fromAbleton);
        const auto keyText = project.valid() ? project.name() + (fromAbleton ? fr (", read from Ableton") : juce::String())
                                             : juce::String ("unknown");

        for (int l = 0; l < numLanes; ++l)
        {
            TuningInfo info;
            info.enabled = isTuned (l);
            const auto sample = getSample (l);
            const int category = lanes[(size_t) l].category;

            const int mode = lanes[(size_t) l].mode.load();
            if (sample == nullptr || ! isTunableCategory (category) || mode != modeShot)
            {
                info.description = mode == modeLoop ? fr ("Tune: one-shots only (not in loop mode)")
                                 : mode == modeMidi ? fr ("Tune: not needed in MIDI mode (the notes set the pitch, the sample is on C)")
                                                    : fr ("Tune to the project key: for kicks, 808s, toms, bass and vocals");
            }
            else
            {
                info.available = true;
                SamplePitchInfo pitch;
                SampleEntry entry;
                if (database->getEntry (lanes[(size_t) l].file, entry) && entry.key.isNotEmpty())
                    pitch.key = parseKey (entry.key);
                if (! pitch.key.valid())
                    pitch.key = keyFromFileName (lanes[(size_t) l].file.getFileName());
                if (! pitch.key.valid())
                    pitch.detectedMidi = sample->detectedPitch (isBassTuningCategory (category));

                juce::String reason;
                info.shift = tuningShift (pitch, category, project, info.ok, reason);
                const auto shiftText = (info.shift >= 0.0f ? "+" : "") + juce::String (info.shift, 1)
                                     + " st";
                if (! info.ok)
                    info.description = fr ("Tune: not possible for this sound (") + reason + ")";
                else if (info.enabled)
                    info.description = fr ("Tuned to ") + keyText + " : " + shiftText + "\n" + reason;
                else
                    info.description = fr ("Tune to the project key (") + keyText + juce::String ("): ") + shiftText + "\n" + reason;
            }

            tuneShifts[(size_t) l] = info.enabled && info.ok ? info.shift : 0.0f;
            tuningInfos[(size_t) l] = info;
        }
    }

    void DovakyBeatProcessor::timerCallback()
    {
        // Tonalite d'Ableton (fichier temoin du script) chaque seconde, accordage a chaque tick.
        if (timerTicks++ % 4 == 0)
            readAbletonKey (jobsDirectory());
        refreshTuning();

        // Libere les samples qui ne sont plus utilises par personne (ni piste, ni voix).
        for (int i = pool.size(); --i >= 0;)
            if (pool.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
                pool.remove (i);

        // Premier lancement : on pioche un kit des que la bibliotheque est prete.
        if (! autoKitDone && database->getStats().total > 0)
        {
            autoKitDone = true;
            randomKit();
        }

        checkPendingDrops();

        // Reponse du script Ableton ?
        if (pendingJob != juce::File())
        {
            const auto resultFile = pendingJob.getSiblingFile (pendingJob.getFileNameWithoutExtension() + ".result.json");
            if (resultFile.existsAsFile())
            {
                const auto result = juce::JSON::parse (resultFile.loadFileAsString());
                const bool ok = result.getProperty ("ok", false);
                const auto message = result.getProperty ("message", "").toString();
                resultFile.deleteFile();
                pendingJob = juce::File();
                if (ok && ! pendingIsBuildup)
                    applyLinksFromResult (result);
                setStatus (ok ? juce::String::fromUTF8 ("\u2713 Tracks created in Ableton. ") + message
                              : "Ableton reported a problem: " + message);
            }
            else if (! jobPickedUp && ! pendingJob.existsAsFile())
            {
                // Le script a pris la demande (il la renomme en .working) : on lui laisse le temps.
                jobPickedUp = true;
                pendingDeadline = juce::Time::getCurrentTime() + juce::RelativeTime::seconds (90.0);
                setStatus (juce::String::fromUTF8 ("Ableton received the beat, creating tracks\u2026"));
            }
            else if (juce::Time::getCurrentTime() > pendingDeadline)
            {
                pendingJob.deleteFile();   // sans effet si le script l'a deja prise
                const bool neverPickedUp = ! jobPickedUp;
                pendingJob = juce::File();
                setStatus (neverPickedUp
                    ? juce::String ("Ableton did not answer: is \"DovakyBeat\" selected as a Control Surface "
                                    "(Preferences > Link, Tempo & MIDI)? Meanwhile, drag the MIDI or Audio files.")
                    : juce::String ("Ableton did not confirm the tracks were created (see Ableton's Log.txt)."));
            }
        }
    }

    //==============================================================================
    void DovakyBeatProcessor::getStateInformation (juce::MemoryBlock& destData)
    {
        juce::XmlElement root ("DovakyBeat");
        root.setAttribute ("version", 1);

        if (auto params = apvts.copyState().createXml())
            root.addChildElement (params.release());

        for (int l = 0; l < numLanes; ++l)
        {
            auto* e = root.createNewChildElement ("Lane");
            e->setAttribute ("index", l);
            e->setAttribute ("file", lanes[(size_t) l].file.getFullPathName());
            e->setAttribute ("filter", lanes[(size_t) l].filter);
            e->setAttribute ("category", categoryInfo (lanes[(size_t) l].category).id);
            e->setAttribute ("style", lanes[(size_t) l].style);
            e->setAttribute ("locked", lanes[(size_t) l].locked);
            e->setAttribute ("samePack", lanes[(size_t) l].samePack);
            e->setAttribute ("favOnly", lanes[(size_t) l].favouritesOnly);
            e->setAttribute ("gate", lanes[(size_t) l].gateNotes);
            e->setAttribute ("rootC", lanes[(size_t) l].rootOnC);
            e->setAttribute ("sampler", lanes[(size_t) l].useSampler);
            e->setAttribute ("similarRef", lanes[(size_t) l].similarRef.getFullPathName());
            e->setAttribute ("linkTrack", links[(size_t) l].track);
            e->setAttribute ("linkSample", links[(size_t) l].sample);
            std::array<uint8_t, numSteps> laneSteps {};
            for (int s = 0; s < numSteps; ++s)
                laneSteps[(size_t) s] = getStep (l, s);
            e->setAttribute ("steps", laneToString (laneSteps));
            e->setAttribute ("loop", lanes[(size_t) l].isLoop());
            e->setAttribute ("mode", laneModeName (lanes[(size_t) l].mode.load()));
            juce::String mask;
            for (int s = 0; s < maxLaneSteps; ++s)
                mask << (getLoopStep (l, s) ? "1" : "0");
            while (mask.length() > numSteps && mask.endsWithChar ('1'))   // au-dela de 4 mesures : seulement si mute
                mask = mask.dropLastCharacters (1);
            e->setAttribute ("loopSteps", mask);
            if (const auto clip = getMidiClip (l); clip != nullptr)
            {
                auto* m = e->createNewChildElement ("Midi");
                m->setAttribute ("name", clip->name);
                m->setAttribute ("file", lanes[(size_t) l].midiFile.getFullPathName());
                m->setAttribute ("length", clip->lengthBeats);
                m->setAttribute ("notes", clip->notesToString());
            }
            e->setAttribute ("oneShotFile", lanes[(size_t) l].modeFiles[0].getFullPathName());
            e->setAttribute ("loopFile", lanes[(size_t) l].modeFiles[1].getFullPathName());
        }

        for (int slot = 0; slot < numFxSlots; ++slot)
        {
            const auto& f = fx[(size_t) slot];
            auto* e = root.createNewChildElement ("Fx");
            e->setAttribute ("slot", slot);
            e->setAttribute ("v", 2);   // 2 emplacements par type (v1 : un seul, numero = type)
            e->setAttribute ("style", f.style);
            e->setAttribute ("file", f.file.getFullPathName());
            e->setAttribute ("enabled", f.enabled.load());
            e->setAttribute ("volume", (double) f.volumeDb.load());
            e->setAttribute ("position", f.position.load());
            e->setAttribute ("length", f.lengthChoice);
        }

        if (favouriteList.count() > 0)
            root.createNewChildElement ("Favourites")->addTextElement (favouriteList.toString());   // propres a cette instance
        copyXmlToBinary (root, destData);
    }

    void DovakyBeatProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        auto xml = getXmlFromBinary (data, sizeInBytes);
        if (xml == nullptr || ! xml->hasTagName ("DovakyBeat"))
            return;

        if (auto* params = xml->getChildByName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*params));

        autoKitDone = true;
        juce::Array<juce::File> files;
        files.resize (numLanes);

        favouriteList.fromString (xml->getChildByName ("Favourites") != nullptr ? xml->getChildByName ("Favourites")->getAllSubText() : juce::String());
        for (auto* e : xml->getChildWithTagNameIterator ("Lane"))
        {
            const int l = e->getIntAttribute ("index", -1);
            if (l < 0 || l >= numLanes)
                continue;

            std::array<uint8_t, numSteps> laneSteps {};
            laneFromString (e->getStringAttribute ("steps"), laneSteps);
            for (int s = 0; s < numSteps; ++s)
                setStep (l, s, laneSteps[(size_t) s]);

            files.set (l, juce::File (e->getStringAttribute ("file")));
            lanes[(size_t) l].filter = e->getStringAttribute ("filter");
            lanes[(size_t) l].style = migrateStyleFilter (e->getStringAttribute ("style"));
            if (const int c = categoryFromId (e->getStringAttribute ("category")); c >= 0)
                lanes[(size_t) l].category = c == catFx ? catPerc : c;   // FX n'est plus un type de piste
            lanes[(size_t) l].locked = e->getBoolAttribute ("locked");
            lanes[(size_t) l].samePack = e->getBoolAttribute ("samePack");
            lanes[(size_t) l].favouritesOnly = e->getBoolAttribute ("favOnly");
            lanes[(size_t) l].gateNotes = e->getBoolAttribute ("gate", defaultGateNotes (lanes[(size_t) l].category));
            lanes[(size_t) l].rootOnC = e->getBoolAttribute ("rootC", defaultRootOnC (lanes[(size_t) l].category));
            lanes[(size_t) l].useSampler = e->getBoolAttribute ("sampler", false);
            const auto similarRef = e->getStringAttribute ("similarRef");
            lanes[(size_t) l].similarRef = similarRef.isNotEmpty() ? juce::File (similarRef) : juce::File();
            links[(size_t) l] = { e->getStringAttribute ("linkTrack"), e->getStringAttribute ("linkSample") };
            int mode = e->getBoolAttribute ("loop") ? modeLoop : modeShot;
            for (int m = 0; m < numLaneModes; ++m)
                if (e->getStringAttribute ("mode") == laneModeName (m))
                    mode = m;
            lanes[(size_t) l].mode = mode;
            const auto mask = e->getStringAttribute ("loopSteps");
            for (int s = 0; s < maxLaneSteps; ++s)
                setLoopStep (l, s, s >= mask.length() || mask[s] != '0');
            MidiClip::Ptr clip;
            if (auto* m = e->getChildByName ("Midi"))
                clip = MidiClip::fromString (m->getStringAttribute ("notes"), m->getStringAttribute ("name"), m->getDoubleAttribute ("length", 16.0));
            const auto midiPath = e->getChildByName ("Midi") != nullptr ? e->getChildByName ("Midi")->getStringAttribute ("file") : juce::String();
            setMidiClip (l, clip, midiPath.isNotEmpty() ? juce::File (midiPath) : juce::File());
            for (int m = 0; m < 2; ++m)
            {
                const auto path = e->getStringAttribute (m == 0 ? "oneShotFile" : "loopFile");
                lanes[(size_t) l].modeFiles[(size_t) m] = path.isNotEmpty() ? juce::File (path) : juce::File();
            }
        }

        std::array<juce::File, numFxSlots> fxFiles;
        std::array<bool, numFxSlots> fxEnabled {};
        for (auto* e : xml->getChildWithTagNameIterator ("Fx"))
        {
            int slot = e->getIntAttribute ("slot", -1);
            if (e->getIntAttribute ("v", 1) < 2)
                slot = slot >= 0 && slot < numFxTypes ? fxSlotFor (slot, 0) : -1;   // ancien projet : 1er emplacement du type
            if (slot < 0 || slot >= numFxSlots)
                continue;
            auto& f = fx[(size_t) slot];
            const auto path = e->getStringAttribute ("file");
            fxFiles[(size_t) slot] = path.isNotEmpty() ? juce::File (path) : juce::File();
            fxEnabled[(size_t) slot] = e->getBoolAttribute ("enabled");
            f.volumeDb = (float) e->getDoubleAttribute ("volume", 0.0);
            f.position = juce::jlimit (0, maxFxPositionSteps - 1, e->getIntAttribute ("position", 0));
            f.lengthChoice = juce::jlimit (0, numFxLengthChoices - 1, e->getIntAttribute ("length", 0));
            f.style = e->getStringAttribute ("style");
        }

        auto loadAll = [this, files, fxFiles, fxEnabled]
        {
            for (int l = 0; l < numLanes; ++l)
                if (files[l] != juce::File())
                    loadSample (l, files[l]);
            for (int slot = 0; slot < numFxSlots; ++slot)
            {
                if (fxFiles[(size_t) slot] != juce::File())
                    loadFx (slot, fxFiles[(size_t) slot]);
                fx[(size_t) slot].enabled = fxEnabled[(size_t) slot];
            }
            sendChangeMessage();
        };

        if (juce::MessageManager::getInstance()->isThisTheMessageThread())
            loadAll();
        else
            juce::MessageManager::callAsync (loadAll);
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new dovaky::DovakyBeatProcessor();
}
