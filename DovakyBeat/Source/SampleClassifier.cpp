#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        /** Mots faits de lettres et chiffres ("Kick_808-HardHit01" -> kick, 808, hard, hit, 01). */
        juce::StringArray tokens (const juce::String& text)
        {
            juce::StringArray result;
            juce::String current;
            auto flush = [&]
            {
                if (current.isNotEmpty())
                    result.add (current.toLowerCase());
                current.clear();
            };

            juce::juce_wchar previous = 0;
            for (auto c : text)
            {
                const bool letter = juce::CharacterFunctions::isLetter (c);
                const bool digit = juce::CharacterFunctions::isDigit (c);
                if (! letter && ! digit)
                {
                    flush();
                }
                else
                {
                    const bool camel = letter && juce::CharacterFunctions::isUpperCase (c) && juce::CharacterFunctions::isLowerCase (previous);
                    const bool kindChange = current.isNotEmpty() && (digit != juce::CharacterFunctions::isDigit (previous)) && ! (digit && previous == 0);
                    // "808" reste un mot, "Kick01" -> kick + 01, mais "tr909" -> tr + 909
                    if (camel || kindChange)
                        flush();
                    current += c;
                }
                previous = (letter || digit) ? c : 0;
            }
            flush();
            return result;
        }

        bool has (const juce::StringArray& t, std::initializer_list<const char*> words)
        {
            for (auto* w : words)
                if (t.contains (w))
                    return true;
            return false;
        }

        bool loopish (const juce::StringArray& t, bool strict)
        {
            for (auto& w : t)
                if (w.startsWith ("loop") || (strict && (w == "bpm" || w == "groove" || w == "grooves" || w == "fill" || w == "fills")))
                    return true;
            return false;
        }

        /** Un mot "basse" qui n'est pas un morceau de nom de style ("future bass", "bass house", "drum and bass"). */
        bool hasBassWord (const juce::StringArray& t)
        {
            if (has (t, { "loop", "loops", "bassline", "basslines", "bassdrum" }))
                return false;
            if (has (t, { "synthbass", "subbass", "reese", "bassshot", "basse" }))
                return true;
            for (int i = 0; i < t.size(); ++i)
            {
                if (t[i] != "bass" && t[i] != "basses")
                    continue;
                const auto previous = i > 0 ? t[i - 1] : juce::String();
                const auto beforePrevious = i > 1 ? t[i - 2] : juce::String();
                const auto next = i + 1 < t.size() ? t[i + 1] : juce::String();
                const bool genre = previous == "future" || previous == "uk" || previous == "ghetto" || previous == "drum"
                                || previous == "drums" || previous == "jungle"
                                || ((previous == "and" || previous == "n") && (beforePrevious == "drum" || beforePrevious == "drums"))
                                || next == "house" || next == "music" || next == "drum";
                if (! genre)
                    return true;
            }
            return false;
        }

        int classifyTokens (const juce::StringArray& t)
        {
            const bool open = has (t, { "open", "opened", "oh", "ohh", "ohat", "openhat", "openhh", "openhihat" });
            const bool hat = has (t, { "hat", "hats", "hihat", "hihats", "hh", "chh", "ohh", "hhat", "openhat", "closedhat",
                                       "ohat", "chat", "openhh", "closedhh", "openhihat", "closedhihat" })
                             || (has (t, { "hi" }) && has (t, { "hat", "hats" }));

            if (has (t, { "kick", "kicks", "kck", "kik", "bd", "bassdrum", "kickdrum" }))   return catKick;
            if (has (t, { "clap", "claps", "clp", "handclap", "handclaps" }))               return catClap;
            if (has (t, { "rim", "rims", "rimshot", "rimshots", "sidestick", "stick" }))     return catRim;
            if (has (t, { "snare", "snares", "snr", "sd", "sn" }))                          return catSnare;
            if (hat)                                                                        return open ? catOpenHat : catHat;
            if (has (t, { "shaker", "shakers", "shake", "tamb", "tambourine", "tambo" }))     return catShaker;
            if (has (t, { "tom", "toms", "floortom" }))                                      return catTom;
            if (has (t, { "crash", "ride", "rides", "cymbal", "cymbals", "splash", "china", "cym" })) return catCymbal;
            if (has (t, { "perc", "percs", "percussion", "conga", "congas", "bongo", "bongos", "cowbell", "clave",
                          "claves", "woodblock", "block", "timbale", "timbales", "tabla", "guiro", "cabasa", "triangle",
                          "snap", "snaps", "fingersnap", "click", "tick", "knock", "zap" }))      return catPerc;
            if (has (t, { "808", "808s" }) && ! has (t, { "loop" }))                         return cat808;
            if (has (t, { "fx", "sfx", "riser", "risers", "impact", "impacts", "sweep", "sweeps", "uplifter",
                          "downlifter", "whoosh", "noise", "reverse", "rev", "transition" }))  return catFx;
            if (has (t, { "vox", "vocal", "vocals", "chant", "chants", "shout", "shouts", "adlib", "adlibs", "voice" })) return catVocal;
            // Basse : pas quand "bass" fait partie d'un nom de style (Future Bass, Bass House, Drum & Bass...)
            if (hasBassWord (t))
                return catBass;
            if (has (t, { "sub", "subs" }) && ! has (t, { "loop" }))                         return cat808;
            return -1;
        }

        struct StyleAlias { const char* match; const char* canonical; };

        /** Alias et graphies courantes -> style canonique. Les plus longs d'abord. */
        const std::vector<StyleAlias>& styleAliases()
        {
            static const std::vector<StyleAlias> aliases = {
                { "melodic techno", "melodic techno" }, { "hard techno", "hard techno" }, { "minimal techno", "minimal techno" },
                { "industrial techno", "hard techno" }, { "peak time", "techno" }, { "acid techno", "techno" },
                { "tech house", "tech house" }, { "deep house", "deep house" }, { "afro house", "afro house" },
                { "progressive house", "progressive house" }, { "electro house", "electro house" }, { "future house", "future house" },
                { "bass house", "bass house" }, { "big room", "big room house" }, { "tropical house", "tropical house" },
                { "acid house", "acid house" }, { "jackin", "house" }, { "garage house", "house" },
                { "drum and bass", "drum and bass" }, { "drum n bass", "drum and bass" }, { "drum & bass", "drum and bass" },
                { "dnb", "drum and bass" }, { "d&b", "drum and bass" }, { "liquid", "drum and bass" }, { "neurofunk", "drum and bass" },
                { "uk garage", "uk garage" }, { "ukg", "uk garage" }, { "2 step", "uk garage" }, { "2step", "uk garage" },
                { "uk drill", "drill" }, { "ny drill", "drill" }, { "drill", "drill" },
                { "lo fi", "lo-fi hip hop" }, { "lofi", "lo-fi hip hop" }, { "lo-fi", "lo-fi hip hop" },
                { "boom bap", "boom bap" }, { "boombap", "boom bap" }, { "hip hop", "hip hop" }, { "hiphop", "hip hop" },
                { "hip-hop", "hip hop" }, { "rap", "hip hop" }, { "trap", "trap" }, { "phonk", "phonk" }, { "rage", "trap" },
                { "r&b", "r&b" }, { "rnb", "r&b" }, { "r n b", "r&b" },
                { "afrobeats", "afrobeats" }, { "afrobeat", "afrobeats" }, { "afro", "afrobeats" }, { "amapiano", "amapiano" },
                { "reggaeton", "reggaeton" }, { "dembow", "reggaeton" }, { "dancehall", "dancehall" }, { "baile funk", "baile funk" },
                { "funk carioca", "baile funk" }, { "jersey club", "jersey club" }, { "footwork", "footwork" }, { "juke", "footwork" },
                { "future bass", "future bass" }, { "dubstep", "dubstep" }, { "riddim", "dubstep" }, { "brostep", "dubstep" },
                { "trance", "trance" }, { "psytrance", "psytrance" }, { "psy trance", "psytrance" }, { "hardstyle", "hardstyle" },
                { "hardcore", "hardcore" }, { "gabber", "hardcore" }, { "breakbeat", "breakbeat" }, { "breaks", "breakbeat" },
                { "jungle", "jungle" }, { "electro", "electro" }, { "edm", "edm" }, { "festival", "edm" },
                { "nu disco", "nu-disco" }, { "nu-disco", "nu-disco" }, { "disco", "disco" }, { "funk", "funk" }, { "soul", "soul" },
                { "synthwave", "synthwave" }, { "retrowave", "synthwave" }, { "pop", "pop" }, { "k-pop", "pop" }, { "kpop", "pop" },
                { "ambient", "ambient" }, { "cinematic", "cinematic" }, { "trip hop", "trip hop" }, { "downtempo", "downtempo" },
                { "garage", "uk garage" }, { "grime", "grime" }, { "house", "house" }, { "techno", "techno" }, { "minimal", "minimal techno" },
                { "latin", "latin" }, { "jazz", "jazz" }, { "rock", "rock" }, { "indie", "indie dance" }, { "idm", "idm" },
                { "experimental", "experimental" }, { "glitch", "experimental" }, { "industrial", "industrial" },
            };
            return aliases;
        }

        /** Texte normalise pour la recherche de styles : minuscules, separateurs -> espace, espaces encadrants. */
        juce::String normaliseForStyles (const juce::String& text)
        {
            juce::String out = " ";
            for (auto c : text.toLowerCase())
                out += (juce::CharacterFunctions::isLetterOrDigit (c) || c == '&') ? c : (juce::juce_wchar) ' ';
            while (out.contains ("  "))
                out = out.replace ("  ", " ");
            return out + " ";
        }

        const juce::StringArray& descriptorWords()
        {
            static const juce::StringArray words {
                "punchy", "hard", "soft", "dry", "wet", "short", "long", "tight", "deep", "heavy", "fat", "thin", "big",
                "dirty", "clean", "distorted", "dist", "saturated", "crunchy", "gritty", "lofi", "vinyl", "dusty", "analog",
                "acoustic", "live", "electronic", "layered", "processed", "reverb", "verb", "room", "roomy", "boomy",
                "subby", "sub", "click", "clicky", "snappy", "crisp", "bright", "dark", "warm", "metallic", "noisy",
                "organic", "vintage", "modern", "tuned", "pitched", "reversed", "rimshot", "ghost", "rolling", "rumble",
                "909", "808", "707", "606", "727", "linn", "sp1200", "mpc", "tr",
            };
            return words;
        }
    }

    const char* audioFileWildcard() { return "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg"; }

    bool isAudioFile (const juce::File& file) { return file.hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"); }

    namespace
    {
        juce::StringArray pathParts (const juce::String& path)
        {
            juce::StringArray parts;
            parts.addTokens (path.replaceCharacter ('\\', '/'), "/", "");
            parts.removeEmptyStrings();
            return parts;
        }
    }

    bool looksLikeLoop (const juce::String& path)
    {
        const auto parts = pathParts (path);
        if (parts.isEmpty())
            return false;
        if (loopish (tokens (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false)), true))
            return true;
        for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 4); --i)
            if (loopish (tokens (parts[i]), false))
                return true;
        return false;
    }

    int classifySamplePath (const juce::String& path)
    {
        const auto parts = pathParts (path);
        if (parts.isEmpty() || looksLikeLoop (path))
            return -1;

        const auto name = parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false);
        if (const auto fromName = classifyTokens (tokens (name)); fromName >= 0)
            return fromName;

        // Les dossiers ne servent qu'en dernier recours, du plus proche au plus lointain.
        for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 4); --i)
            if (const auto fromFolder = classifyTokens (tokens (parts[i])); fromFolder >= 0)
                return fromFolder;

        return -1;
    }

    namespace
    {
        bool hasDrumLoopWord (const juce::StringArray& t)
        {
            return has (t, { "drum", "drums", "beat", "beats", "break", "breaks", "breakbeat", "breakbeats", "groove", "grooves",
                             "top", "tops", "toploop", "drumloop", "full", "kit", "fill", "fills" });
        }

        bool isMelodic (const juce::StringArray& t)
        {
            return has (t, { "synth", "synths", "melody", "melodic", "chord", "chords", "piano", "keys", "guitar", "pad",
                             "pads", "lead", "leads", "arp", "arps", "pluck", "plucks", "strings", "brass", "organ", "music",
                             "musical", "rhodes", "bell", "bells" });
        }

        int classifyLoopTokens (juce::StringArray t)
        {
            for (auto* w : { "loop", "loops", "bpm" })
                t.removeString (w);
            if (has (t, { "bassline", "basslines", "bassloop" }))
                return catBass;
            if (has (t, { "top", "tops", "toploop", "toploops" }))
                return catTops;    // top loop : la batterie sans kick, a poser sur son propre kick
            const int c = classifyTokens (t);
            if (c == catKick && hasDrumLoopWord (t) && ! has (t, { "kick", "kicks" }))
                return catDrums;   // "bd" isole dans un nom de boucle complete
            if (c >= 0)
                return c;
            if (hasDrumLoopWord (t))
                return catDrums;
            return -1;
        }
    }

    int classifyLoopPath (const juce::String& path)
    {
        const auto parts = pathParts (path);
        if (parts.isEmpty())
            return -1;
        const auto nameTokens = tokens (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false));
        if (isMelodic (nameTokens))
            return -1;
        const auto fromName = classifyLoopTokens (nameTokens);
        for (int i = parts.size() - 2; i >= juce::jmax (0, parts.size() - 4); --i)
        {
            if (fromName >= 0 && fromName != catDrums)
                break;
            const auto folder = tokens (parts[i]);
            if (fromName < 0 && isMelodic (folder))
                return -1;
            if (const auto c = classifyLoopTokens (folder); c >= 0)
            {
                // "Groove_03" dans un dossier "Tops" : le dossier precise la boucle generique
                if (fromName < 0 || c == catTops)
                    return c;
            }
        }
        return fromName;
    }

    int classifyLoop (const juce::String& path, const juce::StringArray& spliceTags)
    {
        const auto parts = pathParts (path);
        const auto nameTokens = parts.isEmpty() ? juce::StringArray()
                                                : tokens (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false));
        if (const auto fromName = classifyLoopTokens (nameTokens); fromName >= 0 && ! isMelodic (nameTokens))
            return fromName;

        juce::StringArray t;
        for (auto& tag : spliceTags)
            if (canonicalStyle (tag).isEmpty())
                t.addArray (tokens (tag));
        if (isMelodic (t) && ! hasDrumLoopWord (t))
            return -1;
        // Une boucle "drums" avec kick, snare et hats dans ses tags reste une boucle complete.
        if (has (t, { "top", "tops", "toploop", "toploops" }))
            return catTops;
        if (has (t, { "drums", "drum", "beats", "breaks" }))
            return catDrums;
        if (const auto c = classifyLoopTokens (t); c >= 0)
            return c;
        return classifyLoopPath (path);
    }

    double tempoFromFileName (const juce::String& fileName)
    {
        const auto t = tokens (fileName.upToLastOccurrenceOf (".", false, false));
        for (int i = 0; i < t.size(); ++i)
        {
            if (t[i].endsWith ("bpm") && t[i].length() > 3 && t[i].dropLastCharacters (3).containsOnly ("0123456789."))
                return t[i].dropLastCharacters (3).getDoubleValue();
            if (t[i] == "bpm" && i > 0 && t[i - 1].containsOnly ("0123456789."))
                return t[i - 1].getDoubleValue();
        }
        for (auto& w : t)
            if (w.length() >= 2 && w.length() <= 3 && w.containsOnly ("0123456789"))
                if (const int v = w.getIntValue(); v >= 60 && v <= 200)
                    return v;
        return 0.0;
    }

    double estimateLoopBpm (double seconds, double hint)
    {
        if (seconds <= 0.0)
            return hint > 0.0 ? hint : 120.0;
        if (hint >= 40.0 && hint <= 250.0)
            return hint;
        double best = 0.0, bestScore = 1.0e9;
        for (int beats : { 2, 4, 8, 16, 32, 64 })
        {
            const double bpm = beats * 60.0 / seconds;
            if (bpm < 80.0 || bpm > 170.0)
                continue;
            const double score = std::abs (bpm - 125.0);
            if (score < bestScore)
            {
                bestScore = score;
                best = bpm;
            }
        }
        return best > 0.0 ? best : juce::jlimit (60.0, 200.0, 16.0 * 60.0 / seconds);
    }

    int loopBeatsFor (double seconds, double bpm)
    {
        return juce::jmax (1, (int) std::round (seconds * bpm / 60.0));
    }

    int classifySample (const juce::File& file)
    {
        return isAudioFile (file) ? classifySamplePath (file.getFullPathName()) : -1;
    }

    int categoryFromTags (const juce::StringArray& tags)
    {
        juce::StringArray t;
        for (auto& tag : tags)
            if (canonicalStyle (tag).isEmpty() || ! tag.containsIgnoreCase ("bass"))   // "future bass", "bass house" : un style, pas une basse
                t.addArray (tokens (tag));

        // "percussion" et "drums" sont generiques : on cherche d'abord un tag precis.
        auto precise = t;
        precise.removeString ("percussion");
        precise.removeString ("drums");
        precise.removeString ("drum");
        if (const auto c = classifyTokens (precise); c >= 0)
            return c;
        if (has (t, { "percussion" }))
            return catPerc;
        return -1;
    }

    const juce::StringArray& knownStyles()
    {
        static const juce::StringArray styles = []
        {
            juce::StringArray s;
            for (auto& a : styleAliases())
                s.addIfNotAlreadyThere (a.canonical);
            s.sort (true);
            return s;
        }();
        return styles;
    }

    namespace
    {
        const std::vector<std::pair<const char*, std::vector<const char*>>>& familyTable()
        {
            static const std::vector<std::pair<const char*, std::vector<const char*>>> table = {
                { "House", { "house", "deep house", "tech house", "afro house", "progressive house", "electro house",
                             "future house", "bass house", "big room house", "tropical house", "acid house" } },
                { "Techno", { "techno", "melodic techno", "hard techno", "minimal techno", "industrial" } },
                { "Hip-Hop", { "hip hop", "trap", "drill", "boom bap", "lo-fi hip hop", "phonk", "grime" } },
                { "Bass Music", { "dubstep", "drum and bass", "jungle", "uk garage", "breakbeat", "future bass",
                                  "footwork", "jersey club" } },
                { "Afro & Latin", { "afrobeats", "amapiano", "reggaeton", "dancehall", "baile funk", "latin" } },
                { "Pop, R&B & Soul", { "pop", "r&b", "soul", "funk", "disco", "nu-disco", "jazz", "rock" } },
                { "EDM & Trance", { "edm", "trance", "psytrance", "hardstyle", "hardcore", "electro", "synthwave",
                                    "indie dance" } },
                { "Chill & Experimental", { "ambient", "cinematic", "trip hop", "downtempo", "idm", "experimental" } },
            };
            return table;
        }
    }

    const juce::StringArray& styleFamilies()
    {
        static const juce::StringArray families = []
        {
            juce::StringArray f;
            for (auto& [family, styles] : familyTable())
                f.add (family);
            f.add ("Other");
            return f;
        }();
        return families;
    }

    juce::String styleFamily (const juce::String& style)
    {
        for (auto& [family, styles] : familyTable())
            for (auto* s : styles)
                if (style == s)
                    return family;
        return "Other";
    }

    bool styleFilterMatches (const juce::String& filter, const juce::StringArray& styles)
    {
        if (filter.isEmpty())
            return true;
        if (filter.startsWith ("family:"))
        {
            const auto family = filter.fromFirstOccurrenceOf ("family:", false, false);
            for (auto& s : styles)
                if (styleFamily (s) == family)
                    return true;
            return false;
        }
        return styles.contains (filter);
    }

    juce::String styleFilterLabel (const juce::String& filter)
    {
        return filter.startsWith ("family:") ? filter.fromFirstOccurrenceOf ("family:", false, false) : filter;
    }

    juce::String canonicalStyle (const juce::String& text)
    {
        const auto norm = normaliseForStyles (text);
        for (auto& a : styleAliases())
            if (norm == normaliseForStyles (a.match) || norm == normaliseForStyles (a.canonical))
                return a.canonical;
        return {};
    }

    juce::StringArray detectStyles (const juce::String& text)
    {
        juce::StringArray found;
        auto norm = normaliseForStyles (text);
        for (auto& a : styleAliases())
        {
            const auto needle = normaliseForStyles (a.match);
            if (norm.contains (needle))
            {
                found.addIfNotAlreadyThere (a.canonical);
                norm = norm.replace (needle, " | ");  // "tech house" ne compte pas aussi comme "house"
            }
        }
        return found;
    }

    juce::StringArray descriptorTags (const juce::String& fileName)
    {
        juce::StringArray result;
        const auto& words = descriptorWords();
        for (auto& t : tokens (fileName.upToLastOccurrenceOf (".", false, false)))
        {
            auto w = t == "dist" ? juce::String ("distorted") : (t == "verb" ? juce::String ("reverb") : t);
            if (words.contains (w))
                result.addIfNotAlreadyThere (w);
        }
        return result;
    }

    juce::String packNameForFile (const juce::File& file, const juce::File& scanRoot)
    {
        const auto relative = file.getRelativePathFrom (scanRoot).replaceCharacter ('\\', '/');
        auto parts = pathParts (relative);
        parts.removeString ("..");
        if (parts.size() < 2)
            return scanRoot.getFileName();

        for (int i = 0; i < parts.size() - 2; ++i)
            if (parts[i].equalsIgnoreCase ("packs"))
                return parts[i + 1];

        // Pas de structure Splice : premier dossier sous la racine, en sautant "sounds"
        int first = parts[0].equalsIgnoreCase ("sounds") && parts.size() > 2 ? 1 : 0;
        return parts[first];
    }
}
