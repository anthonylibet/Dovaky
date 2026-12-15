#pragma once

#include "PluginProcessor.h"
#include "Look.h"
#include "ShapePanel.h"
#include "StylePicker.h"

namespace dovaky
{
    /** Vue compacte : le panneau du son d'une piste, centre au-dessus de l'interface (clic sur la vignette).
        Un Dovaky Sampler simplifie, limite a ce que le Simpler sait refaire : mode de la piste, recherche du son
        (style, mots, similaires, meme pack, tonalite), forme (courbe + potards), hauteur, volume, longueur,
        One-shot / Gate et instrument dans Ableton. Les boutons allumes prennent la couleur de la piste. */
    class SoundPanel : public juce::Component, private juce::Timer
    {
    public:
        SoundPanel (DovakyBeatProcessor& p, int laneIndex);
        ~SoundPanel() override;

        std::function<void()> onClose;
        std::function<void()> onChanged;                           // le son ou un reglage de la piste a change
        std::function<void (juce::Component& anchor)> onOpenStyle; // panneau des styles de la piste
        std::function<void (juce::Component& target)> onModeMenu;  // menu du mode (fichiers MIDI, clip d'Ableton)
        std::function<void()> onEditMidi;                          // editeur de notes de la piste

        int getLane() const { return lane; }
        juce::Rectangle<int> cardBounds() const;
        /** Relit l'etat de la piste (son, mode, boutons, textes). */
        void refresh();

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;   // clic hors de la carte : fermer
        bool keyPressed (const juce::KeyPress&) override;    // Echap : fermer

    private:
        struct Knob
        {
            juce::Label name;
            juce::Slider slider;
            std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
        };

        void timerCallback() override;
        void applyColour();
        void setMode (int mode);
        void setupKnob (Knob&, const char* suffix, const juce::String& label, const juce::String& tooltip,
                        std::function<juce::String (double)> text);
        void changed();

        DovakyBeatProcessor& processor;
        const int lane;
        juce::Colour colour;

        // en-tete
        juce::Label typeLabel, countLabel, abletonLabel;
        std::array<juce::TextButton, 3> modeButtons;   // SHOT / LOOP / MIDI
        juce::TextButton modeMenuButton;
        IconButton prev { IconButton::Icon::previous, "Previous sample" },
                   next { IconButton::Icon::next, "Next sample" },
                   dice { IconButton::Icon::dice, "Random sample (in this style)" },
                   play { IconButton::Icon::play, "Listen" },
                   close { IconButton::Icon::close, "Close (Esc)" };
        FileDragLabel sampleName;
        juce::TextButton simplerButton, samplerButton;

        // recherche
        StyleBox style;
        juce::TextEditor words;
        IconButton similar { IconButton::Icon::similar, "Similar sounds" },
                   samePack { IconButton::Icon::pack, "Stay in the same pack" },
                   inKey { IconButton::Icon::tune, "Tune to the project key" };

        // forme
        ShapeWaveView wave;
        WaveThumbnail loopView;   // en mode loop : la boucle (la forme ne s'applique pas)
        juce::TextButton snapButton, resetButton;
        Knob start, attack, fade, curve, transpose, volume;
        juce::Rectangle<int> curveBlock, playBlock, infoBlock;
        juce::Rectangle<int> separators[2];

        // lecture
        std::array<juce::TextButton, 6> lengthButtons;
        std::array<int, 6> lengthChoiceOf {};
        juce::TextButton oneShotButton, gateButton, rootButton;
        juce::Label infoTitle, info;
        bool loopLayout = false;   // mode loop : ni longueur, ni One-shot / Gate

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SoundPanel)
    };
}
