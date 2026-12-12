#include "SpliceDatabase.h"

#if JUCE_WINDOWS
 #include <winsqlite/winsqlite3.h>
#else
 #include <sqlite3.h>
#endif

namespace dovaky
{
    namespace
    {
        struct Db
        {
            sqlite3* handle = nullptr;
            ~Db() { if (handle != nullptr) sqlite3_close (handle); }
        };

        struct Statement
        {
            sqlite3_stmt* handle = nullptr;
            ~Statement() { if (handle != nullptr) sqlite3_finalize (handle); }
        };

        juce::StringArray columnsOf (sqlite3* db, const juce::String& table)
        {
            juce::StringArray columns;
            Statement st;
            const auto sql = "PRAGMA table_info(" + table + ")";
            if (sqlite3_prepare_v2 (db, sql.toRawUTF8(), -1, &st.handle, nullptr) != SQLITE_OK)
                return columns;
            while (sqlite3_step (st.handle) == SQLITE_ROW)
                if (auto* name = sqlite3_column_text (st.handle, 1))
                    columns.add (juce::String::fromUTF8 ((const char*) name).toLowerCase());
            return columns;
        }

        juce::String text (sqlite3_stmt* st, int column)
        {
            if (column < 0)
                return {};
            auto* t = sqlite3_column_text (st, column);
            return t != nullptr ? juce::String::fromUTF8 ((const char*) t) : juce::String();
        }

        juce::String firstPresent (const juce::StringArray& columns, std::initializer_list<const char*> names)
        {
            for (auto* n : names)
                if (columns.contains (n))
                    return n;
            return {};
        }
    }

    juce::String SpliceIndex::normalisePath (const juce::String& path)
    {
        return path.replaceCharacter ('\\', '/').toLowerCase().trim();
    }

    juce::Array<juce::File> SpliceIndex::findDatabases()
    {
        juce::Array<juce::File> bases;
        const auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
       #if JUCE_MAC
        bases.add (appData.getChildFile ("Application Support/com.splice.Splice"));
        bases.add (appData.getChildFile ("Application Support/Splice"));
       #elif JUCE_WINDOWS
        bases.add (appData.getChildFile ("Splice"));   // %APPDATA%\Splice
        bases.add (juce::File::getSpecialLocation (juce::File::windowsLocalAppData).getChildFile ("Splice"));
       #else
        bases.add (appData.getChildFile ("Splice"));
       #endif

        juce::Array<juce::File> found;
        for (auto& base : bases)
        {
            const auto users = base.getChildFile ("users");
            if (! users.isDirectory())
                continue;
            for (const auto& entry : juce::RangedDirectoryIterator (users, true, "sounds.db", juce::File::findFiles))
                found.addIfNotAlreadyThere (entry.getFile());
        }

        // La plus recemment modifiee d'abord (compte actif)
        std::sort (found.begin(), found.end(), [] (const juce::File& a, const juce::File& b)
                   { return a.getLastModificationTime() > b.getLastModificationTime(); });
        return found;
    }

