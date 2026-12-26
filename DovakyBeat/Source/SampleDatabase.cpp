#include "SampleDatabase.h"
#include "SampleClassifier.h"
#include "ClaudeStyles.h"
#include "SoundFeatures.h"
#include <cmath>

namespace dovaky
{
    namespace
    {
        constexpr int rescanIntervalMs = 30000;
        constexpr int cacheVersion = 10;   // 3 : tonalite Splice, 4 : categorie Basse, 5 : boucles, 6 : tops, 7 : date + empreinte,
                                          // 8 : styles de Splice, 9 : FX (risers longs...), 10 : autres FX (synth fx...)
        constexpr double featureSecondsOneShot = 1.0, featureSecondsLoop = 2.0;
        constexpr double maxLoopSeconds = 40.0;

        double maxSecondsFor (int category, bool spliceOneShot)
        {
            if (category == catFx)
                return 30.0;   // risers et downlifters de 8 mesures et plus
            if (spliceOneShot)
                return 10.0;
            switch (category)
            {
                case cat808: case catBass: case catFx: case catVocal: case catCymbal: case catCrash: case catRide: return 8.0;
                default:                                                return 4.0;
            }
        }

        juce::var toVar (const juce::StringArray& a)
        {
            juce::Array<juce::var> arr;
            for (auto& s : a)
                arr.add (s);
            return arr;
        }

        juce::StringArray fromVar (const juce::var& v)
        {
            juce::StringArray a;
            if (auto* arr = v.getArray())
                for (auto& s : *arr)
                    a.add (s.toString());
            return a;
        }

        juce::String spliceStampFor (const juce::File& db)
        {
            if (! db.existsAsFile())
                return "none";
            const auto wal = db.getSiblingFile (db.getFileName() + "-wal");
            return db.getFullPathName() + "|" + juce::String (db.getLastModificationTime().toMilliseconds())
                   + "|" + juce::String (db.getSize()) + "|" + juce::String (wal.getLastModificationTime().toMilliseconds());
        }
    }

    juce::File SampleDatabase::defaultDataDirectory()
    {
        auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        base = base.getChildFile ("Application Support");
       #endif
        return base.getChildFile ("Dovaky Beat");
    }

    juce::Array<juce::File> SampleDatabase::defaultSpliceFolders()
    {
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);
        const auto docs = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
        const auto music = juce::File::getSpecialLocation (juce::File::userMusicDirectory);

