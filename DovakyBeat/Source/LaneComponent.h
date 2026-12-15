#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include "ShapePanel.h"
#include "StylePicker.h"

namespace dovaky
{
    /** Les 16 pas d'une mesure pour une piste. Clic = on/off, glisser = peindre.
        Clic droit + glisser vers le haut / le bas = velocite du pas (Maj : 8 crans) ; la case se remplit a sa velocite.
        En mode loop : la forme d'onde de la boucle, decoupee en 1/16 ; un clic coupe (ou rejoue) ce 1/16
        (plus longue que le motif, la boucle entiere tient dans la grille).
        En mode MIDI : les notes du clip, en entier (il boucle sur sa propre longueur). */
    class StepGrid : public juce::Component
    {
    public:
        StepGrid (DovakyBeatProcessor& p, int laneIndex);

        void setBar (int bar) { currentBar = bar; repaint(); }
        std::function<void()> onEditMidi;   // clic sur la grille d'une piste MIDI : ouvrir l'editeur de notes
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        int cellAt (juce::Point<int>) const;
        juce::Rectangle<float> cellBounds (int cell) const;
        void apply (int cell);
        void paintLoop (juce::Graphics&, SampleData&);
        void paintMidi (juce::Graphics&);
        void paintBarLines (juce::Graphics&, int bars);
        bool showsLoop() const;

        /** Une loop plus longue que le motif : toute la boucle tient dans la grille (une case par 1/16). */
        bool isWhole() const;
        int numCells() const;
        int firstStep() const { return isWhole() ? 0 : currentBar * stepsPerBar; }

        DovakyBeatProcessor& processor;
        const int lane;
        int currentBar = 0;
        uint8_t paintValue = stepOn;
        int lastPainted = -1;
        bool loopEditing = false;
        int velocityStep = -1;              // pas dont on regle la velocite (clic droit), -1 sinon
        int velocityAtDown = stepOn;
        static constexpr float velocityPerPixel = 1.0f;   // ~130 px pour toute la course
    };

    class LaneComponent : public juce::Component,
                          public juce::FileDragAndDropTarget
    {
    public:
        LaneComponent (DovakyBeatProcessor& p, int laneIndex);

        void refresh();          // sample, styles disponibles, position dans la bibliotheque
        void updateShapeIndicator();   // redessine la vignette si le son ou sa forme ont change

        std::function<void (int lane)> onEditShape;
        std::function<void (int lane)> onEditMidi;
        std::function<void (int lane)> onOpenSound;   // vue compacte : clic sur la vignette, panneau du son

        /** Vue compacte : une ligne (type, vignette, fleches, favoris, verrou, grille, volume) ; le reste est
            dans le panneau du son. Vue classique : deux lignes avec tous les reglages. */
        void setCompact (bool compactView);
        bool isCompact() const { return compact; }
        juce::Rectangle<int> getGridBounds() const { return grid.getBounds(); }
        juce::Rectangle<int> getVolumeBounds() const { return volume.getBounds(); }
        /** Menu du mode de la piste (SHOT / LOOP / MIDI, fichiers MIDI), ouvert sous "target" (le bouton du mode par defaut). */
        void openModeMenu (juce::Component* target = nullptr);
        /** Panneau des styles, ouvert sous "anchor" (le selecteur de style de la piste par defaut). */
        void openStylePicker (juce::Component* anchor = nullptr);
        void setBar (int bar) { grid.setBar (bar); }
        void repaintGrid() { grid.repaint(); }

        void paint (juce::Graphics&) override;
        void resized() override;

        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragHover = false; repaint(); }
        void filesDropped (const juce::StringArray& files, int, int) override;

    private:
        void rebuildStyles();
        void rebuildCategories();
        bool categoriesForLoop = false;
        void openFilter();
        void updateTuneButton();
        void chooseMidiFile();
        bool compact = false;

        DovakyBeatProcessor& processor;
        const int lane;
        juce::Colour colour;   // couleur du type de son de la piste
        void applyColour();
        bool dragHover = false;

        juce::ComboBox category;
        StyleBox style;   // ouvre le grand panneau des styles
        FileDragLabel sampleName;
        DragGrip grip;
        juce::Label position;
        IconButton prev { IconButton::Icon::previous, "Previous sample" },
                   next { IconButton::Icon::next,     "Next sample" },
                   dice { IconButton::Icon::dice,     "Random sample (in this style)" },
                   play { IconButton::Icon::play,     "Listen" },
                   lock { IconButton::Icon::lock,     "Lock: Random kit keeps this sound" },
                   samePack { IconButton::Icon::pack, "Stay in the same pack" },
                   similar { IconButton::Icon::similar, "Similar sounds" },
                   filterButton { IconButton::Icon::filter, "Word filter" },
                   tune { IconButton::Icon::tune, "Tune to the project key" },
                   star { IconButton::Icon::star, "Keep this sound in the favourites" },
                   favouritesButton { IconButton::Icon::favourites, "Favourites only" };
        juce::TextButton mute { "M" }, solo { "S" }, modeButton { "SHOT" };
        std::unique_ptr<juce::FileChooser> midiChooser;
        juce::Slider volume, pitch;
        juce::Label volumeLabel, pitchLabel, shapeLabel;
        WaveThumbnail thumbnail;
        StepGrid grid;

        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAttachment, pitchAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAttachment, soloAttachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaneComponent)
    };
}
