#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include "StylePicker.h"

namespace dovaky
{
    /** Couleur d'un type de FX (riser, downlifter, impact). */
    juce::Colour fxColour (int type);

    /** Frise d'un emplacement FX : le cycle (motif repete jusqu'a contenir le FX), la grille, le FX place
        et la tete de lecture. Un clic (ou un glisser) choisit le pas ou le riser arrive / ou le FX commence. */
    class FxTimeline : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        FxTimeline (DovakyBeatProcessor& p, int slotIndex);

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent& e) override { setFromMouse (e); }
        void mouseDrag (const juce::MouseEvent& e) override { setFromMouse (e); }

        /** Pas de la grille (dans le cycle) vise par une abscisse ; "fine" : au 1/16, sinon au temps. */
        int stepAt (float x, bool fine) const;

    private:
        void setFromMouse (const juce::MouseEvent&);
        juce::Rectangle<float> area() const { return getLocalBounds().toFloat().withTrimmedTop (14.0f).reduced (1.0f); }
        const std::vector<float>& envelopeFor (const SampleData::Ptr& sample);

        DovakyBeatProcessor& processor;
        const int slot;
        SampleData* envelopeOf = nullptr;
        std::vector<float> envelope;   // niveau crete par tranche du sample (0..1)
    };

    /** Panneau "FX" : six emplacements (deux Risers, deux Downlifters, deux Impacts) joues avec le beat,
        cales sur la grille. Se superpose a l'interface. */
    class FxPanel : public juce::Component,
                    private juce::ChangeListener,
                    private juce::Timer
    {
    public:
        explicit FxPanel (DovakyBeatProcessor& p);
        ~FxPanel() override;

        std::function<void()> onClose;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        struct SlotControls
        {
            juce::TextButton power;
            StyleBox style;
            juce::ComboBox length;
            FileDragLabel name;
            juce::Label timing;
            IconButton previous { IconButton::Icon::previous, "Previous sound" },
                       next { IconButton::Icon::next, "Next sound" },
                       dice { IconButton::Icon::dice, "Random sound (in this style and length)" },
                       play { IconButton::Icon::play, "Listen" };
            juce::Slider volume;
            std::unique_ptr<FxTimeline> timeline;
            bool shownPreviewing = false;
        };

        void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
        void timerCallback() override;
        void refresh();
        void openStylePicker (int slot);
        juce::String timingText (int slot) const;

        juce::Rectangle<int> cardBounds() const { return getLocalBounds().reduced (60, 26); }
        juce::Rectangle<int> slotBounds (int slot) const;

        DovakyBeatProcessor& processor;
        juce::Label title, help;
        IconButton closeButton { IconButton::Icon::close, "Close" };
        std::array<SlotControls, numFxSlots> slots;
        double lastBpm = 0.0;
        int lastBars = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxPanel)
    };
}
