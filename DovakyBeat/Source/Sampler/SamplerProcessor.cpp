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
    juce::File updateFile() { return jobsFolder().getChildFile ("sampler.update"); }

    namespace
    {
        juce::NormalisableRange<float> msRange (float max, float start = 0.0f)
        {
            return juce::NormalisableRange<float> (start, max, 0.01f, 0.3f);
        }

        juce::AudioParameterFloatAttributes ms() { return juce::AudioParameterFloatAttributes().withLabel ("ms"); }
        juce::AudioParameterFloatAttributes percent() { return juce::AudioParameterFloatAttributes().withLabel ("%"); }

        /** x0.25 .. x4, logarithmique : x1 au milieu. */
        juce::NormalisableRange<float> timeScaleRange()
        {
            return juce::NormalisableRange<float> ((float) Settings::minTime, (float) Settings::maxTime,
                                                   [] (float lo, float hi, float v) { return lo * std::pow (hi / lo, v); },
                                                   [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); },
                                                   [] (float lo, float hi, float v) { return juce::jlimit (lo, hi, v); });
        }

        juce::AudioParameterFloatAttributes timeScale()
        {
            return juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
            {
                return "x" + juce::String (v, v >= 1.0f ? 2 : 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
            });
        }

        juce::AudioParameterFloatAttributes degrees()
        {
            return juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
            {
                // Entier : sans decimale (et jamais "-0" ni 2.7e-06 pour un zero a l'arrondi pres)
                const bool whole = std::abs (v - std::round (v)) < 0.05f;
                return (whole ? juce::String (juce::roundToInt (v)) : juce::String (v, 1)) + juce::String::fromUTF8 ("\xc2\xb0");
            });
        }

        juce::NormalisableRange<float> frequencyRange()
        {
            return juce::NormalisableRange<float> (Settings::minFilterHz, Settings::maxFilterHz,
                                                   [] (float lo, float hi, float v) { return lo * std::pow (hi / lo, v); },
                                                   [] (float lo, float hi, float v) { return std::log (v / lo) / std::log (hi / lo); },
                                                   [] (float lo, float hi, float v) { return juce::jlimit (lo, hi, v); });
        }
    }

    juce::String paramId (const char* id, int layer)
    {
        return layer == 0 ? juce::String (id) : "b_" + juce::String (id);
    }

    juce::AudioProcessorValueTreeState::ParameterLayout SamplerProcessor::createLayout()
    {
        using namespace juce;
        AudioProcessorValueTreeState::ParameterLayout layout;
        layout.add (std::make_unique<AudioParameterBool> (ParameterID { ids::layer, 1 }, "Layer B", false));

        for (int layer = 0; layer < numLayers; ++layer)
        {
            const String prefix = layer == 0 ? String() : String ("B ");
            auto pid = [layer] (const char* id) { return ParameterID { paramId (id, layer), 1 }; };
            auto addFloat = [&] (const char* id, const char* name, NormalisableRange<float> range, float def,
                                 AudioParameterFloatAttributes attributes = {})
            {
                layout.add (std::make_unique<AudioParameterFloat> (pid (id), prefix + name, range, def, attributes));
            };
            auto curve = [&] (const char* id, const char* name) { addFloat (id, name, NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f); };
            const auto db = AudioParameterFloatAttributes().withLabel ("dB");
            const auto pc = percent();

            addFloat (ids::start, "Start", msRange (2000.0f), 0.0f, ms());
            StringArray lengths;
            for (int c = 0; c < numLengthChoices; ++c)
                lengths.add (String::fromUTF8 (lengthChoiceName (c)));
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::length), prefix + "Length", lengths, fullLengthChoice));
            addFloat (ids::lengthMs, "Free length", NormalisableRange<float> (5.0f, 10000.0f, 0.01f, 0.3f), 250.0f, ms());
            addFloat (ids::release, "Release", msRange (5000.0f, 1.0f), 8.0f, ms());
            curve (ids::releaseCurve, "Release curve");
            addFloat (ids::glide, "Glide", msRange (2000.0f), 0.0f, ms());
            addFloat (ids::ampMix, "Amp mix", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, pc);
            addFloat (ids::ampTime, "Amp time", timeScaleRange(), 1.0f, timeScale());
            addFloat (ids::pitchMix, "Pitch mix", NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 100.0f, pc);
            addFloat (ids::pitchTimeScale, "Pitch time", timeScaleRange(), 1.0f, timeScale());
            addFloat (ids::offset, "Offset", NormalisableRange<float> (-maxOffsetMs, maxOffsetMs, 0.01f), 0.0f, ms());
            addFloat (ids::phase, "Phase", NormalisableRange<float> (-180.0f, 180.0f, 0.1f), 0.0f, degrees());
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::alignBypass), prefix + "Offset + Phase off", false));
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::mode), prefix + "Mode", StringArray { "One-shot", "Gate" }, 1));
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::voices), prefix + "Voices", StringArray { "Mono", "Poly" }, 0));
            layout.add (std::make_unique<AudioParameterInt> (pid (ids::root), prefix + "Root note", 0, 127, 60,
                                                             AudioParameterIntAttributes().withStringFromValueFunction (
                                                                 [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
            layout.add (std::make_unique<AudioParameterInt> (pid (ids::transpose), prefix + "Transpose", -48, 48, 0,
                                                             AudioParameterIntAttributes().withLabel ("st")));
            addFloat (ids::fine, "Fine", NormalisableRange<float> (-100.0f, 100.0f, 0.1f), 0.0f, AudioParameterFloatAttributes().withLabel ("ct"));
            addFloat (ids::volume, "Volume", NormalisableRange<float> (Settings::minVolumeDb, 24.0f, 0.01f, 2.0f), Settings::defaultVolumeDb,
                      AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int)
                      {
                          return v <= Settings::minVolumeDb + 0.005f ? String ("-inf") : String (v, 1);
                      }));
            addFloat (ids::velocity, "Velocity", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, pc);

            // Filtre : frequences sur une echelle logarithmique ; aux bouts, pas de filtre
            auto hz = [] (bool lowIsOff)
            {
                return AudioParameterFloatAttributes().withStringFromValueFunction ([lowIsOff] (float v, int)
                {
                    if (lowIsOff ? v <= Settings::minFilterHz * 1.001f : v >= Settings::maxFilterHz * 0.999f)
                        return String ("Off");
                    return v >= 1000.0f ? String (v / 1000.0f, v >= 10000.0f ? 1 : 2) + " kHz" : String (roundToInt (v)) + " Hz";
                });
            };
            addFloat (ids::hpf, "Low cut", frequencyRange(), Settings::minFilterHz, hz (true));
            addFloat (ids::hpfRes, "Low cut resonance", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pc);
            addFloat (ids::lpf, "High cut", frequencyRange(), Settings::maxFilterHz, hz (false));
            addFloat (ids::lpfRes, "High cut resonance", NormalisableRange<float> (0.0f, 100.0f, 0.1f), 0.0f, pc);
            const StringArray slopes { "12 dB", "24 dB", "36 dB", "48 dB" };
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::hpfSlope), prefix + "Low cut slope", slopes, 0));
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::lpfSlope), prefix + "High cut slope", slopes, 0));
            addFloat (ids::keyTrack, "Key tracking", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 100.0f, pc);
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::filterOn), prefix + "Filter on", false));

            addFloat (ids::noise, "Noise", NormalisableRange<float> (0.0f, 100.0f, 0.1f, 0.5f), 0.0f, pc);
            curve (ids::noiseColour, "Noise colour");
            addFloat (ids::noiseBass, "Noise bass", NormalisableRange<float> (0.0f, 100.0f, 1.0f), 50.0f, pc);
            layout.add (std::make_unique<AudioParameterChoice> (pid (ids::noiseRoute), prefix + "Noise routing",
                                                                StringArray { "Pre filter", "Post filter" }, 0));
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::noiseOn), prefix + "Noise on", false));

            layout.add (std::make_unique<AudioParameterBool> (pid (ids::parts), prefix + "Tonal / noise", false));
            // Volume de chaque partie : de -inf (tout en bas) a 0 dB
            const auto level = NormalisableRange<float> (PartsSettings::muteDb, 0.0f, 0.01f, 2.5f);
            const auto levelText = AudioParameterFloatAttributes().withLabel ("dB").withStringFromValueFunction ([] (float v, int)
            {
                return v <= PartsSettings::muteDb + 0.005f ? String ("-inf") : String (v, 1);
            });
            const auto eq = NormalisableRange<float> (-18.0f, 18.0f, 0.1f);
            addFloat (ids::tonalLevel, "Tonal level", level, 0.0f, levelText);
            addFloat (ids::tonalLow, "Tonal low", eq, 0.0f, db);
            addFloat (ids::tonalMid, "Tonal mid", eq, 0.0f, db);
            addFloat (ids::tonalHigh, "Tonal high", eq, 0.0f, db);
            addFloat (ids::noiseLevel, "Noise part level", level, 0.0f, levelText);
            addFloat (ids::noiseLow, "Noise part low", eq, 0.0f, db);
            addFloat (ids::noiseMid, "Noise part mid", eq, 0.0f, db);
            addFloat (ids::noiseHigh, "Noise part high", eq, 0.0f, db);
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::tonalSolo), prefix + "Tonal solo", false));
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::noiseSolo), prefix + "Noise part solo", false));
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::mute), (layer == 0 ? "A " : prefix) + "Mute", false));
            layout.add (std::make_unique<AudioParameterBool> (pid (ids::solo), (layer == 0 ? "A " : prefix) + "Solo", false));
        }
        // Lien avec un autre Dovaky Sampler
        auto addBool = [&] (const char* id, const char* name, bool def)
        {
            layout.add (std::make_unique<AudioParameterBool> (ParameterID { id, 1 }, name, def));
        };
        auto addMs = [&] (const char* id, const char* name, float lo, float hi, float def)
        {
            layout.add (std::make_unique<AudioParameterFloat> (ParameterID { id, 1 }, name, NormalisableRange<float> (lo, hi, 0.1f, 0.5f), def,
                                                               AudioParameterFloatAttributes().withLabel ("ms").withStringFromValueFunction (
                                                                   [] (float v, int) { return String (v, v < 100.0f ? 1 : 0); })));
        };
        addBool (ids::linkOn, "Link on", true);
        addBool (ids::linkPhase, "Link phase", true);
        addBool (ids::linkCut, "Link handoff", false);
        addMs (ids::linkAt, "Link handoff time", 5.0f, 500.0f, 90.0f);
        addMs (ids::linkFade, "Link handoff fade", 1.0f, 200.0f, 30.0f);
        addBool (ids::linkLow, "Link handoff lows only", false);
        addBool (ids::linkTail, "Link handoff cuts the tail", true);
        addBool (ids::linkPitch, "Link pitch", false);
        layout.add (std::make_unique<AudioParameterFloat> (ParameterID { ids::linkAmount, 1 }, "Link pitch amount", NormalisableRange<float> (0.0f, 100.0f, 1.0f),
                                                           100.0f, AudioParameterFloatAttributes().withLabel ("%")));
        return layout;
    }

    SamplerProcessor::SamplerProcessor()
        : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                                           .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
          apvts (*this, nullptr, "Params", createLayout())
    {
        formats.registerBasicFormats();
        for (auto& layer : layers)
            for (auto& p : layer.positions)
                p = -1.0;
        uid = juce::Uuid().toString();
        LinkHub::get().add (this);
        startTimer (50);   // un reglage depose par le script Ableton ? les parties tonale / bruit a rejouer ?
    }

    SamplerProcessor::~SamplerProcessor()
    {
        stopTimer();
        port->cutTail = false;
        LinkHub::get().remove (this);
        if (auto* lib = getLibrary())
            lib->removeChangeListener (this);
    }

    //==============================================================================
    namespace
    {
        std::atomic<juce::uint32>& chosenColour()
        {
            static std::atomic<juce::uint32> argb { 0 };   // 0 : celle par defaut
            return argb;
        }

        juce::PropertiesFile::Options preferencesOptions()
        {
            juce::PropertiesFile::Options options;
            options.storageFormat = juce::PropertiesFile::storeAsXML;
            options.millisecondsBeforeSaving = -1;
            return options;
        }
    }

    juce::Colour defaultSamplerColour() { return juce::Colour (0xff9b87ff); }

    juce::Colour samplerColour()
    {
        const auto argb = chosenColour().load();
        return argb != 0 ? juce::Colour (argb) : defaultSamplerColour();
    }

    juce::File samplerPreferencesFile (SampleDatabase& db) { return db.getSettings().getFile().getSiblingFile ("sampler.xml"); }

    void loadSamplerColour (const juce::File& preferences)
    {
        const auto hex = juce::PropertiesFile (preferences, preferencesOptions()).getValue ("colour");
        chosenColour() = hex.isEmpty() ? 0u : ((juce::uint32) hex.getHexValue64() | 0xff000000u);
    }

    void saveSamplerColour (const juce::File& preferences, juce::Colour colour)
    {
        const bool isDefault = colour.withAlpha (1.0f) == defaultSamplerColour();
        chosenColour() = isDefault ? 0u : (colour.getARGB() | 0xff000000u);
        juce::PropertiesFile file (preferences, preferencesOptions());
        if (isDefault)
            file.removeValue ("colour");
        else
            file.setValue ("colour", colour.withAlpha (1.0f).toString());
        file.save();
    }

    //==============================================================================
    SamplerLibrary::SamplerLibrary() : db (SampleDatabase::defaultDataDirectory(), false)
    {
        loadSamplerColour (samplerPreferencesFile (db));
        cacheStamp = db.getCacheFile().getLastModificationTime();
        preferencesStamp = samplerPreferencesFile (db).getLastModificationTime();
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
        if (const auto t = samplerPreferencesFile (db).getLastModificationTime(); t != preferencesStamp)
        {
            preferencesStamp = t;   // la couleur choisie dans un autre logiciel (les autres sampler d'ici l'ont deja)
            loadSamplerColour (samplerPreferencesFile (db));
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
        const auto& l = L();
        q.category = l.category;
        q.style = l.style;
        q.filter = l.filter;
        q.loops = false;
        q.samePack = l.samePack;
        q.favouritesOnly = l.favouritesOnly;
        q.similarRef = l.similarRef;
        q.recentCutoff = recentCutoffFor (l.recentChoice);
        return q;
    }

    juce::Array<juce::File> SamplerProcessor::candidates (bool& restrictedToPack)
    {
        return soundCandidates (getDatabase(), favourites, currentQuery(), L().sampleFile, restrictedToPack);
    }

    juce::String SamplerProcessor::getPack() { return packOf (getDatabase(), L().sampleFile); }

    int SamplerProcessor::getLibraryPosition (int& total)
    {
        bool inPack = false;
        const auto list = candidates (inPack);
        total = list.size();
        return list.indexOf (L().sampleFile);
    }

    void SamplerProcessor::setCategory (int newCategory)
    {
        if (newCategory < 0 || newCategory >= numCategories || ! isLaneCategory (newCategory) || isLoopOnlyCategory (newCategory))
            return;
        auto& l = L();
        if (newCategory == l.category)
            return;
        l.category = newCategory;
        l.similarRef = juce::File();
        l.style = styleToKeep (getDatabase(), l.style, l.category, false);
        randomSample();
        changed();
    }

    bool SamplerProcessor::setSimilar (bool on)
    {
        SampleEntry entry;
        auto& l = L();
        if (on && (l.sampleFile == juce::File() || ! getDatabase().getEntry (l.sampleFile, entry) || entry.features.empty()))
        {
            status = "Similar: this sound is not analysed yet (it must be in the sample library).";
            on = false;
        }
        l.similarRef = on ? l.sampleFile : juce::File();
        changed();
        return on;
    }

    void SamplerProcessor::toggleFavourite()
    {
        const auto& l = L();
        if (l.sampleFile == juce::File())
            return;
        const bool now = favourites.toggle (l.sampleFile, l.category, false);
        status = (now ? juce::String::fromUTF8 ("\u2605 Kept in favourites: ") : juce::String ("Removed from favourites: "))
                 + l.sampleFile.getFileNameWithoutExtension();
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
        int index = list.indexOf (L().sampleFile);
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
        const int current = list.indexOf (L().sampleFile);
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
        if (L().rootOnC)
            applyRootOnC();
        changed();
        return true;
    }

    void SamplerProcessor::updatePitch()
    {
        const auto s = getSample();
        L().detectedPitch = s != nullptr ? s->detectedPitch (isBassTuningCategory (L().category)) : -1.0f;
    }

    void SamplerProcessor::applyRootOnC()
    {
        const float detectedPitch = L().detectedPitch;
        if (detectedPitch < 0.0f)
        {
            status = "On C: the pitch of this sound is unknown (played as it is).";
            return;
        }
        // La note racine joue la hauteur du son : on la decale pour qu'elle joue un C (C3 -> C3).
        const int rootNote = juce::roundToInt (apvts.getRawParameterValue (pid (ids::root))->load());
        double t = rootNote - detectedPitch;
        while (t > 48.0) t -= 12.0;
        while (t < -48.0) t += 12.0;
        const int semitones = (int) std::round (t);
        setParam (ids::transpose, (float) semitones);
        setParam (ids::fine, (float) std::round ((t - semitones) * 100.0));
    }

    void SamplerProcessor::setParam (const char* id, float value)
    {
        if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (pid (id))))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    void SamplerProcessor::setRootOnC (bool on)
    {
        L().rootOnC = on;
        if (on)
            applyRootOnC();
        else
            for (auto* id : { ids::transpose, ids::fine })
                setParam (id, 0.0f);
        changed();
    }

    void SamplerProcessor::setEditLayer (int layer)
    {
        layer = juce::jlimit (0, numLayers - 1, layer);
        if (layer == editLayer)
            return;
        editLayer = layer;
        if (layer > 0 && ! isLinked() && ! hasLayerSound (layer))
        {
            // Un layer tout neuf : un son du meme type et du meme style que A
            L().category = layers[0].category;
            L().style = layers[0].style;
            randomSample();
        }
        changed();
    }

    void SamplerProcessor::setPreferredColour (juce::Colour colour)
    {
        saveSamplerColour (samplerPreferencesFile (getDatabase()), colour);
        if (auto* lib = getLibrary())
            lib->sendChangeMessage();   // les autres Dovaky Sampler ouverts
        changed();
    }

    void SamplerProcessor::setFollowingPitch (bool on)
    {
        followPitch = on;
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        changed();
    }

    bool SamplerProcessor::hasLayerSound (int layer) const
    {
        const auto& l = layers[(size_t) juce::jlimit (0, numLayers - 1, layer)];
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return l.sample != nullptr || l.sampleFile != juce::File();
    }

    bool SamplerProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
    {
        const auto out = layouts.getMainOutputChannelSet();
        if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
            return false;
        // Le sidechain (pour l'affichage) : absent, coupe, mono ou stereo
        const auto in = layouts.inputBuses.isEmpty() ? juce::AudioChannelSet::disabled() : layouts.inputBuses.getReference (0);
        return in.isDisabled() || in == juce::AudioChannelSet::mono() || in == juce::AudioChannelSet::stereo();
    }

    void SamplerProcessor::prepareToPlay (double sampleRate, int maximumBlock)
    {
        sidechainCopy.setSize (2, juce::jmax (maximumBlock, 4096));
        layerMix.setSize (2, juce::jmax (maximumBlock, 4096));
        layerGain.fill (-1.0f);
        maxBlock = juce::jmax (1, maximumBlock);
        duck.reset();
        duckDepth = 0.0f;
        duckHpf.setup (150.0, 0.0f, 1, sampleRate, true);
        duckHpf.reset();
        songParts.fill ({});
        port->busy = false;
        sidechainRate = sampleRate;
        sidechainRecording = false;
        sidechainRawWritten = 0;
        sidechainPre = 0;
        sidechainAnchor = 0.0;
        soundIdle = true;
        std::fill (preRollRing.get(), preRollRing.get() + sidechainPreRollSamples, 0.0f);
        preRollPos = 0;
        for (auto& layer : layers)
            layer.pendingCount = 0;
        positionsNow.reserve (64);
        updateLatency();
        for (auto& layer : layers)
        {
            layer.engine.setSampleRate (sampleRate);
            layer.engine.allNotesOff();
        }
    }

    bool SamplerProcessor::isLayerHeard (int layer) const
    {
        auto on = [this] (const char* id, int l) { return apvts.getRawParameterValue (paramId (id, l))->load() > 0.5f; };
        const bool layerOn = isLayerOn();
        const bool anySolo = on (ids::solo, 0) || (layerOn && on (ids::solo, 1));
        return ! on (ids::mute, layer) && (! anySolo || (on (ids::solo, layer) && (layer == 0 || layerOn)));
    }

    PartsSettings SamplerProcessor::partsFor (int layer) const
    {
        auto value = [this, layer] (const char* id) { return apvts.getRawParameterValue (paramId (id, layer))->load(); };
        PartsSettings p;
        p.on = value (ids::parts) > 0.5f;
        p.tonalDb = value (ids::tonalLevel);
        p.noiseDb = value (ids::noiseLevel);
        p.tonalEq[0] = value (ids::tonalLow);
        p.tonalEq[1] = value (ids::tonalMid);
        p.tonalEq[2] = value (ids::tonalHigh);
        p.noiseEq[0] = value (ids::noiseLow);
        p.noiseEq[1] = value (ids::noiseMid);
        p.noiseEq[2] = value (ids::noiseHigh);
        p.tonalSolo = value (ids::tonalSolo) > 0.5f;
        p.noiseSolo = value (ids::noiseSolo) > 0.5f;
        return p;
    }

    Settings SamplerProcessor::settingsFor (int layer) const
    {
        auto value = [this, layer] (const char* id) { return apvts.getRawParameterValue (paramId (id, layer))->load(); };
        Settings s;
        const int choice = juce::roundToInt (value (ids::length));
        s.shape.startMs = value (ids::start);
        s.shape.attackMs = 0.0;   // l'attaque est dans l'enveloppe de volume
        s.shape.lengthBeats = lengthChoiceBeats (choice);
        s.shape.lengthMs = choice == freeLengthChoice ? (double) value (ids::lengthMs) : 0.0;
        s.shape.fadePercent = 0.0f;   // pas de fondu : la fin de la duree lance le release
        {
            const juce::SpinLock::ScopedLockType sl (envelopeLock);
            s.amp = layers[(size_t) layer].amp;
            s.pitch = layers[(size_t) layer].pitch;
        }
        s.releaseMs = value (ids::release);
        s.releaseCurve = value (ids::releaseCurve) / 100.0f;
        s.glideMs = value (ids::glide);
        s.ampMix = value (ids::ampMix) / 100.0f;
        s.ampTime = value (ids::ampTime);
        s.pitchMix = value (ids::pitchMix) / 100.0f;
        s.pitchTime = value (ids::pitchTimeScale);
        s.followPitch = followPitch.load();
        s.gate = value (ids::mode) > 0.5f;
        s.poly = value (ids::voices) > 0.5f;
        s.rootNote = juce::roundToInt (value (ids::root));
        s.transpose = (float) juce::roundToInt (value (ids::transpose)) + value (ids::fine) / 100.0f;
        s.volumeDb = value (ids::volume);
        s.velocity = value (ids::velocity) / 100.0f;
        s.hpfHz = value (ids::hpf);
        s.hpfResonance = value (ids::hpfRes) / 100.0f;
        s.lpfHz = value (ids::lpf);
        s.lpfResonance = value (ids::lpfRes) / 100.0f;
        s.hpfSlope = juce::roundToInt (value (ids::hpfSlope));
        s.lpfSlope = juce::roundToInt (value (ids::lpfSlope));
        s.keyTrack = value (ids::keyTrack) / 100.0f;
        s.noiseLevel = value (ids::noise) / 100.0f;
        s.noiseColour = value (ids::noiseColour) / 100.0f;
        s.noiseBass = value (ids::noiseBass) / 100.0f;
        s.noisePostFilter = value (ids::noiseRoute) > 0.5f;
        // Sections coupees : comme si elles etaient au neutre (les reglages restent pour les rallumer)
        if (value (ids::filterOn) < 0.5f)
        {
            s.hpfHz = Settings::minFilterHz;
            s.lpfHz = Settings::maxFilterHz;
        }
        if (value (ids::noiseOn) < 0.5f)
            s.noiseLevel = 0.0f;
        if (layer == 0 && isLinked())
        {
            {
                const juce::SpinLock::ScopedLockType sl (linkLock);
                s.link = linkTone;
            }
            const bool on = linkParam (ids::linkOn);
            if (! on || ! linkParam (ids::linkPhase))
                s.link.hilbert = nullptr;
            s.link.shiftMs = heardOffsetMs (0);
            s.link.amount = on && linkParam (ids::linkPitch) ? linkValue (ids::linkAmount) / 100.0f : 0.0f;
        }
        return s;
    }

    namespace
    {
        /** Les anciens parametres de l'enveloppe (value : leur valeur, ou def s'ils manquent) en points. */
        template <typename ValueFn>
        void legacyEnvelopes (ValueFn value, Envelope& amp, Envelope& pitch)
        {
            amp = Envelope::fromAdsr (value (ids::attack, 0.0f), value (ids::attackCurve, 0.0f) / 100.0f, value (ids::decay, 0.0f),
                                      value (ids::decayCurve, 0.0f) / 100.0f, value (ids::sustain, 100.0f) / 100.0f);
            pitch = Envelope::fromPitchDrop (value (ids::pitchEnv, 0.0f), value (ids::pitchTime, 40.0f), value (ids::pitchCurve, 0.0f) / 100.0f);
        }

        void sanitize (Envelope& e, SamplerProcessor::Env which)
        {
            if (which == SamplerProcessor::Env::amp)
                e.sanitize (0.0f, 1.0f, true);
            else
                e.sanitize (-SamplerProcessor::maxPitchEnv, SamplerProcessor::maxPitchEnv);
        }
    }

    Envelope SamplerProcessor::envelopeFor (int layer, Env which) const
    {
        const auto& l = layers[(size_t) juce::jlimit (0, numLayers - 1, layer)];
        const juce::SpinLock::ScopedLockType sl (envelopeLock);
        return which == Env::amp ? l.amp : l.pitch;
    }

    void SamplerProcessor::setEnvelope (Env which, const Envelope& e)
    {
        auto copy = e;
        sanitize (copy, which);
        {
            const juce::SpinLock::ScopedLockType sl (envelopeLock);
            (which == Env::amp ? L().amp : L().pitch) = copy;
        }
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
    }

    SampleData::Ptr SamplerProcessor::getSample() const
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return L().sample;
    }

    SampleData::Ptr SamplerProcessor::getPlayedSample() const
    {
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return L().played != nullptr ? L().played : L().sample;
    }

    SeparatedParts SamplerProcessor::getParts() const
    {
        return L().partsOf != nullptr && L().partsOf == getSample().get() ? L().parts : SeparatedParts();
    }

    float SamplerProcessor::phaseDegrees (int layer) const
    {
        return apvts.getRawParameterValue (paramId (ids::phase, layer))->load();
    }

    bool SamplerProcessor::updateParts()
    {
        bool any = false;
        for (int i = 0; i < numLayers; ++i)
        {
            auto& l = layers[(size_t) i];
            SampleData::Ptr source;
            {
                const juce::SpinLock::ScopedLockType sl (sampleLock);
                source = l.sample;
            }
            auto setPlayed = [&] (SampleData::Ptr p)
            {
                if (l.played == p)
                    return;
                const juce::SpinLock::ScopedLockType sl (sampleLock);
                l.played = p;
                any = true;
            };
            auto setUnrotated = [&] (SampleData::Ptr p)
            {
                if (l.unrotated == p)
                    return;
                const juce::SpinLock::ScopedLockType sl (sampleLock);
                l.unrotated = p;
            };
            auto wanted = partsFor (i);
            const float phase = wrapDegrees (heardPhaseDegrees (i));
            const bool rotate = std::abs (phase) >= 0.05f;
            const bool partsNeutral = ! wanted.on || wanted.isNeutral();
            if (source == nullptr || (partsNeutral && ! rotate))
            {
                // Rien a changer : le son d'origine, exactement
                setPlayed (nullptr);
                setUnrotated (nullptr);
                l.mixed = nullptr;
                l.renderedParts = {};
                l.renderedPhase = 0.0f;
                continue;
            }

            // Le son avant la rotation : celui d'origine, ou avec les reglages des parties
            SampleData::Ptr base = source;
            if (partsNeutral)
            {
                l.mixed = nullptr;
                l.renderedParts = {};
            }
            else
            {
                if (l.partsOf != source.get())
                {
                    l.parts = separateParts (*source);
                    l.partsOf = source.get();
                    l.mixed = nullptr;
                }
                if (l.mixed == nullptr || wanted != l.renderedParts)
                {
                    l.mixed = mixParts (l.parts, wanted);
                    l.renderedParts = wanted;
                }
                if (l.mixed != nullptr)
                    base = l.mixed;
            }
            setUnrotated (base == source ? nullptr : base);
            if (! rotate)
            {
                setPlayed (base);
                l.renderedPhase = 0.0f;
                continue;
            }

            // La rotation de phase : H du son calcule une fois, puis x cos - H sin a chaque reglage
            if (l.hilbertBase != base)
            {
                l.hilbert = hilbert (*base);
                l.hilbertBase = base;
                l.renderedPhase = 0.0f;
            }
            if (l.played != nullptr && l.played != base && juce::approximatelyEqual (phase, l.renderedPhase))
                continue;
            setPlayed (rotatePhase (*base, *l.hilbert, phase));
            l.renderedPhase = phase;
        }
        return any;
    }

    void SamplerProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
    {
        juce::ScopedNoDenormals noDenormals;
        // Le sidechain partage les canaux de la sortie : le garder avant de les effacer
        int sidechainChannels = 0;
        if (getBusCount (true) > 0 && getBus (true, 0)->isEnabled())
        {
            const auto in = getBusBuffer (buffer, true, 0);
            sidechainChannels = juce::jmin (in.getNumChannels(), sidechainCopy.getNumChannels());
            const int n = juce::jmin (in.getNumSamples(), sidechainCopy.getNumSamples());
            for (int c = 0; c < sidechainChannels; ++c)
                sidechainCopy.copyFrom (c, 0, in, c, 0, n);
        }
        sidechainConnected = sidechainChannels > 0;
        int sidechainNoteAt = -1;   // derniere note du bloc : l'enregistrement repart de la
        int sidechainMidiNow = -1;
        bool sidechainAgain = false;   // ... ou elle repart sans note, au meme endroit de la mesure
        buffer.clear();
        juce::int64 song = LinkPort::noSong;   // place dans le morceau (echantillons), si l'hote joue
        double hostBeat = -1.0, barBeats = 4.0;   // position de l'hote s'il joue (< 0 : non), longueur de la mesure
        if (auto* head = getPlayHead())
            if (auto pos = head->getPosition())
            {
                if (auto b = pos->getBpm())
                    bpm = *b;
                if (pos->getIsPlaying())
                {
                    hostBeat = pos->getPpqPosition().orFallback (-1.0);
                    if (const auto samples = pos->getTimeInSamples())
                        song = *samples;
                    else if (hostBeat >= 0.0 && bpm.load() > 0.0)
                        song = (juce::int64) std::llround (hostBeat * 60.0 / bpm.load() * linkRate());
                }
                if (const auto signature = pos->getTimeSignature(); signature.hasValue() && signature->numerator > 0 && signature->denominator > 0)
                    barBeats = signature->numerator * 4.0 / signature->denominator;
            }

        const bool layerOn = isLayerOn();
        if (layerWasOn && ! layerOn)
        {
            layers[1].engine.allNotesOff();   // B se tait (sans clic)
            layers[1].pendingCount = 0;
        }
        layerWasOn = layerOn;
        const int playing = layerOn ? numLayers : 1;

        std::array<Settings, numLayers> s;
        std::array<SampleData::Ptr, numLayers> current;
        {
            const juce::SpinLock::ScopedLockType sl (sampleLock);   // (tenu le temps d'une copie de pointeur ; sinon une note serait perdue)
            for (int i = 0; i < numLayers; ++i)
                current[(size_t) i] = layers[(size_t) i].played != nullptr ? layers[(size_t) i].played : layers[(size_t) i].sample;
        }
        for (int i = 0; i < numLayers; ++i)
        {
            s[(size_t) i] = settingsFor (i);
            layers[(size_t) i].engine.update (s[(size_t) i]);
        }
        const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        const double tempo = bpm.load();
        const int numSamples = buffer.getNumSamples();

        const double wallNow = juce::Time::getMillisecondCounterHiRes();
        // Le lien : le son de l'autre et ses notes ; ici, la queue a couper si un autre prend le relais
        LinkSound::Ptr otherSound;
        LinkPort::Ptr hits, tailPort;
        {
            const juce::SpinLock::ScopedLockType sl (linkLock);
            if (isLinked())
            {
                otherSound = linkSound;
                hits = otherPort;
            }
            // Plusieurs peuvent couper cette queue : celui qui joue
            for (auto* f : followers)
                if (tailPort == nullptr || (! tailPort->wantsTailCut (wallNow) && f->cutTail.load()))
                    tailPort = f;
        }
        port->alive = wallNow;
        songParts[(size_t) songPart] = { song, sampleClock, numSamples };
        songPart = (songPart + 1) % (int) songParts.size();
        const bool linkWorks = isLinked() && linkParam (ids::linkOn), turns = linkWorks && linkParam (ids::linkPhase) && otherSound != nullptr;
        const bool relay = isLinked() && linkParam (ids::linkCut) && hits != nullptr;
        const auto window = linkWindow (rate);
        if (relay)
        {
            const auto wantedDuck = linkDuckFor (rate);
            duck.at = wantedDuck.at;
            duck.fade = wantedDuck.fade;
            duck.pre = wantedDuck.pre;
            if (readingPort != hits.get())
            {
                readingPort = hits.get();
                nextEvent = hits->count();
                duck.reset();
            }
        }
        else
        {
            readingPort = nullptr;
        }

        // Chaque son recoit les notes avec son retard : la latence annoncee + son Offset (jamais negatif)
        std::array<int, numLayers> delays {};
        for (int i = 0; i < numLayers; ++i)
            delays[(size_t) i] = juce::jmax (0, latency.load() + (int) std::round (heardOffsetMs (i) * 0.001 * rate));
        auto schedule = [&] (int kind, int note, float velocity, int at)
        {
            for (int i = 0; i < numLayers; ++i)
            {
                auto& l = layers[(size_t) i];
                if ((kind == 0 && i >= playing) || l.pendingCount >= maxPendingEvents)
                    continue;
                const DelayedEvent e { sampleClock + at + delays[(size_t) i], kind, note, velocity };
                int k = l.pendingCount++;
                for (; k > 0 && l.pending[(size_t) k - 1].time > e.time; --k)
                    l.pending[(size_t) k] = l.pending[(size_t) k - 1];
                l.pending[(size_t) k] = e;
            }
        };
        auto noteOn = [&] (int note, float velocity, int at, bool counts = true)
        {
            sidechainNoteAt = at;
            sidechainAgain = false;
            sidechainMidiNow = note;
            if (counts)
                lastNote = note;
            if (isLayerHeard (0) || (layerOn && isLayerHeard (1)))
                port->push (song == LinkPort::noSong ? song : song + at, wallNow + at / rate * 1000.0);
            schedule (0, note, velocity, at);
        };
        auto noteOff = [&] (int note, int at) { schedule (1, note, 0.0f, at); };

        // Ecoute (bouton, clavier de l'interface) : une note tenue 0,4 s
        if (const int note = previewRequest.exchange (-1); note >= 0)
        {
            if (previewNoteOn >= 0)
                noteOff (previewNoteOn, 0);
            noteOn (note, 1.0f, 0, previewCounts.load());
            previewNoteOn = note;
            previewLeft = (int) (rate * 0.4);
        }

        keyboard.processNextMidiBuffer (midi, 0, numSamples, true);
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            const int at = juce::jlimit (0, numSamples, meta.samplePosition);
            if (m.isNoteOn())
                noteOn (m.getNoteNumber(), m.getFloatVelocity(), at);
            else if (m.isNoteOff())
                noteOff (m.getNoteNumber(), at);
            else if (m.isAllNotesOff() || m.isAllSoundOff())
                schedule (2, 0, 0.0f, at);
        }

        // Le sidechain affiche doit suivre ce qu'on change sur l'autre piste, meme sans nouvelle note : une fois le
        // son termine, il est repris a chaque mesure, la ou tombait la derniere note
        if (hostBeat >= 0.0 && tempo > 0.0)
        {
            const double samplesPerBeat = rate * 60.0 / tempo;
            if (sidechainNoteAt >= 0)
                sidechainAnchor = hostBeat + sidechainNoteAt / samplesPerBeat;
            else if (soundIdle)
            {
                const double bars = std::ceil ((hostBeat - sidechainAnchor) / barBeats - 0.5 / (samplesPerBeat * barBeats));   // (a un demi-echantillon pres)
                const double at = (sidechainAnchor + bars * barBeats - hostBeat) * samplesPerBeat;
                if (at < numSamples - 0.5)
                {
                    sidechainNoteAt = juce::jlimit (0, numSamples - 1, (int) std::round (at));
                    sidechainAgain = true;
                }
            }
        }

        if (relay)
            readHits (*hits, rate, wallNow, numSamples);

        // Chaque son joue ses notes arrivees a echeance dans ce bloc
        for (int i = 0; i < numLayers; ++i)
        {
            auto& l = layers[(size_t) i];
            // Mute / Solo : le son joue toujours (il reprend en route), dans un buffer a part qu'on baisse ou remonte en 5 ms
            float& gain = layerGain[(size_t) i];
            const float wanted = isLayerHeard (i) ? 1.0f : 0.0f;
            if (gain < 0.0f)
                gain = wanted;
            const bool relayed = i == 0 && (relay || duckDepth > 0.0f);
            const bool apart = gain < 1.0f || wanted < 1.0f || relayed;
            if (apart)
            {
                layerMix.setSize (buffer.getNumChannels(), numSamples, false, false, true);
                layerMix.clear();
            }
            auto& target = apart ? layerMix : buffer;
            int done = 0, used = 0;
            if (tailPort != nullptr)
                for (auto& v : l.engine.allVoices())
                {
                    v.tailCutting = tailPort->wantsTailCut (wallNow);
                    if (v.tailCutting && v.tailStart >= 0.0 && v.tailGone <= 0.0f)
                    {
                        const double fade = tailPort->fadeMs.load();   // les reglages de celui qui coupe
                        v.tailStart = juce::jmax (0.0, (tailPort->atMs.load() - 0.5 * fade) * 0.001 * rate - (delays[(size_t) i] - latency.load()));
                        v.tailFade = juce::jmax (1.0, fade * 0.001 * rate);
                        v.tailLowOnly = tailPort->lowOnly.load();
                    }
                }
            auto renderTo = [&] (int at)
            {
                l.engine.render (target, done, at - done);
                if (relayed)
                {
                    // Le relais : silence pendant le coup de l'autre (ou seulement sans les graves), puis le son revient
                    const float step = (float) (1.0 / (0.005 * rate)), low = linkParam (ids::linkLow) ? 1.0f : 0.0f;
                    for (int n = done; n < at; ++n)
                    {
                        duckDepth = juce::jlimit (0.0f, 1.0f, duckDepth + (relay && linkWorks ? step : -step));
                        duckLow = juce::jlimit (0.0f, 1.0f, duckLow + (low > duckLow ? step : -step));
                        const float gone = duckDepth * (1.0f - duck.gainAt (sampleClock + n));
                        for (int ch = 0; ch < juce::jmin (2, target.getNumChannels()); ++ch)
                        {
                            const float x = target.getSample (ch, n), high = duckHpf.process (x, ch);
                            target.setSample (ch, n, x + gone * (duckLow * high - x));
                        }
                    }
                }
                done = at;
            };
            constexpr auto noEvent = std::numeric_limits<juce::int64>::max();
            const int offsetSamples = delays[(size_t) i] - latency.load();
            // Une note jouee avec le coup a venir mais entendue avant lui (Offset negatif, ou jouee un rien plus tot) :
            // le silence commence avec elle, sinon son attaque passerait juste avant l'autre son
            auto joinNextHit = [&]
            {
                if (! relay || i != 0 || duck.numNext == 0)
                    return;
                for (int k = used; k < l.pendingCount; ++k)
                    if (const auto& e = l.pending[(size_t) k]; e.kind == 0 && e.time < duck.next[0]
                                                                   && (double) (duck.next[0] - (e.time - offsetSamples)) <= sameHitMs * 0.001 * rate + 1.0)
                        duck.startBefore (e.time);
            };
            joinNextHit();
            for (;;)
            {
                const auto noteTime = used < l.pendingCount ? l.pending[(size_t) used].time : noEvent;
                const auto hitTime = relayed && duck.numNext > 0 ? duck.next[0] : noEvent;
                if (juce::jmin (noteTime, hitTime) >= sampleClock + numSamples)
                    break;
                const int at = (int) juce::jlimit ((juce::int64) 0, (juce::int64) numSamples, juce::jmin (noteTime, hitTime) - sampleClock);
                renderTo (juce::jmax (done, at));
                if (hitTime <= noteTime)
                {
                    // L'autre frappe : les notes tenues se taisent, et reviendront en phase avec lui
                    duck.take();
                    joinNextHit();
                    if (turns)
                        for (auto& v : l.engine.allVoices())
                            if (v.isActive() && ! v.isReleasing())
                                v.turnTo (linkRotation (v, *otherSound, (double) (sampleClock + done - duck.last), window.getStart(), window.getEnd(), rate),
                                          (int) (relayPreMs * 0.001 * rate));
                    continue;
                }
                const auto e = l.pending[(size_t) used++];
                if (e.kind == 0)
                {
                    l.engine.noteOn (e.note, e.velocity, current[(size_t) i], s[(size_t) i], tempo);
                    auto* v = l.engine.newest();
                    if (v != nullptr && v->elapsed == 0)
                    {
                        if (i == 0 && turns)
                        {
                            // Le coup en cours, s'il y en a un ; sinon comme si l'autre jouait la meme note en meme temps
                            double age = offsetSamples;
                            if (relay && duck.last != LinkDuck::never && (double) (e.time - duck.last) < window.getEnd())
                                age = (double) (e.time - duck.last);
                            v->turnTo (linkRotation (*v, *otherSound, age, window.getStart(), window.getEnd(), rate), (int) (0.0015 * rate));
                        }
                        if (tailPort != nullptr && tailPort->cutTail.load())
                        {
                            const double fade = tailPort->fadeMs.load();
                            v->tailStart = juce::jmax (0.0, (tailPort->atMs.load() - 0.5 * fade) * 0.001 * rate - offsetSamples);
                            v->tailFade = juce::jmax (1.0, fade * 0.001 * rate);
                            v->tailLowOnly = tailPort->lowOnly.load();
                            v->tailHpf.setup (150.0, 0.0f, 1, rate, true);
                            v->tailHpf.reset();
                        }
                    }
                }
                else if (e.kind == 1)
                    l.engine.noteOff (e.note, s[(size_t) i]);
                else
                    l.engine.allNotesOff();
            }
            renderTo (numSamples);
            if (apart)
            {
                const float step = (float) (1.0 / (0.005 * rate));
                for (int n = 0; n < numSamples; ++n)
                {
                    gain = wanted > gain ? juce::jmin (wanted, gain + step) : juce::jmax (wanted, gain - step);
                    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                        buffer.addSample (ch, n, layerMix.getSample (ch, n) * gain);
                }
            }
            for (int k = used; k < l.pendingCount; ++k)
                l.pending[(size_t) (k - used)] = l.pending[(size_t) k];
            l.pendingCount -= used;
        }

        if (sidechainChannels > 0)
        {
            const int n = juce::jmin (numSamples, sidechainCopy.getNumSamples());
            if (sidechainChannels > 1)
            {
                // en mono : la moyenne des canaux
                sidechainCopy.addFrom (0, 0, sidechainCopy, 1, 0, n);
                sidechainCopy.applyGain (0, 0, n, 0.5f);
            }
            const float* mono = sidechainCopy.getReadPointer (0);
            if (sidechainNoteAt >= 0 && sidechainNoteAt < n)
            {
                // Une note : l'enregistrement repart, avec ce qui precedait (jusqu'a maxOffsetMs) devant
                pushPreRoll (mono, sidechainNoteAt);
                sidechainRawWritten.store (0, std::memory_order_release);
                sidechainNotes.store (sidechainNotes.load() + 1, std::memory_order_release);
                const int pre = juce::jmin (sidechainPreRollSamples,
                                            (int) std::ceil (maxOffsetMs * 0.001 * sidechainRate.load()) + 1);
                for (int k = 0; k < pre; ++k)
                    sidechainRaw[(size_t) k].store (preRollRing[(size_t) ((preRollPos - pre + k + 2 * sidechainPreRollSamples)
                                                                          % sidechainPreRollSamples)], std::memory_order_relaxed);
                sidechainPre.store (pre, std::memory_order_relaxed);
                sidechainRawWritten.store (pre, std::memory_order_release);
                sidechainPlayed.store (! sidechainAgain, std::memory_order_relaxed);
                if (! sidechainAgain)
                    sidechainMidi.store (sidechainMidiNow, std::memory_order_relaxed);
                sidechainRecording = true;
                captureSidechain (sidechainCopy, sidechainNoteAt, n - sidechainNoteAt);
                pushPreRoll (mono + sidechainNoteAt, n - sidechainNoteAt);
            }
            else
            {
                if (sidechainRecording.load())
                    captureSidechain (sidechainCopy, 0, n);
                pushPreRoll (mono, n);
            }
        }

        if (previewNoteOn >= 0 && (previewLeft -= numSamples) <= 0)
        {
            noteOff (previewNoteOn, numSamples);
            previewNoteOn = -1;
        }
        sampleClock += numSamples;

        soundIdle = true;
        for (auto& layer : layers)
        {
            layer.engine.playPositions (positionsNow);
            if (&layer == &layers[0])
                port->busy = ! positionsNow.empty() || layer.pendingCount > 0;
            soundIdle = soundIdle && positionsNow.empty() && layer.pendingCount == 0;
            for (size_t i = 0; i < layer.positions.size(); ++i)
                layer.positions[i] = i < positionsNow.size() ? positionsNow[i] : -1.0;
        }
    }

    void SamplerProcessor::captureSidechain (const juce::AudioBuffer<float>& input, int from, int count)
    {
        const auto* data = input.getReadPointer (0);
        int raw = sidechainRawWritten.load();
        for (int i = from; i < from + count && raw < sidechainRawSamples; ++i)
            sidechainRaw[(size_t) raw++].store (data[i], std::memory_order_relaxed);
        sidechainRawWritten.store (raw, std::memory_order_release);
    }

    bool SamplerProcessor::readSidechain (SidechainTake& take, int from, int limit) const
    {
        // Le numero de la note avant et apres la copie : une note arrivee entre-temps a tout remplace
        const int note = sidechainNotes.load (std::memory_order_acquire);
        if (note < 0)
            return false;
        const int written = juce::jmin (limit, sidechainRawWritten.load (std::memory_order_acquire));
        const int pre = sidechainPre.load (std::memory_order_relaxed);
        const bool played = sidechainPlayed.load (std::memory_order_relaxed);
        const int midi = sidechainMidi.load (std::memory_order_relaxed);
        if (written > from)
        {
            take.samples.resize ((size_t) written);
            for (int i = from; i < written; ++i)
                take.samples[(size_t) i] = sidechainRaw[(size_t) i].load (std::memory_order_relaxed);
        }
        if (sidechainNotes.load (std::memory_order_acquire) != note || written < pre)
            return false;
        take.preRoll = pre;
        take.rate = sidechainRate.load();
        take.note = note;
        take.played = played;
        take.midi = midi;
        return true;
    }

    bool SamplerProcessor::readSidechainTake (SidechainTake& take) const
    {
        take.samples.clear();
        return readSidechain (take, 0, sidechainTakeSamples);
    }

    bool SamplerProcessor::followSidechain (SidechainTake& take) const
    {
        if (take.note != sidechainNotes.load (std::memory_order_acquire))
            take = {};
        const int note = take.note;
        if (sidechainRecording.load() && readSidechain (take, (int) take.samples.size(), sidechainRawSamples) && (note < 0 || note == take.note))
            return true;
        take = {};
        return false;
    }

    void SamplerProcessor::pushPreRoll (const float* data, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            preRollRing[(size_t) preRollPos] = data[i];
            preRollPos = (preRollPos + 1) % sidechainPreRollSamples;
        }
    }

    bool SamplerProcessor::isAlignBypassed (int layer) const
    {
        return apvts.getRawParameterValue (paramId (ids::alignBypass, layer))->load() > 0.5f;
    }

    float SamplerProcessor::offsetMs (int layer) const
    {
        return apvts.getRawParameterValue (paramId (ids::offset, layer))->load();
    }

    void SamplerProcessor::updateLatency()
    {
        // L'avance la plus grande parmi les sons joues : tout est retarde d'autant, l'hote compense
        const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
        float advance = juce::jmax (0.0f, -heardOffsetMs (0));
        if (isLayerOn())
            advance = juce::jmax (advance, -heardOffsetMs (1));
        int samples = (int) std::round (advance * 0.001 * rate);
        // Le relais : savoir qu'un coup arrive avant de jouer ce moment-la (un bloc d'avance), meme s'il suit la note de peu
        if (isLinked() && linkParam (ids::linkCut))
            samples += maxBlock.load() + (int) std::ceil ((relayPreMs + sameHitMs) * 0.001 * rate);
        if (samples != latency.load())
        {
            latency = samples;
            setLatencySamples (samples);
        }
    }

    SampleData::Ptr SamplerProcessor::getLayerUnrotatedSample (int layer) const
    {
        const auto& l = layers[(size_t) juce::jlimit (0, numLayers - 1, layer)];
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return l.unrotated != nullptr ? l.unrotated : l.sample;
    }

    SampleData::Ptr SamplerProcessor::getLayerPlayedSample (int layer) const
    {
        const auto& l = layers[(size_t) juce::jlimit (0, numLayers - 1, layer)];
        const juce::SpinLock::ScopedLockType sl (sampleLock);
        return l.played != nullptr ? l.played : l.sample;
    }

    std::vector<double> SamplerProcessor::playPositions() const
    {
        std::vector<double> out;
        for (auto& p : L().positions)
            if (const double v = p.load(); v >= 0.0)
                out.push_back (v);
        return out;
    }

    juce::AudioProcessorEditor* SamplerProcessor::createEditor() { return new SamplerEditor (*this); }

    //==============================================================================
    void SamplerProcessor::setSample (SampleData::Ptr s, const juce::File& file, const juce::String& name)
    {
        auto& l = L();
        l.encodedAudio = s != nullptr ? encodeAudio (*s) : juce::MemoryBlock();
        {
            const juce::SpinLock::ScopedLockType sl (sampleLock);
            l.sample = s;
            l.played = nullptr;   // les parties du nouveau son sont rejouees par le minuteur
            l.unrotated = nullptr;
        }
        l.parts = {};
        l.partsOf = nullptr;
        l.renderedParts = {};
        l.mixed = nullptr;
        l.hilbertBase = nullptr;
        l.hilbert = nullptr;
        l.sampleFile = file;
        l.soundName = name;
        status = {};
        updatePitch();
        updateParts();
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
        // Le reglage d'une piste de Dovaky Beat : le son A
        const int edited = editLayer;
        editLayer = 0;
        const bool ok = applyPatchToA (patch);
        editLayer = edited;
        changed();
        return ok;
    }

    bool SamplerProcessor::applyPatchToA (const juce::var& patch)
    {
        auto& l = layers[0];
        if (const auto* params = patch.getProperty ("params", juce::var()).getDynamicObject())
        {
            for (const auto& p : params->getProperties())
                if (auto* param = dynamic_cast<juce::RangedAudioParameter*> (apvts.getParameter (p.name.toString())))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) (double) p.value));
            // L'attaque (et les anciens reglages d'enveloppe) : les points des enveloppes
            auto value = [params] (const char* id, float def)
            {
                return params->hasProperty (id) ? (float) (double) params->getProperty (id) : def;
            };
            Envelope amp, pitch;
            legacyEnvelopes (value, amp, pitch);
            for (auto* id : { ids::attack, ids::attackCurve, ids::decay, ids::decayCurve, ids::sustain })
                if (params->hasProperty (id))
                {
                    setEnvelope (Env::amp, amp);
                    break;
                }
            for (auto* id : { ids::pitchEnv, ids::pitchTime, ids::pitchCurve })
                if (params->hasProperty (id))
                {
                    setEnvelope (Env::pitch, pitch);
                    break;
                }
        }
        // Recherche du son de la piste : on continue a chercher la ou elle en etait
        juce::File file (patch.getProperty ("sample", "").toString());
        if (const auto browse = patch.getProperty ("browse", juce::var()); browse.isObject())
        {
            if (const int c = categoryFromId (browse.getProperty ("category", "").toString()); c >= 0)
                l.category = c;
            l.style = browse.getProperty ("style", "").toString();
            l.filter = browse.getProperty ("filter", "").toString();
            l.samePack = (bool) browse.getProperty ("samePack", false);
            l.favouritesOnly = (bool) browse.getProperty ("favouritesOnly", false);
            const auto similar = browse.getProperty ("similar", "").toString();
            l.similarRef = similar.isNotEmpty() ? juce::File (similar) : juce::File();
            l.recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, (int) browse.getProperty ("recent", 0));
            favourites.fromString (browse.getProperty ("favourites", "").toString());
            l.rootOnC = (bool) browse.getProperty ("rootOnC", false);   // Transpose arrive deja calee sur C
            // Le sample de la bibliotheque (◀ ▶ et les favoris le retrouvent) plutot que la copie du projet
            if (const juce::File fromLibrary (browse.getProperty ("libraryFile", "").toString()); fromLibrary.existsAsFile())
                file = fromLibrary;
        }
        const bool ok = file.existsAsFile() && loadSampleFile (file);
        if (! ok)
            status = "Sample not found: " + file.getFullPathName();
        const auto name = patch.getProperty ("name", "").toString();
        if (name.isNotEmpty() && ok)
            l.soundName = name + " - " + file.getFileNameWithoutExtension();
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
        history.reset();   // le son arrive de Dovaky Beat : rien a annuler avant
        // Reponse au script (il la lit pour ses avertissements)
        auto* answer = new juce::DynamicObject();
        answer->setProperty ("ok", ok);
        answer->setProperty ("message", ok ? juce::String() : status);
        answer->setProperty ("uid", uid);   // pour que les Update suivants s'adressent a ce sampler
        claim.getSiblingFile ("sampler.answer").replaceWithText (juce::JSON::toString (juce::var (answer)));
        return true;
    }

    bool SamplerProcessor::isUpdateForMe (const juce::var& request) const
    {
        const auto& hub = LinkHub::get();
        const auto wanted = request.getProperty ("uid", "").toString();
        if (wanted == uid)
            return true;
        if (wanted.isNotEmpty() && hub.find (wanted, this) != nullptr)
            return false;
        // Piste exportee avant les identifiants (ou preset charge depuis) : le seul sampler qui joue encore ce son
        const auto old = juce::File::createLegalFileName (request.getProperty ("oldSample", "").toString())
                             .upToLastOccurrenceOf (".", false, false);
        auto plays = [&old] (const SamplerProcessor& p) { return juce::File::createLegalFileName (p.layers[0].soundName) == old; };
        if (old.isEmpty() || ! plays (*this))
            return false;
        for (auto* other : hub.others (this))
            if (plays (*other))
                return false;
        return true;
    }

    bool SamplerProcessor::applyUpdate (const juce::var& request)
    {
        const auto patch = request.getProperty ("patch", juce::var()), browse = patch.getProperty ("browse", juce::var());
        const auto before = request.getProperty ("old", juce::var()), after = request.getProperty ("new", juce::var());
        const bool known = before.isObject() && after.isObject() && before.hasProperty ("source");
        const auto oldSource = before.getProperty ("source", "").toString();
        auto& a = layers[0];
        bool absoluteTune = false;
        if (! known || oldSource != after.getProperty ("source", "").toString())
        {
            juce::File file (browse.getProperty ("libraryFile", "").toString());
            if (! file.existsAsFile())
                file = juce::File (patch.getProperty ("sample", "").toString());
            // Son choisi a la main ici entre-temps : l'ecart de hauteur entre les deux sons de Dovaky Beat ne vaut plus
            const auto oldName = juce::File::createFileWithoutCheckingPath (oldSource).getFileName();
            absoluteTune = a.rootOnC && (bool) browse.getProperty ("rootOnC", false)
                               && (! known || ! a.sampleFile.getFileName().endsWith (oldName));
            if (const int c = categoryFromId (browse.getProperty ("category", "").toString()); c >= 0)
                a.category = c;
            if (! file.existsAsFile() || ! loadSampleFile (file))
            {
                status = "Sample not found: " + file.getFullPathName();
                return false;
            }
            if (const auto name = patch.getProperty ("name", "").toString(); name.isNotEmpty())
                a.soundName = name + " - " + file.getFileNameWithoutExtension();
        }
        auto value = [this] (const char* id) { return (double) apvts.getRawParameterValue (pid (id))->load(); };
        auto change = [&] (const char* id) { return known ? (double) after.getProperty (id, 0.0) - (double) before.getProperty (id, 0.0) : 0.0; };
        double tune = value (ids::transpose) + value (ids::fine) / 100.0 + change ("tune");
        if (absoluteTune)
            tune = (double) after.getProperty ("tune", 0.0);
        if (absoluteTune || std::abs (change ("tune")) > 0.004)
        {
            const double semitones = std::round (tune);
            setParam (ids::transpose, (float) semitones);
            setParam (ids::fine, (float) ((tune - semitones) * 100.0));
        }
        // (un volume tout en bas : coupe expres)
        if (const double v = value (ids::volume); std::abs (change ("volume")) > 0.004
                                                      && v > (double) apvts.getParameterRange (pid (ids::volume)).start + 0.01)
            setParam (ids::volume, (float) (v + change ("volume")));
        return true;
    }

    bool SamplerProcessor::tryTakeUpdate (const juce::File& update)
    {
        if (! update.existsAsFile() || (juce::Time::getCurrentTime() - update.getLastModificationTime()).inSeconds() > claimMaxAgeSeconds)
            return false;
        const auto request = juce::JSON::parse (update.loadFileAsString());
        if (! request.isObject() || ! isUpdateForMe (request) || ! update.deleteFile())
            return false;
        const int edited = editLayer;
        editLayer = 0;
        const bool ok = applyUpdate (request);
        editLayer = edited;
        changed();
        auto* answer = new juce::DynamicObject();
        answer->setProperty ("ok", ok);
        answer->setProperty ("message", ok ? juce::String() : status);
        answer->setProperty ("uid", uid);
        update.getSiblingFile ("sampler.updated").replaceWithText (juce::JSON::toString (juce::var (answer)));
        return true;
    }

    void SamplerProcessor::timerCallback()
    {
        if ((++updateTicks % 10) == 0)   // un Update de Dovaky Beat ? (toutes les 500 ms)
            tryTakeUpdate();
        // Les 12 premieres secondes : un reglage depose par le script Ableton ? (toutes les 200 ms)
        if (! stateRestored && claimTicks <= 240 && (++claimTicks % 4) == 0)
            tryClaimPatch();
        if (updateParts())
            changed();
        updateLink();
        updateLatency();
        pollHistory (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown());
    }

    //==============================================================================
    bool SamplerProcessor::LayerSnapshot::operator== (const LayerSnapshot& o) const
    {
        return sample == o.sample && sampleFile == o.sampleFile && similarRef == o.similarRef
            && soundName == o.soundName && style == o.style && filter == o.filter
            && samePack == o.samePack && favouritesOnly == o.favouritesOnly
            && rootOnC == o.rootOnC && category == o.category && recentChoice == o.recentChoice
            && amp == o.amp && pitch == o.pitch;
    }

    SamplerProcessor::Snapshot SamplerProcessor::captureSnapshot()
    {
        Snapshot s;
        s.params = apvts.copyState();
        s.zeroSnap = zeroSnap;
        s.followPitch = followPitch;
        s.linkId = linkId;
        s.linkName = linkName;
        for (size_t i = 0; i < layers.size(); ++i)
        {
            const auto& l = layers[i];
            auto& t = s.layers[i];
            {
                const juce::SpinLock::ScopedLockType sl (sampleLock);
                t.sample = l.sample;
            }
            t.sampleFile = l.sampleFile;
            t.similarRef = l.similarRef;
            t.soundName = l.soundName;
            t.style = l.style;
            t.filter = l.filter;
            t.samePack = l.samePack;
            t.favouritesOnly = l.favouritesOnly;
            t.rootOnC = l.rootOnC;
            t.category = l.category;
            t.recentChoice = l.recentChoice;
            t.detectedPitch = l.detectedPitch;
            const juce::SpinLock::ScopedLockType el (envelopeLock);
            t.amp = l.amp;
            t.pitch = l.pitch;
        }
        return s;
    }

    void SamplerProcessor::restoreSnapshot (const Snapshot& s)
    {
        apvts.replaceState (s.params.createCopy());
        zeroSnap = s.zeroSnap;
        followPitch = s.followPitch;
        setLinkId (s.linkId, s.linkName);
        const int edited = editLayer;
        for (int i = 0; i < numLayers; ++i)
        {
            const auto& t = s.layers[(size_t) i];
            editLayer = i;
            auto& l = L();
            if (t.sample != getSample() || t.sampleFile != l.sampleFile)
                setSample (t.sample, t.sampleFile, t.soundName);
            l.soundName = t.soundName;
            l.similarRef = t.similarRef;
            l.style = t.style;
            l.filter = t.filter;
            l.samePack = t.samePack;
            l.favouritesOnly = t.favouritesOnly;
            l.rootOnC = t.rootOnC;
            l.category = t.category;
            l.recentChoice = t.recentChoice;
            l.detectedPitch = t.detectedPitch;
            const juce::SpinLock::ScopedLockType el (envelopeLock);
            l.amp = t.amp;
            l.pitch = t.pitch;
        }
        editLayer = edited;
        status = {};
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        changed();
    }

    void SamplerProcessor::pollHistory (bool busy)
    {
        history.poll (captureSnapshot(), busy);
    }

    void SamplerProcessor::undo()
    {
        if (const auto s = history.undo (captureSnapshot()))
            restoreSnapshot (*s);
    }

    void SamplerProcessor::redo()
    {
        if (const auto s = history.redo (captureSnapshot()))
            restoreSnapshot (*s);
    }

    //==============================================================================
    void SamplerProcessor::saveLayer (juce::ValueTree& state, const Layer& l) const
    {
        state.setProperty ("name", l.soundName, nullptr);
        state.setProperty ("file", l.sampleFile.getFullPathName(), nullptr);
        state.setProperty ("category", juce::String (categoryInfo (l.category).id), nullptr);
        state.setProperty ("style", l.style, nullptr);
        state.setProperty ("filter", l.filter, nullptr);
        state.setProperty ("samePack", l.samePack, nullptr);
        state.setProperty ("favouritesOnly", l.favouritesOnly, nullptr);
        state.setProperty ("similar", l.similarRef != juce::File() ? l.similarRef.getFullPathName() : juce::String(), nullptr);
        state.setProperty ("recent", l.recentChoice, nullptr);
        state.setProperty ("rootOnC", l.rootOnC, nullptr);
        {
            const juce::SpinLock::ScopedLockType sl (envelopeLock);
            state.setProperty ("ampEnv", l.amp.toString(), nullptr);
            state.setProperty ("pitchEnv", l.pitch.toString(), nullptr);
        }
        if (l.encodedAudio.getSize() > 0)
            state.setProperty ("audio", l.encodedAudio, nullptr);
    }

    void SamplerProcessor::getStateInformation (juce::MemoryBlock& dest)
    {
        juce::ValueTree state ("DovakySampler");
        state.setProperty ("version", 2, nullptr);
        saveLayer (state, layers[0]);   // le son A a la racine (comme les versions sans layer)
        state.setProperty ("zeroSnap", zeroSnap, nullptr);
        state.setProperty ("followPitch", followPitch.load(), nullptr);
        state.setProperty ("uiSection", shownSection, nullptr);
        state.setProperty ("uiLarge", largeCurve, nullptr);
        state.setProperty ("uid", uid, nullptr);
        state.setProperty ("lastNote", lastNote.load(), nullptr);   // ce qu'un lien montre avant la premiere note
        if (isLinked())
        {
            // Le dernier son connu : le lien marche encore si l'autre piste a disparu (ou est gelee)
            juce::ValueTree link ("Link");
            link.setProperty ("uid", linkId, nullptr);
            link.setProperty ("name", linkName, nullptr);
            if (const auto sound = getLinkSound(); sound != nullptr && ! sound->wave.empty())
            {
                SampleData audio;
                audio.sampleRate = sound->rate;
                audio.buffer.setSize (1, (int) sound->wave.size());
                float peak = 1.0f;   // (le FLAC coupe au-dessus de 0 dB)
                for (float v : sound->wave)
                    peak = juce::jmax (peak, std::abs (v));
                for (size_t i = 0; i < sound->wave.size(); ++i)
                    audio.buffer.setSample (0, (int) i, sound->wave[i] / peak);
                link.setProperty ("audio", encodeAudio (audio), nullptr);
                link.setProperty ("gain", peak, nullptr);
                link.setProperty ("pre", sound->pre, nullptr);
                link.setProperty ("note", sound->note, nullptr);
            }
            state.appendChild (link, nullptr);
        }
        if (favourites.count() > 0)
            state.setProperty ("favourites", favourites.toString(), nullptr);
        if (hasLayerSound (1))
        {
            juce::ValueTree layerB ("LayerB");
            saveLayer (layerB, layers[1]);
            state.appendChild (layerB, nullptr);
        }
        state.appendChild (apvts.copyState(), nullptr);
        juce::MemoryOutputStream out (dest, false);
        state.writeToStream (out);
    }

    void SamplerProcessor::loadLayer (const juce::ValueTree& state, int layer, const juce::ValueTree& params)
    {
        const int edited = editLayer;
        editLayer = layer;
        auto& l = L();
        {
            // Enveloppes : celles du projet ; un ancien projet n'a que les anciens parametres (attaque, decay...)
            auto value = [&] (const char* id, float def)
            {
                const auto p = params.getChildWithProperty ("id", paramId (id, layer));
                return p.isValid() && p.hasProperty ("value") ? (float) p.getProperty ("value") : def;
            };
            Envelope amp, pitch;
            legacyEnvelopes (value, amp, pitch);
            if (state.isValid())
            {
                Envelope::fromString (state.getProperty ("ampEnv", "").toString(), amp);
                Envelope::fromString (state.getProperty ("pitchEnv", "").toString(), pitch);
            }
            sanitize (amp, Env::amp);
            sanitize (pitch, Env::pitch);
            const juce::SpinLock::ScopedLockType sl (envelopeLock);
            l.amp = amp;
            l.pitch = pitch;
        }
        if (! state.isValid())
        {
            editLayer = edited;
            return;
        }
        const int savedCategory = categoryFromId (state.getProperty ("category", "").toString());
        if (savedCategory >= 0)
            l.category = savedCategory;
        l.style = state.getProperty ("style", "").toString();
        l.filter = state.getProperty ("filter", "").toString();
        l.samePack = (bool) state.getProperty ("samePack", false);
        l.favouritesOnly = (bool) state.getProperty ("favouritesOnly", false);
        const auto similar = state.getProperty ("similar", "").toString();
        l.similarRef = similar.isNotEmpty() ? juce::File (similar) : juce::File();
        l.recentChoice = juce::jlimit (0, recentChoiceNames().size() - 1, (int) state.getProperty ("recent", 0));
        l.rootOnC = (bool) state.getProperty ("rootOnC", false);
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
        editLayer = edited;
    }

    void SamplerProcessor::setStateInformation (const void* data, int sizeInBytes)
    {
        const auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
        if (! state.hasType ("DovakySampler"))
            return;
        stateRestored = true;
        auto params = state.getChildWithName (apvts.state.getType());
        if (params.isValid())
        {
            // Un projet d'avant les diodes du filtre et du bruit : ils etaient toujours allumes
            for (int layer = 0; layer < numLayers; ++layer)
                for (auto* id : { ids::filterOn, ids::noiseOn })
                    if (const auto name = paramId (id, layer); ! params.getChildWithProperty ("id", name).isValid())
                        params.appendChild (juce::ValueTree ("PARAM", { { "id", name }, { "value", 1.0f } }), nullptr);
            // ... d'avant Mute et Solo : rien de coupe
            for (int layer = 0; layer < numLayers; ++layer)
                for (auto* id : { ids::mute, ids::solo })
                    if (const auto name = paramId (id, layer); ! params.getChildWithProperty ("id", name).isValid())
                        params.appendChild (juce::ValueTree ("PARAM", { { "id", name }, { "value", 0.0f } }), nullptr);
            apvts.replaceState (params);
        }
        zeroSnap = (bool) state.getProperty ("zeroSnap", true);
        followPitch = (bool) state.getProperty ("followPitch", false);
        shownSection = juce::jlimit (0, numSections - 1, (int) state.getProperty ("uiSection", filterSection));
        largeCurve = (bool) state.getProperty ("uiLarge", false);
        favourites.fromString (state.getProperty ("favourites", "").toString());
        loadLayer (state, 0, params);
        // B sans son : seulement ses enveloppes (anciens parametres "b_..." ou celles par defaut)
        loadLayer (state.getChildWithName ("LayerB"), 1, params);
        // Une piste dupliquee a l'etat de l'original, encore la : elle prend un autre identifiant
        // (un preset charge dans un sampler auquel un autre est relie : il reste lui-meme)
        if (const auto saved = state.getProperty ("uid", "").toString(); saved.isNotEmpty() && ! LinkHub::get().isTarget (this))
            uid = LinkHub::get().find (saved, this) != nullptr ? juce::Uuid().toString() : saved;
        const auto link = state.getChildWithName ("Link");
        lastNote = (int) state.getProperty ("lastNote", -1);
        const auto linkedTo = link.getProperty ("uid", "").toString();
        setLinkId (linkedTo == uid ? juce::String() : linkedTo, link.getProperty ("name", "").toString());
        if (const auto* block = link.getProperty ("audio").getBinaryData(); block != nullptr && isLinked())
            if (const auto audio = decodeAudio (*block, formats))
            {
                LinkSound::Ptr sound = new LinkSound();
                sound->rate = audio->sampleRate;
                sound->pre = (int) link.getProperty ("pre", 0);
                sound->note = (int) link.getProperty ("note", 60);
                const float gain = (float) link.getProperty ("gain", 1.0f);
                for (int i = 0; i < audio->buffer.getNumSamples(); ++i)
                    sound->wave.push_back (audio->buffer.getSample (0, i) * gain);
                sound->analyse();
                const juce::SpinLock::ScopedLockType sl (linkLock);
                linkSound = sound;
            }
        updateLink (true);
        history.reset();   // un autre projet : son historique repart de zero
        changed();
    }

    //==============================================================================
    void SamplerProcessor::setLinkId (const juce::String& id, const juce::String& name)
    {
        linkName = name;
        if (id == linkId)
            return;
        if (auto* before = linkedSampler())
            before->removeFollower (port.get());   // sa queue n'est plus a nous
        linkId = id;
        linked = id.isNotEmpty();
        linkKey = linkPendingKey = ownKey = ownPendingKey = {};
        ownNotesOf = nullptr;
        shownSample = shownBase = nullptr;
        ownLinked = ownPlain = nullptr;
        port->cutTail = false;
        {
            const juce::SpinLock::ScopedLockType sl (linkLock);
            linkSound = nullptr;
            linkTone = {};
            otherPort = nullptr;
        }
        updateLatency();
    }

    void SamplerProcessor::linkTo (SamplerProcessor* other)
    {
        if (other == this)
            return;
        setLinkId (other != nullptr ? other->uid : juce::String(), other != nullptr ? other->nameInSet() : juce::String());
        linkTab = other != nullptr;
        waveSource = other != nullptr ? WaveSource::otherLayer : WaveSource::own;   // les deux sons, l'un sur l'autre
        updateLink (true);
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
        changed();
    }

    SamplerProcessor* SamplerProcessor::linkedSampler() const { return isLinked() ? LinkHub::get().find (linkId, this) : nullptr; }

    juce::String SamplerProcessor::nameInSet() const
    {
        const auto& l = layers[0];
        const auto sound = l.sampleFile != juce::File() ? l.sampleFile.getFileNameWithoutExtension() : l.soundName;
        return trackName.isNotEmpty() && trackName != sound ? sound + "  (" + trackName + ")" : sound;
    }

    LinkSound::Ptr SamplerProcessor::getLinkSound() const
    {
        const juce::SpinLock::ScopedLockType sl (linkLock);
        return linkSound;
    }

    void SamplerProcessor::addFollower (LinkPort::Ptr p)
    {
        juce::ReferenceCountedArray<LinkPort> kept;   // sans ceux qui ne coupent plus
        for (auto* f : followers)
            if (f->cutTail.load() || f == p.get())
                kept.add (f);
        kept.addIfNotAlreadyThere (p);
        if (kept == followers)
            return;
        const juce::SpinLock::ScopedLockType sl (linkLock);
        followers.swapWith (kept);
    }

    void SamplerProcessor::removeFollower (LinkPort* p)
    {
        juce::ReferenceCountedArray<LinkPort> kept (followers);
        kept.removeObject (p);
        const juce::SpinLock::ScopedLockType sl (linkLock);
        followers.swapWith (kept);
    }

    int SamplerProcessor::shownNote() const
    {
        const int n = lastNote.load();
        return n >= 0 ? n : juce::roundToInt (apvts.getRawParameterValue (ids::root)->load());
    }

    juce::Range<double> SamplerProcessor::linkWindow (double rate) const
    {
        const double ms = 0.001 * rate;
        if (! isRelayOn())
            return { 0.0, 150.0 * ms };
        const double at = linkValue (ids::linkAt) * ms, half = juce::jmax (0.5 * linkValue (ids::linkFade), 12.0) * ms;
        return { juce::jmax (0.0, at - half), at + half };
    }

    LinkDuck SamplerProcessor::linkDuckFor (double rate) const
    {
        LinkDuck d;
        d.at = linkValue (ids::linkAt) * 0.001 * rate;
        d.fade = juce::jmax (1.0, linkValue (ids::linkFade) * 0.001 * rate);
        d.pre = relayPreMs * 0.001 * rate;
        return d;
    }

    juce::String SamplerProcessor::soundKey (double rate, bool withLinkSettings) const
    {
        juce::String key;
        key << rate << " " << bpm.load() << " " << shownNote() << (followPitch.load() ? " follow" : "") << (isLinked() ? " linked" : "");
        for (int l = 0; l < numLayers; ++l)
        {
            const auto played = getLayerPlayedSample (l);
            key << " " << (played != nullptr ? played->serial : 0) << " " << envelopeFor (l, Env::amp).toString() << " " << envelopeFor (l, Env::pitch).toString();
        }
        for (auto* p : getParameters())
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p))
                if (withLinkSettings || ! withId->paramID.startsWith ("lk"))
                    key << " " << p->getValue();
        return key;
    }

    LinkSound::Ptr SamplerProcessor::renderHeard (double rate) const
    {
        LinkSound::Ptr out = new LinkSound();
        out->rate = rate;
        out->pre = (int) std::round (LinkSound::preMs * 0.001 * rate);
        out->note = shownNote();
        const int length = (int) (LinkSound::seconds * rate);
        juce::AudioBuffer<float> sum (2, out->pre + length);
        sum.clear();
        for (int l = 0; l < (isLayerOn() ? numLayers : 1); ++l)
        {
            const auto sample = getLayerPlayedSample (l);
            if (sample == nullptr || ! isLayerHeard (l))
                continue;
            auto s = settingsFor (l);
            s.link = {};
            Engine engine;
            engine.setSampleRate (rate);
            engine.noteOn (out->note, 1.0f, sample, s, bpm.load());
            const int from = juce::jmax (0, out->pre + (int) std::round (heardOffsetMs (l) * 0.001 * rate));
            engine.render (sum, from, sum.getNumSamples() - from);
        }
        out->wave.resize ((size_t) sum.getNumSamples());
        for (int i = 0; i < sum.getNumSamples(); ++i)
            out->wave[(size_t) i] = 0.5f * (sum.getSample (0, i) + sum.getSample (1, i));
        return out;
    }

    LinkSound::Ptr SamplerProcessor::renderOwn (int note, double rate, bool withLink) const
    {
        LinkSound::Ptr out = new LinkSound();
        out->rate = rate;
        out->pre = (int) std::round (LinkSound::preMs * 0.001 * rate);
        out->note = note;
        juce::AudioBuffer<float> sum (2, out->pre + (int) (LinkSound::seconds * rate));
        sum.clear();
        if (const auto sample = getLayerPlayedSample (0))
        {
            auto s = settingsFor (0);
            const auto other = getLinkSound();
            if (! withLink)
                s.link = {};
            Engine engine;
            engine.setSampleRate (rate);
            engine.noteOn (note, 1.0f, sample, s, bpm.load());
            const int offset = (int) std::round (heardOffsetMs (0) * 0.001 * rate), from = juce::jmax (0, out->pre + offset);
            if (auto* v = engine.newest(); v != nullptr && other != nullptr && s.link.hilbert != nullptr)
            {
                const auto window = linkWindow (rate);
                v->turnTo (linkRotation (*v, *other, offset, window.getStart(), window.getEnd(), rate), (int) (0.0015 * rate));
            }
            engine.render (sum, from, sum.getNumSamples() - from);
        }
        out->wave.resize ((size_t) sum.getNumSamples());
        auto d = linkDuckFor (rate);
        d.last = 0;
        const bool relayed = withLink && isRelayOn(), lowOnly = linkParam (ids::linkLow);
        SlopeFilter hpf;
        hpf.setup (150.0, 0.0f, 1, rate, true);
        for (int i = 0; i < sum.getNumSamples(); ++i)
        {
            const float x = 0.5f * (sum.getSample (0, i) + sum.getSample (1, i)), high = hpf.process (x, 0);
            out->wave[(size_t) i] = relayed ? x + (1.0f - d.gainAt (i - out->pre)) * ((lowOnly ? high : 0.0f) - x) : x;
        }
        return out;
    }

    float SamplerProcessor::linkDegrees (int note) const
    {
        const auto sample = getLayerPlayedSample (0);
        const auto other = getLinkSound();
        const auto s = settingsFor (0);
        if (sample == nullptr || other == nullptr || s.link.hilbert == nullptr)
            return 0.0f;
        const double rate = linkRate();
        Voice v;
        Engine::configure (v, note, 1.0f, sample, s, bpm.load(), rate);
        const auto window = linkWindow (rate);
        return juce::radiansToDegrees (linkRotation (v, *other, std::round (heardOffsetMs (0) * 0.001 * rate), window.getStart(), window.getEnd(), rate));
    }

    SampleData::Ptr SamplerProcessor::getShownSample() const
    {
        const auto played = getPlayedSample();
        return editLayer == 0 && isLinked() && shownSample != nullptr && shownBase == played ? shownSample : played;
    }

    void SamplerProcessor::updateLink (bool now)
    {
        if (! isLinked())
            return;
        const double rate = linkRate();
        auto* other = linkedSampler();
        bool any = false;
        if (other != nullptr)
        {
            if (const auto name = other->nameInSet(); name != linkName)
            {
                linkName = name;
                any = true;
            }
            // Son son, quand ses reglages ne bougent plus (deux passages du minuteur)
            const auto key = other->soundKey (rate, false);
            if (key != linkKey && (now || getLinkSound() == nullptr || key == linkPendingKey))
            {
                auto sound = other->renderHeard (rate);
                sound->analyse();
                retiredSound = getLinkSound();
                const juce::SpinLock::ScopedLockType sl (linkLock);
                linkSound = sound;
                linkKey = key;
                any = true;
            }
            linkPendingKey = key;
        }
        port->atMs = linkValue (ids::linkAt);
        port->fadeMs = linkValue (ids::linkFade);
        port->lowOnly = linkParam (ids::linkLow);
        port->cutTail = isRelayOn() && linkParam (ids::linkTail);
        if (other != nullptr && port->cutTail.load())
            other->addFollower (port);

        // De quoi corriger le son A : H du son joue, sa hauteur
        const auto played = getLayerPlayedSample (0);
        SampleData::Ptr original;
        {
            const juce::SpinLock::ScopedLockType sl (sampleLock);
            original = layers[0].sample;
        }
        auto tone = [this] { const juce::SpinLock::ScopedLockType sl (linkLock); return linkTone; }();
        if (played == nullptr)
            tone = {};
        else if (tone.hilbertOf != played.get())
        {
            tone.hilbert = hilbert (*played);
            tone.hilbertOf = played.get();
            hilbertBase = played;
        }
        if (original != nullptr && ownNotesOf != original)
        {
            ownNotesOf = original;
            tone.own = NoteTable::make (*original, 0.0, 1.2);
            if (tone.own == nullptr && layers[0].detectedPitch >= 0.0f)
            {
                tone.own = new NoteTable();
                tone.own->notes = { layers[0].detectedPitch };
                tone.own->settled = layers[0].detectedPitch;
            }
        }
        const auto sound = getLinkSound();
        tone.other = sound != nullptr ? sound->notes : nullptr;
        tone.otherRate = sound != nullptr ? sound->rate : rate;
        if (tone.hilbert != linkTone.hilbert || tone.own != linkTone.own || tone.other != linkTone.other)
            retiredTone = linkTone;   // (seul le fil message l'ecrit)
        {
            const juce::SpinLock::ScopedLockType sl (linkLock);
            linkTone = tone;
            otherPort = other != nullptr ? other->port : nullptr;
        }

        // Ce que l'interface montre
        if (const auto key = soundKey (rate, true) + " " + juce::String (sound != nullptr ? sound->serial : 0);
            key != ownKey && (now || key == ownPendingKey || ownKey.isEmpty()))
        {
            ownKey = key;
            const float degrees = linkDegrees (shownNote());
            if (shownBase != played || std::abs (degrees - shownDegrees) > 0.2f || shownSample == nullptr)
            {
                shownBase = played;
                shownDegrees = degrees;
                shownSample = played != nullptr && tone.hilbert != nullptr && std::abs (degrees) > 0.05f ? rotatePhase (*played, *tone.hilbert, degrees) : played;
            }
            if (now || linkWatchers > 0)
            {
                noteDegrees = linkDegrees (shownNote());
                ownLinked = renderOwn (shownNote(), rate, true);
                ownPlain = renderOwn (shownNote(), rate, false);
                if (sound != nullptr)
                {
                    auto lows = [&] (const LinkSound& own, bool cut)
                    {
                        // Sur 400 ms depuis la note de l'autre, sa queue coupee si le relais la coupe
                        const auto count = (size_t) (0.4 * rate);
                        std::vector<float> a (count), b (count);
                        const double at = linkValue (ids::linkAt) * 0.001 * rate, fade = linkValue (ids::linkFade) * 0.001 * rate;
                        SlopeFilter hpf;
                        hpf.setup (150.0, 0.0f, 1, rate, true);
                        for (size_t i = 0; i < count; ++i)
                        {
                            a[i] = own.wave[i + (size_t) own.pre];
                            const float x = LinkSound::valueAt (sound->wave, (double) i * sound->rate / rate + sound->pre), high = hpf.process (x, 0);
                            b[i] = cut ? x + LinkDuck::rise ((double) i, at, fade) * ((linkParam (ids::linkLow) ? high : 0.0f) - x) : x;
                        }
                        return lowsTogether (a, b, rate);
                    };
                    lowsAfter = lows (*ownLinked, port->cutTail.load());
                    lowsBefore = lows (*ownPlain, false);
                }
            }
            else
            {
                ownKey = {};   // a refaire quand quelqu'un regardera
            }
            any = true;
        }
        ownPendingKey = soundKey (rate, true) + " " + juce::String (sound != nullptr ? sound->serial : 0);
        if (any)
            changed();
    }

    void SamplerProcessor::readHits (const LinkPort& from, double rate, double wallNow, int numSamples)
    {
        for (; nextEvent < from.count(); ++nextEvent)
        {
            juce::int64 song = 0, time = 0;
            double wall = 0.0;
            if (! from.read (nextEvent, song, wall))
                continue;
            const auto here = songParts[(size_t) ((songPart + (int) songParts.size() - 1) % (int) songParts.size())].song;
            if (song != LinkPort::noSong && here != LinkPort::noSong)
            {
                // Au meme endroit du morceau, dans un des derniers blocs (le plus recent)
                bool found = false;
                for (int k = 1; k <= (int) songParts.size() && ! found; ++k)
                    if (const auto& part = songParts[(size_t) ((songPart + (int) songParts.size() - k) % (int) songParts.size())];
                        part.song != LinkPort::noSong && song >= part.song && song < part.song + part.length)
                    {
                        time = part.clock + (song - part.song);
                        found = true;
                    }
                if (! found && ++eventWait <= 3)
                    return;   // l'autre a pris un bloc d'avance : au prochain
                eventWait = 0;
                if (! found)
                    continue;   // un endroit du morceau qu'on ne joue pas
            }
            else
            {
                // Hote arrete : a l'heure. Un coup presque en meme temps qu'une note d'ici est le meme geste
                time = sampleClock + juce::jlimit ((juce::int64) -numSamples, (juce::int64) numSamples, (juce::int64) std::llround ((wall - wallNow) * 0.001 * rate));
                const auto& l = layers[0];
                const int offset = (int) std::round (heardOffsetMs (0) * 0.001 * rate);
                for (int k = 0; k < l.pendingCount; ++k)
                    if (const auto note = l.pending[(size_t) k].time - latency.load() - offset;
                        l.pending[(size_t) k].kind == 0 && std::abs ((double) (note - time)) < sameHitMs * 0.001 * rate)
                        time = note;
            }
            duck.add (time + latency.load());
        }
    }

    bool SamplerProcessor::tuneLinked()
    {
        auto* other = linkedSampler();
        const auto sound = getLinkSound();
        const auto s = settingsFor (0);
        if (other == nullptr || sound == nullptr || sound->notes == nullptr || s.link.own == nullptr)
            return false;
        const float target = s.link.own->settled + (float) (shownNote() - s.rootNote) + s.transpose;
        float move = target - sound->notes->settled;
        move -= 12.0f * std::round (move / 12.0f);   // l'octave la plus proche
        for (int l = 0; l < (other->isLayerOn() ? numLayers : 1); ++l)
        {
            const float total = juce::jlimit (-48.0f, 48.0f, other->settingsFor (l).transpose + move);
            const float semitones = std::round (total);
            for (auto [id, value] : { std::pair<const char*, float> { ids::transpose, semitones }, { ids::fine, 100.0f * (total - semitones) } })
                if (auto* p = other->apvts.getParameter (paramId (id, l)))
                {
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (p->convertTo0to1 (value));
                    p->endChangeGesture();
                }
        }
        updateLink (true);
        return true;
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
