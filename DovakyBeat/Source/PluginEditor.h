#pragma once

#include "PluginProcessor.h"
#include "LaneComponent.h"
#include "LibraryPanel.h"
#include "ShapePanel.h"
#include "SoundPanel.h"
#include "MidiEditor.h"
#include "FxPanel.h"
#include "TypeColoursPanel.h"
#include "SettingsPanel.h"
#include "Look.h"
#include "StylePicker.h"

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
        void openMidiEditor (int lane);
        /** Ouvre le panneau FX (riser, downlifter, impact). */
        void openFxPanel();
        /** Settings > Track colours : couleur de chaque type de son. */
        void openTypeColours (int category = catKick);
        /** Ouvre le panneau Settings (bibliotheque, volume, couleurs, favoris, Ableton). */
        void openSettings();
        /** Vue compacte : le panneau du son d'une piste (forme, recherche, Ableton), centre sur la fenetre. */
        void openSoundPanel (int lane);
        /** Vue compacte (par defaut, fenetre plus petite) ou classique ; la fenetre change de taille tout de suite. */
        void setCompactView (bool compactView);
        bool isCompactView() const { return compact; }

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override;
        void timerCallback() override;
        bool keyPressed (const juce::KeyPress&) override;
        void undo();
        void redo();
        void setBar (int bar);
        void refreshAll();
        void updateExportChips();
        void updateBridgeStatus();
        void updateKeyStatus();
        void updateLoopLength();
        void openAllStylePicker();
        void updateAllStyle();
        void updateFxButton();
        void applyView();
        void resizedCompact();
        void resizedClassic();

        DovakyBeatProcessor& processor;
        DovakyLook look;
        juce::TooltipWindow tooltips { this, 600 };

        juce::Label transport;
        IconButton randomKitButton { IconButton::Icon::dice, "New sounds (in each track's style) for every unlocked track" };
        IconButton undoButton { IconButton::Icon::undo, "Undo" }, redoButton { IconButton::Icon::redo, "Redo" };
        StyleBox allStyleBox;   // style de toutes les pistes
        juce::TextButton settingsButton;
        IconButton gearButton { IconButton::Icon::gear, "Settings: sample library, loudness, view, track colours, favourites, Ableton" };
        juce::Label kitLabel;
        bool compact = true;
        juce::Slider swing;
        juce::Label swingLabel;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> swingAttachment;

        juce::ComboBox lengthBox;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> lengthAttachment;
        int shownBars = numBars;
        std::array<juce::TextButton, 3> lengthButtons;   // vue compacte : 1 bar / 2 bars / 4 bars

        std::array<juce::TextButton, numBars> barButtons;
        juce::TextButton copyBarButton, clearButton;
        juce::TextButton fxButton;

        juce::ComboBox recentBox;   // sons telecharges depuis : tous / 7 jours / 30 jours / 6 mois
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> recentAttachment;

        juce::Label keyLabel, keyStatus;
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

        std::unique_ptr<LibraryPanel> libraryPanel;
        std::unique_ptr<ShapePanel> shapePanel;
        std::unique_ptr<SoundPanel> soundPanel;
        std::unique_ptr<MidiEditorPanel> midiPanel;
        std::unique_ptr<FxPanel> fxPanel;
        std::unique_ptr<SettingsPanel> settingsPanel;
        int lastPlayStep = -2;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DovakyBeatEditor)
    };
}
