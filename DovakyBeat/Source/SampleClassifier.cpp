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
            if (has (t, { "crash", "crashes" }))                                             return catCrash;
            if (has (t, { "ride", "rides" }))                                                return catRide;
            if (has (t, { "cymbal", "cymbals", "splash", "china", "cym" }))                  return catCymbal;
            if (has (t, { "perc", "percs", "percussion", "conga", "congas", "bongo", "bongos", "cowbell", "clave",
                          "claves", "woodblock", "block", "timbale", "timbales", "tabla", "guiro", "cabasa", "triangle",
                          "snap", "snaps", "fingersnap", "click", "tick", "knock", "zap" }))      return catPerc;
            if (has (t, { "808", "808s" }) && ! has (t, { "loop" }))                         return cat808;
            if (has (t, { "fx", "sfx", "riser", "risers", "impact", "impacts", "sweep", "sweeps", "uplifter", "uplifters",
                          "downlifter", "downlifters", "downer", "downers", "whoosh", "whooshes", "noise", "reverse", "rev",
                          "transition", "transitions", "rise", "boom", "booms", "subdrop", "subdrops", "swell", "swells",
                          "upsweep", "downsweep", "explosion", "effect", "effects", "swoosh", "swooshes", "swish", "laser",
                          "lasers", "siren", "sirens", "glitch", "glitches", "stutter" })
                || (has (t, { "sub" }) && has (t, { "drop", "drops" })))                   return catFx;
            if (has (t, { "vox", "vocal", "vocals", "chant", "chants", "shout", "shouts", "adlib", "adlibs", "voice" })) return catVocal;
            // Basse : pas quand "bass" fait partie d'un nom de style (Future Bass, Bass House, Drum & Bass...)
            if (hasBassWord (t))
                return catBass;
            if (has (t, { "sub", "subs" }) && ! has (t, { "loop" }))                         return cat808;
            return -1;
        }

        /** Familles et styles de Splice (splice.com/sounds/genres), dans leur ordre et avec leurs noms.
            Les styles hors Splice (Hardcore, Electro House) sont ranges dans la famille la plus proche.
            Le style canonique est le nom en minuscules ("tech house"). */
        const std::vector<std::pair<const char*, std::vector<const char*>>>& familyTable()
        {
            static const std::vector<std::pair<const char*, std::vector<const char*>>> table = {
                { "Hip Hop / R&B", { "Hip Hop", "Trap", "R&B", "Pluggnb", "Rage", "Drill", "UK Drill", "Lo-Fi Hip Hop",
                                     "Boom Bap", "Brazilian Funk", "Soul", "Neo Soul", "Future Soul", "Reggaeton",
                                     "Dancehall", "Jersey Club", "Moombahton", "Future Bass", "Glitch Hop" } },
                { "House / Techno", { "Techno", "House", "Tech House", "Deep House", "Nu Disco", "Afro House", "Amapiano",
                                      "Disco", "Electro", "Minimal Techno", "Dub Techno", "Hard Techno", "UK Garage",
                                      "Speed Garage", "Rave", "Melodic Techno", "French House", "Acid House", "Bass House",
                                      "Progressive House", "Melodic House", "Big Room House", "Hardstyle", "Hardcore" } },
                { "Pop / EDM", { "Pop", "EDM", "Indie Pop", "Afropop & Afrobeats", "Hyperpop", "Synth-Pop", "K-Pop",
                                 "Bedroom Pop", "Dream Pop", "Drift Phonk", "Trap EDM", "Trance", "Psytrance", "Eurodance",
                                 "Future House", "Fidget House", "Tropical House", "Electro House" } },
                { "Bass Music", { "Drum and Bass", "Jungle", "Jump Up DnB", "Drumstep", "Breakbeat", "Dubstep",
                                  "Tearout Dubstep", "Grime", "Leftfield Bass" } },
                { "Electronic", { "Downtempo", "Ambient", "Synthwave", "Chillout", "Indie Electronic", "Chillwave", "IDM",
                                  "Experimental", "Industrial", "Chiptune", "Trip Hop", "Footwork" } },
                { "Live Sounds", { "Rock", "Indie Rock", "Indie Dance", "Jazz", "Blues", "Gospel", "Heavy Metal", "Funk",
                                   "Dub", "Reggae", "Afrobeat", "Folk", "Country", "Classical", "Shoegaze", "Emo", "Punk",
                                   "Post-Punk", "Bossa Nova", "Cumbia", "Salsa", "Flamenco", "Samba" } },
                { "Global", { "African", "Asian", "Brazilian", "Caribbean", "Indian", "Latin American", "Middle Eastern",
                              "South Asian" } },
                { "Cinematic / FX", { "Cinematic", "Game Audio" } },
            };
            return table;
        }

        struct StyleAlias { juce::String match, canonical; };

        /** Alias et graphies courantes -> style canonique (chaque style se reconnait aussi a son propre nom).
            Tries du plus long au plus court : "tech house" est reconnu avant "house". */
        const std::vector<StyleAlias>& styleAliases()
        {
            static const std::vector<StyleAlias> aliases = []
            {
                std::vector<StyleAlias> list = {
                    // Hip Hop / R&B
                    { "hiphop", "hip hop" }, { "rap", "hip hop" }, { "rnb", "r&b" }, { "r n b", "r&b" }, { "r b", "r&b" },
                    { "plugg", "pluggnb" }, { "plug n b", "pluggnb" }, { "ny drill", "drill" }, { "lo fi", "lo-fi hip hop" },
                    { "lofi", "lo-fi hip hop" }, { "lo fi hip hop", "lo-fi hip hop" }, { "boombap", "boom bap" },
                    { "baile funk", "brazilian funk" }, { "funk carioca", "brazilian funk" }, { "funk brasileiro", "brazilian funk" },
                    { "neosoul", "neo soul" }, { "dembow", "reggaeton" }, { "moombah", "moombahton" },
                    // House / Techno
                    { "peak time", "techno" }, { "acid techno", "techno" }, { "industrial techno", "hard techno" },
                    { "minimal", "minimal techno" }, { "jackin", "house" }, { "garage house", "house" }, { "nudisco", "nu disco" },
                    { "ukg", "uk garage" }, { "2 step", "uk garage" }, { "2step", "uk garage" }, { "garage", "uk garage" },
                    { "big room", "big room house" }, { "melodic house & techno", "melodic techno" }, { "gabber", "hardcore" },
                    { "afro tech", "afro house" },
                    // Pop / EDM
                    { "afrobeats", "afropop & afrobeats" }, { "afropop", "afropop & afrobeats" }, { "afro pop", "afropop & afrobeats" },
                    { "afropop afrobeats", "afropop & afrobeats" }, { "afro", "afropop & afrobeats" },
                    { "synthpop", "synth-pop" }, { "kpop", "k-pop" }, { "phonk", "drift phonk" }, { "festival", "edm" },
                    { "psy trance", "psytrance" }, { "goa", "psytrance" },
                    // Bass Music
                    { "drum n bass", "drum and bass" }, { "drum & bass", "drum and bass" }, { "dnb", "drum and bass" },
                    { "d&b", "drum and bass" }, { "liquid", "drum and bass" }, { "neurofunk", "drum and bass" },
                    { "jump up", "jump up dnb" }, { "breaks", "breakbeat" }, { "riddim", "dubstep" }, { "brostep", "dubstep" },
                    { "tearout", "tearout dubstep" },
                    // Electronic
                    { "chill out", "chillout" }, { "chill", "chillout" }, { "glitch", "experimental" }, { "juke", "footwork" },
                    { "8 bit", "chiptune" }, { "8bit", "chiptune" }, { "retrowave", "synthwave" }, { "triphop", "trip hop" },
                    // Live Sounds
                    { "metal", "heavy metal" }, { "post punk", "post-punk" }, { "indie", "indie dance" }, { "orchestral", "classical" },
                    // Global
                    { "latin", "latin american" }, { "arabic", "middle eastern" }, { "bollywood", "indian" },
                    // Cinematic / FX
                    { "trailer", "cinematic" }, { "video game", "game audio" },
                };
                for (auto& [family, styles] : familyTable())
                    for (auto* style : styles)
                        list.push_back ({ juce::String (style).toLowerCase(), juce::String (style).toLowerCase() });
                std::stable_sort (list.begin(), list.end(), [] (const StyleAlias& x, const StyleAlias& y)
                                  { return x.match.length() > y.match.length(); });
                return list;
            }();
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

        /** Type de FX d'apres des mots ; -1 si aucun. */
        int fxTypeFromTokens (const juce::StringArray& t)
        {
            const bool up = has (t, { "up" }), down = has (t, { "down" });
            const bool lifter = has (t, { "lifter", "lifters", "lift", "sweep", "sweeps", "filter", "noise" });
            if (has (t, { "downlifter", "downlifters", "downer", "downers", "downsweep", "fall", "falls", "falling", "downfilter" })
                || (down && lifter))
                return fxDownlifter;
            if (has (t, { "riser", "risers", "uplifter", "uplifters", "rise", "rising", "upsweep", "buildup", "swell", "swells",
                          "upfilter" })
                || (up && lifter) || (has (t, { "build" }) && up))
                return fxRiser;
            if (has (t, { "impact", "impacts", "boom", "booms", "slam", "slams", "subdrop", "subdrops", "thud", "explosion",
                          "explosions", "hit", "hits" })
                || (has (t, { "sub" }) && has (t, { "drop", "drops" })))
                return fxImpact;
            return -1;
        }

        bool hasFxWord (const juce::StringArray& t) { return has (t, { "fx", "sfx", "effect", "effects" }); }

        /** Tous les types de FX que disent des mots (masque). */
        int fxTypesFromTokens (const juce::StringArray& t)
        {
            int mask = fxTypeBit (fxTypeFromTokens (t));
            if (has (t, { "impact", "impacts", "boom", "booms", "slam", "slams", "subdrop", "subdrops" }))
                mask |= fxTypeBit (fxImpact);      // "Downlifter_Impact" : les deux
            if (has (t, { "riser", "risers", "uplifter", "uplifters" }))
                mask |= fxTypeBit (fxRiser);
            if (has (t, { "sub", "subs", "subby", "subdrop", "subdrops", "subboom" }))
                mask |= fxTypeBit (fxSub);
            if (has (t, { "transition", "transitions", "whoosh", "whooshes", "swoosh", "swooshes", "swish", "sweep", "sweeps",
                          "upsweep", "downsweep", "reverse", "reversed", "rev" }))
                mask |= fxTypeBit (fxTransition);
            if (has (t, { "synth", "synths", "laser", "lasers", "zap", "zaps", "siren", "sirens", "arp", "arps", "glitch",
                          "glitches", "robot", "scifi" })
                || (has (t, { "sci" }) && has (t, { "fi" })))
                mask |= fxTypeBit (fxSynth);
            if (has (t, { "vox", "vocal", "vocals", "voice", "voices", "chant", "chants", "shout", "shouts", "adlib", "adlibs",
                          "scream", "screams", "whisper", "whispers", "breath", "breaths", "choir", "speech" }))
                mask |= fxTypeBit (fxVoice);
            if (has (t, { "noise", "noises", "whitenoise", "static", "hiss", "crackle", "crackles" }))
                mask |= fxTypeBit (fxNoise);
            return mask;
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

    int fxTypesFor (const juce::String& path, const juce::StringArray& tags)
    {
        constexpr int shapes = (1 << fxRiser) | (1 << fxDownlifter) | (1 << fxImpact);
        const auto parts = pathParts (path);
        const int fromName = parts.isEmpty() ? 0 : fxTypesFromTokens (tokens (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false)));
        juce::StringArray t;
        for (auto& tag : tags)
            t.addArray (tokens (tag));
        const int fromTags = fxTypesFromTokens (t);

        // Riser / downlifter / impact : le nom d'abord (plus sur que les tags) ; le reste s'ajoute
        int mask = (fromName | fromTags) & ~shapes;
        mask |= (fromName & shapes) != 0 ? fromName & shapes : fromTags & shapes;
        if (parts.size() >= 2)   // dossier "Vocal FX", "Synth FX" : le type s'ajoute
            if (const auto folder = tokens (parts[parts.size() - 2]); hasFxWord (folder))
                mask |= fxTypesFromTokens (folder) & (fxTypeBit (fxSynth) | fxTypeBit (fxVoice) | fxTypeBit (fxSub) | fxTypeBit (fxNoise));
        for (int i = parts.size() - 2; mask == 0 && i >= juce::jmax (0, parts.size() - 4); --i)
            mask = fxTypesFromTokens (tokens (parts[i]));
        return mask;
    }

    bool isFxInContext (int category, const juce::String& path, const juce::StringArray& tags)
    {
        if (category != catVocal && category != cat808 && category != catBass)
            return false;
        const auto parts = pathParts (path);
        for (int i = parts.size() - 1; i >= juce::jmax (0, parts.size() - 2); --i)
            if (hasFxWord (tokens (parts[i])))
                return true;
        for (auto& tag : tags)
            if (hasFxWord (tokens (tag)))
                return true;
        return false;
    }

    int classifyLoopPath (const juce::String& path)
    {
        const auto parts = pathParts (path);
        if (parts.isEmpty())
            return -1;
        const auto nameTokens = tokens (parts[parts.size() - 1].upToLastOccurrenceOf (".", false, false));
        if (fxTypeFromTokens (nameTokens) >= 0)
            return catFx;   // "Synth Riser 128 BPM" : un FX, pas une boucle melodique
        if (isMelodic (nameTokens))
            return hasFxWord (nameTokens) ? catFx : -1;   // "Synth_FX_Loop"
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
        if (fxTypeFromTokens (nameTokens) >= 0 || (isMelodic (nameTokens) && hasFxWord (nameTokens)))
            return catFx;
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

    int refineCymbal (int category, const juce::String& path, const juce::StringArray& tags)
    {
        if (category != catCymbal)
            return category;
        // Le nom d'abord, puis les tags
        for (const int c : { classifySamplePath (path), categoryFromTags (tags) })
            if (c == catCrash || c == catRide)
                return c;
        return category;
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
            for (auto& [family, styles] : familyTable())
                for (auto* style : styles)
                    s.add (juce::String (style).toLowerCase());
            return s;
        }();
        return styles;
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
                if (style.equalsIgnoreCase (s))
                    return family;
        return "Other";
    }

    juce::String styleDisplayName (const juce::String& style)
    {
        for (auto& [family, styles] : familyTable())
            for (auto* s : styles)
                if (style.equalsIgnoreCase (s))
                    return s;
        return style;
    }

    juce::StringArray styleFilterParts (const juce::String& filter)
    {
        juce::StringArray parts;
        parts.addTokens (filter, "|", "");
        parts.trim();
        parts.removeEmptyStrings();
        parts.removeDuplicates (false);
        return parts;
    }

    juce::String joinStyleFilter (const juce::StringArray& parts)
    {
        auto p = parts;
        p.removeEmptyStrings();
        p.removeDuplicates (false);
        return p.joinIntoString ("|");
    }

    juce::String toggleStyleFilter (const juce::String& filter, const juce::String& part)
    {
        auto parts = styleFilterParts (filter);
        if (parts.contains (part))
            parts.removeString (part);
        else
            parts.add (part);
        return joinStyleFilter (parts);
    }

    juce::String migrateStyleFilter (const juce::String& filter)
    {
        if (filter.contains ("|"))
        {
            juce::StringArray parts;
            for (auto& p : styleFilterParts (filter))
                parts.add (migrateStyleFilter (p));
            return joinStyleFilter (parts);
        }
        if (filter.isEmpty())
            return {};
        if (filter.startsWith ("family:"))
        {
            const auto family = filter.fromFirstOccurrenceOf ("family:", false, false);
            if (styleFamilies().contains (family))
                return filter;
            // Familles des versions precedentes -> familles de Splice
            static const std::pair<const char*, const char*> renamed[] = {
                { "House", "House / Techno" }, { "Techno", "House / Techno" }, { "Hip-Hop", "Hip Hop / R&B" },
                { "Afro & Latin", "Global" }, { "Pop, R&B & Soul", "Pop / EDM" }, { "EDM & Trance", "Pop / EDM" },
                { "Chill & Experimental", "Electronic" },
            };
            for (auto& [from, to] : renamed)
                if (family == from)
                    return familyFilter (to);
            return {};
        }
        const auto canonical = canonicalStyle (filter);
        return canonical.isNotEmpty() ? canonical : filter;
    }

    bool styleFilterMatches (const juce::String& filter, const juce::StringArray& styles)
    {
        if (filter.isEmpty())
            return true;
        if (filter.contains ("|"))   // plusieurs styles / familles : l'un OU l'autre
        {
            for (auto& p : styleFilterParts (filter))
                if (styleFilterMatches (p, styles))
                    return true;
            return false;
        }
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
        const auto parts = styleFilterParts (filter);
        if (parts.isEmpty())
            return "All styles";
        juce::StringArray names;
        for (auto& p : parts)
            names.add (p.startsWith ("family:") ? p.fromFirstOccurrenceOf ("family:", false, false) : styleDisplayName (p));
        return names.size() <= 2 ? names.joinIntoString (", ") : names[0] + ", " + names[1] + " +" + juce::String (names.size() - 2);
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
