#pragma once

#include "PluginProcessor.h"
#include "Look.h"

namespace dovaky
{
    /** Couleur d'un emplacement FX (riser, downlifter, impact). */
    juce::Colour fxColour (int slot);

    /** Frise d'un emplacement FX : le cycle (motif repete jusqu'a contenir le FX), la grille, le FX place
        et la tete de lecture. Un clic (ou un glisser) choisit le pas ou le riser arrive / ou le FX commence. */
    class FxTimeline : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        FxTimeline (DovakyBeatProcessor& p, int slotIndex);

        void paint (juce::Graphics&) override;
        std::function<void()> onPick;   // clic sur la frise (le panneau selectionne l'emplacement)
        void mouseDown (const juce::MouseEvent& e) override { if (onPick) onPick(); setFromMouse (e); }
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

    /** Panneau "FX" : trois emplacements (Riser, Downlifter, Impact) joues avec le beat, cales sur la grille,
        et la liste des sons de l'emplacement choisi. Se superpose a l'interface. */
    class FxPanel : public juce::Component,
                    private juce::ChangeListener,
                    private juce::Timer,
                    private juce::ListBoxModel
    {
    public:
        explicit FxPanel (DovakyBeatProcessor& p);
        ~FxPanel() override;

        std::function<void()> onClose;
        void selectSlot (int slot);

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;

    private:
        struct SlotControls
        {
            juce::TextButton power;
            juce::Label name, timing;
            IconButton previous { IconButton::Icon::previous, "Previous sound" },
                       next { IconButton::Icon::next, "Next sound" },
                       dice { IconButton::Icon::dice, "Random sound" },
                       play { IconButton::Icon::play, "Listen" };
            juce::ComboBox length;
            juce::Slider volume;
            std::unique_ptr<FxTimeline> timeline;
        };

        void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
        void timerCallback() override;
        void refresh();
        void rebuildList();
        juce::String timingText (int slot) const;

        int getNumRows() override { return (int) rows.size(); }
        void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override;

        juce::Rectangle<int> cardBounds() const { return getLocalBounds().reduced (60, 26); }
        juce::Rectangle<int> slotBounds (int slot) const;

        DovakyBeatProcessor& processor;
        juce::Label title, help, listTitle;
        IconButton closeButton { IconButton::Icon::close, "Close" };
        std::array<SlotControls, numFxTypes> slots;
        juce::ToggleButton showAll { "All FX types" };
        juce::ListBox list;

        struct Row { juce::File file; juce::String name, pack; float seconds = 0.0f; int type = -1; };
        std::vector<Row> rows;
        int selected = fxRiser;
        double lastBpm = 0.0;
        int lastBars = 0;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxPanel)
    };
}
