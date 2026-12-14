#include "Favourites.h"

namespace dovaky
{
    namespace favourites
    {
        namespace
        {
            struct Entry { juce::File file; int category; bool loop; };
            std::vector<Entry>& entries()
            {
                static std::vector<Entry> list;   // le plus recent en tete
                return list;
            }

            void save (juce::PropertiesFile& settings)
            {
                juce::StringArray lines;
                for (auto& e : entries())
                    lines.add (juce::String (categoryInfo (e.category).id) + "|" + (e.loop ? "loop" : "shot") + "|" + e.file.getFullPathName());
                settings.setValue ("favourites", lines.joinIntoString ("\n"));
                settings.saveIfNeeded();
            }

            bool sameType (int laneCategory, int favCategory)
            {
                return laneCategory == favCategory || categoryMatches (laneCategory, favCategory) || categoryMatches (favCategory, laneCategory);
            }
        }

        void load (juce::PropertiesFile& settings)
        {
            auto& list = entries();
            list.clear();
            for (auto& line : juce::StringArray::fromLines (settings.getValue ("favourites")))
            {
                const auto parts = juce::StringArray::fromTokens (line, "|", "");
                if (parts.size() < 3)
                    continue;
                const int category = categoryFromId (parts[0]);
                const auto path = line.fromFirstOccurrenceOf (parts[0] + "|" + parts[1] + "|", false, false);
                if (category >= 0 && juce::File::isAbsolutePath (path))
                    list.push_back ({ juce::File (path), category, parts[1] == "loop" });
            }
        }

        bool contains (const juce::File& file)
        {
            for (auto& e : entries())
                if (e.file == file)
                    return true;
            return false;
        }

        void remove (juce::PropertiesFile& settings, const juce::File& file)
        {
            auto& list = entries();
            list.erase (std::remove_if (list.begin(), list.end(), [&] (const Entry& e) { return e.file == file; }), list.end());
            save (settings);
        }

        bool toggle (juce::PropertiesFile& settings, const juce::File& file, int category, bool loop)
        {
            if (file == juce::File())
                return false;
            if (contains (file))
            {
                remove (settings, file);
                return false;
            }
            entries().insert (entries().begin(), { file, category, loop });
            save (settings);
            return true;
        }

        juce::Array<juce::File> forLane (int category, bool loop)
        {
            juce::Array<juce::File> files;
            for (auto& e : entries())
                if (e.loop == loop && sameType (category, e.category) && e.file.existsAsFile())
                    files.add (e.file);
            return files;
        }

        int count() { return (int) entries().size(); }

        void clear (juce::PropertiesFile& settings)
        {
            entries().clear();
            save (settings);
        }
    }
}
