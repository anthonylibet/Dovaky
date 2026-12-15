#pragma once

#include "SamplerProcessor.h"
#include "../Look.h"
#include "../StylePicker.h"

namespace dovaky::sampler
{
    /** Forme d'onde haute definition du son et son enveloppe, qu'on regle directement sur la courbe :
        debut, attaque, decay / sustain, fin (duree) puis release, et en mode Gate le relachement d'une note d'exemple.
        Les losanges se tirent vers le haut / le bas pour courber chaque segment (double-clic : droit).
        Molette : zoom (autour de la souris) ; Maj + molette : defiler. Aimant : debut et fin sur un passage a zero. */
    class EnvelopeView : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit EnvelopeView (SamplerProcessor& p);

        enum class Handle { none, start, attack, attackCurve, decay, decayCurve, end, noteOff, release, releaseCurve,
                            pitchAmount, pitchTime, pitchCurve };

        /** Ce qui est dessine : la note racine jouee depuis le debut du son. Temps "entendu" = echantillons
            apres le debut, a la vitesse de la note ; positions "source" = echantillons du sample. */
        struct Geometry
        {
            juce::Rectangle<float> area;
            double total = 1.0;          // echantillons source de la vue d'ensemble (depuis le debut du sample)
            double viewStart = 0.0, viewLength = 1.0;   // partie affichee (zoom), en echantillons source
            double rate = 44100.0;       // frequence du sample (le temps entendu est compte a cette frequence)
            double increment = 1.0;      // echantillons source par echantillon entendu
            double start = 0.0;          // debut du son (source)
            double attackEnd = 0.0, decayEnd = 0.0;   // entendu
            double end = 0.0;            // fin de la duree (entendu), ou fin du sample
            bool hasLength = false;      // duree reglee (sinon le son va jusqu'au bout du sample)
            double noteOff = -1.0;       // mode Gate : relachement de la note d'exemple (entendu)
            double releaseStart = -1.0, releaseEnd = -1.0;   // le release (entendu) : fin de la duree ou de la note
            float sustain = 1.0f;
            // Enveloppe de hauteur : le debut du son est lu plus vite / plus lentement. warp[k] = temps "a vitesse
            // normale" ecoule apres k pas de warpLength / (taille - 1) echantillons entendus.
            std::vector<double> warp;
            double warpLength = 0.0;
            // Vue Pitch : notes MIDI affichees, hauteur de base entendue (sans l'enveloppe) et note racine
            float pitchLow = 36.0f, pitchHigh = 60.0f, basePitch = 48.0f, rootNote = 60.0f;

