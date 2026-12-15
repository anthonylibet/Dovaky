#include "SoundPanel.h"
#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        const juce::Colour cardColour { 0xff1d1f27 }, blockColour { 0xff15171d }, segColour { 0xff22252e };
        constexpr int cardHeight = 330;

        juce::String msText (double ms)
        {
            return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (ms, ms < 10.0 ? 1 : 0) + " ms";
        }

        /** Les longueurs proposees (indices de "len") : celles du Simpler en notes, plus le sample entier. */
        constexpr int panelLengths[6] = { 0, 1, 3, 5, 6, fullLengthChoice };

        void segButton (juce::TextButton& b)
        {
            b.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b.setColour (juce::TextButton::textColourOffId, colours::text);
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        }
    }

    SoundPanel::SoundPanel (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex)), wave (p, laneIndex), loopView (p, laneIndex)
    {
        setWantsKeyboardFocus (true);

        typeLabel.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        addAndMakeVisible (typeLabel);

        const int modes[] = { modeShot, modeLoop, modeMidi };
        const char* modeTips[] = { "SHOT: a one-shot sound triggered by the pattern",
                                   "LOOP: a loop synced to the tempo; the grid shows its waveform, click a 1/16 to mute it",
                                   "MIDI: the notes of a MIDI clip play the sound, tuned on C (click the grid to edit them)" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = modeButtons[(size_t) i];
            b.setButtonText (laneModeName (modes[i]));
            b.setTooltip (modeTips[i]);
            segButton (b);
            b.onClick = [this, mode = modes[i]] { setMode (mode); };
            addAndMakeVisible (b);
        }
        modeMenuButton.setButtonText (juce::String::fromUTF8 ("▾"));
        modeMenuButton.setTooltip (fr ("MIDI files: edit the notes, load a .mid, import the clip selected in Ableton"));
        segButton (modeMenuButton);
        modeMenuButton.onClick = [this] { if (onModeMenu) onModeMenu (modeMenuButton); };
        addAndMakeVisible (modeMenuButton);

        prev.onClick = [this] { processor.stepSample (lane, -1); changed(); };
        next.onClick = [this] { processor.stepSample (lane, +1); changed(); };
        dice.onClick = [this] { processor.randomSample (lane); changed(); };
        play.onClick = [this] { processor.preview (lane); };
        for (auto* b : { &prev, &next, &dice, &play })
        {
            b->setOffColour (juce::Colours::transparentBlack);
            addAndMakeVisible (*b);
        }

        sampleName.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
        sampleName.setColour (juce::Label::textColourId, colours::text);
        sampleName.setMinimumHorizontalScale (0.7f);
        sampleName.getFile = [this] { return processor.getSampleFile (lane); };
        addAndMakeVisible (sampleName);

        countLabel.setFont (juce::Font (juce::FontOptions (11.5f)));
        countLabel.setColour (juce::Label::textColourId, colours::textDim);
        countLabel.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (countLabel);

        abletonLabel.setText ("ABLETON", juce::dontSendNotification);
        abletonLabel.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        abletonLabel.setColour (juce::Label::textColourId, colours::textDim);
        abletonLabel.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (abletonLabel);

        simplerButton.setButtonText ("Simpler");
        simplerButton.setTooltip (fr ("Send to Ableton: a Simpler with the original sample, set like this track"));
        samplerButton.setButtonText ("Dovaky Sampler");
        samplerButton.setTooltip (fr ("Send to Ableton: a Dovaky Sampler instead of a Simpler (the exact shape of this track, "
                                      "plus attack / decay curves, sustain and release to tweak). The Simpler is used if the plugin "
                                      "is not installed. Loops are always audio clips."));
        for (auto* b : { &simplerButton, &samplerButton })
        {
            segButton (*b);
            addAndMakeVisible (*b);
        }
        simplerButton.onClick = [this] { processor.setUseSampler (lane, false); changed(); };
        samplerButton.onClick = [this] { processor.setUseSampler (lane, true); changed(); };

        close.setOffColour (juce::Colours::transparentBlack);
        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close);

        // ---- recherche
        style.onOpen = [this] { if (onOpenStyle) onOpenStyle (style); };
        addAndMakeVisible (style);

        words.setTextToShowWhenEmpty (fr ("Words: punchy, 909…"), colours::textDim);
        words.setFont (juce::Font (juce::FontOptions (13.0f)));
        words.setIndents (10, 6);
        words.setColour (juce::TextEditor::backgroundColourId, colours::background);
        words.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        words.setColour (juce::TextEditor::textColourId, colours::text);
        words.setTooltip (fr ("Word filter: ◀ ▶ and 🎲 only pick sounds whose name or tags hold these words (Enter: a random one)"));
        words.onTextChange = [this] { processor.setFilter (lane, words.getText()); refresh(); };
        words.onReturnKey = [this] { processor.randomSample (lane); changed(); };
        words.onEscapeKey = [this] { if (onClose) onClose(); };
        addAndMakeVisible (words);

        similar.setLabel ("Similar");
        samePack.setLabel ("Same pack");
        inKey.setLabel ("In key");
        for (auto* b : { &similar, &samePack, &inKey })
        {
            b->setClickingTogglesState (true);
            addAndMakeVisible (*b);
        }
        similar.onClick = [this] { processor.setSimilar (lane, similar.getToggleState()); changed(); };
        samePack.onClick = [this] { processor.setSamePack (lane, samePack.getToggleState()); changed(); };
        inKey.onClick = [this] { processor.setTuned (lane, inKey.getToggleState()); changed(); };

        // ---- forme
        wave.setCompactMargins (true);
        addAndMakeVisible (wave);
        addChildComponent (loopView);

        snapButton.setButtonText ("Snap");
        snapButton.setTooltip (fr ("Snap: dragging End lands on note values (1/16, 1/8...). Shift does the opposite"));
        snapButton.setClickingTogglesState (true);
        snapButton.onClick = [this] { wave.setSnap (snapButton.getToggleState()); };
        resetButton.setButtonText ("Reset");
        resetButton.setTooltip (fr ("Back to the whole sample, no attack or fade"));
        resetButton.onClick = [this] { resetShape (processor, lane); wave.repaint(); };
        for (auto* b : { &snapButton, &resetButton })
        {
            b->setColour (juce::TextButton::buttonColourId, colours::panelLight);
            b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            addAndMakeVisible (*b);
        }

        setupKnob (start, "start", "Start", fr ("Where the sound starts in the sample"), [] (double v) { return msText (v); });
        setupKnob (attack, "attack", "Attack", fr ("Fade-in at the start of the sound"), [] (double v) { return msText (v); });
        setupKnob (fade, "fade", "Fade", fr ("Fade-out: part of the length taken by the fade (the Release in Gate mode)"),
                   [] (double v) { return juce::String (juce::roundToInt (v)) + " %"; });
        setupKnob (curve, "fcurve", "Curve", fr ("Shape of the fade: up = the sound holds then drops, down = it drops fast"),
                   [] (double v) { return juce::roundToInt (v) == 0 ? juce::String ("linear") : juce::String (juce::roundToInt (v)); });
        setupKnob (transpose, "pitch", "Transpose", fr ("Pitch in semitones (the Simpler's Transpose)"),
                   [] (double v) { return (v > 0 ? "+" : "") + juce::String (juce::roundToInt (v)) + " st"; });
        setupKnob (volume, "vol", "Volume", fr ("Track volume"), [] (double v) { return juce::String (v, 1) + " dB"; });

        // ---- lecture
        for (size_t i = 0; i < lengthButtons.size(); ++i)
        {
            const int choice = panelLengths[i];
            auto& b = lengthButtons[i];
            lengthChoiceOf[i] = choice;
            b.setButtonText (juce::String::fromUTF8 (lengthChoiceName (choice)));
            b.setTooltip (choice == fullLengthChoice ? juce::String ("Play the whole sample")
                                                     : "Cut the sound after a " + juce::String::fromUTF8 (lengthChoiceName (choice))
                                                           + " note (follows the tempo)");
            segButton (b);
            b.onClick = [this, choice]
            {
                wave.setParam ("len", (float) choice);
                processor.preview (lane);
                refresh();
            };
            addAndMakeVisible (b);
        }
        oneShotButton.setButtonText ("One-shot");
        oneShotButton.setTooltip (fr ("Short MIDI notes: the whole shape plays (Simpler in One-Shot mode)"));
        gateButton.setButtonText ("Gate");
        gateButton.setTooltip (fr ("Each MIDI note lasts as long as the shape: the note holds the sound "
                                   "(Simpler in Classic mode, the fade becomes its Release)"));
        for (auto* b : { &oneShotButton, &gateButton })
        {
            segButton (*b);
            addAndMakeVisible (*b);
        }
        oneShotButton.onClick = [this] { processor.setGateNotes (lane, false); changed(); };
        gateButton.onClick = [this] { processor.setGateNotes (lane, true); changed(); };

        rootButton.setButtonText (fr ("Root on C, real notes"));
        rootButton.setTooltip (fr ("Send to Ableton: the Simpler is transposed so that the sample sounds on C, "
                                   "and the MIDI notes carry the real pitch played (e.g. F1 for a bass in F). "
                                   "Uses the pitch detected in the sample."));
        rootButton.setClickingTogglesState (true);
        rootButton.setColour (juce::TextButton::buttonColourId, segColour);
        rootButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        rootButton.onClick = [this] { processor.setRootOnC (lane, rootButton.getToggleState()); changed(); };
        addAndMakeVisible (rootButton);

        infoTitle.setText ("IN ABLETON", juce::dontSendNotification);
        infoTitle.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
        infoTitle.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (infoTitle);
        info.setFont (juce::Font (juce::FontOptions (12.0f)));
        info.setColour (juce::Label::textColourId, colours::text.withAlpha (0.85f));
        info.setJustificationType (juce::Justification::topLeft);
        info.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (info);

        applyColour();
        refresh();
        startTimerHz (15);
    }

    SoundPanel::~SoundPanel()
    {
        stopTimer();
    }

    void SoundPanel::setupKnob (Knob& k, const char* suffix, const juce::String& label, const juce::String& tooltip,
                                std::function<juce::String (double)> text)
    {
        k.name.setText (label, juce::dontSendNotification);
        k.name.setFont (juce::Font (juce::FontOptions (11.0f)));
        k.name.setColour (juce::Label::textColourId, colours::textDim);
        k.name.setJustificationType (juce::Justification::centred);
        k.name.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (k.name);

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, true, 64, 14);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
        k.slider.setTooltip (tooltip);
        k.slider.setName (suffix);
        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, suffix), k.slider);
        k.slider.textFromValueFunction = std::move (text);
        k.slider.updateText();
        addAndMakeVisible (k.slider);
    }

    void SoundPanel::applyColour()
    {
        for (auto* b : { &modeButtons[0], &modeButtons[1], &modeButtons[2], &simplerButton, &samplerButton, &oneShotButton, &gateButton,
                         &snapButton, &rootButton })
            b->setColour (juce::TextButton::buttonOnColourId, colour);
        for (auto& b : lengthButtons)
            b.setColour (juce::TextButton::buttonOnColourId, colour);
        for (auto* b : { &similar, &samePack, &inKey })
        {
            b->setOnColour (colour.withAlpha (0.38f));
            b->setOffColour (segColour);
        }
        inKey.setIconColour (colour);
        play.setIconColour (colour);
        typeLabel.setColour (juce::Label::textColourId, colour);
        for (auto* k : { &start, &attack, &fade, &curve, &transpose, &volume })
            k->slider.setColour (juce::Slider::rotarySliderFillColourId, colour);
        wave.repaint();
        loopView.repaint();
        repaint();
    }

    void SoundPanel::changed()
    {
        refresh();
        if (onChanged)
            onChanged();
    }

    void SoundPanel::setMode (int mode)
    {
        if (mode == modeMidi && processor.getMidiClip (lane) == nullptr)
        {
            // Pas encore de clip : un clip vide de la longueur du motif, a remplir dans l'editeur de notes
            processor.applyMidiClip (lane, MidiClip::fromNotes ({}, processor.getLaneName (lane), processor.getPatternBars() * 4.0));
            processor.setLaneMode (lane, modeMidi);
            changed();
            if (onEditMidi)
                onEditMidi();
            return;
        }
        processor.setLaneMode (lane, mode);
        changed();
    }

    void SoundPanel::refresh()
    {
        if (const auto c = processor.getLaneColour (lane); c != colour)
        {
            colour = c;
            applyColour();
        }

        const int mode = processor.getLaneMode (lane);
        const bool loop = mode == modeLoop;
        typeLabel.setText (processor.getLaneName (lane), juce::dontSendNotification);
        const int modes[] = { modeShot, modeLoop, modeMidi };
        for (int i = 0; i < 3; ++i)
            modeButtons[(size_t) i].setToggleState (modes[i] == mode, juce::dontSendNotification);

        const auto file = processor.getSampleFile (lane);
        sampleName.setText (file == juce::File() ? fr ("No sound: use the arrows or drop a sample on the track")
                                                 : file.getFileNameWithoutExtension(),
                            juce::dontSendNotification);
        sampleName.setTooltip (file == juce::File() ? juce::String()
                                                    : file.getFullPathName() + "\n" + fr ("Pack: ") + processor.getLanePack (lane)
                                                          + "\n" + fr ("Drag the name into Ableton to drop the original sample."));
        int total = 0;
        const int index = processor.getLibraryPosition (lane, total);
        countLabel.setText (total == 0 ? (loop ? juce::String ("0 loops") : juce::String ("0 sounds"))
                                       : (index >= 0 ? juce::String (index + 1) + " / " + juce::String (total)
                                                     : juce::String (total) + (loop ? " loops" : " sounds")),
                            juce::dontSendNotification);

        const bool sampler = processor.isUseSampler (lane);
        simplerButton.setToggleState (! sampler || loop, juce::dontSendNotification);
        samplerButton.setToggleState (sampler && ! loop, juce::dontSendNotification);
        simplerButton.setEnabled (! loop);
        samplerButton.setEnabled (! loop);
        simplerButton.setButtonText (loop ? juce::String ("Audio clip") : juce::String ("Simpler"));

        // recherche
        const auto label = styleFilterLabel (processor.getStyle (lane));
        if (style.getText() != label)
            style.setText (label, juce::dontSendNotification);
        style.setTooltip (fr ("Style of this track: click to choose one or several styles"));
        if (! words.hasKeyboardFocus (false) && words.getText() != processor.getFilter (lane))
            words.setText (processor.getFilter (lane), juce::dontSendNotification);

        SampleEntry entry;
        const bool known = file != juce::File() && processor.getDatabase().getEntry (file, entry);
        const auto reference = processor.getSimilarReference (lane);
        similar.setToggleState (reference != juce::File(), juce::dontSendNotification);
        similar.setEnabled (known || reference != juce::File());
        similar.setTooltip (reference == juce::File()
            ? fr ("Similar sounds: ◀ ▶ and 🎲 pick the sounds that sound closest to this one")
            : fr ("Similar to “") + reference.getFileNameWithoutExtension() + fr ("”: click to turn off"));
        const auto pack = processor.getLanePack (lane);
        samePack.setToggleState (processor.isSamePack (lane), juce::dontSendNotification);
        samePack.setEnabled (pack.isNotEmpty() || processor.isSamePack (lane));
        samePack.setTooltip (pack.isEmpty() ? fr ("Stay in the same pack (sound outside the library: unknown pack)")
                                            : fr ("Stay in the pack “") + pack + fr ("”: ◀ ▶ and 🎲 only pick from this pack"));
        const auto tuning = processor.getTuningInfo (lane);
        inKey.setToggleState (tuning.enabled, juce::dontSendNotification);
        inKey.setEnabled (tuning.available || tuning.enabled);
        inKey.setTooltip (tuning.description.isNotEmpty() ? tuning.description
                                                          : fr ("Tune to the project key (kick, 808, tom, bass and vocal tracks)"));

        // forme (pas en mode loop : la boucle est jouee entiere, calee au tempo)
        wave.setVisible (! loop);
        loopView.setVisible (loop);
        for (juce::Component* c : { (juce::Component*) &snapButton, (juce::Component*) &resetButton,
                                    (juce::Component*) &start.slider, (juce::Component*) &start.name,
                                    (juce::Component*) &attack.slider, (juce::Component*) &attack.name,
                                    (juce::Component*) &fade.slider, (juce::Component*) &fade.name,
                                    (juce::Component*) &curve.slider, (juce::Component*) &curve.name })
            c->setVisible (! loop);
        snapButton.setToggleState (wave.isSnapping(), juce::dontSendNotification);

        const int choice = (int) std::round (processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "len"))->load());
        for (size_t i = 0; i < lengthButtons.size(); ++i)
        {
            lengthButtons[i].setToggleState (lengthChoiceOf[i] == choice, juce::dontSendNotification);
            lengthButtons[i].setVisible (! loop);
        }
        const bool gate = processor.isGateNotes (lane);
        oneShotButton.setToggleState (! gate, juce::dontSendNotification);
        gateButton.setToggleState (gate, juce::dontSendNotification);
        rootButton.setToggleState (processor.isRootOnC (lane), juce::dontSendNotification);
        for (auto* b : { &oneShotButton, &gateButton, &rootButton })
            b->setVisible (! loop);
        if (loop != loopLayout)
        {
            loopLayout = loop;
            resized();
        }

        juce::String text;
        if (loop)
        {
            const double bpm = processor.getLoopBpm (lane);
            text = bpm > 0.0 ? fr ("Loop at ") + juce::String (bpm, juce::approximatelyEqual (bpm, std::floor (bpm)) ? 0 : 1) + fr (" BPM, ")
                                   + juce::String (processor.getLoopBeats (lane)) + fr (" beats, synced to the tempo. ")
                             : fr ("No loop loaded. ");
            text << fr ("Sent as an audio clip (warped), the muted 1/16 cut out.");
        }
        else
        {
            const juce::String instrument = sampler ? "Dovaky Sampler" : "Simpler";
            text = gate ? fr ("Notes as long as the shape: ") + instrument + (sampler ? fr (" in Gate") : fr (" in Classic mode, the fade becomes the Release."))
                        : fr ("Short notes: ") + instrument + fr (" in One-Shot, the whole shape plays.");
            if (mode == modeMidi)
                text << fr (" The clip's notes play the sound.");
        }
        if (info.getText() != text)
            info.setText (text, juce::dontSendNotification);
        repaint (cardBounds());
    }

    void SoundPanel::timerCallback()
    {
        refresh();
        wave.repaint();
        loopView.refreshIfChanged();
    }

    juce::Rectangle<int> SoundPanel::cardBounds() const
    {
        return getLocalBounds().reduced (24, 0).withSizeKeepingCentre (getWidth() - 48, juce::jmin (cardHeight, getHeight() - 24));
    }

    void SoundPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colour (0xff08090c).withAlpha (0.6f));
        const auto card = cardBounds().toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillRoundedRectangle (card.translated (0.0f, 10.0f).expanded (4.0f), 16.0f);
        g.setColour (cardColour);
        g.fillRoundedRectangle (card, 12.0f);
        g.setColour (colour);
        g.drawRoundedRectangle (card.reduced (0.5f), 12.0f, 1.0f);

        // blocs et groupes de boutons
        g.setColour (blockColour);
        for (auto b : { curveBlock, playBlock, infoBlock })
            g.fillRoundedRectangle (b.toFloat(), 8.0f);
        g.setColour (segColour);
        auto seg = [&] (juce::Component& first, juce::Component& last)
        {
            g.fillRoundedRectangle (first.getBounds().getUnion (last.getBounds()).expanded (2).toFloat(), 6.0f);
        };
        seg (modeButtons[0], modeMenuButton);
        seg (prev, play);
        seg (simplerButton, samplerButton);
        if (! loopLayout)
        {
            seg (lengthButtons.front(), lengthButtons.back());
            seg (oneShotButton, gateButton);
        }

        g.setColour (colours::cellOff);
        for (auto s : separators)
            if (! s.isEmpty() && transpose.slider.isVisible())
                g.fillRect (s);
    }

    void SoundPanel::resized()
    {
        auto r = cardBounds().reduced (14, 12);

        // Ligne 1 : type, mode, parcourir, nom du son, compteur | ABLETON Simpler / Dovaky Sampler, fermer
        auto top = r.removeFromTop (30);
        close.setBounds (top.removeFromRight (30).reduced (2));
        top.removeFromRight (8);
        samplerButton.setBounds (top.removeFromRight (120).reduced (0, 3));
        simplerButton.setBounds (top.removeFromRight (82).reduced (0, 3));
        top.removeFromRight (6);
        abletonLabel.setBounds (top.removeFromRight (60));
        top.removeFromRight (14);

        typeLabel.setBounds (top.removeFromLeft (juce::jmax (60, juce::GlyphArrangement::getStringWidthInt (typeLabel.getFont(), typeLabel.getText()) + 10)));
        top.removeFromLeft (4);
        for (auto& b : modeButtons)
            b.setBounds (top.removeFromLeft (46).reduced (0, 3));
        modeMenuButton.setBounds (top.removeFromLeft (22).reduced (0, 3));
        top.removeFromLeft (14);
        for (juce::Component* b : { &prev, &next, &dice, &play })
            b->setBounds (top.removeFromLeft (26).reduced (0, 3));
        top.removeFromLeft (12);
        countLabel.setBounds (top.removeFromRight (70));
        sampleName.setBounds (top);

        // Ligne 2 : style, mots, Similar, Same pack, In key
        r.removeFromTop (8);
        auto search = r.removeFromTop (28);
        style.setBounds (search.removeFromLeft (180));
        search.removeFromLeft (8);
        inKey.setBounds (search.removeFromRight (92));
        search.removeFromRight (6);
        samePack.setBounds (search.removeFromRight (118));
        search.removeFromRight (6);
        similar.setBounds (search.removeFromRight (100));
        search.removeFromRight (8);
        words.setBounds (search);

        // Bloc de la courbe (forme d'onde, potards) | colonne de droite (longueurs, One-shot / Gate, Ableton)
        r.removeFromTop (10);
        auto right = r.removeFromRight (270);
        r.removeFromRight (10);
        curveBlock = r;
        auto c = r.reduced (8);
        auto knobs = c.removeFromBottom (68);
        c.removeFromBottom (4);
        wave.setBounds (c);
        loopView.setBounds (c);

        auto place = [&] (Knob& k, juce::Rectangle<int> area)
        {
            k.name.setBounds (area.removeFromTop (14));
            k.slider.setBounds (area);
        };
        const int kw = 62;
        for (auto* k : { &start, &attack, &fade, &curve })
            place (*k, knobs.removeFromLeft (kw));
        place (volume, knobs.removeFromRight (kw));
        separators[1] = knobs.removeFromRight (13).withSizeKeepingCentre (1, 44);
        place (transpose, knobs.removeFromRight (kw));
        separators[0] = knobs.removeFromRight (13).withSizeKeepingCentre (1, 44);
        auto buttons = knobs.withSizeKeepingCentre (juce::jmin (knobs.getWidth(), 74), 56);
        snapButton.setBounds (buttons.removeFromTop (26));
        buttons.removeFromTop (4);
        resetButton.setBounds (buttons.removeFromTop (26));

        playBlock = loopLayout ? juce::Rectangle<int>() : right.removeFromTop (78);
        auto pb = playBlock.reduced (10, 10);
        auto lengths = pb.removeFromTop (26);
        const int lw = lengths.getWidth() / (int) lengthButtons.size();
        for (auto& b : lengthButtons)
            b.setBounds (lengths.removeFromLeft (lw));
        pb.removeFromTop (6);
        auto modesRow = pb.removeFromTop (26);
        oneShotButton.setBounds (modesRow.removeFromLeft (modesRow.getWidth() / 2));
        gateButton.setBounds (modesRow);

        if (! loopLayout)
            right.removeFromTop (10);
        infoBlock = right;
        auto ib = infoBlock.reduced (12, 10);
        rootButton.setBounds (ib.removeFromBottom (28));
        ib.removeFromBottom (6);
        infoTitle.setBounds (ib.removeFromTop (16));
        ib.removeFromTop (2);
        info.setBounds (ib);
    }

    void SoundPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }

    bool SoundPanel::keyPressed (const juce::KeyPress& key)
    {
        if (key == juce::KeyPress::escapeKey)
        {
            if (onClose)
                onClose();
            return true;
        }
        return false;
    }
}
