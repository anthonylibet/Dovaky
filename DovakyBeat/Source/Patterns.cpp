#include "Patterns.h"

namespace dovaky
{
    const std::vector<PatternPreset>& patternPresets()
    {
        static const std::vector<PatternPreset> presets = {
            { "Electro / House", "X...x...x...x...", "....X.......X...", "..x...x...x...x.", 0.0f },
            { "Techno",    "X...x...x...x...", "....x.......x...", "x.X.x.X.x.X.x.X.", 0.0f },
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
                steps[(size_t) i] = c == 'X' || c == 'x' ? stepOn : stepOff;   // X : ancien accent (127 aussi)
            }
        }
    }

    void applyPreset (Pattern& p, const PatternPreset& preset)
    {
        fillLane (p[0], preset.kick);
        fillLane (p[1], preset.clap);
        fillLane (p[2], preset.hat);
    }

    Pattern defaultPattern()
    {
        Pattern p {};
        applyPreset (p, patternPresets().front());
        return p;
    }

    std::array<uint8_t, numSteps> randomLane (int category, juce::Random& random)
    {
        auto chance = [&] (float probability) { return random.nextFloat() < probability; };
        std::array<uint8_t, stepsPerBar> bar {};

        switch (category)
        {
            case catKick:
                bar[0] = stepOn;
                if (chance (0.5f))
                {
                    for (int s = 4; s < stepsPerBar; s += 4) bar[(size_t) s] = stepOn;    // quatre temps
                }
                else
                {
                    for (int s = 1; s < stepsPerBar; ++s)
                        if (s != 4 && s != 12 && chance (s % 4 == 0 ? 0.45f : (s % 2 == 0 ? 0.3f : 0.12f)))
                            bar[(size_t) s] = stepOn;
                }
                break;

            case catClap: case catSnare:
                bar[4] = stepOn;
                bar[12] = stepOn;
                if (chance (0.25f)) bar[15] = stepOn;
                if (chance (0.15f)) bar[7] = stepOn;
                break;

            case catHat: case catHats:
            {
                const int grid = chance (0.5f) ? 2 : 1;
                const int offset = (grid == 2 && chance (0.5f)) ? 2 : 0;          // croches ou contretemps
                for (int s = offset; s < stepsPerBar; s += (offset == 2 ? 4 : grid))
                    if (chance (0.9f))
                        bar[(size_t) s] = (s % 4 == 0 || chance (0.15f)) ? stepOn : stepOn;
                break;
            }

            case catRide:                                             // a la noire ou a la croche
            {
                const int grid = chance (0.5f) ? 4 : 2;
                for (int s = 0; s < stepsPerBar; s += grid)
                    bar[(size_t) s] = stepOn;
                break;
            }

            case catOpenHat:
                for (int s = 2; s < stepsPerBar; s += 4)
                    if (chance (0.6f)) bar[(size_t) s] = stepOn;
                break;

            case catShaker:
                for (int s = 0; s < stepsPerBar; ++s)
                    if (chance (s % 2 == 0 ? 0.7f : 0.45f)) bar[(size_t) s] = s % 4 == 2 ? stepOn : stepOn;
                break;

            case catCymbal: case catCrash: case catFx:
                bar[0] = stepOn;
                break;

            case catBass:
                if (chance (0.5f))
                {
                    // basse a contretemps (electro / house) : entre les coups de kick
                    for (int s = 2; s < stepsPerBar; s += 4)
                        bar[(size_t) s] = s == 2 ? stepOn : stepOn;
                    if (chance (0.5f)) bar[3] = stepOn;
                    if (chance (0.4f)) bar[11] = stepOn;
                }
                else
                {
                    // basse syncopee : un coup fort sur le 1, puis des croches decalees
                    bar[0] = stepOn;
                    for (int s = 3; s < stepsPerBar; ++s)
                        if (chance (s % 4 == 3 ? 0.5f : (s % 2 == 0 ? 0.25f : 0.1f)))
                            bar[(size_t) s] = stepOn;
                }
                break;

            default: // rim, perc, tom, 808, voix : quelques coups bien places
                for (int s = 0; s < stepsPerBar; ++s)
                    if (chance (s % 2 == 1 ? 0.18f : 0.1f)) bar[(size_t) s] = stepOn;
                break;
        }

        std::array<uint8_t, numSteps> lane {};
        for (int b = 0; b < numBars; ++b)
            for (int s = 0; s < stepsPerBar; ++s)
                lane[(size_t) (b * stepsPerBar + s)] = bar[(size_t) s];

        // Variations : mesures 2 et 4 pour le kick, roulement de hat en fin de phrase
        if (category == catKick)
            for (int b = 1; b < numBars; b += 2)
            {
                const int s = 8 + random.nextInt (8);
                if (s != 12)
                {
                    auto& v = lane[(size_t) (b * stepsPerBar + s)];
                    v = v == stepOff ? stepOn : stepOff;
                }
            }
        if (category == catHat && chance (0.6f))
            for (int s = 12; s < stepsPerBar; ++s)
                lane[(size_t) ((numBars - 1) * stepsPerBar + s)] = s == 15 ? stepOn : stepOn;
        if (category == catCymbal || category == catCrash || category == catFx)
            for (int b = 1; b < numBars; ++b)
                lane[(size_t) (b * stepsPerBar)] = stepOff;      // une seule fois, au debut des 4 mesures

        return lane;
    }

    juce::String laneToString (const std::array<uint8_t, numSteps>& steps)
    {
        // "x" / "." tant que tout est a 127 (lisible par les versions precedentes), sinon "v:" + velocites en hexa
        bool plain = true;
        for (auto v : steps)
            plain = plain && (v == stepOff || v == stepOn);
        juce::String s;
        if (! plain)
            s << "v:";
        for (auto v : steps)
            s << (plain ? (v == stepOff ? "." : "x") : juce::String::toHexString ((int) v).paddedLeft ('0', 2));
        return s;
    }

    void laneFromString (const juce::String& text, std::array<uint8_t, numSteps>& steps)
    {
        if (text.startsWith ("v:"))
        {
            for (int i = 0; i < numSteps; ++i)
                steps[(size_t) i] = (uint8_t) juce::jlimit (0, 127, text.substring (2 + i * 2, 4 + i * 2).getHexValue32());
            return;
        }
        for (int i = 0; i < numSteps; ++i)
        {
            const auto c = i < text.length() ? text[i] : '.';
            steps[(size_t) i] = c == 'X' || c == 'x' ? stepOn : stepOff;   // X : ancien accent (127 aussi)
        }
    }
}
