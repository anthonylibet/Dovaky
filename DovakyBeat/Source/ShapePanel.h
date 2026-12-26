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
            double startS = 0, endS = 0, fadeS = 0, attackS = 0;
            float curve = curveLinear;
            bool valid() const { return sample != nullptr && length > 1; }
        };
        Geometry computeGeometry() const;
        void setParam (const juce::String& suffix, float value);
        /** Valeur de note (indice de "len") la plus proche d'une duree en temps. */
        static int nearestTempoChoice (double beats);
        /** Snap : la fin se cale sur les valeurs de note sans tenir Maj (Maj fait alors l'inverse). */
        void setSnap (bool on) { snap = on; }
        bool isSnapping() const { return snap; }
        /** Marges de la forme d'onde (haut : valeurs de note et etiquettes, bas : axe du temps). */
        void setCompactMargins (bool compactLayout) { compact = compactLayout; repaint(); }

    private:
        enum class Handle { none, start, end, fade, attack, curve };
        static juce::StringArray paramsFor (Handle);
        float envelopeY (double s, const Geometry& g, float top, float bottom) const;
        juce::Point<float> curveHandle (const Geometry& g) const;
        bool hasCurveHandle (const Geometry& g) const;

        juce::Rectangle<float> waveArea() const;
        float sampleToX (double s, const Geometry& g) const;
        double xToSample (float x, const Geometry& g) const;
        Handle handleAt (juce::Point<float> p) const;
        void gesture (const juce::String& suffix, bool begin);
        void dragTo (float x, bool snapToNotes);
        void rebuildPeaks (const Geometry& g, int width);

        DovakyBeatProcessor& processor;
        const int lane;
        juce::Colour colour;   // relue au dessin (couleur du type de son)
        Handle dragging = Handle::none;
        float dragStartCurve = 0.0f;
        bool snap = false, compact = false;

        juce::int64 peaksFor = 0;   // SampleData::serial
        int peaksWidth = 0;
        std::vector<std::pair<float, float>> peaks;   // min / max par colonne de pixels
    };

    /** Forme courante d'une piste (sample, debut / attaque / fondu / fin en echantillons sources). */
    ShapeWaveView::Geometry computeShapeGeometry (DovakyBeatProcessor& processor, int lane);
    /** Remet la forme d'une piste a zero (sample entier, sans attaque ni fondu). */
    void resetShape (DovakyBeatProcessor& processor, int lane);
    /** "1/16", "3/16", "1/4", "1 bar"... pour un nombre de triples-croches. */
    juce::String noteValueLabel (int thirtySeconds);

    /** Vignette a droite de chaque piste : forme d'onde du son tel qu'il sera joue.
        Un clic ouvre l'editeur de forme. */
    class WaveThumbnail : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        WaveThumbnail (DovakyBeatProcessor& p, int laneIndex);

        std::function<void()> onClick;
        /** Fichier a glisser hors du plugin (vers Ableton) quand on tire la vignette ; vide = pas de glisser. */
        std::function<juce::File()> getDragFile;
        /** Infobulle fixe (vue compacte) ; vide : celle qui decrit la forme ou la boucle. */
        void setFixedTooltip (const juce::String& tip) { fixedTooltip = tip; lastKey = {}; refreshIfChanged(); }
        void refreshIfChanged();   // a appeler regulierement : ne redessine que si le son ou sa forme changent

        void paint (juce::Graphics&) override;
        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit (const juce::MouseEvent&) override { repaint(); }
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void resized() override { peaksWidth = 0; }

    private:
        DovakyBeatProcessor& processor;
        const int lane;
        juce::Colour colour;   // relue au dessin (couleur du type de son)
        bool dragging = false;
        juce::String fixedTooltip;

        juce::String lastKey;
        juce::int64 peaksFor = 0;   // SampleData::serial
        int peaksWidth = 0;
        std::vector<std::pair<float, float>> peaks;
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

        DovakyBeatProcessor& processor;
        const int lane;
        const juce::Colour colour;

        juce::Label title, info, help;
        ShapeWaveView wave;
        juce::Label lengthLabel;
        std::array<juce::TextButton, numLengthChoices> lengthButtons;
        std::array<int, numLengthChoices> lengthChoiceOf {};
        juce::TextButton resetButton;
        juce::Label exportLabel, exportInfo;
        juce::TextButton gateButton, rootButton, samplerButton;   // reglages de l'export Ableton
        IconButton play { IconButton::Icon::play, "Listen" },
                   close { IconButton::Icon::close, "Close" };

        juce::String lastInfo;
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ShapePanel)
    };
}
