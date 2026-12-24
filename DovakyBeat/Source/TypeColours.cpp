#include "TypeColours.h"

namespace dovaky
{
    namespace
    {
        std::array<std::atomic<juce::uint32>, numCategories>& custom()
        {
            static std::array<std::atomic<juce::uint32>, numCategories> colours {};   // 0 = couleur par defaut
            return colours;
        }

        void save (juce::PropertiesFile& settings)
        {
            juce::StringArray parts;
            for (int c = 0; c < numCategories; ++c)
                if (const auto argb = custom()[(size_t) c].load(); argb != 0)
                    parts.add (juce::String (categoryInfo (c).id) + "=" + juce::String::toHexString ((int) argb));
            settings.setValue ("typeColours", parts.joinIntoString (","));
            settings.saveIfNeeded();
        }
    }

    juce::Colour defaultCategoryColour (int category)
    {
        static const juce::uint32 colours[numCategories] = {
            0xffff5a36,   // kick
            0xffffc23d,   // clap
            0xffc77dff,   // snare
            0xffe0a2ff,   // rim
            0xff3dd6ff,   // closed hat
            0xff7be38a,   // open hat
            0xff4fd9e0,   // all hats
            0xff38e0b0,   // shaker
            0xffff7eb6,   // perc
            0xffff9a4d,   // tom
            0xffd8e86a,   // cymbal
            0xfff2e24d,   // crash
            0xffb4d455,   // ride
            0xffff3d6e,   // 808
            0xff9b87ff,   // fx
            0xfff59bff,   // vocal
            0xff5b8cff,   // bass
            0xffff7eb6,   // drums (loops)
            0xff59e3cf,   // tops (loops)
        };
        return juce::Colour (colours[juce::jlimit (0, numCategories - 1, category)]);
    }

    juce::Colour categoryColour (int category)
    {
        category = juce::jlimit (0, numCategories - 1, category);
        const auto argb = custom()[(size_t) category].load();
        return argb != 0 ? juce::Colour (argb) : defaultCategoryColour (category);
    }

    bool hasCustomCategoryColour (int category)
    {
        return category >= 0 && category < numCategories && custom()[(size_t) category].load() != 0;
    }

    void loadCategoryColours (juce::PropertiesFile& settings)
    {
        for (auto& c : custom())
            c = 0;
        for (auto& part : juce::StringArray::fromTokens (settings.getValue ("typeColours"), ",", ""))
        {
            const int category = categoryFromId (part.upToFirstOccurrenceOf ("=", false, false).trim());
            const auto hex = part.fromFirstOccurrenceOf ("=", false, false).trim();
            if (category >= 0 && hex.isNotEmpty())
                custom()[(size_t) category] = (juce::uint32) hex.getHexValue64() | 0xff000000u;
        }
    }

    void setCategoryColour (juce::PropertiesFile& settings, int category, juce::Colour colour)
    {
        if (category < 0 || category >= numCategories)
            return;
        custom()[(size_t) category] = colour.getARGB() == defaultCategoryColour (category).getARGB() ? 0u : (colour.getARGB() | 0xff000000u);
        save (settings);
    }

    void resetCategoryColours (juce::PropertiesFile& settings)
    {
        for (auto& c : custom())
            c = 0;
        save (settings);
    }
}
