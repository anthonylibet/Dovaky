#include "SamplerProcessor.h"
#include "SamplerEditor.h"
#include "../Tuning.h"

namespace dovaky::sampler
{
    juce::File jobsFolder()
    {
        // Meme dossier que Dovaky Beat (BeatExporter.cpp : jobsDirectory) et que le script Ableton
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support");
       #endif
        return base.getChildFile ("Dovaky Beat").getChildFile ("Jobs");
    }

    juce::File claimFile() { return jobsFolder().getChildFile ("sampler.claim"); }

    namespace
    {
        juce::NormalisableRange<float> msRange (float max, float start = 0.0f)
        {
            return juce::NormalisableRange<float> (start, max, 0.01f, 0.3f);
        }

        juce::AudioParameterFloatAttributes ms() { return juce::AudioParameterFloatAttributes().withLabel ("ms"); }
        juce::AudioParameterFloatAttributes percent() { return juce::AudioParameterFloatAttributes().withLabel ("%"); }
    }

    juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
    {
        using namespace juce;
        AudioProcessorValueTreeState::ParameterLayout layout;
        auto curve = [&] (const char* id, const char* name)
        {
            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name,
                                                               NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f));
        };
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::start, 1 }, "Start", msRange (2000.0f), 0.0f, ms()));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::attack, 1 }, "Attack", msRange (2000.0f), 0.0f, ms()));
        curve (ids::attackCurve, "Attack curve");
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::decay, 1 }, "Decay", msRange (5000.0f), 0.0f, ms()));
        curve (ids::decayCurve, "Decay curve");
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::sustain, 1 }, "Sustain",
                                                           NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, percent()));
        StringArray lengths;
        for (int c = 0; c < numLengthChoices; ++c)
            lengths.add (String::fromUTF8 (lengthChoiceName (c)));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::length, 1 }, "Length", lengths, fullLengthChoice));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::lengthMs, 1 }, "Free length",
                                                           NormalisableRange<float> (5.0f, 10000.0f, 0.01f, 0.3f), 250.0f, ms()));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::release, 1 }, "Release", msRange (5000.0f, 1.0f), 8.0f, ms()));
        curve (ids::releaseCurve, "Release curve");
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::glide, 1 }, "Glide", msRange (2000.0f), 0.0f, ms()));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::pitchEnv, 1 }, "Pitch envelope",
                                                           NormalisableRange<float> (-48.0f, 48.0f, 0.01f), 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("st")));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::pitchTime, 1 }, "Pitch time", msRange (2000.0f, 1.0f), 40.0f, ms()));
        curve (ids::pitchCurve, "Pitch curve");
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::mode, 1 }, "Mode", StringArray { "One-shot", "Gate" }, 0));
        layout.add (std::make_unique<AudioParameterChoice> (ParameterID { ids::voices, 1 }, "Voices", StringArray { "Mono", "Poly" }, 0));
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { ids::root, 1 }, "Root note", 0, 127, 60,
                                                         AudioParameterIntAttributes().withStringFromValueFunction (
                                                             [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
        layout.add (std::make_unique<AudioParameterInt> (ParameterID { ids::transpose, 1 }, "Transpose", -48, 48, 0,
                                                         AudioParameterIntAttributes().withLabel ("st")));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::fine, 1 }, "Fine",
                                                           NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("ct")));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::volume, 1 }, "Volume",
                                                           NormalisableRange<float> (-60.0f, 24.0f, 0.01f, 2.0f), 0.0f,
                                                           AudioParameterFloatAttributes().withLabel ("dB")));
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::velocity, 1 }, "Velocity",
                                                           NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, percent()));
        return layout;
    }

    SamplerProcessor::SamplerProcessor()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "Params", createLayout())
    {
        formats.registerBasicFormats();
        for (auto& p : positions)
            p = -1.0;
        startTimer (200);   // un reglage depose par le script Ableton ?
    }

    SamplerProcessor::~SamplerProcessor()
    {
        stopTimer();
        if (auto* lib = getLibrary())
            lib->removeChangeListener (this);
    }

    //==============================================================================
    SamplerLibrary::SamplerLibrary() : db (SampleDatabase::defaultDataDirectory(), false)
    {
        loadCategoryColours (db.getSettings());
        cacheStamp = db.getCacheFile().getLastModificationTime();
        settingsStamp = db.getSettings().getFile().getLastModificationTime();
        startTimer (2000);
    }

    SamplerLibrary::~SamplerLibrary() { stopTimer(); }

    void SamplerLibrary::timerCallback()
    {
        // Dovaky Beat analyse et ecrit la bibliotheque ; on relit ce qu'il a ecrit.
        bool any = false;
        if (const auto t = db.getCacheFile().getLastModificationTime(); t != cacheStamp)
        {
            cacheStamp = t;
            db.reloadFromCache();
            any = true;
        }
        if (const auto t = db.getSettings().getFile().getLastModificationTime(); t != settingsStamp)
        {
            settingsStamp = t;
            db.getSettings().reload();
            loadCategoryColours (db.getSettings());
            any = true;
        }
        if (any)
            sendChangeMessage();
    }

    //==============================================================================
    SampleDatabase& SamplerProcessor::getDatabase()
    {
        if (database == nullptr)
        {
            library = std::make_unique<juce::SharedResourcePointer<SamplerLibrary>>();
            (*library)->addChangeListener (this);
            database = &(*library)->database();
        }
        return *database;
    }

    SoundQuery SamplerProcessor::currentQuery() const
    {
        SoundQuery q;
        q.category = category;
        q.style = style;
        q.filter = filter;
        q.loops = false;
        q.samePack = samePack;
        q.favouritesOnly = favouritesOnly;
        q.similarRef = similarRef;
        q.recentCutoff = recentCutoffFor (recentChoice);
        return q;
    }

    juce::Array<juce::File> SamplerProcessor::candidates (bool& restrictedToPack)
    {
        return soundCandidates (getDatabase(), favourites, currentQuery(), sampleFile, restrictedToPack);
    }

    juce::String SamplerProcessor::getPack() { return packOf (getDatabase(), sampleFile); }

    int SamplerProcessor::getLibraryPosition (int& total)
    {
        bool inPack = false;
        const auto list = candidates (inPack);
        total = list.size();
        return list.indexOf (sampleFile);
    }

    void SamplerProcessor::setCategory (int newCategory)
    {
        if (newCategory < 0 || newCategory >= numCategories || ! isLaneCategory (newCategory) || isLoopOnlyCategory (newCategory))
            return;
        if (newCategory == category && ! colourFromPatch)
            return;
        category = newCategory;
        colourFromPatch = false;
        similarRef = juce::File();
        style = styleToKeep (getDatabase(), style, category, false);
        randomSample();
        changed();
    }

    bool SamplerProcessor::setSimilar (bool on)
    {
        SampleEntry entry;
        if (on && (sampleFile == juce::File() || ! getDatabase().getEntry (sampleFile, entry) || entry.features.empty()))
        {
            status = "Similar: this sound is not analysed yet (it must be in the sample library).";
            on = false;
        }
        similarRef = on ? sampleFile : juce::File();
        changed();
        return on;
    }

    void SamplerProcessor::toggleFavourite()
    {
        if (sampleFile == juce::File())
            return;
        const bool now = favourites.toggle (sampleFile, category, false);
        status = (now ? juce::String::fromUTF8 ("\u2605 Kept in favourites: ") : juce::String ("Removed from favourites: "))
                 + sampleFile.getFileNameWithoutExtension();
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        changed();
    }

    void SamplerProcessor::stepSample (int delta)
    {
        bool inPack = false;
        const auto list = candidates (inPack);
        if (list.isEmpty())
        {
            status = noSoundMessage (currentQuery());
            changed();
            return;
        }
        int index = list.indexOf (sampleFile);
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            index = index < 0 ? (delta >= 0 ? 0 : list.size() - 1)
                              : (index + delta + list.size()) % list.size();
            if (loadLibrarySample (list[index]))
                return;
        }
    }

    void SamplerProcessor::randomSample()
    {
        bool inPack = false;
        const auto list = candidates (inPack);
        if (list.isEmpty())
        {
            status = noSoundMessage (currentQuery());
            changed();
            return;
        }
        const int current = list.indexOf (sampleFile);
        auto weights = randomWeights (getDatabase(), list, currentQuery());
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            int index = pickWeighted (weights, current, random);
            if (index < 0)
                index = random.nextInt (list.size());
            if (loadLibrarySample (list[index]))
                return;
            weights[(size_t) index] = 0.0;   // illisible : on en tire un autre
        }
    }

    bool SamplerProcessor::loadLibrarySample (const juce::File& file)
    {
        if (! loadSampleFile (file))
        {
            changed();
            return false;
        }
        if (rootOnC)
            applyRootOnC();
        changed();
        return true;
    }

    void SamplerProcessor::updatePitch()
    {
        const auto s = getSample();
        detectedPitch = s != nullptr ? s->detectedPitch (isBassTuningCategory (category)) : -1.0f;
    }

    void SamplerProcessor::applyRootOnC()
    {
        if (detectedPitch < 0.0f)
        {
            status = "On C: the pitch of this sound is unknown (played as it is).";
            return;
        }
        // La note racine joue la hauteur du son : on la decale pour qu'elle joue un C (C3 -> C3).
        const int rootNote = juce::roundToInt (apvts.getRawParameterValue (ids::root)->load());
        double t = rootNote - detectedPitch;
        while (t > 48.0) t -= 12.0;
        while (t < -48.0) t += 12.0;
        const int semitones = (int) std::round (t);
        auto set = [this] (const char* id, float v)
        {
            if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
                param->setValueNotifyingHost (param->convertTo0to1 (v));
        };
        set (ids::transpose, (float) semitones);
        set (ids::fine, (float) std::round ((t - semitones) * 100.0));
    }

    void SamplerProcessor::setRootOnC (bool on)
    {
        rootOnC = on;
        if (on)
            applyRootOnC();
        else
            for (auto* id : { ids::transpose, ids::fine })
                if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (id)))
                    param->setValueNotifyingHost (param->convertTo0to1 (0.0f));
        changed();
    }

    bool SamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
    }

    void SamplerProcessor::prepareToPlay (double sampleRate, int)
    {
        engine.setSampleRate (sampleRate);
        engine.allNotesOff();
    }

    Settings SamplerProcessor::currentSettings() const
    {
        auto value = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
        Settings s;
        const int choice = juce::roundToInt (value (ids::length));
        s.shape.startMs = value (ids::start);
        s.shape.attackMs = value (ids::attack);
        s.shape.lengthBeats = lengthChoiceBeats (choice);
        s.shape.lengthMs = choice == freeLengthChoice ? (double) value (ids::lengthMs) : 0.0;
        s.shape.fadePercent = 0.0f;   // pas de fondu : la fin de la duree lance le release
        s.attackCurve = value (ids::attackCurve) / 100.0f;
        s.decayMs = value (ids::decay);
        s.decayCurve = value (ids::decayCurve) / 100.0f;
        s.sustain = value (ids::sustain) / 100.0f;
        s.releaseMs = value (ids::release);
        s.releaseCurve = value (ids::releaseCurve) / 100.0f;
        s.glideMs = value (ids::glide);
        s.pitchEnvSemitones = value (ids::pitchEnv);
        s.pitchEnvMs = value (ids::pitchTime);
        s.pitchEnvCurve = value (ids::pitchCurve) / 100.0f;
        s.gate = value (ids::mode) > 0.5f;
        s.poly = value (ids::voices) > 0.5f;
        s.rootNote = juce::roundToInt (value (ids::root));
        s.transpose = (float) juce::roundToInt (value (ids::transpose)) + value (ids::fine) / 100.0f;
        s.volumeDb = value (ids::volume);
        s.velocity = value (ids::velocity) / 100.0f;
        return s;
    }

    SampleData::Ptr SamplerProcessor::getSample() const
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return sample;
    }

    void SamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;
        buffer.clear();
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
                if (auto b = pos->getBpm())
                    bpm = *b;

        const auto s = currentSettings();
        SampleData::Ptr current;
        {
            const juce::SpinLock::ScopedTryLockType sl (sampleLock);
            if (sl.isLocked())
                current = sample;
        }
        const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        const double tempo = bpm.load();
        const int numSamples = buffer.getNumSamples();

        // Ecoute (bouton, clavier de l'interface) : une note tenue 0,4 s
        if (const int note = previewRequest.exchange (-1); note >= 0 && current != nullptr)
        {
            if (previewNoteOn >= 0)
                engine.noteOff (previewNoteOn, s);
            engine.noteOn (note, 1.0f, current, s, tempo);
            previewNoteOn = note;
            previewLeft = (int) (rate * 0.4);
        }

        keyboard.processNextMidiBuffer (midi, 0, numSamples, true);
        int done = 0;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int at = juce::jlimit (0, numSamples, meta.samplePosition);
            engine.render (buffer, done, at - done);
            done = at;
            if (m.isNoteOn())
                engine.noteOn (m.getNoteNumber(), m.getFloatVelocity(), current, s, tempo);
            else if (m.isNoteOff())
                engine.noteOff (m.getNoteNumber(), s);
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                engine.allNotesOff();
        }
        engine.render (buffer, done, numSamples - done);

        if (previewNoteOn >= 0 && (previewLeft -= numSamples) <= 0)
        {
            engine.noteOff (previewNoteOn, s);
            previewNoteOn = -1;
        }

        std::vector<double> playing;
        engine.playPositions (playing);
        for (size_t i = 0; i < positions.size(); ++i)
            positions[i] = i < playing.size() ? playing[i] : -1.0;
    }

    std::vector<double> SamplerProcessor::playPositions() const
    {
        std::vector<double> out;
        for (auto& p : positions)
            if (const double v = p.load(); v >= 0.0)
                out.push_back (v);
        return out;
    }

    juce::AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor (*this); }

    //==============================================================================
    void SamplerProcessor::setSample (SampleData::Ptr s, const juce::File& file, const juce::String& name)
    {
        encodedAudio = s != nullptr ? encodeAudio (*s) : juce::MemoryBlock();
        {
            const juce::SpinLock::ScopedLockType sl (sampleLock);
            sample = s;
        }
        sampleFile = file;
        soundName = name;
        status = {};
        updatePitch();
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }

    bool SamplerProcessor::loadSampleFile (const juce::File& file)
    {
        auto s = SampleData::load (file, formats, 60.0);
        if (s == nullptr)
        {
            status = "Cannot read " + file.getFileName();
            return false;
        }
        setSample (s, file, file.getFileNameWithoutExtension());
        return true;
    }

    bool SamplerProcessor::applyPatch (const juce::var& patch)
    {
        if (const auto* params = patch.getProperty ("params", juce::var()).getDynamicObject())
            for (const auto& p : params->getProperties())
                if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (p.name.toString())))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) (double) p.value));
        if (const auto c = patch.getProperty ("colour", juce::var()); c.isString() && c.toString().isNotEmpty())
        {
            colour = juce::Colour::fromString (c.toString()).withAlpha (1.0f);
            colourFromPatch = true;
        }
        else if (c.isInt() || c.isInt64() || c.isDouble())
        {
            colour = juce::Colour ((juce::uint32) (juce::int64) c).withAlpha (1.0f);
            colourFromPatch = true;
        }

        // Recherche du son de la piste : on continue a chercher la ou elle en etait
        juce::File file (patch.getProperty ("sample", "").toString());
        if (const auto browse = patch.getProperty ("browse", juce::var()); browse.isObject())
        {
            if (const int c = categoryFromId (browse.getProperty ("category", "").toString()); c >= 0)
            {
                category = c;
                colourFromPatch = false;   // la couleur suit le type (et Settings > Track colours)
            }
            style = browse.getProperty ("style", "").toString();
            filter = browse.getProperty ("filter", "").toString();
            samePack = (bool) browse.getProperty ("samePack", false);
            favouritesOnly = (bool) browse.getProperty ("favouritesOnly", false);
            const auto similar = browse.getProperty ("similar", "").toString();
            similarRef = similar.isNotEmpty() ? juce::File (similar) : juce::File();
            recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, (int) browse.getProperty ("recent", 0));
            favourites.fromString (browse.getProperty ("favourites", "").toString());
            rootOnC = (bool) browse.getProperty ("rootOnC", false);   // Transpose arrive deja calee sur C
            // Le sample de la bibliotheque (◀ ▶ et les favoris le retrouvent) plutot que la copie du projet
            if (const juce::File fromLibrary (browse.getProperty ("libraryFile", "").toString()); fromLibrary.existsAsFile())
                file = fromLibrary;
        }
        const bool ok = file.existsAsFile() && loadSampleFile (file);
        if (! ok)
            status = "Sample not found: " + file.getFullPathName();
        const auto name = patch.getProperty ("name", "").toString();
        if (name.isNotEmpty() && ok)
            soundName = name + " - " + file.getFileNameWithoutExtension();
        changed();
        return ok;
    }

    bool SamplerProcessor::tryClaimPatch (const juce::File& claim)
    {
        if (stateRestored)
            return false;
        if (! claim.existsAsFile())
            return false;
        if ((juce::Time::getCurrentTime() - claim.getLastModificationTime()).inSeconds() > claimMaxAgeSeconds)
            return false;
        // Le premier plugin qui renomme le fichier le prend (les autres ne le trouvent plus)
        const auto taken = claim.getSiblingFile ("sampler.claim." + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        if (! claim.moveFileTo (taken))
            return false;
        const auto patch = juce::JSON::parse (taken.loadFileAsString());
        taken.deleteFile();
        stateRestored = true;   // ce plugin a son son : plus de reglage a prendre
        const bool ok = applyPatch (patch);
        // Reponse au script (il la lit pour ses avertissements)
        auto* answer = new juce::DynamicObject();
        answer->setProperty ("ok", ok);
        answer->setProperty ("message", ok ? juce::String() : status);
        claim.getSiblingFile ("sampler.answer").replaceWithText (juce::JSON::toString (juce::var (answer)));
        return true;
    }

    void SamplerProcessor::timerCallback()
    {
        if (stateRestored || ++claimTicks > 60 || tryClaimPatch())
            stopTimer();
    }

    //==============================================================================
    void SamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
    {
        juce::ValueTree state ("DovakySampler");
        state.setProperty ("version", 1, nullptr);
        state.setProperty ("name", soundName, nullptr);
        state.setProperty ("file", sampleFile.getFullPathName(), nullptr);
        state.setProperty ("colour", (int) colour.getARGB(), nullptr);
        state.setProperty ("patchColour", colourFromPatch, nullptr);
        state.setProperty ("category", juce::String (categoryInfo (category).id), nullptr);
        state.setProperty ("style", style, nullptr);
        state.setProperty ("filter", filter, nullptr);
        state.setProperty ("samePack", samePack, nullptr);
        state.setProperty ("favouritesOnly", favouritesOnly, nullptr);
        state.setProperty ("similar", similarRef != juce::File() ? similarRef.getFullPathName() : juce::String(), nullptr);
        state.setProperty ("recent", recentChoice, nullptr);
        state.setProperty ("rootOnC", rootOnC, nullptr);
        state.setProperty ("zeroSnap", zeroSnap, nullptr);
        if (favourites.count() > 0)
            state.setProperty ("favourites", favourites.toString(), nullptr);
        if (encodedAudio.getSize() > 0)
            state.setProperty ("audio", encodedAudio, nullptr);
        state.appendChild (apvts.copyState(), nullptr);
        juce::MemoryOutputStream out (dest, false);
        state.writeToStream (out);
    }

    void SamplerProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        const auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
        if (! state.hasType ("DovakySampler"))
            return;
        stateRestored = true;
        const auto params = state.getChildWithName (apvts.state.getType());
        if (params.isValid())
            apvts.replaceState (params);
        colour = juce::Colour ((juce::uint32) (int) state.getProperty ("colour", (int) colour.getARGB()));
        const int savedCategory = categoryFromId (state.getProperty ("category", "").toString());
        colourFromPatch = savedCategory < 0 || (bool) state.getProperty ("patchColour", false);
        if (savedCategory >= 0)
            category = savedCategory;
        style = state.getProperty ("style", "").toString();
        filter = state.getProperty ("filter", "").toString();
        samePack = (bool) state.getProperty ("samePack", false);
        favouritesOnly = (bool) state.getProperty ("favouritesOnly", false);
        const auto similar = state.getProperty ("similar", "").toString();
        similarRef = similar.isNotEmpty() ? juce::File (similar) : juce::File();
        recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, (int) state.getProperty ("recent", 0));
        rootOnC = (bool) state.getProperty ("rootOnC", false);
        zeroSnap = (bool) state.getProperty ("zeroSnap", true);
        favourites.fromString (state.getProperty ("favourites", "").toString());
        const juce::File file (state.getProperty ("file", "").toString());
        SampleData::Ptr s;
        if (const auto* block = state.getProperty ("audio").getBinaryData())
            s = decodeAudio (*block, formats);
        if (s == nullptr && file.existsAsFile())
            s = SampleData::load (file, formats, 60.0);
        if (s != nullptr)
            s->file = file;
        setSample (s, file, state.getProperty ("name", "").toString());
        if (s == nullptr && file != juce::File())
            status = "Sample not found: " + file.getFullPathName();
        changed();
    }

    //==============================================================================
    juce::MemoryBlock encodeAudio (const SampleData& s)
    {
        juce::MemoryBlock block;
        const auto& b = s.buffer;
        if (b.getNumSamples() == 0)
            return block;
        auto write = [&] (juce::AudioFormat& format, int bits)
        {
            block.reset();
            auto* stream = new juce::MemoryOutputStream (block, false);
            std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (stream, s.sampleRate, (unsigned int) b.getNumChannels(),
                                                                                    bits, {}, 0));
            if (writer == nullptr)
            {
                delete stream;
                return false;
            }
            const bool ok = writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
            writer.reset();   // vide le flux dans "block"
            return ok && block.getSize() > 0;
        };
        juce::FlacAudioFormat flac;
        if (write (flac, 24))
            return block;
        juce::WavAudioFormat wav;
        if (write (wav, 32))
            return block;
        return {};
    }

    SampleData::Ptr decodeAudio (const juce::MemoryBlock& block, juce::AudioFormatManager& formats)
    {
        std::unique_ptr<juce::AudioFormatReader> reader (
            formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (block, false)));
        if (reader == nullptr || reader->lengthInSamples <= 0)
            return nullptr;
        SampleData::Ptr s = new SampleData();
        s->sampleRate = reader->sampleRate;
        s->buffer.setSize ((int) juce::jmin<juce::uint32> (2, reader->numChannels), (int) reader->lengthInSamples);
        reader->read (&s->buffer, 0, (int) reader->lengthInSamples, 0, true, true);
        s->analyseLevel();
        return s;
    }
}

#if ! DOVAKY_SAMPLER_NO_ENTRY
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new dovaky::sampler::SamplerProcessor();
}
#endif
