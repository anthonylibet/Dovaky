#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>
#include <juce_data_structures/juce_data_structures.h>
#include "Common.h"
#include "SpliceDatabase.h"
#include <map>

namespace dovaky
{
    /** Un one-shot de batterie analyse. */
    struct SampleEntry
    {
        juce::File file;
        int category = -1;
        juce::String pack;
        juce::StringArray styles;    // "techno", "tech house"...
        juce::StringArray tags;      // tags Splice + mots descriptifs du nom
        juce::String source;         // "splice" si les tags viennent de l'app Splice, sinon "nom"
        float seconds = 0.0f;
        juce::String key;            // tonalite donnee par Splice ("C#", "Am"...), vide sinon
        bool loop = false;           // boucle (mode loop des pistes) plutot que one-shot
        float bpm = 0.0f;            // tempo d'origine d'une boucle
        juce::int64 added = 0;       // date de telechargement (Splice), sinon de creation du fichier (ms)
        std::vector<float> features; // empreinte sonore (SoundFeatures.h), vide si illisible
        bool fx = false;             // propose par Dovaky FX ; fxTypes : ses types (masque, 0 = aucun). Deduits, pas enregistres.
        int fxTypes = 0;
        bool unreadable = false;     // le fichier ne s'ouvrait pas (encore en train d'arriver ?) : a relire au prochain scan
    };

    /** Statistiques affichees dans le panneau Bibliotheque. */
    struct DatabaseStats
    {
        std::array<int, numCategories> perCategory {};
        int total = 0, fromSplice = 0, withStyle = 0, packs = 0, packsWithoutStyle = 0;   // fromSplice / withStyle : one-shots + boucles
        int loops = 0;                                   // boucles (comptees a part des one-shots)
        juce::File spliceDatabase;
        int spliceEntries = 0;
        juce::String spliceError;
    };