            double warped (double heard) const;
            double unwarped (double w) const;
            double sourceForHeard (double heard) const { return start + warped (heard) * increment; }
            double heardForSource (double pos) const { return unwarped ((pos - start) / increment); }
            float xForSource (double pos) const { return area.getX() + (float) ((pos - viewStart) / viewLength) * area.getWidth(); }
            float xForHeard (double heard) const { return xForSource (sourceForHeard (heard)); }
            double sourceAt (float x) const { return viewStart + (x - area.getX()) / juce::jmax (1.0f, area.getWidth()) * viewLength; }
            double heardAt (float x) const { return heardForSource (sourceAt (x)); }
            float yFor (float gain) const { return area.getBottom() - gain * area.getHeight(); }
            float gainAt (float y) const { return juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight())); }
            float yForNote (float note) const { return area.getBottom() - (note - pitchLow) / juce::jmax (0.01f, pitchHigh - pitchLow) * area.getHeight(); }
            float noteAt (float y) const { return pitchLow + (area.getBottom() - y) / juce::jmax (1.0f, area.getHeight()) * (pitchHigh - pitchLow); }
        };
        Geometry computeGeometry() const;
        /** Gain de l'enveloppe "entendu" echantillons apres le debut (release compris). */
        float envelopeAt (const Geometry&, double heard) const;
        juce::Point<float> handlePosition (const Geometry&, Handle) const;
        Handle handleAt (juce::Point<float>) const;
        bool isAvailable (const Geometry&, Handle) const;

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        /** Glisser une poignee jusqu'a un point (aussi pour les tests). */
        void dragHandleTo (Handle, juce::Point<float>, bool snap = false);
        /** Zoom : facteur > 1 rapproche, autour de x (pixels de la vue). */
        void zoomBy (double factor, float x);
        void scrollBy (double fraction);   // fraction de la largeur affichee
        void zoomToFit() { zoomStart = zoomLength = 0.0; fit.setEnabled (false); repaint(); }
        bool isZoomed() const { return zoomLength > 0.0; }
        /** Le debut sur le passage a zero le plus proche (quand l'aimant s'allume). */
        void snapStartToZero();
        /** Apres un changement du processeur : aimant, couleur ; un autre son revient a la vue d'ensemble. */
        void refreshButtons();
        /** Vue Pitch : la hauteur du sample au fil du temps et l'enveloppe de hauteur (sinon : volume). */
        void setPitchView (bool on);
        bool isPitchView() const { return pitchView; }
        /** Hauteur du sample (calculee une fois par son). */
        const std::vector<PitchPoint>& pitchTrack() const;

    private:
        struct Peaks
        {
            const SampleData* sample = nullptr;
            double from = 0.0, length = 0.0;
            int columns = 0;
            float displayGain = 1.0f;
            std::vector<float> mins, maxs, rms;
        };
        void configureVoice() const;
        void updatePeaks (const SampleData&, double from, double length, int columns) const;
        void paintWave (juce::Graphics&, const Geometry&, const SampleData&, float scale) const;
        void paintPitch (juce::Graphics&, const Geometry&) const;
        void paintHandles (juce::Graphics&, const Geometry&, std::initializer_list<Handle> points, std::initializer_list<Handle> curves) const;
        void setParam (const char* id, float value);
        float param (const char* id) const;
        juce::String describe (Handle) const;
        static const char* curveParam (Handle);
        double snapSource (double sourcePos) const;

        SamplerProcessor& processor;
        mutable Voice voice;                 // la note racine, configuree comme le moteur
        mutable Peaks peaks;
        Handle hover = Handle::none, dragging = Handle::none;
        double frozenTotal = 0.0;            // la vue ne bouge pas pendant un reglage
        double zoomStart = 0.0, zoomLength = 0.0;   // zoom (echantillons source) ; longueur 0 : tout le son
        const SampleData* shownSample = nullptr;
        bool pitchView = false;
        float frozenPitchLow = 0.0f, frozenPitchHigh = 0.0f;   // l'echelle des notes ne bouge pas pendant un reglage
        mutable std::vector<PitchPoint> track;
        mutable const SampleData* trackedSample = nullptr;
        double noteOffMs = -1.0;             // mode Gate : note d'exemple (ms ; < 0 : automatique)
        float curveAtDown = 0.0f;
        juce::String dragText;
        juce::TextButton zoomOut { "-" }, zoomIn { "+" }, fit { "Fit" }, zeroSnap { "Zero" }, ampButton { "Amp" }, pitchButton { "Pitch" };
    };

    /** Petit potard : nom au-dessus, valeur en dessous, relie a un parametre. */
    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    class SamplerEditor : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer,
                          private juce::ChangeListener
    {
    public:
        explicit SamplerEditor (SamplerProcessor&);
        ~SamplerEditor() override;

        void paint (juce::Graphics&) override;
        void paintOverChildren (juce::Graphics&) override;
        void resized() override;

        bool isInterestedInFileDrag (const juce::StringArray& files) override;
        void filesDropped (const juce::StringArray& files, int, int) override;
        void fileDragEnter (const juce::StringArray&, int, int) override { dragHover = true; repaint(); }
        void fileDragExit (const juce::StringArray&) override { dragHover = false; repaint(); }

        /** Tout ce qui vient de la bibliotheque (nom, position, styles, boutons) : apres un changement. */
        void refreshBrowser();
        EnvelopeView& getEnvelope() { return envelope; }

    private:
        void timerCallback() override;
        void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshBrowser(); }
        void addKnob (const char* id, const char* name, const char* tooltip);
        /** Les potards et boutons suivent le son edite (A ou B). */
        void switchLayer (int layer);
        void setLayerOn (bool on);
        Knob& knob (const char* id) { return knobs[id]; }
        void setChoice (const char* id, int index);
        void refreshControls();
        void applyColour();
        void openStylePicker();
        void openFilter();
        void layoutKnobs (juce::Rectangle<int>& row, const juce::String& title, std::initializer_list<const char*> ids,
                          int extraWidth = 0);

        SamplerProcessor& processor;
        DovakyLook look;
        juce::TooltipWindow tooltips { this, 600 };

        juce::Label title, position, status, lengthLabel;
        FileDragLabel soundName;
        juce::ComboBox category, recent;
        StyleBox style;
        IconButton prev { IconButton::Icon::previous, "Previous sound" },
                   next { IconButton::Icon::next, "Next sound" },
                   dice { IconButton::Icon::dice, "Random sound (in this style)" },
                   play { IconButton::Icon::play, "Listen (root note)" },
                   samePack { IconButton::Icon::pack, "Stay in the same pack" },
                   similar { IconButton::Icon::similar, "Similar sounds" },
                   filterButton { IconButton::Icon::filter, "Word filter" },
                   star { IconButton::Icon::star, "Keep this sound in the favourites" },
                   favouritesButton { IconButton::Icon::favourites, "Favourites only" };
        juce::TextButton rootOnC { "On C" }, loadButton { juce::String::fromUTF8 ("Load…") };
        EnvelopeView envelope;
        std::map<juce::String, Knob> knobs;
        std::array<juce::TextButton, numLengthChoices> lengthButtons;
        juce::TextButton oneShot { "One-shot" }, gate { "Gate" }, mono { "Mono" }, poly { "Poly" };
        juce::TextButton layerA { "A" }, layerB { "B" }, layerOn { "Layer B" };
        juce::TextButton preFilter { "Pre" }, postFilter { "Post" }, partsOn { "On" };
        juce::MidiKeyboardComponent keyboard;
        std::unique_ptr<juce::FileChooser> chooser;

        struct Group
        {
            juce::Rectangle<int> area;
            juce::String title;
        };
        std::vector<Group> knobGroups;
        bool dragHover = false;
        juce::Colour shownColour;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SamplerEditor)
    };
}
