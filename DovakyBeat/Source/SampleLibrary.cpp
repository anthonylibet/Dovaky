#include "SampleLibrary.h"
#include "SampleClassifier.h"
#include <map>

namespace dovaky
{
    namespace
    {
        constexpr double maxOneShotSeconds = 4.0;
        constexpr int rescanIntervalMs = 15000;

        juce::PropertiesFile::Options settingsOptions()
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "Dovaky Beat";
            o.folderName = "Dovaky Beat";
            o.filenameSuffix = ".settings";
            o.osxLibrarySubFolder = "Application Support";
            o.storageFormat = juce::PropertiesFile::storeAsXML;
            return o;
        }
    }

    juce::Array<juce::File> SampleLibrary::defaultSpliceFolders()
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

    SampleLibrary::SampleLibrary() : juce::Thread ("Dovaky Beat sample scan")
    {
        settings = std::make_unique<juce::PropertiesFile> (settingsOptions());
        formats.registerBasicFormats();

        const auto saved = settings->getValue ("folders");
        if (saved.isNotEmpty() || settings->containsKey ("folders"))
        {
            juce::StringArray paths;
            paths.addLines (saved);
            for (auto& p : paths)
                if (p.isNotEmpty())
                    folders.add (juce::File (p));
        }
        else
        {
            folders = defaultSpliceFolders();
            saveFolders();
        }

        startThread (juce::Thread::Priority::low);
    }

    SampleLibrary::~SampleLibrary()
    {
        stopThread (5000);
        settings->saveIfNeeded();
    }

    juce::Array<juce::File> SampleLibrary::getFolders() const
    {
        const juce::ScopedLock sl (lock);
        return folders;
    }

    void SampleLibrary::addFolder (const juce::File& folder)
    {
        {
            const juce::ScopedLock sl (lock);
            folders.addIfNotAlreadyThere (folder);
        }
        saveFolders();
        rescan();
    }

    void SampleLibrary::removeFolder (const juce::File& folder)
    {
        {
            const juce::ScopedLock sl (lock);
            folders.removeAllInstancesOf (folder);
        }
        saveFolders();
        rescan();
    }

    void SampleLibrary::saveFolders()
    {
        juce::StringArray paths;
        for (auto& f : getFolders())
            paths.add (f.getFullPathName());
        settings->setValue ("folders", paths.joinIntoString ("\n"));
        settings->saveIfNeeded();
    }

    void SampleLibrary::rescan() { notify(); }

    juce::Array<juce::File> SampleLibrary::getFiles (int category, const juce::String& filter) const
    {
        juce::Array<juce::File> all;
        {
            const juce::ScopedLock sl (lock);
            if (category < 0 || category >= numLanes)
                return {};
            all = files[(size_t) category];
        }

        juce::StringArray words;
        words.addTokens (filter.toLowerCase(), " ", "");
        words.removeEmptyStrings();
        if (words.isEmpty())
            return all;

        juce::Array<juce::File> filtered;
        for (auto& f : all)
        {
            const auto path = f.getFullPathName().toLowerCase();
            bool ok = true;
            for (auto& w : words)
                ok = ok && path.contains (w);
            if (ok)
                filtered.add (f);
        }
        return filtered;
    }

    int SampleLibrary::getCount (int category) const
    {
        const juce::ScopedLock sl (lock);
        return category >= 0 && category < numLanes ? files[(size_t) category].size() : 0;
    }

    juce::Time SampleLibrary::getLastScanTime() const
    {
        const juce::ScopedLock sl (lock);
        return lastScan;
    }

    void SampleLibrary::run()
    {
        while (! threadShouldExit())
        {
            scanOnce();
            wait (rescanIntervalMs);
        }
    }

    void SampleLibrary::scanOnce()
    {
        scanning = true;
        sendChangeMessage();

        std::array<juce::Array<juce::File>, numLanes> found;
        std::map<juce::String, CacheEntry> newCache;

        for (auto& folder : getFolders())
        {
            if (! folder.isDirectory())
                continue;

            for (const auto& entry : juce::RangedDirectoryIterator (folder, true, audioFileWildcard(), juce::File::findFiles))
            {
                if (threadShouldExit())
                {
                    scanning = false;
                    return;
                }

                const auto file = entry.getFile();
                const auto path = file.getFullPathName();
                const auto modified = entry.getModificationTime().toMilliseconds();

                int category = -1;
                if (auto it = cache.find (path); it != cache.end() && it->second.modified == modified)
                {
                    category = it->second.category;
                }
                else
                {
                    category = classifySample (file);
                    if (category >= 0)
                    {
                        // On ecarte ce qui est trop long pour un one-shot (lecture de l'en-tete seulement).
                        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
                        if (reader == nullptr || reader->sampleRate <= 0
                            || (double) reader->lengthInSamples / reader->sampleRate > maxOneShotSeconds)
                            category = -1;
                    }
                }

                newCache[path] = { category, modified };
                if (category >= 0)
                    found[(size_t) category].add (file);
            }
        }

        for (auto& list : found)
        {
            juce::File::NaturalFileComparator cmp { false };
            list.sort (cmp);
        }

        cache = std::move (newCache);
        {
            const juce::ScopedLock sl (lock);
            files = std::move (found);
            lastScan = juce::Time::getCurrentTime();
        }
        scanning = false;
        sendChangeMessage();
    }
}
