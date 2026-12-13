#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include "TypeColours.h"
#include "Look.h"

namespace dovaky
{
    /** Settings > Track colours : la couleur de chaque type de son (kick, snare...), choisie dans un nuancier.
        S'ouvre dans une bulle sous le bouton Settings. */
    class TypeColoursPanel : public juce::Component, private juce::ChangeListener
    {
    public:
        TypeColoursPanel (juce::PropertiesFile& settings, int selectedCategory = catKick);
        ~TypeColoursPanel() override;

        std::function<void()> onChange;   // une couleur a change : redessiner les pistes

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

        /** Types proposes (ceux des pistes). */
        static std::vector<int> categories();

    private:
        /** Nuancier : espace de couleurs + 16 couleurs toutes pretes. */
        struct Selector : public juce::ColourSelector
        {
            Selector() : juce::ColourSelector (juce::ColourSelector::showColourspace | juce::ColourSelector::showColourAtTop) {}
            int getNumSwatches() const override { return 16; }
            juce::Colour getSwatchColour (int index) const override;
            void setSwatchColour (int, const juce::Colour&) override {}
        };

        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void select (int category);
        juce::Rectangle<int> rowBounds (int index) const;

        juce::PropertiesFile& settings;
        std::vector<int> types;
        int selected = catKick;
        bool updating = false;
        juce::Label title;
        Selector selector;
        juce::TextButton resetButton { "Reset all" };
    };
}
