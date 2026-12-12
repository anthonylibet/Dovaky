#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#include "Common.h"

namespace dovaky
{
    /** Liste des one-shots kick / clap / hat trouves dans les dossiers surveilles (Splice par defaut).
        Partagee entre toutes les instances du plugin (juce::SharedResourcePointer).
        Un thread rescane les dossiers regulierement : un son telecharge dans Splice apparait tout seul. */
    class SampleLibrary : public juce::ChangeBroadcaster,
                          private juce::Thread
    {
    public:
        SampleLibrary();
        ~SampleLibrary() override;

        juce::Array<juce::File> getFolders() const;
        void addFolder (const juce::File& folder);
        void removeFolder (const juce::File& folder);
        void rescan();

        /** Fichiers d'une categorie (0 kick, 1 clap, 2 hat), filtres par texte (mots separes par des espaces). */
        juce::Array<juce::File> getFiles (int category, const juce::String& filter = {}) const;
        int getCount (int category) const;
        bool isScanning() const { return scanning.load(); }
        juce::Time getLastScanTime() const;

        /** Reglages globaux (dossiers, destination de l'export...). */
        juce::PropertiesFile& getSettings() { return *settings; }

        static juce::Array<juce::File> defaultSpliceFolders();

    private:
        void run() override;
        void scanOnce();
        void saveFolders();

        struct CacheEntry { int category; juce::int64 modified; };

        std::unique_ptr<juce::PropertiesFile> settings;
        mutable juce::CriticalSection lock;
        juce::Array<juce::File> folders;
        std::array<juce::Array<juce::File>, numLanes> files;
        juce::Time lastScan;
        std::atomic<bool> scanning { false };

        // utilise uniquement par le thread de scan
        std::map<juce::String, CacheEntry> cache;
        juce::AudioFormatManager formats;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleLibrary)
    };
}
