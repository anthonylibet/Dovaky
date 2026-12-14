#pragma once

#include "SamplerProcessor.h"
#include "../Look.h"

namespace dovaky::sampler
{
    /** Forme d'onde du son joue (depuis le debut), son enveloppe dessinee par-dessus et les voix qui jouent. */
    class EnvelopeView : public juce::Component
    {
    public:
        explicit EnvelopeView (SamplerProcessor& p) : processor (p) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        SamplerProcessor& processor;
    };

    /** Un potard avec son nom au-dessus et sa valeur en dessous, relie a un parametre. */
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    class SamplerEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
    {
    public:
        explicit SamplerEditor (SamplerProcessor&);
        ~SamplerEditor() override;

        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;

        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void filesDropped (const juce::StringArray& files, int, int) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragHover = false; repaint(); }

    private:
        void timerCallback() override;
        void addKnob (const char* id, const char* name, const char* tooltip);
        Knob& knob (const char* id);
        void setChoice (const char* id, int index);
        void refresh();
        void layoutSection (juce::Rectangle<int> area, const juce::String& title, std::initializer_list<const char*> ids);

        SamplerProcessor& processor;
        DovakyLook look;
        juce::TooltipWindow tooltips { this, 600 };

        juce::Label title, soundName, status, help;
        juce::TextButton loadButton { juce::String::fromUTF8 ("Load sample…") };
        IconButton play { IconButton::Icon::play, "Listen (root note)" };
        EnvelopeView envelope;
        std::map<juce::String, Knob> knobs;
        juce::ComboBox lengthBox;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lengthAttachment;
        juce::TextButton oneShot { "One-shot" }, gate { "Gate" }, mono { "Mono" }, poly { "Poly" };
        juce::MidiKeyboardComponent keyboard;
        std::unique_ptr<juce::FileChooser> chooser;

        struct Section { juce::Rectangle<int> area; juce::String title; };
        std::vector<Section> sections;
        bool dragHover = false;
        juce::Colour shownColour;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
    };
}
