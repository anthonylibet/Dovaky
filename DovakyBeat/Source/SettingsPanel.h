#pragma once

#include "PluginProcessor.h"
#include "Look.h"

namespace dovaky
{
    /** Settings : un panneau a droite de la fenetre (au lieu d'un menu), par sections :
        bibliotheque de sons, volume (normalisation), couleurs des types, favoris, export vers Ableton. */
    class SettingsPanel : public juce::Component, private juce::Timer
    {
    public:
        explicit SettingsPanel (DovakyBeatProcessor& p);
        ~SettingsPanel() override;

        std::function<void()> onClose;
        std::function<void()> onOpenLibrary;
        std::function<void (juce::Rectangle<int> screenArea)> onOpenColours;
        std::function<void()> onChanged;   // un reglage a change : rafraichir les pistes
        std::function<void (bool compact)> onViewChanged;   // vue compacte / classique choisie

        void refresh();
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

        juce::Rectangle<int> cardBounds() const;

    private:
        struct Section { juce::String title; juce::Rectangle<int> bounds; bool columnStart = false; };
        void timerCallback() override { refresh(); }
        juce::Label& makeText (juce::Label&, float size, juce::Colour);

        DovakyBeatProcessor& processor;
        std::vector<Section> sections;
        juce::Rectangle<int> swatchArea;
        int columns = 1;

        IconButton closeButton { IconButton::Icon::close, "Close" };
        juce::Label viewInfo, libraryInfo, spliceInfo, normalizeInfo, coloursInfo, favouritesInfo, bridgeInfo, exportInfo, instrumentInfo;
        juce::TextButton compactButton { "Compact" }, classicButton { "Classic" };
        juce::TextButton libraryButton,
                         normalizeButton { "Normalize loudness" },
                         coloursButton,
                         clearFavourites { "Clear the favourites" },
                         exportButton { "Open the export folder" },
                         allSimpler { "All tracks: Simpler" },
                         allSampler { "All tracks: Dovaky Sampler" };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SettingsPanel)
    };
}
