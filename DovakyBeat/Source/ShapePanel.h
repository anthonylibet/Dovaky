#pragma once

#include "PluginProcessor.h"
#include "Look.h"

namespace dovaky
{
    /** Forme d'onde d'un sample avec les poignees Debut / Fin / Fondu a tirer a la souris. */
    class ShapeWaveView : public juce::Component
    {
    public:
        ShapeWaveView (DovakyBeatProcessor& p, int laneIndex);

        bool snapToTempo = true;

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        /** Positions des poignees, en echantillons du sample d'origine. */
        struct Geometry
        {
            SampleData::Ptr sample;
            double ratio = 1.0, bpm = 120.0;
            int length = 0;
            double startS = 0, endS = 0, fadeS = 0;
            int curve = curveLinear;
            bool valid() const { return sample != nullptr && length > 1; }
        };
        Geometry computeGeometry() const;

    private:
        enum class Handle { none, start, end, fade };

        juce::Rectangle<float> waveArea() const;
        float sampleToX (double s, const Geometry& g) const;
        double xToSample (float x, const Geometry& g) const;
        Handle handleAt (juce::Point<float> p) const;
        void setParam (const juce::String& suffix, float value);
        void gesture (const juce::String& suffix, bool begin);
        void dragTo (float x);
        void rebuildPeaks (const Geometry& g, int width);

        DovakyBeatProcessor& processor;
        const int lane;
        const juce::Colour colour;
        Handle dragging = Handle::none;

        SampleData* peaksFor = nullptr;
        int peaksWidth = 0;
        std::vector<std::pair<float, float>> peaks;   // min / max par colonne de pixels
    };

    /** Panneau "Forme du son" d'une piste : se superpose a l'interface. */
    class ShapePanel : public juce::Component, private juce::Timer
    {
    public:
        ShapePanel (DovakyBeatProcessor& p, int laneIndex);
        ~ShapePanel() override;

        std::function<void()> onClose;
        int getLane() const { return lane; }

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;   // clic hors de la carte : fermer

    private:
        void timerCallback() override;
        void updateTexts();
        juce::Rectangle<int> cardBounds() const;
        void resetShape();

        DovakyBeatProcessor& processor;
        const int lane;
        const juce::Colour colour;

        juce::Label title, info, help;
        ShapeWaveView wave;
        juce::Label curveLabel;
        std::array<juce::TextButton, numFadeCurves> curveButtons;
        juce::ToggleButton snap;
        juce::TextButton resetButton;
        IconButton play { IconButton::Icon::play, fr ("Écouter") },
                   close { IconButton::Icon::close, fr ("Fermer") };

        juce::String lastInfo;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShapePanel)
    };
}
