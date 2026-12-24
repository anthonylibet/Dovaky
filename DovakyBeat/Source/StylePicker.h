#pragma once

#include "SampleDatabase.h"
#include "Look.h"

namespace dovaky
{
    /** Grand panneau de choix des styles d'une piste : une carte par famille (comme sur Splice), sur 3 colonnes.
        Un clic coche / decoche un style (ou toute une famille avec le titre d'une carte) : plusieurs choix = l'un OU l'autre.
        "All styles" decoche tout ; "Done" ou un clic a cote ferme le panneau. */
    class StylePicker : public juce::Component
    {
    public:
        StylePicker (const std::vector<SampleDatabase::StyleFamilyCount>& families, int totalSounds,
                     const juce::String& currentFilter, juce::Colour laneColour, const juce::String& title);
        ~StylePicker() override;

        /** Appele a chaque changement avec le filtre ("" = tous, sinon styles / familles separes par "|"). */
        std::function<void (const juce::String&)> onChange;
        /** Appele a la fermeture avec le filtre final et s'il a change depuis l'ouverture. */
        std::function<void (const juce::String&, bool changed)> onClose;

        juce::String getFilter() const { return filter; }

        void paint (juce::Graphics&) override;
        void resized() override;

        /** Ouvre le panneau sous "anchor", sur l'ecran : il peut etre plus large que le plugin sans etre rogne. */
        static void open (std::unique_ptr<StylePicker>, const juce::Component& anchor);

        static constexpr int panelWidth = 1120;
        static constexpr int maxPanelHeight = 600;

    private:
        class Cards;
        void toggle (const juce::String& part);
        void setFilter (const juce::String& newFilter);
        void close();
        void fit (int width, int maxHeight);

        juce::Colour colour;
        juce::String titleText, filter, initialFilter;
        juce::TextButton allButton, doneButton;
        juce::Viewport viewport;
        std::unique_ptr<Cards> cards;
        bool anyFamily = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StylePicker)
    };

    /** Menu de style d'une piste : s'affiche comme un menu deroulant, mais ouvre le StylePicker. */
    class StyleBox : public juce::ComboBox
    {
    public:
        std::function<void()> onOpen;
        void showPopup() override
        {
            hidePopup();   // sinon le menu se croit encore ouvert et ignore les clics suivants
            // Un clic, un seul panneau : ComboBox demande aussi le menu quand on glisse et quand on relache le bouton
            if (pressed && opened)
                return;
            opened = true;
            if (onOpen)
                onOpen();
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            pressed = true;
            opened = false;
            ComboBox::mouseDown (e);
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            ComboBox::mouseUp (e);
            // (apres le showPopup que mouseUp vient peut-etre de demander, lui aussi en differe)
            juce::MessageManager::callAsync ([safe = SafePointer<StyleBox> (this)] { if (safe != nullptr) safe->pressed = false; });
        }

    private:
        bool pressed = false, opened = false;
    };
}
