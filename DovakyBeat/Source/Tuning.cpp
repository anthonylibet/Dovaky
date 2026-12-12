#include "Tuning.h"

namespace dovaky
{
    namespace
    {
        const char* const pitchNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };

        /** Ramene un intervalle dans [-6, +6[ (le plus petit deplacement). */
        float wrapShift (float semitones)
        {
            float s = std::fmod (semitones, 12.0f);
            if (s < -6.0f) s += 12.0f;
            if (s >= 6.0f) s -= 12.0f;
            return s;
        }

        int letterPitch (juce::juce_wchar c)
        {
            switch (juce::CharacterFunctions::toUpperCase (c))
            {
                case 'C': return 0;  case 'D': return 2;  case 'E': return 4;  case 'F': return 5;
                case 'G': return 7;  case 'A': return 9;  case 'B': return 11; default: return -1;
            }
        }

        /** Lit "note + alteration + mode" dans t. fromFileName : la lettre doit etre en majuscule. */
        MusicalKey parseKeyToken (const juce::String& t, bool fromFileName)
        {
            MusicalKey k;
            if (t.isEmpty())
                return k;
            const auto first = t[0];
            if (fromFileName && ! juce::CharacterFunctions::isUpperCase (first))
                return k;
            int pc = letterPitch (first);
            if (pc < 0)
                return k;

            auto rest = t.substring (1);
            bool accidental = false;
            if (rest.startsWith ("#") || rest.startsWithIgnoreCase ("sharp"))
            {
                pc += 1;
                accidental = true;
                rest = rest.startsWith ("#") ? rest.substring (1) : rest.substring (5);
            }
            else if (rest.startsWith ("b") || rest.startsWithIgnoreCase ("flat"))
            {
                pc -= 1;
                accidental = true;
                rest = rest.startsWithIgnoreCase ("flat") ? rest.substring (4) : rest.substring (1);
            }
            rest = rest.trimStart();

            if (rest == "M" || rest == "-")
                return k;   // "FM" (synthese FM), notation ambigue
            const auto mode = rest.toLowerCase();
            if (mode.isEmpty())
            {
                // Dans un nom de fichier, une lettre seule ("Kick_B_02") est trop souvent une variante.
                if (fromFileName && ! accidental)
                    return k;
            }
            else if (mode == "m" || mode == "min" || mode == "minor" || mode == "mineur")
            {
                k.minor = true;
                k.modeKnown = true;
            }
            else if (mode == "maj" || mode == "major" || mode == "majeur" || mode == "dur")
            {
                k.modeKnown = true;
            }
            else
            {
                return k;   // "Clap", "Bass", "Am7"... : pas une tonalite
            }

            k.pitchClass = (pc + 12) % 12;
            return k;
        }
    }

    juce::String MusicalKey::name() const
    {
        if (! valid())
            return fr ("inconnue");
        juce::String s (pitchClassName (pitchClass));
        if (modeKnown)
            s << (minor ? fr (" mineur") : fr (" majeur"));
        return s;
    }

    const char* pitchClassName (int pitchClass) { return pitchNames[((pitchClass % 12) + 12) % 12]; }

    juce::String midiNoteName (float midi)
    {
        if (midi < 0.0f)
            return "?";
        const int note = juce::roundToInt (midi);
        const int cents = juce::roundToInt ((midi - (float) note) * 100.0f);
        juce::String s = juce::String (pitchClassName (note)) + juce::String (note / 12 - 2);   // C3 = 60 comme dans Live
        if (cents != 0)
            s << " " << (cents > 0 ? "+" : "") << cents << " cents";
        return s;
    }

    juce::StringArray keyChoiceNames()
    {
        juce::StringArray names { fr ("Auto (Ableton)") };
        for (int pc = 0; pc < 12; ++pc)
        {
            names.add (juce::String (pitchNames[pc]) + fr (" majeur"));
            names.add (juce::String (pitchNames[pc]) + fr (" mineur"));
        }
        return names;
    }

    MusicalKey keyForChoice (int choice)
    {
        MusicalKey k;
        if (choice < 1 || choice >= numKeyChoices)
            return k;
        k.pitchClass = (choice - 1) / 2;
        k.minor = (choice - 1) % 2 == 1;
        k.modeKnown = true;
        return k;
    }

    MusicalKey parseKey (const juce::String& text)
    {
        return parseKeyToken (text.trim().removeCharacters (" "), false);
    }

    MusicalKey keyFromFileName (const juce::String& fileName)
    {
        const auto base = fileName.upToLastOccurrenceOf (".", false, false);
        juce::StringArray tokens;
        tokens.addTokens (base, " _-.()[]", {});
        tokens.removeEmptyStrings();

        // On lit de la fin vers le debut : la tonalite est en general apres le nom ("Vox_Hey_Am_120").
        for (int i = tokens.size(); --i >= 0;)
        {
            MusicalKey k;
            // "Bb" "min" en deux morceaux / "G" "minor"
            if (i + 1 < tokens.size())
            {
                const auto next = tokens[i + 1].toLowerCase();
                if (next == "min" || next == "minor" || next == "maj" || next == "major")
                    k = parseKeyToken (tokens[i] + next, true);
            }
            if (! k.valid())
                k = parseKeyToken (tokens[i], true);
            // "Key C" / "in C"
            if (! k.valid() && i > 0)
            {
                const auto previous = tokens[i - 1].toLowerCase();
                if ((previous == "key" || previous == "in") && tokens[i].length() <= 2)
                    k = parseKeyToken (tokens[i] + "maj", true), k.modeKnown = false;
            }
            if (k.valid())
                return k;
        }
        return {};
    }

    MusicalKey keyFromLive (int rootNote, const juce::String& scaleName)
    {
        MusicalKey k;
        if (rootNote < 0 || rootNote > 11)
            return k;
        k.pitchClass = rootNote;
        const auto s = scaleName.toLowerCase();
        k.minor = s.contains ("minor") || s.contains ("dorian") || s.contains ("phrygian") || s.contains ("locrian")
               || s.contains ("aeolian") || s.contains ("mineur");
        k.modeKnown = true;
        return k;
    }

    float detectPitch (const juce::AudioBuffer<float>& buffer, double sampleRate, bool bass)
    {
        const int length = buffer.getNumSamples();
        if (length < 64 || sampleRate <= 0.0)
            return -1.0f;

        // Mono, sous-echantillonne (moyenne glissante) pour aller vite.
        const int decimation = juce::jmax (1, (int) std::round (sampleRate / (bass ? 5512.5 : 11025.0)));
        const double rate = sampleRate / decimation;
        std::vector<float> mono;
        mono.reserve ((size_t) (length / decimation + 1));
        for (int i = 0; i + decimation <= length; i += decimation)
        {
            float sum = 0.0f;
            for (int j = 0; j < decimation; ++j)
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    sum += buffer.getSample (ch, i + j);
            mono.push_back (sum / (float) (decimation * buffer.getNumChannels()));
        }

        const double minHz = bass ? 28.0 : 70.0, maxHz = bass ? 300.0 : 1000.0;
        const int maxTau = (int) (rate / minHz), minTau = juce::jmax (2, (int) (rate / maxHz));
        const int window = juce::jmax (maxTau * 2, (int) (rate * (bass ? 0.09 : 0.04)));
        const int hop = juce::jmax (1, window / 4);

        // Zone analysee : pour un kick, on saute l'attaque (le "clic" et la descente de hauteur).
        int peak = 0;
        float peakValue = 0.0f;
        for (int i = 0; i < (int) mono.size(); ++i)
            if (std::abs (mono[(size_t) i]) > peakValue)
                peakValue = std::abs (mono[(size_t) i]), peak = i;
        if (peakValue < 1.0e-4f)
            return -1.0f;
        const int from = bass ? peak + (int) (rate * 0.03) : 0;
        const int to = juce::jmin ((int) mono.size(), from + (int) (rate * (bass ? 0.6 : 2.5)));

        std::vector<float> diff ((size_t) maxTau + 2);
        std::vector<std::pair<float, float>> estimates;   // (note MIDI, energie)
        for (int start = from; start + window + maxTau <= to; start += hop)
        {
            const float* x = mono.data() + start;
            float energy = 0.0f;
            for (int i = 0; i < window; ++i)
                energy += x[i] * x[i];
            const float rms = std::sqrt (energy / (float) window);
            if (rms < peakValue * (bass ? 0.03f : 0.05f))
                continue;   // trop faible : queue ou silence

            // YIN : difference cumulee normalisee
            diff[0] = 1.0f;
            double running = 0.0;
            for (int tau = 1; tau <= maxTau; ++tau)
            {
                double d = 0.0;
                for (int i = 0; i < window; ++i)
                {
                    const float delta = x[i] - x[i + tau];
                    d += delta * delta;
                }
                running += d;
                diff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
            }

            int best = -1;
            for (int tau = minTau; tau < maxTau; ++tau)
            {
                if (diff[(size_t) tau] < 0.2f)
                {
                    while (tau + 1 < maxTau && diff[(size_t) tau + 1] < diff[(size_t) tau])
                        ++tau;
                    best = tau;
                    break;
                }
            }
            if (best < 0)
                continue;   // pas de periode claire (bruit)

            // Interpolation parabolique autour du minimum
            const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
            const float denom = a - 2.0f * b + c;
            const float tau = (float) best + (std::abs (denom) > 1.0e-9f ? 0.5f * (a - c) / denom : 0.0f);
            const float hz = (float) rate / tau;
            estimates.push_back ({ 69.0f + 12.0f * std::log2 (hz / 440.0f), energy });
        }

        if (estimates.size() < 2)
            return -1.0f;

        // Mediane ponderee par l'energie : resiste aux trames ratees.
        std::sort (estimates.begin(), estimates.end());
        float total = 0.0f;
        for (auto& e : estimates)
            total += e.second;
        float acc = 0.0f;
        for (auto& e : estimates)
        {
            acc += e.second;
            if (acc >= total * 0.5f)
                return e.first;
        }
        return estimates.back().first;
    }

    float tuningShift (const SamplePitchInfo& info, int category, const MusicalKey& project, bool& ok, juce::String& reason)
    {
        ok = false;
        if (! isTunableCategory (category))
        {
            reason = fr ("seulement pour les kicks, 808, toms, basses et voix");
            return 0.0f;
        }
        if (! project.valid())
        {
            reason = fr ("tonalité du projet inconnue : choisis-la dans TONALITÉ");
            return 0.0f;
        }

        if (isBassTuningCategory (category))
        {
            // La note du kick va sur la tonique du projet.
            if (info.key.valid())
            {
                ok = true;
                reason = fr ("note du son : ") + juce::String (pitchClassName (info.key.pitchClass)) + fr (" (Splice / nom du fichier)");
                return wrapShift ((float) (project.pitchClass - info.key.pitchClass));
            }
            if (info.detectedMidi > 0.0f)
            {
                ok = true;
                reason = fr ("note détectée : ") + midiNoteName (info.detectedMidi);
                return wrapShift ((float) project.pitchClass - info.detectedMidi);
            }
            reason = fr ("pas de note claire dans ce son");
            return 0.0f;
        }

        // Voix : tonalite connue -> on transpose la tonalite (en passant par la relative majeure).
        if (info.key.valid())
        {
            const bool sourceMinor = info.key.modeKnown ? info.key.minor : project.minor;
            const int sourceMajor = (info.key.pitchClass + (sourceMinor ? 3 : 0)) % 12;
            const int targetMajor = (project.pitchClass + (project.minor ? 3 : 0)) % 12;
            ok = true;
            MusicalKey shown = info.key;
            shown.minor = sourceMinor;
            shown.modeKnown = true;
            reason = fr ("tonalité du son : ") + shown.name() + fr (" (Splice / nom du fichier)");
            return wrapShift ((float) (targetMajor - sourceMajor));
        }

        // Sinon : la note chantee va sur la note de la gamme la plus proche.
        if (info.detectedMidi > 0.0f)
        {
            static const int majorScale[7] = { 0, 2, 4, 5, 7, 9, 11 };
            static const int minorScale[7] = { 0, 2, 3, 5, 7, 8, 10 };
            const int* scale = project.minor ? minorScale : majorScale;
            float best = 12.0f;
            for (int i = 0; i < 7; ++i)
            {
                const float shift = wrapShift ((float) (project.pitchClass + scale[i]) - info.detectedMidi);
                if (std::abs (shift) < std::abs (best))
                    best = shift;
            }
            ok = true;
            reason = fr ("note détectée : ") + midiNoteName (info.detectedMidi);
            return best;
        }

        reason = fr ("pas de note claire dans ce son");
        return 0.0f;
    }
}
