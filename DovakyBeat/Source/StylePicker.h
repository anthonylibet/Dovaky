#pragma once

#include "SampleDatabase.h"
#include "Look.h"

namespace dovaky
{
    /** Grand panneau de choix du style d'une piste : une carte par famille (comme sur Splice), sur 3 colonnes.
        Clic sur le titre d'une carte = toute la famille ; clic sur un style = ce style ; "All styles" en haut. */
    class StylePicker : public juce::Component
    {
    public:
        StylePicker (const std::vector<SampleDatabase::StyleFamilyCount>& families, int totalSounds,
                     const juce::String& currentFilter, juce::Colour laneColour, const juce::String& title);
        ~StylePicker() override;

        /** Appele avec le filtre choisi ("" = tous, "family:..." = une famille, sinon un style). */
        std::function<void (const juce::String&)> onPick;

        void paint (juce::Graphics&) override;
        void resized() override;

        static constexpr int panelWidth = 1120;
        static constexpr int maxPanelHeight = 600;

    private:
        class Cards;
        void pick (const juce::String& filter);

        juce::Colour colour;
        juce::String titleText;
        juce::TextButton allButton;
        juce::Viewport viewport;
        std::unique_ptr<Cards> cards;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StylePicker)
    };

    /** Menu de style d'une piste : s'affiche comme un menu deroulant, mais ouvre le StylePicker. */
    class StyleBox : public juce::ComboBox
    {
    public:
        std::function<void()> onOpen;
        void showPopup() override { if (onOpen) onOpen(); }
    };
}
