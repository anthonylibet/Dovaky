#include "Favourites.h"

namespace dovaky
{
    namespace
    {
        bool sameType (int laneCategory, int favCategory)
        {
            return laneCategory == favCategory || categoryMatches (laneCategory, favCategory) || categoryMatches (favCategory, laneCategory);
        }
    }

    bool FavouriteList::contains (const juce::File& file) const
    {
        for (auto& e : entries)
            if (e.file == file)
                return true;
        return false;
    }

    void FavouriteList::remove (const juce::File& file)
    {
        entries.erase (std::remove_if (entries.begin(), entries.end(), [&] (const Entry& e) { return e.file == file; }), entries.end());
    }

    bool FavouriteList::toggle (const juce::File& file, int category, bool loop)
    {
        if (file == juce::File())
            return false;
        if (contains (file))
        {
            remove (file);
            return false;
        }
        entries.insert (entries.begin(), { file, category, loop });
        return true;
    }

    juce::Array<juce::File> FavouriteList::forLane (int category, bool loop) const
    {
        juce::Array<juce::File> files;
        for (auto& e : entries)
            if (e.loop == loop && sameType (category, e.category) && e.file.existsAsFile())
                files.add (e.file);
        return files;
    }

    juce::String FavouriteList::toString() const
    {
        juce::StringArray lines;
        for (auto& e : entries)
            lines.add (juce::String (categoryInfo (e.category).id) + "|" + (e.loop ? "loop" : "shot") + "|" + e.file.getFullPathName());
        return lines.joinIntoString ("\n");
    }

    void FavouriteList::fromString (const juce::String& text)
    {
        entries.clear();
        for (auto& line : juce::StringArray::fromLines (text))
        {
            const auto parts = juce::StringArray::fromTokens (line, "|", "");
            if (parts.size() < 3)
                continue;
            const int category = categoryFromId (parts[0]);
            const auto path = line.fromFirstOccurrenceOf (parts[0] + "|" + parts[1] + "|", false, false);
            if (category >= 0 && juce::File::isAbsolutePath (path))
                entries.push_back ({ juce::File (path), category, parts[1] == "loop" });
        }
    }
}
