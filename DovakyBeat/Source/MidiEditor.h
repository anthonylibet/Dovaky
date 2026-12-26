#pragma once

#include "PluginProcessor.h"
#include "Look.h"

namespace dovaky
{
    /** Piano roll d'un clip MIDI : clavier a gauche, notes au centre, velocites en bas.
        Garde toutes les notes, meme celles au-dela de la longueur (raccourcir puis rallonger les rend). */
    class PianoRoll : public juce::Component, private juce::ScrollBar::Listener
    {
    public:
        explicit PianoRoll (juce::Colour colour);

        std::function<void()> onEdited;               // apres chaque geste qui change les notes
        std::function<void (int note)> onPreviewNote;  // note a faire entendre
        std::function<double()> getPlayBeat;           // tete de lecture dans le clip (beats), < 0 = arret

        void setNotes (std::vector<MidiNote> newNotes, double lengthBeats, bool resetView);
        const std::vector<MidiNote>& getNotes() const { return notes; }
        double getLength() const { return lengthBeats; }
        void setLength (double beats);
        void setSnap (double beats) { snap = beats; }   // 0 = libre
        double getSnap() const { return snap; }
        void clear();
        bool undo();
        int getSelectionSize() const { return selection.size(); }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool keyPressed (const juce::KeyPress&) override;

        static constexpr int keysWidth = 52, rulerHeight = 18, velocityHeight = 56, barSize = 10;

    private:
        enum class Drag { none, move, resize, create, velocity, keys };

        juce::Rectangle<int> noteArea() const;
        juce::Rectangle<int> velocityArea() const;
        juce::Rectangle<int> keysArea() const;
        float beatToX (double beat) const;
        double xToBeat (float x) const;
        float pitchToY (int pitch) const;
        int yToPitch (float y) const;
        juce::Rectangle<float> noteRect (const MidiNote&) const;
        int noteAt (juce::Point<float>) const;
        double snapDown (double beat) const;
        double snapRound (double beats) const;
        double minLength() const { return snap > 0.0 ? snap : 1.0 / 16.0; }
        double totalBeats() const;
        void updateScrollBars();
        void fitView();
        void scrollBarMoved (juce::ScrollBar*, double) override;
        void setVelocityAt (juce::Point<float>);
        void finishGesture();
        void dropDrag();   // les notes vont changer autrement qu'a la souris : elle lache ce qu'elle tenait
        void deleteNote (int index);
        void preview (int note);

        const juce::Colour colour;
        std::vector<MidiNote> notes;
        double lengthBeats = 16.0;
        double snap = 0.25, lastLength = 0.25;
        juce::SortedSet<int> selection;

        // Vue
        double startBeat = 0.0, beatsVisible = 16.0;
        int topPitch = 72;
        float keyHeight = 12.0f;
        bool needsFit = false;
        juce::ScrollBar hbar { false }, vbar { true };

        // Geste en cours
        Drag drag = Drag::none;
        int dragNote = -1, downPitch = 0, lastPreviewed = -1;
        double downBeat = 0.0;
        std::vector<MidiNote> before;   // notes avant le geste (annuler)
        std::vector<std::vector<MidiNote>> undoStack;
    };

    /** Editeur MIDI d'une piste en mode MIDI : se superpose a l'interface, comme l'editeur de forme. */
    class MidiEditorPanel : public juce::Component, private juce::Timer
    {
    public:
        MidiEditorPanel (DovakyBeatProcessor& p, int laneIndex);
        ~MidiEditorPanel() override;

        std::function<void()> onClose;
        int getLane() const { return lane; }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;   // clic hors de la carte : fermer

        static const std::array<int, 6> lengthBars;

    private:
        void timerCallback() override;
        void reloadFromProcessor (bool resetView);
        void commit();
        void updateTexts();
        juce::Rectangle<int> cardBounds() const;

        DovakyBeatProcessor& processor;
        const int lane;
        const juce::Colour colour;

        juce::Label title, info, help, status, lengthLabel, snapLabel;
        std::array<juce::TextButton, 6> lengthButtons;
        juce::ComboBox snapBox;
        juce::TextButton loadButton, importButton, clearButton;
        IconButton close { IconButton::Icon::close, "Close" };
        PianoRoll roll;

        MidiClip::Ptr shownClip;   // clip affiche : s'il change ailleurs (fichier, Ableton), on recharge
        juce::String clipName;
        std::unique_ptr<juce::FileChooser> chooser;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiEditorPanel)
    };
}
