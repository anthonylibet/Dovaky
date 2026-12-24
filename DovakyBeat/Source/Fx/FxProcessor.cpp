#include "FxProcessor.h"
#include "FxEditor.h"
#include "FxRender.h"
#include "../SampleClassifier.h"
#include "../SoundBrowser.h"

namespace dovaky::fxp
{
    namespace
    {
        constexpr double maxLoadSeconds = 40.0;
        double pitchRatio (int semitones) { return std::pow (2.0, semitones / 12.0); }
    }

    FxProcessor::FxProcessor()
        : juce::AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "PARAMS", createLayout())
    {
        formats.registerBasicFormats();
        for (int i = 0; i < numTracks; ++i)
        {
            auto& t = tracks[(size_t) i];
            t.on = apvts.getRawParameterValue (paramId (i, "on"));
            t.volume = apvts.getRawParameterValue (paramId (i, "vol"));
            t.pitch = apvts.getRawParameterValue (paramId (i, "pitch"));
            t.fit = apvts.getRawParameterValue (paramId (i, "fit"));
            t.type = defaultType (i);
        }
        normalizeParam = apvts.getRawParameterValue ("normalize");
        recentParam = apvts.getRawParameterValue ("recent");
        loopParam = apvts.getRawParameterValue ("loop");
        renderFolder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Dovaky Beat").getChildFile ("FX");
        startTimer (250);
    }

    FxProcessor::~FxProcessor()
    {
        stopTimer();
        for (auto& t : tracks)
            if (t.cancel != nullptr)
                *t.cancel = true;
        jobs.removeAllJobs (true, -1);
    }

    juce::AudioProcessorValueTreeState::ParameterLayout FxProcessor::createLayout()
    {
        juce::AudioProcessorValueTreeState::ParameterLayout layout;
        for (int i = 0; i < numTracks; ++i)
        {
            const auto name = "FX " + juce::String (i + 1);
            layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { paramId (i, "on"), 1 }, name + " On", true));
            layout.add (std::make_unique<juce::AudioParameterFloat> (
                juce::ParameterID { paramId (i, "vol"), 1 }, name + " Volume",
                juce::NormalisableRange<float> (-48.0f, 6.0f, 0.1f, 2.0f), 0.0f,
                juce::AudioParameterFloatAttributes().withLabel ("dB")));
            layout.add (std::make_unique<juce::AudioParameterInt> (
                juce::ParameterID { paramId (i, "pitch"), 1 }, name + " Pitch", -24, 24, 0,
                juce::AudioParameterIntAttributes().withLabel ("st")));
        }
        juce::StringArray fits;
        for (int c = 0; c < numFitChoices; ++c)
            fits.add (fitName (c));
        for (int i = 0; i < numTracks; ++i)
            layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { paramId (i, "fit"), 1 },
                                                                      "FX " + juce::String (i + 1) + " Length", fits, 0));
        juce::StringArray loops;
        for (int c = 0; c < numLoopChoices; ++c)
            loops.add (juce::String (barsForLoopChoice (c)) + (c == 0 ? " bar" : " bars"));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "loop", 1 }, "Repeat every", loops, defaultLoopChoice));
        layout.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { "normalize", 1 }, "Normalize", true));
        layout.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { "recent", 1 }, "Recent sounds", recentChoiceNames(), 0));
        return layout;
    }

    SampleDatabase& FxProcessor::getDatabase() const
    {
        if (database == nullptr)
        {
            library = std::make_unique<juce::SharedResourcePointer<SampleDatabase>>();
            database = &library->get();
        }
        return *database;
    }

    //==============================================================================
    void FxProcessor::prepareToPlay (double sampleRate, int)
    {
        currentSampleRate = sampleRate;
        for (auto& t : tracks)
        {
            t.engine.reset();
            t.lastCycle = std::numeric_limits<long long>::min();
            t.wasActive = false;
        }
        lastBlockEndPpq = -1.0;
    }

    bool FxProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
    }

    void FxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        midi.clear();

        double bpm = hostBpm.load(), ppq = 0.0;
        bool playing = false;
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
            {
                bpm = position->getBpm().orFallback (bpm);
                playing = position->getIsPlaying() && position->getPpqPosition().hasValue();
                ppq = position->getPpqPosition().orFallback (0.0);
            }
        hostBpm = bpm;
        hostPlaying = playing;
        playPpq = ppq;

        const int numSamples = buffer.getNumSamples();
        const bool valid = playing && bpm > 0.0 && numSamples > 0;
        const double samplesPerBeat = valid ? currentSampleRate * 60.0 / bpm : 1.0;
        const double ppqEnd = ppq + numSamples / samplesPerBeat;
        // Lecture qui demarre ou saut de la tete de lecture : un FX deja commence repart au bon endroit.
        const bool jumped = valid && (lastBlockEndPpq < 0.0 || std::abs (ppq - lastBlockEndPpq) > 1.0e-3);
        lastBlockEndPpq = valid ? ppqEnd : -1.0;
        const bool normalize = normalizeParam->load() > 0.5f;
        const double loopBeats = getLoopBeats();
        const bool loopChanged = std::abs (loopBeats - lastLoopBeats) > 0.01;
        lastLoopBeats = loopBeats;

        for (auto& t : tracks)
        {
            SampleData::Ptr original, sample;   // sample : ce qu'on lit, l'original ou sa version calee sur le tempo
            {
                const juce::SpinLock::ScopedLockType sl (t.lock);
                original = t.current;
                sample = t.stretched;
            }
            const double beatSeconds = 60.0 / juce::jmax (1.0, bpm);
            const double fit = original != nullptr ? fitBeats (juce::roundToInt (t.fit->load()), original->lengthSeconds() / beatSeconds) : 0.0;
            if (fit <= 0.0 || sample == nullptr)
                sample = original;
            const int semitones = juce::roundToInt (t.pitch->load());
            const double ratio = pitchRatio (semitones);
            const float db = t.volume->load();
            float gain = db <= -47.9f ? 0.0f : juce::Decibels::decibelsToGain (db);
            if (normalize && original != nullptr)
                gain *= std::pow (10.0f, original->normalizeGainDb() / 20.0f);
            // Un son cale dure toujours exactement ce qu'il faut, meme pendant que sa version allongee se calcule
            const double seconds = fit > 0.0 ? fit * beatSeconds : original != nullptr ? original->lengthSeconds() / ratio : 0.0;
            const double increment = sample != nullptr && seconds > 0.0 ? sample->buffer.getNumSamples() / (seconds * currentSampleRate) : 1.0;
            for (auto& v : t.engine.voices)      // volume : tout de suite, meme au milieu d'un long riser
                if (v.isActive() && v.sample == sample)
                {
                    v.gain = gain;
                    if (fit > 0.0)
                        v.increment = juce::jmax (0.01, increment);   // il suit le tempo
                }

            int cursor = 0;
            if (t.stopRequest.exchange (false))
            {
                t.engine.release (currentSampleRate);   // bouton stop de l'ecoute
                t.previewing = false;
            }
            if (! t.pending.load() && t.previewRequest.exchange (false) && sample != nullptr)
            {
                t.engine.trigger (sample, increment, gain, currentSampleRate);
                t.previewing = true;
            }
            bool resync = t.resync.exchange (false) || loopChanged || std::abs (fit - t.lastFit) > 1.0e-9;
            t.lastFit = fit;
            if (semitones != t.lastPitch)
            {
                t.lastPitch = semitones;
                // Un son cale ne change pas de vitesse : sa version au nouveau pitch arrive des qu'elle est calculee
                if (fit <= 0.0 && t.previewing.load())
                {
                    for (auto& v : t.engine.voices)
                        if (v.isActive())
                            v.increment = juce::jmax (0.01, increment);
                }
                else if (fit <= 0.0)
                    resync = true;
            }

            const bool active = valid && t.on->load() > 0.5f && sample != nullptr;
            if (! active)
            {
                if (t.wasActive)
                    t.engine.release (currentSampleRate);   // arret ou piste coupee : fondu de 3 ms
                t.lastCycle = std::numeric_limits<long long>::min();
            }
            else
            {
                const auto time = makeTiming (alignsOnEnd (t.type.load()), t.position.load(), seconds / beatSeconds, loopBeats);
                const long long first = (long long) std::floor ((ppq - time.start) / time.cycle);
                const double phase = ppq - ((double) first * time.cycle + time.start);   // [0, cycle)
                const bool inside = phase > 1.0e-6 && phase < time.length;
                if (jumped || ! t.wasActive || resync)
                {
                    if (resync && t.wasActive && ! jumped && ! inside && ! t.previewing.load())
                        t.engine.release (currentSampleRate);
                    // Le morceau qui boucle revient dans un cycle deja joue : le FX doit repartir
                    t.lastCycle = std::numeric_limits<long long>::min();
                    if (inside)
                    {
                        VoiceShape shape;
                        shape.start = (int) (phase / time.length * sample->buffer.getNumSamples());
                        t.engine.trigger (sample, increment, gain, currentSampleRate, shape);
                        t.lastCycle = first;
                        t.previewing = false;
                    }
                }
                for (long long c = first; c <= first + 1; ++c)
                {
                    const double at = (double) c * time.cycle + time.start;
                    if (at < ppq - 1.0e-9 || at >= ppqEnd || c == t.lastCycle)
                        continue;
                    const int offset = juce::jlimit (0, numSamples - 1, (int) std::round ((at - ppq) * samplesPerBeat));
                    t.engine.render (buffer, cursor, offset - cursor);
                    cursor = offset;
                    t.engine.trigger (sample, increment, gain, currentSampleRate);
                    t.lastCycle = c;
                    t.previewing = false;
                }
            }
            t.wasActive = active;
            t.engine.render (buffer, cursor, numSamples - cursor);
            if (! t.engine.isPlaying())
                t.previewing = false;
        }
    }

    //== Pistes (thread message) ==================================================
    SampleData::Ptr FxProcessor::getSample (int track) const
    {
        const auto& t = tracks[(size_t) track];
        const juce::SpinLock::ScopedLockType sl (t.lock);
        return t.current;
    }

    void FxProcessor::setCurrentSample (int track, SampleData::Ptr sample)
    {
        auto& t = tracks[(size_t) track];
        if (t.cancel != nullptr)
            *t.cancel = true;
        t.cancel = nullptr;
        t.wanted = t.seen = {};
        const juce::SpinLock::ScopedLockType sl (t.lock);
        t.current = sample;
        t.stretched = nullptr;
        ++t.wantedId;
        t.pending = false;
    }

    bool FxProcessor::loadSound (int track, const juce::File& file)
    {
        auto data = SampleData::load (file, formats, maxLoadSeconds);
        if (data == nullptr)
            return false;
        pool.add (data);
        auto& t = tracks[(size_t) track];
        setCurrentSample (track, data);
        t.file = file;
        t.resync = true;
        updateStretch (track, true);
        status.clear();
        sendChangeMessage();
        return true;
    }

    Timing FxProcessor::timingAt (int track, double position) const
    {
        const auto sample = getSample (track);
        const double natural = sample != nullptr ? sample->lengthSeconds() * juce::jmax (1.0, hostBpm.load()) / 60.0 : 0.0;
        const double fit = natural > 0.0 ? fitBeats (getFit (track), natural) : 0.0;
        return makeTiming (alignsOnEnd (getType (track)), position, fit > 0.0 ? fit : natural / pitchRatio (getPitch (track)), getLoopBeats());
    }

    //== Son cale sur le tempo ====================================================
    FxProcessor::Stretch FxProcessor::wantedStretch (int track) const
    {
        const auto sample = getSample (track);
        if (sample == nullptr)
            return {};
        const double beatSeconds = 60.0 / juce::jmax (1.0, hostBpm.load());
        const double fit = fitBeats (getFit (track), sample->lengthSeconds() / beatSeconds);
        const int semitones = getPitch (track), length = juce::roundToInt (fit * beatSeconds * sample->sampleRate);
        const int natural = sample->buffer.getNumSamples();
        if (length <= 0 || (semitones == 0 && std::abs (length - natural) <= natural / 1000))
            return {};   // libre, ou deja a la bonne longueur
        return { sample.get(), semitones, length };
    }

    void FxProcessor::updateStretch (int track, bool now)
    {
        auto& t = tracks[(size_t) track];
        const auto wanted = wantedStretch (track);
        if (wanted.sameAs (t.wanted))
            return;
        if (! now && ! wanted.sameAs (t.seen))
        {
            t.seen = wanted;   // tempo ou pitch en train de bouger : on attend qu'il se pose
            return;
        }
        t.seen = t.wanted = wanted;
        if (t.cancel != nullptr)
            *t.cancel = true;
        t.cancel = nullptr;
        const auto source = getSample (track);
        int id = 0;
        {
            const juce::SpinLock::ScopedLockType sl (t.lock);
            id = ++t.wantedId;
            if (wanted.length <= 0)
                t.stretched = nullptr;
            t.pending = wanted.length > 0;
        }
        if (wanted.length <= 0)
        {
            t.resync = true;
            return;
        }
        t.cancel = std::make_shared<std::atomic<bool>> (false);
        jobs.addJob ([this, &t, source, wanted, id, cancel = t.cancel]
        {
            auto audio = stretchToLength (source->buffer, pitchRatio (wanted.semitones), wanted.length, cancel.get());
            if (cancel->load() || audio.getNumSamples() == 0)
                return;
            SampleData::Ptr data = new SampleData();
            data->file = source->file;
            data->sampleRate = source->sampleRate;
            data->buffer = std::move (audio);
            pool.add (data);
            {
                const juce::SpinLock::ScopedLockType sl (t.lock);
                if (id != t.wantedId)
                    return;
                t.stretched = data;
                t.pending = false;
            }
            t.resync = true;
        });
    }

    //== Glisser vers Ableton =====================================================
    void FxProcessor::setDraggingOriginal (bool original)
    {
        auto& settings = getDatabase().getSettings();
        settings.setValue ("fxDragOriginal", original);
        settings.saveIfNeeded();
        sendChangeMessage();
    }

    juce::AudioBuffer<float> FxProcessor::renderAsHeard (int track, double& sampleRate)
    {
        const auto& t = tracks[(size_t) track];
        const auto original = getSample (track);
        auto sample = original;
        if (const auto wanted = wantedStretch (track); wanted.length > 0)
        {
            sample = nullptr;
            if (wanted.sameAs (t.wanted))
            {
                const juce::SpinLock::ScopedLockType sl (t.lock);
                if (! t.pending.load())
                    sample = t.stretched;
            }
            if (sample == nullptr)
            {
                sample = new SampleData();
                sample->sampleRate = original->sampleRate;
                sample->buffer = stretchToLength (original->buffer, pitchRatio (wanted.semitones), wanted.length);
            }
        }
        sampleRate = sample->sampleRate;
        const auto time = getTiming (track);
        const double samplesPerBeat = sampleRate * 60.0 / juce::jmax (1.0, hostBpm.load());
        const int cycle = juce::jmax (1, juce::roundToInt (time.cycle * samplesPerBeat));
        const int length = juce::jlimit (1, cycle, juce::roundToInt (time.length * samplesPerBeat));
        // Un riser se cale par sa fin, a l'echantillon pres : rien ne deborde au debut du fichier
        const int start = alignsOnEnd (getType (track)) ? juce::roundToInt ((time.start + time.length) * samplesPerBeat) - length
                                                        : juce::roundToInt (time.start * samplesPerBeat);

        const float db = t.volume->load();
        float gain = db <= -47.9f ? 0.0f : juce::Decibels::decibelsToGain (db);
        if (isNormalizing())
            gain *= std::pow (10.0f, original->normalizeGainDb() / 20.0f);
        juce::AudioBuffer<float> sound (sample->buffer.getNumChannels(), length), out (sound.getNumChannels(), cycle);
        sound.clear();
        out.clear();
        DrumVoice voice;
        voice.start (sample, sample->buffer.getNumSamples() / (time.length * samplesPerBeat), gain);
        voice.render (sound, 0, length);
        // A cheval sur la fin du cycle : la suite revient au debut, comme sur la frise
        const int from = ((start % cycle) + cycle) % cycle, head = juce::jmin (length, cycle - from);
        for (int ch = 0; ch < out.getNumChannels(); ++ch)
        {
            out.addFrom (ch, from, sound, ch, 0, head);
            if (length > head)
                out.addFrom (ch, 0, sound, ch, head, length - head);
        }
        return out;
    }

    juce::File FxProcessor::fileToDrag (int track)
    {
        auto& t = tracks[(size_t) track];
        const auto sample = getSample (track);
        if (sample == nullptr || isDraggingOriginal())
            return t.file;

        const auto time = getTiming (track);
        const double bpm = hostBpm.load();
        juce::String key;
        key << t.file.getFullPathName() << "|" << bpm << "|" << time.start << "|" << time.length << "|" << time.cycle << "|" << getPitch (track)
            << "|" << t.volume->load() << "|" << (int) isNormalizing();
        if (key == t.renderKey && t.renderFile.existsAsFile())
            return t.renderFile;   // rien n'a change depuis le dernier glisser

        double rate = 0.0;
        const auto audio = renderAsHeard (track, rate);
        juce::String name = t.file.getFileNameWithoutExtension();
        if (const int st = getPitch (track); st != 0)
            name << (st > 0 ? " +" : " ") << st << "st";
        const int bars = juce::roundToInt (time.cycle / 4.0);
        name << " " << juce::String (bpm, std::abs (bpm - std::round (bpm)) < 0.01 ? 0 : 1) << "bpm " << bars << (bars == 1 ? "bar" : "bars");
        // Jamais par-dessus un ancien rendu : il sert peut-etre deja dans un morceau
        const auto file = renderFolder.getNonexistentChildFile (juce::File::createLegalFileName (name), ".wav");
        if (! renderFolder.createDirectory() || ! writeFloatWav (file, audio, rate))
        {
            file.deleteFile();
            setStatus ("Can't write in " + renderFolder.getFullPathName());
            return {};
        }
        t.renderKey = key;
        t.renderFile = file;
        return file;
    }

    void FxProcessor::setPosition (int track, double beats)
    {
        auto& t = tracks[(size_t) track];
        beats = wrapBeat (beats, 4096.0);
        if (std::abs (beats - t.position.load()) < 1.0e-9)
            return;
        t.position = beats;
        t.resync = true;
        sendChangeMessage();
    }

    void FxProcessor::setType (int track, int type)
    {
        auto& t = tracks[(size_t) track];
        type = type >= 0 && type < numFxTypes ? type : fxAnyType;
        const int before = t.type.load();
        if (type == before)
            return;

        const auto timing = getTiming (track);
        const auto file = t.file;
        t.type = type;
        // Le style est garde s'il existe pour ce type
        if (t.style.isNotEmpty() && getDatabase().getFxFiles (type, t.style).isEmpty())
            t.style.clear();
        if (file == juce::File() || ! soundFits (track))
            randomSound (track);
        // Meme son : il reste ou il est (la position se lit sur sa fin pour un riser, sur son debut sinon)
        if (file == t.file && alignsOnEnd (type) != alignsOnEnd (before) && timing.length > 0.0)
            t.position = wrapBeat (timing.start + (alignsOnEnd (type) ? timing.length : 0.0), timing.cycle);
        sendChangeMessage();
    }

    void FxProcessor::setStyleForAll (const juce::String& style)
    {
        for (auto& t : tracks)
            t.style = style;
        sendChangeMessage();
    }

    juce::String FxProcessor::getStyleForAll (bool& mixed) const
    {
        mixed = false;
        for (auto& t : tracks)
            mixed = mixed || t.style != tracks[0].style;
        return mixed ? juce::String() : tracks[0].style;
    }

    void FxProcessor::setSecondsRange (int track, double minimum, double maximum)
    {
        auto& t = tracks[(size_t) track];
        t.minSeconds = juce::jlimit (0.0, maxRangeSeconds, minimum);
        t.maxSeconds = maximum <= 0.0 || maximum >= maxRangeSeconds ? 0.0 : juce::jmax (t.minSeconds, maximum);
        sendChangeMessage();
    }

    void FxProcessor::setSecondsRangeForAll (double minimum, double maximum)
    {
        for (int i = 0; i < numTracks; ++i)
            setSecondsRange (i, minimum, maximum);
    }

    void FxProcessor::getSecondsRangeForAll (double& minimum, double& maximum, bool& mixed) const
    {
        minimum = tracks[0].minSeconds;
        maximum = tracks[0].maxSeconds;
        mixed = false;
        for (auto& t : tracks)
            mixed = mixed || std::abs (t.minSeconds - minimum) > 1.0e-6 || std::abs (t.maxSeconds - maximum) > 1.0e-6;
        if (mixed)
            minimum = maximum = 0.0;
    }

    juce::Array<juce::File> FxProcessor::filesFor (int track, bool recentOnly) const
    {
        const auto& t = tracks[(size_t) track];
        const double ratio = getFit (track) > 0 ? 1.0 : pitchRatio (getPitch (track));   // durees entendues -> durees des fichiers
        const auto cutoff = recentOnly ? recentCutoffFor (juce::roundToInt (recentParam->load())) : 0;
        return getDatabase().getFxFiles (getType (track), t.style, t.minSeconds * ratio,
                                         t.maxSeconds * ratio, {}, cutoff);
    }

    juce::Array<juce::File> FxProcessor::candidates (int track) const
    {
        auto list = filesFor (track, true);
        if (list.isEmpty())   // aucun FX recent : tous
            list = filesFor (track, false);
        return list;
    }

    bool FxProcessor::soundFits (int track) const
    {
        const auto& file = tracks[(size_t) track].file;
        return file == juce::File() || filesFor (track, false).contains (file);
    }

    void FxProcessor::stepSound (int track, int delta)
    {
        const auto list = candidates (track);
        setStatus (list.isEmpty() ? juce::String ("No ") + fxTypeName (getType (track)) + " found with this style and time." : juce::String());
        if (list.isEmpty())
            return;
        const int current = list.indexOf (tracks[(size_t) track].file);
        const int next = current < 0 ? (delta >= 0 ? 0 : list.size() - 1)
                                     : ((current + delta) % list.size() + list.size()) % list.size();
        if (! loadSound (track, list[next]))
            setStatus ("Can't read " + list[next].getFileName());
    }

    void FxProcessor::randomSound (int track)
    {
        const auto list = candidates (track);
        setStatus (list.isEmpty() ? juce::String ("No ") + fxTypeName (getType (track)) + " found with this style and time." : juce::String());
        if (list.isEmpty())
            return;
        const auto now = juce::Time::currentTimeMillis();
        const auto dates = getDatabase().getAddedDates (list);
        std::vector<double> weights (dates.size(), 1.0);
        for (size_t i = 0; i < dates.size(); ++i)
            weights[i] = recencyWeight (now, dates[i]);
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            int index = pickWeighted (weights, list.indexOf (tracks[(size_t) track].file), random);
            if (index < 0)
                index = random.nextInt (list.size());
            if (loadSound (track, list[index]))
                return;
            weights[(size_t) index] = 0.0;
        }
    }

    void FxProcessor::setStatus (const juce::String& s)
    {
        if (s == status)
            return;
        status = s;
        sendChangeMessage();
    }

    void FxProcessor::timerCallback()
    {
        pollStretch();
        {
            const juce::ScopedLock sl (pool.getLock());
            for (int i = pool.size(); --i >= 0;)
                if (pool.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
                    pool.remove (i);
        }
        pollHistory (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown());
    }

    //== Etat =====================================================================
    std::unique_ptr<juce::XmlElement> FxProcessor::createStateXml (bool withUi)
    {
        auto xml = std::make_unique<juce::XmlElement> ("DovakyFX");
        xml->setAttribute ("version", 1);
        if (withUi)
            xml->setAttribute ("grid", gridChoice);
        if (auto params = apvts.copyState().createXml())
            xml->addChildElement (params.release());
        for (int i = 0; i < numTracks; ++i)
        {
            const auto& t = tracks[(size_t) i];
            auto* e = xml->createNewChildElement ("Track");
            e->setAttribute ("index", i);
            e->setAttribute ("type", fxTypeId (t.type.load()));
            e->setAttribute ("style", t.style);
            e->setAttribute ("min", t.minSeconds);
            e->setAttribute ("max", t.maxSeconds);
            e->setAttribute ("position", t.position.load());
            e->setAttribute ("file", t.file.getFullPathName());
        }
        return xml;
    }

    void FxProcessor::getStateInformation (juce::MemoryBlock& destData) { copyXmlToBinary (*createStateXml (true), destData); }

    void FxProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        const auto xml = getXmlFromBinary (data, sizeInBytes);
        if (xml == nullptr || ! xml->hasTagName ("DovakyFX"))
            return;
        applyStateXml (*xml, false);
        history.reset();   // un autre projet : son historique repart de zero
    }

    void FxProcessor::applyStateXml (const juce::XmlElement& xml, bool undoing)
    {
        if (auto* params = xml.getChildByName (apvts.state.getType()))
            apvts.replaceState (juce::ValueTree::fromXml (*params));
        if (! undoing)
            setGridChoice (xml.getIntAttribute ("grid", defaultGridChoice));

        std::array<juce::File, numTracks> files;
        for (auto* e : xml.getChildWithTagNameIterator ("Track"))
        {
            const int i = e->getIntAttribute ("index", -1);
            if (i < 0 || i >= numTracks)
                continue;
            auto& t = tracks[(size_t) i];
            t.type = fxTypeFromId (e->getStringAttribute ("type"));
            t.style = migrateStyleFilter (e->getStringAttribute ("style"));
            t.minSeconds = juce::jmax (0.0, e->getDoubleAttribute ("min"));
            t.maxSeconds = juce::jmax (0.0, e->getDoubleAttribute ("max"));
            t.position = wrapBeat (e->getDoubleAttribute ("position"), 4096.0);
            const auto path = e->getStringAttribute ("file");
            files[(size_t) i] = path.isNotEmpty() ? juce::File (path) : juce::File();
        }

        auto loadAll = [this, files]
        {
            for (int i = 0; i < numTracks; ++i)
            {
                auto& t = tracks[(size_t) i];
                const auto& file = files[(size_t) i];
                t.resync = true;
                if (file != juce::File() && file == t.file && getSample (i) != nullptr)
                    continue;   // deja charge
                if (file == juce::File() || ! loadSound (i, file))
                {
                    // Pas de son, ou fichier absent : son chemin reste dans le projet (il peut revenir)
                    setCurrentSample (i, nullptr);
                    t.file = file;
                }
            }
            sendChangeMessage();
        };
        if (undoing || juce::MessageManager::getInstance()->isThisTheMessageThread())
            loadAll();
        else
            juce::MessageManager::callAsync ([safe = juce::WeakReference<FxProcessor> (this), loadAll] { if (safe != nullptr) loadAll(); });
    }

    juce::String FxProcessor::captureSnapshot()
    {
        return createStateXml (false)->toString (juce::XmlElement::TextFormat().withoutHeader().singleLine());
    }

    void FxProcessor::restoreSnapshot (const std::optional<juce::String>& snapshot, const char* message)
    {
        if (! snapshot.has_value())
            return;
        if (const auto xml = juce::parseXML (*snapshot))
        {
            applyStateXml (*xml, true);
            setStatus (message);
        }
    }

    void FxProcessor::undo() { restoreSnapshot (history.undo (captureSnapshot()), "Undo"); }
    void FxProcessor::redo() { restoreSnapshot (history.redo (captureSnapshot()), "Redo"); }
}

#if ! DOVAKY_FX_NO_ENTRY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new dovaky::fxp::FxProcessor();
}
#endif
