#pragma once

#include "FxProcessor.h"
#include "../LibraryPanel.h"
#include "../Look.h"
#include "../StylePicker.h"

namespace dovaky::fxp
{
    /** Couleur d'un type de FX (gris pour une piste sans type). */
    juce::Colour typeColour (int type);

    /** Duree mini / maxi des sons : une plage qu'on attrape par ses deux bords. Tout a gauche : pas de minimum,
        tout a droite : pas de maximum. Double-clic : toutes les durees. */
    class TimeRange : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        TimeRange();
        std::function<void()> onChange;   // pendant le glisser
        std::function<void()> onDone;     // souris relachee, si la plage a change

        void setColour (juce::Colour c) { colour = c; repaint(); }
        /** 0 = sans limite. */
        void setRange (double minimum, double maximum, bool mixedValues = false);
        double getMinimum() const { return low; }
        double getMaximum() const { return high; }
        juce::String getText() const;

        static double secondsAt (double proportion);      // 0..1 -> secondes, par crans ronds
        static double proportionFor (double seconds);

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

    private:
        enum Edge { none, left, right };
        juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (1.0f, 2.0f); }
        float xMin() const { return area().getX() + 6.0f; }
        float xMax() const { return area().getRight() - 6.0f; }
        float xOf (Edge) const;
        Edge edgeAt (float x) const;

        juce::Colour colour { 0xff9b87ff };
        double low = 0.0, high = 0.0, lowAtDown = 0.0, highAtDown = 0.0;
        bool mixed = false;
        Edge dragged = none, hovered = none;
    };

    /** Frise d'une piste : le cycle, la grille, la forme d'onde et la tete de lecture.
        La forme d'onde s'attrape et se glisse, sur la grille ou librement ; un simple clic ne deplace rien. */
    class FxTimeline : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        FxTimeline (FxProcessor&, int trackIndex);

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        /** Position montree : celle de la piste, ou celle du glisser en cours. */
        double shownPosition() const { return dragging ? dragPosition : processor.getPosition (track); }
        std::function<void()> onDragged;

        bool isOverSound (float x) const;
        /** Position apres un glisser de deltaBeats ; snap : sur la grille choisie. */
        double positionAfterDrag (double from, double deltaBeats, bool snap) const;

        juce::Rectangle<float> area() const { return getLocalBounds().toFloat().withTrimmedTop (14.0f).reduced (1.0f); }

    private:
        const std::vector<float>& envelopeFor (const SampleData::Ptr&);

        FxProcessor& processor;
        const int track;
        bool grabbed = false, dragging = false, hovered = false;
        double grabPosition = 0.0, dragPosition = 0.0;
        juce::int64 envelopeOf = -1;   // SampleData::serial (0 : aucun son)
        std::vector<float> envelope;   // niveau crete par tranche du son (0..1)
    };

    /** Reglages : ce qu'on depose dans Ableton, le volume egal, la bibliotheque. */
    class FxSettingsPanel : public juce::Component
    {
    public:
        explicit FxSettingsPanel (FxProcessor&);
        std::function<void()> onLibrary;
        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void refresh();
        FxProcessor& processor;
        juce::TextButton asHeard { "As you hear it" }, original { "Original sample" }, normalize { "Normalize" }, library { "Sample library..." };
        juce::AudioProcessorValueTreeState::ButtonAttachment normalizeAttachment;
        juce::Rectangle<int> dragTitle, dragNote, normalizeNote;
    };

    class FxEditor : public juce::AudioProcessorEditor,
                     private juce::ChangeListener,
                     private juce::Timer
    {
    public:
        explicit FxEditor (FxProcessor&);
        ~FxEditor() override;

        void paint (juce::Graphics&) override;
        void resized() override;
        bool keyPressed (const juce::KeyPress&) override;

        FxTimeline& getTimeline (int track) { return *rows[(size_t) track].timeline; }

    private:
        using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
        using ComboAttachment = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

        struct Row
        {
            LedButton power;
            juce::ComboBox type;
            StyleBox style;
            TimeRange time;
            FileDragLabel name;
            IconButton previous { IconButton::Icon::previous, "Previous sound" },
                       next { IconButton::Icon::next, "Next sound" },
                       dice { IconButton::Icon::dice, "Random sound (type, style and time of this track)" },
                       play { IconButton::Icon::play, "Listen" };
            juce::Slider pitch, volume;
            juce::Label pitchLabel, volumeLabel;
            juce::Label timing;
            juce::ComboBox fit;
            std::unique_ptr<ComboAttachment> fitAttachment;
            std::unique_ptr<FxTimeline> timeline;
            std::unique_ptr<SliderAttachment> pitchAttachment, volumeAttachment;
            bool shownPreviewing = false;
        };

        void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }
        void timerCallback() override;
        void refresh();
        void updateTiming (int track);
        void openStylePicker (int track);   // -1 : toutes les pistes
        void openLibrary();
        /** Un autre son si celui de la piste ne correspond plus a ce qu'on demande. */
        void replaceIfNeeded (int track);
        juce::Rectangle<int> rowBounds (int track) const;
        void setParam (const juce::String& id, float value);

        FxProcessor& processor;
        SamplerLook look;
        juce::TooltipWindow tooltips { this, 600 };

        IconButton undoButton { IconButton::Icon::undo, "Undo" }, redoButton { IconButton::Icon::redo, "Redo" };
        IconButton settingsButton { IconButton::Icon::gear, "Settings" };
        juce::ComboBox recentBox;
        std::array<juce::TextButton, numLoopChoices> loopButtons;
        std::array<juce::TextButton, numGridChoices> gridButtons;
        std::unique_ptr<ComboAttachment> recentAttachment;
        StyleBox allStyle;
        TimeRange allTime;
        juce::Label status;
        std::array<Row, numTracks> rows;
        std::unique_ptr<LibraryPanel> libraryPanel;
        juce::Rectangle<int> playBlock, loopTrack, gridTrack;   // bas de la fenetre : Repeat et Grid
        double lastBpm = 0.0, lastLoop = 0.0;
        bool wasPlaying = false;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (FxEditor)
    };
}
