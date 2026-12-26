#pragma once

#include "SamplerProcessor.h"
#include "../Look.h"

namespace dovaky::sampler
{
    /** Onglet LINK : ce qui corrige le son A avec l'autre Dovaky Sampler (phase, relais, hauteur) et les graves gagnes. */
    class LinkPanel : public juce::Component
    {
    public:
        explicit LinkPanel (SamplerProcessor& owner);
        ~LinkPanel() override;
        void refresh();
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        struct Knob
        {
            juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
            juce::Label label;
            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        };
        void setup (Knob&, const char* id, const char* name, const char* tip, const char* suffix);
        void toggle (const char* id);

        SamplerProcessor& processor;
        LedButton phaseLed, relayLed, pitchLed;
        Knob at, fade, amount;
        juce::TextButton lowOnly { "Lows only" }, tail { "Cut tail" }, tune { "Tune" };
        std::array<juce::Rectangle<int>, 4> titles;
        juce::Rectangle<int> phaseBox, lowsBox;
        juce::String phaseText, noteText, lowsText, beforeText, tuneMessage;
    };
}
