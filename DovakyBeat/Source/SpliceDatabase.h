#pragma once

#include "Common.h"
#include <map>

namespace dovaky
{
    /** Ce que l'app Splice sait d'un son telecharge (table "samples" de sounds.db). */
    struct SpliceSampleInfo
    {
        juce::StringArray tags;      // ex : drums, kicks, techno, punchy
        juce::String genre;
        juce::String sampleType;     // "oneshot" ou "loop"
        juce::String provider;       // label
        juce::String pack;           // nom de la banque si la base le donne
        double bpm = 0.0;
        juce::String key;
        juce::int64 addedMs = 0;     // date de telechargement (ms depuis 1970), 0 si inconnue
    };

    /** Date lue dans sounds.db : nombre (secondes ou millisecondes depuis 1970) ou texte ISO 8601.
        0 si illisible ou hors de 2005 .. maintenant + 1 jour. */
    juce::int64 parseSpliceDate (const juce::String& value);

    /** Index des sons Splice, par chemin normalise et par nom de fichier. */
    class SpliceIndex
    {
    public:
        /** Lit sounds.db (copie temporaire, lecture seule). Colonnes detectees automatiquement. */
        bool load (const juce::File& database, juce::String& error);

        const SpliceSampleInfo* find (const juce::File& file) const;
        int size() const { return (int) byPath.size(); }
        bool isEmpty() const { return byPath.empty(); }

        static juce::String normalisePath (const juce::String& path);

        /** Emplacements habituels de sounds.db (app Splice sur Mac et Windows). */
        static juce::Array<juce::File> findDatabases();

    private:
        std::map<juce::String, SpliceSampleInfo> byPath;
        std::map<juce::String, juce::String> pathByName;   // nom de fichier -> chemin (si unique)
    };
}