        juce::Array<juce::File> found;
        for (auto candidate : { home.getChildFile ("Splice"), docs.getChildFile ("Splice"), music.getChildFile ("Splice") })
            if (candidate.isDirectory())
                found.addIfNotAlreadyThere (candidate);
        return found;
    }

    SampleDatabase::SampleDatabase() : SampleDatabase (defaultDataDirectory(), true) {}

    SampleDatabase::SampleDatabase (const juce::File& dir, bool startScanning)
        : juce::Thread ("Dovaky Beat sample analysis"), dataDirectory (dir)
    {
        dataDirectory.createDirectory();
        juce::PropertiesFile::Options options;
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        options.millisecondsBeforeSaving = 500;
        settings = std::make_unique<juce::PropertiesFile> (dataDirectory.getChildFile ("settings.xml"), options);
        formats.registerBasicFormats();

        if (settings->containsKey ("folders"))
        {
            readFolders();
        }
        else
        {
            folders = defaultSpliceFolders();
            saveFolders();
        }

        settingsOnDisk = settings->getAllProperties();
        readPackStyles();
        loadCache();
        rebuildIndex();

        if (startScanning)
            startThread (juce::Thread::Priority::low);
    }

    void SampleDatabase::readFolders()
    {
        juce::StringArray paths;
        paths.addLines (settings->getValue ("folders"));
        const juce::ScopedLock sl (lock);
        folders.clear();
        for (auto& p : paths)
            if (p.isNotEmpty())
                folders.add (juce::File (p));
    }

    void SampleDatabase::readPackStyles()
    {
        const auto saved = juce::JSON::parse (settings->getValue ("packStyles"));
        const juce::ScopedLock sl (lock);
        if (auto* obj = saved.getDynamicObject())
            for (auto& prop : obj->getProperties())
                packStyles[prop.name.toString()] = fromVar (prop.value);
    }

    void SampleDatabase::syncWithDisk()
    {
        if (settings->getFile().existsAsFile())
        {
            juce::PropertiesFile::Options options;
            options.storageFormat = juce::PropertiesFile::storeAsXML;
            options.millisecondsBeforeSaving = -1;
            juce::PropertiesFile disk (settings->getFile(), options);
            bool changed = false;
            for (auto& key : disk.getAllProperties().getAllKeys())
            {
                // Seulement ce qui a change sur le disque depuis la derniere fois : un reglage qu'on vient de changer
                // ici, pas encore ecrit, n'est pas defait.
                const auto value = disk.getValue (key);
                if (settingsOnDisk.containsKey (key) && settingsOnDisk[key] == value)
                    continue;
                settingsOnDisk.set (key, value);
                if (value != settings->getValue (key))
                {
                    settings->setValue (key, value);
                    changed = true;
                }
            }
            if (changed)
            {
                readFolders();
                readPackStyles();
            }
        }
        if (const auto t = getCacheFile().getLastModificationTime(); t != juce::Time() && t != cacheFileTime)
            loadCache();
    }

    class SampleDatabase::ClaudeJob : public juce::Thread
    {
    public:
        ClaudeJob (SampleDatabase& d, juce::String k, juce::String m)
            : juce::Thread ("Dovaky Beat Claude"), db (d), key (std::move (k)), model (std::move (m)) {}

        void run() override
        {
            const auto packs = db.getPacksWithoutStyle();
            if (packs.isEmpty())
            {
                db.setClaudeStatus (fr ("Every pack already has a style."));
                return;
            }

            db.setClaudeStatus (fr ("Claude is analysing ") + juce::String (packs.size()) + fr (" packs…"));
            const auto result = askClaudeForPackStyles (key, model, packs,
                [this] (int done, int total)
                {
                    db.setClaudeStatus (fr ("Claude is analysing the packs… batch ") + juce::String (juce::jmin (done + 1, total))
                                        + " / " + juce::String (total));
                },
                [this] { return threadShouldExit(); });

            // Banques traitees, y compris celles sans style : on ne les redemandera pas.
            std::map<juce::String, juce::StringArray> styles = result.styles;
            db.setPackStyles (styles);

            int styled = 0;
            for (auto& [pack, st] : styles)
                if (! st.isEmpty())
                    ++styled;

            db.setClaudeStatus (result.ok ? fr ("Claude found a style for ") + juce::String (styled) + " / "
                                                + juce::String (packs.size()) + fr (" packs.")
                                          : result.error);
        }

    private:
        SampleDatabase& db;
        juce::String key, model;
    };

    void SampleDatabase::setClaudeStatus (const juce::String& s)
    {
        {
            const juce::ScopedLock sl (lock);
            claudeStatus = s;
        }
        sendChangeMessage();
    }

    void SampleDatabase::startClaudeStyles (const juce::String& apiKey, const juce::String& model)
    {
        if (isClaudeRunning())
            return;
        settings->setValue ("claudeKey", apiKey.trim());
        settings->setValue ("claudeModel", model);
        settings->saveIfNeeded();
        claudeJob = std::make_unique<ClaudeJob> (*this, apiKey, model);
        claudeJob->startThread();
    }

    bool SampleDatabase::isClaudeRunning() const
    {
        return claudeJob != nullptr && claudeJob->isThreadRunning();
    }

    juce::String SampleDatabase::getClaudeStatus() const
    {
        const juce::ScopedLock sl (lock);
        return claudeStatus;
    }

    SampleDatabase::~SampleDatabase()
    {
        if (claudeJob != nullptr)
            claudeJob->stopThread (10000);
        stopThread (8000);
        settings->saveIfNeeded();
    }

    //==============================================================================
    juce::Array<juce::File> SampleDatabase::getFolders() const
    {
        const juce::ScopedLock sl (lock);
        return folders;
    }

    void SampleDatabase::addFolder (const juce::File& folder)
    {
        {
            const juce::ScopedLock sl (lock);
            folders.addIfNotAlreadyThere (folder);
        }
        saveFolders();
        rescan();
    }

    void SampleDatabase::removeFolder (const juce::File& folder)
    {
        {
            const juce::ScopedLock sl (lock);
            folders.removeAllInstancesOf (folder);
        }
        saveFolders();
        rebuildIndex();
        sendChangeMessage();
    }

    void SampleDatabase::saveFolders()
    {
        juce::StringArray paths;
        for (auto& f : getFolders())
            paths.add (f.getFullPathName());
        settings->setValue ("folders", paths.joinIntoString ("\n"));
        settings->saveIfNeeded();
    }

    void SampleDatabase::rescan() { notify(); }

    juce::File SampleDatabase::getSpliceDatabaseSetting() const
    {
        return juce::File (settings->getValue ("spliceDb"));
    }

    void SampleDatabase::setSpliceDatabase (const juce::File& file)
    {
        settings->setValue ("spliceDb", file.getFullPathName());
        settings->saveIfNeeded();
        rescan();
    }

    //==============================================================================
    void SampleDatabase::run()
    {
        while (! threadShouldExit())
        {
            scanNow();
            wait (rescanIntervalMs);
        }
    }

    /** Le meme son, a l'arrondi du fichier de la bibliotheque pres. */
    static bool sameContent (const SampleEntry& a, const SampleEntry& b)
    {
        if (a.category != b.category)
            return false;
        if (a.category < 0)
            return true;   // ignore : rien d'autre n'est garde
        if (a.pack != b.pack || a.styles != b.styles || a.tags != b.tags || a.source != b.source || a.key != b.key || a.loop != b.loop
            || a.added != b.added || std::abs (a.seconds - b.seconds) > 1.0e-4f || std::abs (a.bpm - b.bpm) > 1.0e-3f
            || a.features.size() != b.features.size())
            return false;
        for (size_t i = 0; i < a.features.size(); ++i)
            if (std::abs (a.features[i] - b.features[i]) > 1.0e-3f)
                return false;
        return true;
    }

    void SampleDatabase::scanNow()
    {
        const juce::ScopedLock scanGuard (scanLock);
        scanning = true;
        progress = 0.0f;
        syncWithDisk();
        sendChangeMessage();

        // --- Base Splice
        auto spliceFile = getSpliceDatabaseSetting();
        if (! spliceFile.existsAsFile())
            spliceFile = SpliceIndex::findDatabases().getFirst();

        const auto stamp = spliceStampFor (spliceFile);
        juce::String previousStamp;
        {
            const juce::ScopedLock sl (lock);
            previousStamp = cacheSpliceStamp;
        }
        const bool spliceChanged = stamp != previousStamp;
        if (stamp != loadedSpliceStamp)
        {
            // On ne relit sounds.db que s'il a change.
            spliceIndex = SpliceIndex();
            spliceLoadError.clear();
            if (spliceFile.existsAsFile())
                spliceIndex.load (spliceFile, spliceLoadError);
            loadedSpliceStamp = stamp;
        }
        const auto& splice = spliceIndex;
        const auto& spliceError = spliceLoadError;

        // --- Liste des fichiers
        struct Item { juce::File file, root; juce::int64 modified; };
        std::vector<Item> items;
        for (auto& folder : getFolders())
        {
            if (! folder.isDirectory())
                continue;
            for (const auto& e : juce::RangedDirectoryIterator (folder, true, audioFileWildcard(), juce::File::findFiles))
            {
                if (threadShouldExit())
                {
                    scanning = false;
                    return;
                }
                items.push_back ({ e.getFile(), folder, e.getModificationTime().toMilliseconds() });
            }
        }

        // --- Analyse (le cache evite de relire les fichiers deja vus)
        std::map<juce::String, CacheEntry> oldCache;
        {
            const juce::ScopedLock sl (lock);
            oldCache = cache;
        }

        std::map<juce::String, CacheEntry> newCache;
        bool changed = spliceChanged;
        for (size_t i = 0; i < items.size(); ++i)
        {
            if (threadShouldExit())
            {
                scanning = false;
                return;
            }

            const auto& item = items[i];
            const auto path = item.file.getFullPathName();
            auto old = oldCache.find (path);
            // Un fichier ecrit a l'instant (ou illisible) a pu etre lu trop tot : sa date ne suffit pas, on le relit
            const bool sameDate = old != oldCache.end() && old->second.modified == item.modified;
            const bool sameFile = sameDate && ! old->second.again;
            if (sameFile && ! spliceChanged && ! old->second.needsFeatures && ! old->second.staleStyles)
            {
                newCache[path] = old->second;
            }
            else   // l'empreinte d'un fichier inchange est reprise telle quelle (seuls les tags Splice ont pu changer)
            {
                const auto now = juce::Time::currentTimeMillis();
                CacheEntry fresh { item.modified, analyse (item.file, item.root, splice,
                                                           sameFile && ! old->second.needsFeatures ? &old->second.entry : nullptr) };
                fresh.again = fresh.entry.unreadable || std::abs (now - item.modified) < 2000;
                // Relu, et pareil : rien de neuf, la bibliotheque partagee n'est pas reecrite
                changed = changed || ! sameDate || old->second.needsFeatures || old->second.staleStyles
                          || fresh.again != old->second.again || ! sameContent (fresh.entry, old->second.entry);
                newCache[path] = std::move (fresh);
            }

            progress = (float) (i + 1) / (float) items.size();
        }

        changed = changed || newCache.size() != oldCache.size();
        {
            const juce::ScopedLock sl (lock);
            cache = std::move (newCache);
            cacheSpliceStamp = stamp;
            stats.spliceDatabase = spliceFile.existsAsFile() ? spliceFile : juce::File();
            stats.spliceEntries = splice.size();
            stats.spliceError = spliceError;
        }

        rebuildIndex();
        if (changed || ! getCacheFile().existsAsFile())   // rien de neuf : les autres plugins n'ont pas a tout relire
            saveCache();
        progress = 1.0f;
        scanning = false;
        sendChangeMessage();
    }

    SampleEntry SampleDatabase::analyse (const juce::File& file, const juce::File& root, const SpliceIndex& splice,
                                         const SampleEntry* previous)
    {
        SampleEntry e;
        e.file = file;
        e.pack = packNameForFile (file, root);
        e.source = "nom";

        const auto path = file.getFullPathName();
        const auto* info = splice.find (file);

        e.loop = (info != nullptr && info->sampleType.contains ("loop")) || (info == nullptr && looksLikeLoop (path));

        if (e.loop)
        {
            if (info != nullptr)
            {
                e.source = "splice";
                if (info->pack.isNotEmpty())
                    e.pack = info->pack;
            }
            e.category = info != nullptr ? classifyLoop (path, info->tags) : classifyLoopPath (path);
        }
        else if (info != nullptr)
        {
            e.source = "splice";
            if (info->pack.isNotEmpty())
                e.pack = info->pack;

            const int fromTags = categoryFromTags (info->tags);
            const int fromName = classifySamplePath (path);
            e.category = fromTags;
            if (e.category < 0 || (e.category == catPerc && fromName >= 0))
                e.category = fromName;
            if (e.category == catHat && fromName == catOpenHat)
                e.category = catOpenHat;
            e.category = refineCymbal (e.category, path, info->tags);
        }
        else
        {
            e.category = classifySamplePath (path);
        }

        if (e.category < 0)
            return e;

        // Duree (lecture de l'en-tete seulement)
        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
        if (reader == nullptr || reader->sampleRate <= 0 || reader->lengthInSamples <= 0)
        {
            e.category = -1;
            e.unreadable = true;
            return e;
        }
        e.seconds = (float) ((double) reader->lengthInSamples / reader->sampleRate);
        if (e.seconds > (e.loop ? maxLoopSeconds : maxSecondsFor (e.category, info != nullptr && info->sampleType == "oneshot"))
            || (e.loop && e.seconds < 0.5f))
        {
            e.category = -1;
            return e;
        }
        // Date de telechargement : celle de Splice, sinon la creation du fichier
        e.added = info != nullptr && info->addedMs > 0 ? info->addedMs : file.getCreationTime().toMilliseconds();
        if (e.added <= 0)
            e.added = file.getLastModificationTime().toMilliseconds();

        // Empreinte sonore (sons similaires) : debut du son
        if (previous != nullptr && previous->category >= 0)
        {
            e.features = previous->features;
        }
        else
        {
            const auto n = (int) juce::jmin ((juce::int64) (reader->sampleRate * (e.loop ? featureSecondsLoop : featureSecondsOneShot)),
                                             reader->lengthInSamples);
            juce::AudioBuffer<float> audio ((int) juce::jlimit (1u, 2u, reader->numChannels), juce::jmax (1, n));
            audio.clear();
            if (n > 0 && reader->read (&audio, 0, n, 0, true, audio.getNumChannels() > 1))
                e.features = computeSoundFeatures (audio, n, reader->sampleRate, e.seconds);
        }

        if (e.loop)
            e.bpm = (float) estimateLoopBpm (e.seconds, info != nullptr && info->bpm > 0.0 ? info->bpm
                                                                                           : tempoFromFileName (file.getFileName()));

        // Styles : genre et tags Splice, sinon nom de la banque / du label, sinon dossiers
        if (info != nullptr)
        {
            if (auto g = canonicalStyle (info->genre); g.isNotEmpty())
                e.styles.add (g);
            for (auto& t : info->tags)
                if (auto s = canonicalStyle (t); s.isNotEmpty())
                    e.styles.addIfNotAlreadyThere (s);
        }
        if (e.styles.isEmpty())
            e.styles = detectStyles (e.pack + " " + (info != nullptr ? info->provider : juce::String()));
        if (e.styles.isEmpty())
            e.styles = detectStyles (file.getParentDirectory().getRelativePathFrom (root));

        if (info != nullptr)
            e.key = info->key;

        // Tags : ceux de Splice + mots descriptifs du nom
        if (info != nullptr)
            for (auto& t : info->tags)
                e.tags.addIfNotAlreadyThere (t.toLowerCase());
        for (auto& t : descriptorTags (file.getFileName()))
            e.tags.addIfNotAlreadyThere (t);

        return e;
    }

    void SampleDatabase::rebuildIndex()
    {
        const juce::ScopedLock sl (lock);

        entries.clear();
        indexByPath.clear();
        DatabaseStats s;
        s.spliceDatabase = stats.spliceDatabase;
        s.spliceEntries = stats.spliceEntries;
        s.spliceError = stats.spliceError;

        std::map<juce::String, bool> packHasStyle;

        for (auto& [path, cached] : cache)
        {
            if (cached.entry.category < 0)
                continue;

            bool inFolder = false;
            for (auto& f : folders)
                inFolder = inFolder || cached.entry.file.isAChildOf (f);
            if (! inFolder)
                continue;

            auto e = cached.entry;
            applyPackStyles (e);
            packHasStyle[e.pack] = packHasStyle[e.pack] || ! e.styles.isEmpty();
            e.fx = e.category == catFx || isFxInContext (e.category, path, e.tags);
            e.fxTypes = e.fx ? fxTypesFor (path, e.tags) | (e.category == catVocal ? fxTypeBit (fxVoice) : e.category == cat808 ? fxTypeBit (fxSub) : 0) : 0;

            if (e.loop)
                s.loops++;
            else
            {
                s.perCategory[(size_t) e.category]++;
                s.total++;
            }
            if (e.source == "splice") s.fromSplice++;
            if (! e.styles.isEmpty()) s.withStyle++;

            indexByPath[path] = entries.size();
            entries.push_back (std::move (e));
        }

        // Ecart type de chaque caracteristique : met les distances a la meme echelle
        featureScale.assign ((size_t) numSoundFeatures, 1.0f);
        {
            std::vector<double> sum ((size_t) numSoundFeatures, 0.0), sumSq ((size_t) numSoundFeatures, 0.0);
            int n = 0;
            for (auto& e : entries)
            {
                if (e.features.size() != (size_t) numSoundFeatures)
                    continue;
                ++n;
                for (size_t i = 0; i < e.features.size(); ++i)
                {
                    sum[i] += e.features[i];
                    sumSq[i] += (double) e.features[i] * e.features[i];
                }
            }
            if (n >= 2)
                for (size_t i = 0; i < featureScale.size(); ++i)
                {
                    const double mean = sum[i] / n;
                    featureScale[i] = (float) std::sqrt (juce::jmax (1.0e-6, sumSq[i] / n - mean * mean));
                }
        }

        s.packs = (int) packHasStyle.size();
        for (auto& [pack, hasStyle] : packHasStyle)
            if (! hasStyle && packStyles.find (pack) == packStyles.end())
                s.packsWithoutStyle++;
        stats = s;
    }

    void SampleDatabase::applyPackStyles (SampleEntry& e) const
    {
        if (e.styles.isEmpty())
            if (auto it = packStyles.find (e.pack); it != packStyles.end())
                for (auto& st : it->second)   // styles donnes par Claude avant le passage aux noms de Splice
                    if (auto c = canonicalStyle (st); c.isNotEmpty())
                        e.styles.addIfNotAlreadyThere (c);
    }

    //==============================================================================
    juce::Array<juce::File> SampleDatabase::getFiles (int category, const juce::String& style, const juce::String& filter,
                                                      const juce::String& pack, bool loops, juce::int64 addedAfter) const
    {
        juce::StringArray words;
        words.addTokens (filter.toLowerCase(), " ", "");
        words.removeEmptyStrings();

        std::vector<const SampleEntry*> found;
        const juce::ScopedLock sl (lock);
        for (auto& e : entries)
        {
            if (e.loop != loops || ! categoryMatches (category, e.category))
                continue;
            if (addedAfter > 0 && e.added < addedAfter)
                continue;
            if (pack.isNotEmpty() && e.pack != pack)
                continue;
            if (! styleFilterMatches (style, e.styles))
                continue;
            if (! words.isEmpty())
            {
                const auto hay = e.file.getFullPathName().toLowerCase() + " " + e.tags.joinIntoString (" ") + " " + e.styles.joinIntoString (" ");
                bool ok = true;
                for (auto& w : words)
                    ok = ok && hay.contains (w);
                if (! ok)
                    continue;
            }
            found.push_back (&e);
        }

        // Les plus recents d'abord (meme date : ordre alphabetique du chemin)
        std::stable_sort (found.begin(), found.end(), [] (const SampleEntry* a, const SampleEntry* b) { return a->added > b->added; });
        juce::Array<juce::File> result;
        result.ensureStorageAllocated ((int) found.size());
        for (auto* e : found)
            result.add (e->file);
        return result;
    }

    juce::Array<juce::File> SampleDatabase::getFxFiles (int fxType, const juce::String& style, double minSeconds,
                                                        double maxSeconds, const juce::String& filter, juce::int64 addedAfter) const
    {
        juce::StringArray words;
        words.addTokens (filter.toLowerCase(), " ", "");
        words.removeEmptyStrings();

        std::vector<const SampleEntry*> found;
        const juce::ScopedLock sl (lock);
        for (auto& e : entries)
        {
            if (! e.fx || ! hasFxType (e.fxTypes, fxType))
                continue;
            if ((minSeconds > 0.0 && e.seconds < minSeconds) || (maxSeconds > 0.0 && e.seconds > maxSeconds))
                continue;
            if (addedAfter > 0 && e.added < addedAfter)
                continue;
            if (! styleFilterMatches (style, e.styles))
                continue;
            if (! words.isEmpty())
            {
                const auto hay = e.file.getFullPathName().toLowerCase() + " " + e.tags.joinIntoString (" ") + " " + e.styles.joinIntoString (" ");
                bool ok = true;
                for (auto& w : words)
                    ok = ok && hay.contains (w);
                if (! ok)
                    continue;
            }
            found.push_back (&e);
        }
        std::stable_sort (found.begin(), found.end(), [] (const SampleEntry* a, const SampleEntry* b) { return a->added > b->added; });
        juce::Array<juce::File> result;
        for (auto* e : found)
            result.add (e->file);
        return result;
    }

    int SampleDatabase::getFxTypes (const juce::File& file) const
    {
        const juce::ScopedLock sl (lock);
        if (auto it = indexByPath.find (file.getFullPathName()); it != indexByPath.end())
            return entries[it->second].fxTypes;
        return 0;
    }

    juce::Array<juce::File> SampleDatabase::getSimilar (const juce::File& reference, const juce::Array<juce::File>& candidates,
                                                        int maxResults) const
    {
        const juce::ScopedLock sl (lock);
        const auto ref = indexByPath.find (reference.getFullPathName());
        if (ref == indexByPath.end() || entries[ref->second].features.empty())
            return {};
        const auto& refFeatures = entries[ref->second].features;

        std::vector<std::pair<float, juce::File>> scored;
        for (auto& f : candidates)
        {
            if (f == reference)
                continue;
            const auto it = indexByPath.find (f.getFullPathName());
            if (it == indexByPath.end() || entries[it->second].features.empty())
                continue;
            scored.emplace_back (soundFeatureDistance (refFeatures, entries[it->second].features, featureScale), f);
        }
        const auto count = (size_t) juce::jmin ((int) scored.size(), juce::jmax (0, maxResults));
        std::partial_sort (scored.begin(), scored.begin() + (std::ptrdiff_t) count, scored.end(),
                           [] (const auto& a, const auto& b) { return a.first < b.first; });

        juce::Array<juce::File> result;
        for (size_t i = 0; i < count; ++i)
            result.add (scored[i].second);
        return result;
    }

    std::vector<std::pair<juce::String, int>> SampleDatabase::getStyles (int category, bool loops) const
    {
        std::map<juce::String, int> counts;
        {
            const juce::ScopedLock sl (lock);
            for (auto& e : entries)
                if (e.loop == loops && categoryMatches (category, e.category))
                    for (auto& s : e.styles)
                        counts[s]++;
        }
        std::vector<std::pair<juce::String, int>> result (counts.begin(), counts.end());
        std::sort (result.begin(), result.end(), [] (auto& a, auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
        return result;
    }

    std::vector<SampleDatabase::StyleFamilyCount> SampleDatabase::getFxStyleFamilies (int fxType) const
    {
        std::map<juce::String, int> familyCounts, styleCounts;
        {
            const juce::ScopedLock sl (lock);
            for (auto& e : entries)
            {
                if (! e.fx || ! hasFxType (e.fxTypes, fxType))
                    continue;
                juce::StringArray families;
                for (auto& s : e.styles)
                {
                    styleCounts[s]++;
                    families.addIfNotAlreadyThere (styleFamily (s));
                }
                for (auto& f : families)
                    familyCounts[f]++;
            }
        }
        std::vector<std::pair<juce::String, int>> styles (styleCounts.begin(), styleCounts.end());
        std::sort (styles.begin(), styles.end(), [] (auto& a, auto& b) { return a.second != b.second ? a.second > b.second : a.first < b.first; });
        std::vector<StyleFamilyCount> result;
        for (auto& family : styleFamilies())
        {
            if (familyCounts[family] == 0)
                continue;
            StyleFamilyCount fc;
            fc.family = family;
            fc.count = familyCounts[family];
            for (auto& s : styles)
                if (styleFamily (s.first) == family)
                    fc.styles.push_back (s);
            result.push_back (fc);
        }
        return result;
    }

    std::vector<SampleDatabase::StyleFamilyCount> SampleDatabase::getStyleFamilies (int category, bool loops) const
    {
        std::map<juce::String, int> familyCounts;
        {
            const juce::ScopedLock sl (lock);
            for (auto& e : entries)
                if (e.loop == loops && categoryMatches (category, e.category))
                {
                    juce::StringArray families;   // un son compte une seule fois par famille
                    for (auto& s : e.styles)
                        families.addIfNotAlreadyThere (styleFamily (s));
                    for (auto& f : families)
                        familyCounts[f]++;
                }
        }
        const auto styles = getStyles (category, loops);
        std::vector<StyleFamilyCount> result;
        for (auto& family : styleFamilies())
        {
            if (familyCounts[family] == 0)
                continue;
            StyleFamilyCount fc;
            fc.family = family;
            fc.count = familyCounts[family];
            for (auto& s : styles)
                if (styleFamily (s.first) == family)
                    fc.styles.push_back (s);
            result.push_back (fc);
        }
        return result;
    }

    bool SampleDatabase::getEntry (const juce::File& file, SampleEntry& out) const
    {
        const juce::ScopedLock sl (lock);
        if (auto it = indexByPath.find (file.getFullPathName()); it != indexByPath.end())
        {
            out = entries[it->second];
            return true;
        }
        return false;
    }

    std::vector<juce::int64> SampleDatabase::getAddedDates (const juce::Array<juce::File>& files) const
    {
        std::vector<juce::int64> dates ((size_t) files.size(), 0);
        const juce::ScopedLock sl (lock);
        for (int i = 0; i < files.size(); ++i)
            if (auto it = indexByPath.find (files[i].getFullPathName()); it != indexByPath.end())
                dates[(size_t) i] = entries[it->second].added;
        return dates;
    }

    DatabaseStats SampleDatabase::getStats() const
    {
        const juce::ScopedLock sl (lock);
        return stats;
    }

    juce::StringArray SampleDatabase::getPacksWithoutStyle() const
    {
        std::map<juce::String, bool> hasStyle;
        {
            const juce::ScopedLock sl (lock);
            for (auto& e : entries)
                hasStyle[e.pack] = hasStyle[e.pack] || ! e.styles.isEmpty();
        }
        juce::StringArray packs;
        const juce::ScopedLock sl (lock);
        for (auto& [pack, styled] : hasStyle)
            if (! styled && pack.isNotEmpty() && packStyles.find (pack) == packStyles.end())
                packs.add (pack);   // jamais demandee a Claude
        return packs;
    }

    void SampleDatabase::setPackStyles (const std::map<juce::String, juce::StringArray>& styles)
    {
        auto* obj = new juce::DynamicObject();
        {
            const juce::ScopedLock sl (lock);
            for (auto& [pack, s] : styles)
                packStyles[pack] = s;
            for (auto& [pack, s] : packStyles)
                obj->setProperty (pack, toVar (s));
        }
        settings->setValue ("packStyles", juce::JSON::toString (juce::var (obj), true));
        settings->saveIfNeeded();
        rebuildIndex();
        sendChangeMessage();
    }

    //==============================================================================
    void SampleDatabase::saveCache()
    {
        juce::Array<juce::var> files;
        juce::String stamp;
        {
            const juce::ScopedLock sl (lock);
            stamp = cacheSpliceStamp;
            for (auto& [path, c] : cache)
            {
                auto* o = new juce::DynamicObject();
                o->setProperty ("p", path);
                o->setProperty ("m", c.modified);
                o->setProperty ("c", c.entry.category >= 0 ? juce::String (categoryInfo (c.entry.category).id) : juce::String());
                if (c.again)
                    o->setProperty ("again", true);
                if (c.entry.category >= 0)
                {
                    o->setProperty ("pk", c.entry.pack);
                    o->setProperty ("st", toVar (c.entry.styles));
                    o->setProperty ("tg", toVar (c.entry.tags));
                    o->setProperty ("src", c.entry.source);
                    o->setProperty ("d", c.entry.seconds);
                    if (c.entry.key.isNotEmpty())
                        o->setProperty ("k", c.entry.key);
                    if (c.entry.loop)
                    {
                        o->setProperty ("lp", true);
                        o->setProperty ("bpm", c.entry.bpm);
                    }
                    o->setProperty ("t", c.entry.added);
                    juce::Array<juce::var> f;
                    for (float x : c.entry.features)
                        f.add (std::round (x * 1000.0f) / 1000.0f);
                    o->setProperty ("f", f);
                }
                files.add (juce::var (o));
            }
        }

        auto* root = new juce::DynamicObject();
        root->setProperty ("version", cacheVersion);
        root->setProperty ("spliceStamp", stamp);
        root->setProperty ("files", files);

        const auto file = dataDirectory.getChildFile ("library.json");
        const auto tmp = file.getSiblingFile ("library.json.tmp");
        if (tmp.replaceWithText (juce::JSON::toString (juce::var (root), true)))
            tmp.moveFileTo (file);
        cacheFileTime = file.getLastModificationTime();
    }

    void SampleDatabase::reloadFromCache()
    {
        {
            const juce::ScopedLock sl (lock);
            cache.clear();
        }
        loadCache();
        rebuildIndex();
        sendChangeMessage();
    }

    void SampleDatabase::loadCache()
    {
        cacheFileTime = getCacheFile().getLastModificationTime();
        const auto json = juce::JSON::parse (getCacheFile());
        const int version = (int) json.getProperty ("version", 0);
        if (version < 6 || version > cacheVersion)
            return;   // versions 6 et 7 : reprises ; le prochain scan refait les styles (et l'empreinte pour la 6)

        const juce::ScopedLock sl (lock);
        cacheSpliceStamp = json.getProperty ("spliceStamp", "").toString();
        if (auto* files = json.getProperty ("files", {}).getArray())
        {
            for (auto& f : *files)
            {
                CacheEntry c;
                c.modified = (juce::int64) f.getProperty ("m", 0);
                c.entry.file = juce::File (f.getProperty ("p", "").toString());
                c.entry.category = categoryFromId (f.getProperty ("c", "").toString());
                c.entry.pack = f.getProperty ("pk", "").toString();
                c.entry.styles = fromVar (f.getProperty ("st", {}));
                c.entry.tags = fromVar (f.getProperty ("tg", {}));
                // Bibliotheque d'avant les types Crash et Ride : precises tout de suite, sans nouvelle analyse
                c.entry.category = refineCymbal (c.entry.category, c.entry.file.getFullPathName(), c.entry.tags);
                c.entry.source = f.getProperty ("src", "nom").toString();
                c.entry.seconds = (float) (double) f.getProperty ("d", 0.0);
                c.entry.key = f.getProperty ("k", "").toString();
                c.entry.loop = (bool) f.getProperty ("lp", false);
                c.entry.bpm = (float) (double) f.getProperty ("bpm", 0.0);
                c.entry.added = (juce::int64) f.getProperty ("t", 0);
                if (auto* fa = f.getProperty ("f", {}).getArray())
                    for (auto& x : *fa)
                        c.entry.features.push_back ((float) (double) x);
                c.needsFeatures = version < 7 && c.entry.category >= 0;
                // < 10 : tout est reclasse (nouveaux mots FX, FX plus longs acceptes), l'empreinte est reprise
                c.staleStyles = version < 10;
                c.again = (bool) f.getProperty ("again", false);
                cache[c.entry.file.getFullPathName()] = c;
            }
        }
    }
}