    bool SpliceIndex::load (const juce::File& database, juce::String& error)
    {
        byPath.clear();
        pathByName.clear();

        if (! database.existsAsFile())
        {
            error = fr ("Base Splice introuvable : ") + database.getFullPathName();
            return false;
        }

        // Copie (avec le journal WAL) pour ne jamais gener l'app Splice.
        const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("DovakyBeat-splice-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        tempDir.createDirectory();
        const auto copy = tempDir.getChildFile ("sounds.db");
        database.copyFileTo (copy);
        for (auto suffix : { "-wal", "-shm" })
        {
            const auto side = database.getSiblingFile (database.getFileName() + suffix);
            if (side.existsAsFile())
                side.copyFileTo (tempDir.getChildFile (juce::String ("sounds.db") + suffix));
        }

        struct Cleanup { juce::File dir; ~Cleanup() { dir.deleteRecursively(); } } cleanup { tempDir };

        Db db;
        if (sqlite3_open_v2 (copy.getFullPathName().toRawUTF8(), &db.handle, SQLITE_OPEN_READWRITE, nullptr) != SQLITE_OK)
        {
            error = fr ("Impossible d'ouvrir la base Splice");
            return false;
        }

        const auto cols = columnsOf (db.handle, "samples");
        const auto pathCol = firstPresent (cols, { "local_path", "path", "file_path" });
        if (pathCol.isEmpty())
        {
            error = fr ("Format de base Splice inconnu (pas de table samples / local_path)");
            return false;
        }

        const juce::String wanted[] = {
            pathCol,
            firstPresent (cols, { "filename", "name" }),
            firstPresent (cols, { "tags" }),
            firstPresent (cols, { "genre" }),
            firstPresent (cols, { "sample_type", "type" }),
            firstPresent (cols, { "provider_name", "provider", "label" }),
            firstPresent (cols, { "bpm" }),
            firstPresent (cols, { "audio_key", "key" }),
            firstPresent (cols, { "pack_uuid" }),
        };

        juce::StringArray select;
        for (auto& c : wanted)
            select.add (c.isEmpty() ? juce::String ("NULL") : "s.\"" + c + "\"");

        // Nom des banques si une table "packs" existe
        juce::String packName = "NULL", join;
        const auto packCols = columnsOf (db.handle, "packs");
        const auto packKey = firstPresent (packCols, { "uuid", "pack_uuid", "id" });
        const auto packTitle = firstPresent (packCols, { "name", "title" });
        if (wanted[8].isNotEmpty() && packKey.isNotEmpty() && packTitle.isNotEmpty())
        {
            packName = "p.\"" + packTitle + "\"";
            join = " LEFT JOIN packs p ON p.\"" + packKey + "\" = s.\"" + wanted[8] + "\"";
        }

        const auto sql = "SELECT " + select.joinIntoString (", ") + ", " + packName + " FROM samples s" + join
                         + " WHERE s.\"" + pathCol + "\" IS NOT NULL";

        Statement st;
        if (sqlite3_prepare_v2 (db.handle, sql.toRawUTF8(), -1, &st.handle, nullptr) != SQLITE_OK)
        {
            error = fr ("Lecture de la base Splice impossible : ") + juce::String::fromUTF8 (sqlite3_errmsg (db.handle));
            return false;
        }

        std::map<juce::String, int> nameCounts;
        while (sqlite3_step (st.handle) == SQLITE_ROW)
        {
            const auto path = text (st.handle, 0);
            if (path.isEmpty())
                continue;

            SpliceSampleInfo info;
            info.tags.addTokens (text (st.handle, 2), ",;|", "\"");
            info.tags.trim();
            info.tags.removeEmptyStrings();
            info.genre = text (st.handle, 3).trim();
            info.sampleType = text (st.handle, 4).trim().toLowerCase();
            info.provider = text (st.handle, 5).trim();
            info.bpm = text (st.handle, 6).getDoubleValue();
            info.key = text (st.handle, 7).trim();
            info.pack = text (st.handle, 9).trim();

            const auto key = normalisePath (path);
            byPath[key] = info;

            auto name = text (st.handle, 1);
            if (name.isEmpty())
                name = path.replaceCharacter ('\\', '/').fromLastOccurrenceOf ("/", false, false);
            name = name.toLowerCase();
            if (++nameCounts[name] == 1)
                pathByName[name] = key;
        }

        // Un nom de fichier present plusieurs fois ne permet pas de retrouver le bon son.
        for (auto& [name, count] : nameCounts)
            if (count > 1)
                pathByName.erase (name);

        return true;
    }

    const SpliceSampleInfo* SpliceIndex::find (const juce::File& file) const
    {
        if (auto it = byPath.find (normalisePath (file.getFullPathName())); it != byPath.end())
            return &it->second;

        // Dossier Splice deplace : on retombe sur le nom de fichier.
        if (auto n = pathByName.find (file.getFileName().toLowerCase()); n != pathByName.end())
            if (auto it = byPath.find (n->second); it != byPath.end())
                return &it->second;

        return nullptr;
    }
}
