#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        /** Decoupe en mots faits uniquement de lettres ("Kick_808-Hard01" -> kick, hard). */
        juce::StringArray lettersTokens (const juce::String& text)
        {
            juce::StringArray tokens;
            juce::String current;

            auto flush = [&]
            {
                if (current.isNotEmpty())
                    tokens.add (current.toLowerCase());
                current.clear();
            };

            for (auto c : text)
            {
                if (juce::CharacterFunctions::isLetter (c))
                {
                    // Separe aussi le camelCase : "ClosedHat" -> closed, hat
                    if (juce::CharacterFunctions::isUpperCase (c) && current.isNotEmpty()
                        && juce::CharacterFunctions::isLowerCase (current.getLastCharacter()))
                        flush();
                    current += c;
                }
                else
                {
                    flush();
                }
            }
            flush();
            return tokens;
        }

        bool anyToken (const juce::StringArray& tokens, std::initializer_list<const char*> words)
        {
            for (auto& t : tokens)
                for (auto* w : words)
                    if (t == w)
                        return true;
            return false;
        }

        /** Mots qui signalent une boucle ou un motif plutot qu'un one-shot (dans le nom du fichier). */
        bool nameIsLoopish (const juce::StringArray& tokens)
        {
            for (auto& t : tokens)
                if (t.startsWith ("loop") || t == "bpm" || t == "groove" || t == "fill" || t == "fills")
                    return true;
            return false;
        }

        /** Dans les dossiers on reste prudent : seul "loop(s)" exclut (un pack peut s'appeler "Beats Vol. 2"). */
        bool folderIsLoopish (const juce::StringArray& tokens)
        {
            for (auto& t : tokens)
                if (t.startsWith ("loop"))
                    return true;
            return false;
        }

        int classifyTokens (const juce::StringArray& t)
        {
            const bool kick = anyToken (t, { "kick", "kicks", "kck", "kik", "bd", "bassdrum", "kickdrum" });
            const bool clap = anyToken (t, { "clap", "claps", "clp", "handclap", "handclaps" });
            const bool hat  = anyToken (t, { "hat", "hats", "hihat", "hihats", "hh", "chh", "ohh", "hhat",
                                             "openhat", "closedhat" });

            // En cas de conflit ("Kick & Hat") on privilegie kick > clap > hat.
            if (kick) return 0;
            if (clap) return 1;
            if (hat)  return 2;
            return -1;
        }
    }

    const char* audioFileWildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"; }

    bool isAudioFile (const juce::File& file)
    {
        return file.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg");
    }

    int classifySamplePath (const juce::String& path)
    {
        const auto normalised = path.replaceCharacter ('\\', '/');
        juce::StringArray parts;
        parts.addTokens (normalised, "/", "");
        parts.removeEmptyStrings();
        if (parts.isEmpty())
            return -1;

        auto name = parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false);
        const auto nameTokens = lettersTokens (name);

        if (nameIsLoopish (nameTokens))
            return -1;

        // Dossiers parents (les 3 plus proches) : "Drum Loops" exclut, "Kicks" classe.
        juce::StringArray folderTokens;
        for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 4); --i)
            folderTokens.addArray (lettersTokens (parts[i]));

        if (folderIsLoopish (folderTokens))
            return -1;

        if (const auto fromName = classifyTokens (nameTokens); fromName >= 0)
            return fromName;

        // Les dossiers ne servent qu'en dernier recours, du plus proche au plus lointain.
        for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 4); --i)
            if (const auto fromFolder = classifyTokens (lettersTokens (parts[i])); fromFolder >= 0)
                return fromFolder;

        return -1;
    }

    int classifySample (const juce::File& file)
    {
        if (! isAudioFile (file))
            return -1;
        return classifySamplePath (file.getFullPathName());
    }
}