    /** Base des one-shots de batterie des dossiers surveilles (Splice par defaut).
        - classe chaque son (13 categories) d'apres les tags Splice (sounds.db) ou son nom ;
        - en deduit le(s) style(s) : genre Splice, sinon nom de la banque, sinon styles donnes par Claude ;
        - garde tout dans un cache (library.json) et rescane regulierement en arriere-plan.
        Partagee entre toutes les instances du plugin (juce::SharedResourcePointer). */
    class SampleDatabase : public juce::ChangeBroadcaster,
                           private juce::Thread
    {
    public:
        SampleDatabase();                                          // dossier de donnees standard, scan auto
        SampleDatabase (const juce::File& dataDirectory, bool startScanning);
        ~SampleDatabase() override;

        //== Dossiers =============================================================
        juce::Array<juce::File> getFolders() const;
        void addFolder (const juce::File& folder);
        void removeFolder (const juce::File& folder);
        void rescan();

        /** Base Splice (sounds.db) : chemin choisi, ou recherche automatique si vide. */
        juce::File getSpliceDatabaseSetting() const;
        void setSpliceDatabase (const juce::File& file);

        //== Requetes =============================================================
        /** Fichiers d'une categorie, filtres par style ("" = tous) et par texte (mots du chemin ou des tags). */
        /** Sons d'une categorie, filtres par style, par mots (tags / chemin) et, si "pack" n'est pas vide, par pack. */
        /** Styles d'une categorie regroupes par famille : nombre de sons de la famille et de chaque style. */
        struct StyleFamilyCount
        {
            juce::String family;
            int count = 0;
            std::vector<std::pair<juce::String, int>> styles;
        };
        std::vector<StyleFamilyCount> getStyleFamilies (int category, bool loops = false) const;
        /** Styles des FX d'un type (-1 : tous les FX), one-shots et boucles ensemble. */
        std::vector<StyleFamilyCount> getFxStyleFamilies (int fxType) const;

        /** loops = true : boucles (mode loop) au lieu des one-shots.
            Les plus recents d'abord ; addedAfter (ms depuis 1970, 0 = tous) ne garde que les sons telecharges apres. */
        juce::Array<juce::File> getFiles (int category, const juce::String& style = {}, const juce::String& filter = {},
                                          const juce::String& pack = {}, bool loops = false, juce::int64 addedAfter = 0) const;

        /** FX : fxType = FxType, -1 = tous les FX. Duree entre minSeconds et maxSeconds (0 = sans limite), style,
            mots (tags / chemin) ; one-shots et boucles ; les plus recents d'abord. */
        juce::Array<juce::File> getFxFiles (int fxType, const juce::String& style = {}, double minSeconds = 0.0,
                                            double maxSeconds = 0.0, const juce::String& filter = {},
                                            juce::int64 addedAfter = 0) const;
        /** Types de FX d'un son de la base (masque ; 0 : autre FX ou inconnu). */
        int getFxTypes (const juce::File& file) const;

        /** Sons les plus proches de "reference" (le plus proche d'abord, sans la reference), parmi "candidates". */
        juce::Array<juce::File> getSimilar (const juce::File& reference, const juce::Array<juce::File>& candidates,
                                            int maxResults = 40) const;

        /** Styles presents pour une categorie, du plus frequent au moins frequent, avec leur nombre. */
        std::vector<std::pair<juce::String, int>> getStyles (int category, bool loops = false) const;

        bool getEntry (const juce::File& file, SampleEntry& out) const;
        /** Date de telechargement de chaque fichier (0 si inconnu de la base). */
        std::vector<juce::int64> getAddedDates (const juce::Array<juce::File>& files) const;
        DatabaseStats getStats() const;

        /** Banques sans style deduit (a proposer a Claude). */
        juce::StringArray getPacksWithoutStyle() const;
        /** Styles d'une banque donnes par Claude (ou corriges a la main). */
        void setPackStyles (const std::map<juce::String, juce::StringArray>& styles);

        /** Envoie a Claude les noms des banques sans style (en arriere-plan). */
        void startClaudeStyles (const juce::String& apiKey, const juce::String& model);
        bool isClaudeRunning() const;
        juce::String getClaudeStatus() const;

        bool isScanning() const { return scanning.load(); }
        float getProgress() const { return progress.load(); }

        /** Relit library.json (ecrit par une autre instance, p. ex. Dovaky Beat pour le Dovaky Sampler) sans rien analyser. */
        void reloadFromCache();
        juce::File getCacheFile() const { return dataDirectory.getChildFile ("library.json"); }

        /** Analyse complete, synchrone (le thread l'appelle ; les tests aussi). */
        void scanNow();

        juce::PropertiesFile& getSettings() { return *settings; }
        static juce::Array<juce::File> defaultSpliceFolders();
        static juce::File defaultDataDirectory();

    private:
        void run() override;
        void saveFolders();
        void readFolders();
        void readPackStyles();
        /** Une autre instance (Dovaky Beat / Dovaky FX) a change les reglages ou la bibliotheque : on reprend les siens. */
        void syncWithDisk();
        void loadCache();
        void saveCache();
        void rebuildIndex();
        SampleEntry analyse (const juce::File& file, const juce::File& root, const SpliceIndex& splice,
                             const SampleEntry* previous);
        void applyPackStyles (SampleEntry& e) const;
        void setClaudeStatus (const juce::String& s);

        struct CacheEntry { juce::int64 modified; SampleEntry entry; bool needsFeatures = false, staleStyles = false;
                            bool again = false; };   // again : vu pendant qu'il s'ecrivait, ou illisible

        juce::File dataDirectory;
        std::unique_ptr<juce::PropertiesFile> settings;
        juce::StringPairArray settingsOnDisk;   // derniers reglages lus sur le disque (thread d'analyse)

        mutable juce::CriticalSection lock;
        juce::CriticalSection scanLock;   // une seule analyse a la fois (thread de fond / bouton / tests)
        juce::Array<juce::File> folders;
        std::vector<SampleEntry> entries;                       // categorie >= 0 uniquement
        std::map<juce::String, size_t> indexByPath;
        std::map<juce::String, juce::StringArray> packStyles;   // styles donnes par Claude
        DatabaseStats stats;
        std::vector<float> featureScale;                        // ecart type de chaque caracteristique

        std::map<juce::String, CacheEntry> cache;               // tous les fichiers vus (y compris non retenus)
        juce::String cacheSpliceStamp;
        juce::Time cacheFileTime;                               // library.json : date de la derniere lecture / ecriture d'ici
        SpliceIndex spliceIndex;               // thread d'analyse uniquement
        juce::String loadedSpliceStamp, spliceLoadError;
        std::atomic<bool> scanning { false };
        std::atomic<float> progress { 0.0f };
        juce::AudioFormatManager formats;

        class ClaudeJob;
        std::unique_ptr<ClaudeJob> claudeJob;
        juce::String claudeStatus;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SampleDatabase)
    };
}
