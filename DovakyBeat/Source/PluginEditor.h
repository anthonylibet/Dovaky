#pragma once

#include "PluginProcessor.h"
#include "LaneComponent.h"
#include "LibraryPanel.h"
#include "ShapePanel.h"
#include "Look.h"

namespace dovaky
{
    /** Pastille qu'on fait glisser vers Ableton (fichiers MIDI ou boucles audio du dernier export). */
    class DragChip : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        DragChip (juce::String label, juce::String tooltip);
        void setFiles (const juce::Array<juce::File>& f) { files = f; repaint(); }
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }

    private:
        juce::String text;
        juce::Array<juce::File> files;
        bool dragging = false;
    };

    class DovakyBeatEditor : public juce::AudioProcessorEditor,
                             public juce::DragAndDropContainer,
                             private juce::ChangeListener,
                             private juce::Timer
    {
    public:
        explicit DovakyBeatEditor (DovakyBeatProcessor&);
        ~DovakyBeatEditor() override;

        /** Ouvre le panneau Bibliotheque (dossiers, base Splice, Claude). */
        void openLibrary();
        /** Ouvre l'editeur de forme du son d'une piste. */
        void openShapeEditor (int lane);

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        void setBar (int bar);
        void refreshAll();
        void updateExportChips();
        void updateBridgeStatus();
        void updateKeyStatus();
        void updateLoopLength();

        DovakyBeatProcessor& processor;
        DovakyLook look;
        juce::TooltipWindow tooltips { this, 600 };

        juce::Label transport;
        juce::ComboBox presets;
        juce::TextButton randomPatternButton, randomKitButton, libraryButton;
        juce::Slider swing;
        juce::Label swingLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> swingAttachment;

        juce::Label lengthLabel;
        juce::ComboBox lengthBox;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lengthAttachment;
        int shownBars = numBars;

        juce::Label barLabel;
        std::array<juce::TextButton, numBars> barButtons;
        juce::TextButton copyBarButton, clearButton;

        juce::Label keyLabel, keyStatus;
        juce::TextButton normalizeButton;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> normalizeAttachment;
        juce::ComboBox keyBox;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> keyAttachment;
        int currentBar = 0;

        juce::OwnedArray<LaneComponent> laneComponents;

        juce::TextButton exportButton;
        juce::ComboBox target;
        juce::TextButton buildUpButton, unlinkButton;
        void startExport();
        void updateLinkButton();
        juce::ComboBox buildUpBars;
        juce::Label status, bridgeStatus;
        int bridgeState = -1, bridgeCheckCountdown = 0;
        DragChip midiChip, audioChip;
        juce::TextButton openFolderButton;

        std::unique_ptr<LibraryPanel> libraryPanel;
        std::unique_ptr<ShapePanel> shapePanel;
        int lastPlayStep = -2;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DovakyBeatEditor)
    };
}
