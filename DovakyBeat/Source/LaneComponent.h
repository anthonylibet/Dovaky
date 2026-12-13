#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include "ShapePanel.h"

namespace dovaky
{
    /** Les 16 pas d'une mesure pour une piste. Clic = on/off, clic droit (ou Maj+clic) = accent, glisser = peindre.
        En mode loop : la forme d'onde de la boucle, decoupee en 1/16 ; un clic coupe (ou rejoue) ce 1/16. */
    class StepGrid : public juce::Component
    {
    public:
        StepGrid (DovakyBeatProcessor& p, int laneIndex);

        void setBar (int bar) { currentBar = bar; repaint(); }
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;

    private:
        int cellAt (juce::Point<int>) const;
        juce::Rectangle<float> cellBounds (int cell) const;
        void apply (int cell);
        void paintLoop (juce::Graphics&, SampleData&);
        bool showsLoop() const;

        DovakyBeatProcessor& processor;
        const int lane;
        int currentBar = 0;
        uint8_t paintValue = stepOn;
        int lastPainted = -1;
        bool loopEditing = false;
    };

    class LaneComponent : public juce::Component,
                          public juce::FileDragAndDropTarget
    {
    public:
        LaneComponent (DovakyBeatProcessor& p, int laneIndex);

        void refresh();          // sample, styles disponibles, position dans la bibliotheque
        void updateShapeIndicator();   // redessine la vignette si le son ou sa forme ont change

        std::function<void (int lane)> onEditShape;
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
        void openFilter();
        void updateTuneButton();

        DovakyBeatProcessor& processor;
        const int lane;
        const juce::Colour colour;
        bool dragHover = false;

        juce::ComboBox category, style;
        juce::Label sampleName, position;
        IconButton prev { IconButton::Icon::previous, fr ("Sample précédent") },
                   next { IconButton::Icon::next,     fr ("Sample suivant") },
                   dice { IconButton::Icon::dice,     fr ("Sample au hasard (dans ce style)") },
                   play { IconButton::Icon::play,     fr ("Écouter") },
                   lock { IconButton::Icon::lock,     fr ("Verrouiller : le kit au hasard ne change pas ce son") },
                   samePack { IconButton::Icon::pack, fr ("Rester dans le même pack") },
                   filterButton { IconButton::Icon::filter, fr ("Filtre par mots") },
                   tune { IconButton::Icon::tune, fr ("Accorder sur la tonalité du projet") };
        juce::TextButton mute { "M" }, loopButton { "SHOT" };
        juce::Slider volume, pitch;
        juce::Label volumeLabel, pitchLabel, shapeLabel;
        WaveThumbnail thumbnail;
        StepGrid grid;
        juce::StringArray styleIds;   // index du menu -> style ("" = tous)

        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> volumeAttachment, pitchAttachment;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAttachment;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LaneComponent)
    };
}
