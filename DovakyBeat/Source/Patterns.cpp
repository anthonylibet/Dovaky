#include "Patterns.h"

namespace dovaky
{
    const std::vector<PatternPreset>& patternPresets()
    {
        static const std::vector<PatternPreset> presets = {
            { "House",     "X...x...x...x...", "....X.......X...", "..x...x...x...x.", 0.0f },
            { "Trap",      "X.........x..x..", "........X.......", "x.x.x.x.xxx.x.xX", 0.0f },
            { "Boom bap",  "X......x..x.....", "....X.......X...", "x.x.x.x.x.x.x.x.", 0.55f },
            { "Afro",      "X..x..x...x..x..", "....X.......X...", "x.xxx.xxx.xxx.xx", 0.25f },
            { "Drill",     "X.....x...x.....", "......X.......X.", "x..x..x.x..x..x.", 0.0f },
            { "Reggaeton", "X...x...x...x...", "...x..x....x..x.", "x.x.x.x.x.x.x.x.", 0.0f },
            { "Vide",      "................", "................", "................", 0.0f },
        };
        return presets;
    }

    namespace
    {
        void fillLane (std::array<uint8_t, numSteps>& steps, const char* bar)
        {
            for (int i = 0; i < numSteps; ++i)
            {
                const char c = bar[i % stepsPerBar];
                steps[(size_t) i] = c == 'X' ? stepAccent : (c == 'x' ? stepOn : stepOff);
            }
        }
    }

    Pattern patternFromPreset (const PatternPreset& preset)
    {
        Pattern p {};
        fillLane (p[0], preset.kick);
        fillLane (p[1], preset.clap);
        fillLane (p[2], preset.hat);
        return p;
    }

    Pattern randomPattern (juce::Random& random)
    {
        Pattern p {};
        auto chance = [&] (float probability) { return random.nextFloat() < probability; };

        // Une mesure de base, recopiee, puis petites variations sur les mesures 2 et 4.
        std::array<uint8_t, stepsPerBar> kick {}, clap {}, hat {};

        kick[0] = stepAccent;
        for (int s = 1; s < stepsPerBar; ++s)
        {
            const bool onBeat = s % 4 == 0;
            const bool eighth = s % 2 == 0;
            const float pr = onBeat ? 0.45f : (eighth ? 0.3f : 0.12f);
            if (s != 4 && s != 12 && chance (pr))
                kick[(size_t) s] = stepOn;
        }

        clap[4] = stepAccent;
        clap[12] = stepAccent;
        if (chance (0.25f)) clap[15] = stepOn;
        if (chance (0.15f)) clap[7]  = stepOn;

        const int hatGrid = chance (0.5f) ? 2 : 1; // croches ou double-croches
        for (int s = 0; s < stepsPerBar; s += hatGrid)
            if (chance (hatGrid == 1 ? 0.85f : 0.95f))
                hat[(size_t) s] = (s % 4 == 0 || chance (0.15f)) ? stepAccent : stepOn;

        for (int bar = 0; bar < numBars; ++bar)
        {
            for (int s = 0; s < stepsPerBar; ++s)
            {
                const auto i = (size_t) (bar * stepsPerBar + s);
                p[0][i] = kick[(size_t) s];
                p[1][i] = clap[(size_t) s];
                p[2][i] = hat[(size_t) s];
            }

            if (bar % 2 == 1)
            {
                // variation : un kick en plus ou en moins dans la deuxieme moitie
                const int s = 8 + random.nextInt (8);
                const auto i = (size_t) (bar * stepsPerBar + s);
                if (s != 12)
                    p[0][i] = p[0][i] == stepOff ? stepOn : stepOff;
            }

            if (bar == numBars - 1 && chance (0.6f))
            {
                // roulement de hats sur la fin
                for (int s = 12; s < stepsPerBar; ++s)
                    p[2][(size_t) (bar * stepsPerBar + s)] = s == 15 ? stepAccent : stepOn;
            }
        }

        return p;
    }

    juce::String laneToString (const std::array<uint8_t, numSteps>& steps)
    {
        juce::String s;
        for (auto v : steps)
            s << (v == stepAccent ? "X" : (v == stepOn ? "x" : "."));
        return s;
    }

    void laneFromString (const juce::String& text, std::array<uint8_t, numSteps>& steps)
    {
        for (int i = 0; i < numSteps; ++i)
        {
            const auto c = i < text.length() ? text[i] : '.';
            steps[(size_t) i] = c == 'X' ? stepAccent : (c == 'x' ? stepOn : stepOff);
        }
    }
}
