#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "Common.h"

namespace dovaky
{
    namespace colours
    {
        const juce::Colour background { 0xff111217 };
        const juce::Colour panel      { 0xff1a1c23 };
        const juce::Colour panelLight { 0xff252832 };
        const juce::Colour cellOff    { 0xff2b2e39 };
        const juce::Colour cellOffAlt { 0xff343846 };
        const juce::Colour text       { 0xffe9eaf0 };
        const juce::Colour textDim    { 0xff8a8ea0 };
        const juce::Colour accent     { 0xff9b87ff };
    }

    class DovakyLook : public juce::LookAndFeel_V4
    {
    public:
        DovakyLook();

        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float startAngle, float endAngle, juce::Slider&) override;
        void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& background,
                                   bool highlighted, bool down) override;
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Font getLabelFont (juce::Label&) override;
        juce::Font getPopupMenuFont() override;
    };

    /** Nom d'un sample qu'on fait glisser hors du plugin (vers Ableton, le Finder...) : le fichier d'origine. */
    class FileDragLabel : public juce::Label
    {
    public:
        FileDragLabel();
        std::function<juce::File()> getFile;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void paint (juce::Graphics&) override;

    private:
        bool dragging = false;
    };

    /** Poignee (six points) qu'on fait glisser hors du plugin : le fichier n'est fabrique qu'au debut du glisser. */
    class DragGrip : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        DragGrip();
        std::function<juce::File()> makeFile;
        void setColour (juce::Colour c) { colour = c; repaint(); }
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override { dragging = false; }
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

    private:
        juce::Colour colour { 0xff8a8ea0 };
        bool dragging = false;
    };

    /** Petit bouton dessine (pas de police d'icones : rendu identique sur Mac et Windows). */
    class IconButton : public juce::Button
    {
    public:
        enum class Icon { previous, next, dice, play, stop, lock, folder, close, pack, filter, tune, similar, undo, redo, star, favourites, gear, expand, shrink };

        IconButton (Icon icon, const juce::String& tooltip);
        void setIcon (Icon i) { icon = i; repaint(); }
        void setIconColour (juce::Colour c) { colour = c; repaint(); }
        /** Texte a droite de l'icone (bouton plus large). */
        void setLabel (const juce::String& text) { label = text; repaint(); }
        /** Fond du bouton allume (par defaut : violet translucide) et fond eteint. */
        void setOnColour (juce::Colour c) { onColour = c; repaint(); }
        void setOffColour (juce::Colour c) { offColour = c; repaint(); }
        /** Arrondi des coins (un rayon >= la moitie de la hauteur : bouton rond). */
        void setCornerRadius (float r) { radius = r; repaint(); }

        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        Icon icon;
        juce::Colour colour = colours::text;
        juce::Colour onColour = colours::accent.withAlpha (0.35f), offColour = colours::panelLight;
        float radius = 5.0f;
        juce::String label;
    };

    /** Le look de Dovaky, en un peu plus petit (Dovaky Sampler et Dovaky FX).
        Les curseurs nommes "eq" sont de petits faders verticaux qui partent du milieu (0 dB). */
    class SamplerLook : public DovakyLook
    {
    public:
        juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
        juce::Font getComboBoxFont (juce::ComboBox&) override;
        juce::Label* createSliderTextBox (juce::Slider&) override;
        int getSliderThumbRadius (juce::Slider&) override;
        void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                               float maxSliderPos, juce::Slider::SliderStyle, juce::Slider&) override;
    };

    /** Petite diode : allume / coupe une section. Toujours un rond plein : gris = coupee, couleur de la piste = allumee. */
    class LedButton : public juce::Button
    {
    public:
        LedButton() : juce::Button ("power") { setWantsKeyboardFocus (false); }
        void setLed (bool nowOn, bool nowUsed, juce::Colour newColour)
        {
            if (nowOn != on || nowUsed != used || newColour != colour)
            {
                on = nowOn;
                used = nowUsed;
                colour = newColour;
                repaint();
            }
        }
        bool isLit() const { return on; }
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;

    private:
        bool on = false, used = false;
        juce::Colour colour;
    };
}
