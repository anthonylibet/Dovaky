#include "SamplerEditor.h"

namespace dovaky::sampler
{
    using namespace juce;

    namespace
    {
        constexpr int knobWidth = 70, knobHeight = 92, sectionTitle = 18, pad = 8;

        String noSampleText() { return String::fromUTF8 ("Glisse un son ici (ou Load sample…)"); }
    }

    // ---------------------------------------------------------------- forme d'onde + enveloppe

    void EnvelopeView::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 6.0f);

        const auto sample = processor.getSample();
        const auto accent = processor.getColour();
        if (sample == nullptr || sample->buffer.getNumSamples() < 2)
        {
            g.setColour (colours::textDim);
            g.setFont (FontOptions (15.0f));
            g.drawText (noSampleText(), getLocalBounds(), Justification::centred);
            return;
        }

        const auto area = r.reduced (8.0f, 10.0f);
        const int sampleLength = sample->buffer.getNumSamples();
        const int channels = sample->buffer.getNumChannels();
        const float midY = area.getCentreY(), halfH = area.getHeight() * 0.5f;

        // L'enveloppe telle qu'elle joue la note racine (meme calcul que le moteur).
        const auto s = processor.currentSettings();
        Voice v;
        Engine::configure (v, s.rootNote, 1.0f, sample, s, processor.getBpm(), sample->sampleRate);
        auto envelopeAt = [&] (double pos) -> float
        {
            if (pos < v.shape.start)
                return 0.0f;
            const int at = (int) ((pos - v.shape.start) / v.increment);
            return jmax (0.0f, v.shapeGain (at));
        };

        // Vue zoomee sur ce qu'on entend (plus un peu de marge), pour voir l'enveloppe d'un son raccourci.
        double heardEnd = sampleLength;
        for (int step = jmax (64, sampleLength / 2000), at = 0;; at += step)
        {
            if (v.shapeGain (at) < 0.0f)
            {
                heardEnd = jmin ((double) sampleLength, v.shape.start + at * v.increment);
                break;
            }
            if (v.shape.start + at * v.increment >= sampleLength)
                break;
        }
        const int total = jmin (sampleLength, jmax ((int) (heardEnd * 1.2), (int) (sample->sampleRate * 0.05)));
        auto xFor = [&] (double pos) { return area.getX() + (float) (pos / (double) total) * area.getWidth(); };

        // Forme d'onde : brute en sourdine, telle qu'on l'entend par-dessus.
        const int columns = jmax (1, (int) area.getWidth());
        Path raw, heard;
        for (int c = 0; c < columns; ++c)
        {
            const int from = (int) ((double) c / columns * total);
            const int to = jmin (total, jmax (from + 1, (int) ((double) (c + 1) / columns * total)));
            float peak = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                peak = jmax (peak, sample->buffer.getMagnitude (ch, from, to - from));
            peak = jmin (1.0f, peak);
            const float x = area.getX() + (float) c;
            const float env = envelopeAt ((from + to) * 0.5);
            raw.addRectangle (x, midY - peak * halfH, 1.0f, jmax (1.0f, 2.0f * peak * halfH));
            if (env > 0.0f)
                heard.addRectangle (x, midY - peak * env * halfH, 1.0f, jmax (1.0f, 2.0f * peak * env * halfH));
        }
        g.setColour (colours::cellOffAlt);
        g.fillPath (raw);
        g.setColour (accent.withAlpha (0.75f));
        g.fillPath (heard);

        // Courbe de l'enveloppe.
        Path curve;
        bool started = false;
        for (int c = 0; c <= columns; ++c)
        {
            const double pos = (double) c / columns * total;
            if (pos < v.shape.start)
                continue;
            const float y = area.getBottom() - envelopeAt (pos) * area.getHeight();
            const float x = area.getX() + (float) c;
            if (! started) { curve.startNewSubPath (x, area.getBottom()); started = true; }
            curve.lineTo (x, y);
        }
        g.setColour (colours::text.withAlpha (0.9f));
        g.strokePath (curve, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));

        // Debut du son.
        const float startX = xFor (v.shape.start);
        g.setColour (accent);
        g.fillRect (startX - 1.0f, area.getY(), 2.0f, area.getHeight());

        // Mode Gate : le sustain tient tant que la note est tenue.
        g.setFont (FontOptions (12.0f));
        g.setColour (colours::textDim);
        String info = s.gate ? String::fromUTF8 ("Gate : relâcher la note coupe le son (release ")
                                   + String (s.releaseMs, s.releaseMs < 10 ? 1 : 0) + " ms)"
                             : String ("One-shot : le son joue sa forme en entier");
        info << "   " << String (total / sample->sampleRate, 2) << " / " << String (sample->lengthSeconds(), 2) << " s";
        g.drawText (info, getLocalBounds().reduced (10, 6), Justification::topRight);

        // Voix qui jouent.
        g.setColour (colours::text);
        for (auto pos : processor.playPositions())
            if (pos >= 0.0 && pos < total)
                g.fillRect (xFor (pos) - 0.5f, area.getY(), 1.5f, area.getHeight());
    }

    void EnvelopeView::mouseDown (const MouseEvent&)
    {
        processor.previewNote (processor.currentSettings().rootNote);
    }

    // ---------------------------------------------------------------- editeur

    SamplerEditor::SamplerEditor (SamplerProcessor& p)
        : AudioProcessorEditor (p), processor (p), envelope (p),
          keyboard (p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&look);

        title.setText ("DOVAKY SAMPLER", dontSendNotification);
        title.setFont (FontOptions (20.0f, Font::bold));
        title.setColour (Label::textColourId, colours::text);
        addAndMakeVisible (title);

        soundName.setFont (FontOptions (15.0f));
        soundName.setColour (Label::textColourId, colours::text);
        addAndMakeVisible (soundName);
        status.setFont (FontOptions (12.0f));
        status.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (status);

        loadButton.onClick = [this]
        {
            chooser = std::make_unique<FileChooser> ("Charger un son", processor.getSampleFile(),
                                                     "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                  [this] (const FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          processor.loadSampleFile (fc.getResult());
                                      refresh();
                                  });
        };
        addAndMakeVisible (loadButton);
        play.onClick = [this] { processor.previewNote (processor.currentSettings().rootNote); };
        addAndMakeVisible (play);
        addAndMakeVisible (envelope);
        help.setText (String::fromUTF8 ("Glisse un son sur la fenêtre pour le charger.\nClique la forme d'onde pour écouter la note racine.\n"
                                        "Le son est enregistré dans le projet."), dontSendNotification);
        help.setFont (FontOptions (12.0f));
        help.setColour (Label::textColourId, colours::textDim);
        help.setJustificationType (Justification::centredLeft);
        addAndMakeVisible (help);

        addKnob (ids::start, "Start", "Debut du son dans le sample (ms)");
        addKnob (ids::root, "Root", "Note qui joue le sample a sa hauteur d'origine");
        addKnob (ids::transpose, "Transpose", "Demi-tons");
        addKnob (ids::fine, "Fine", "Centiemes de demi-ton");
        addKnob (ids::attack, "Attack", "Montee du son au debut de la note (ms)");
        addKnob (ids::attackCurve, "Curve", "Courbe de l'attaque : a gauche demarre doucement, a droite monte tout de suite");
        addKnob (ids::decay, "Decay", "Apres l'attaque : descente vers le sustain (ms)");
        addKnob (ids::decayCurve, "Curve", "Courbe du decay");
        addKnob (ids::sustain, "Sustain", "Niveau tenu apres le decay");
        addKnob (ids::lengthMs, "Free ms", "Duree du son quand Length est sur Free");
        addKnob (ids::fade, "Fade", "Fondu de fin (part de la duree)");
        addKnob (ids::fadeCurve, "Curve", "Courbe du fondu de fin");
        addKnob (ids::release, "Release", "Mode Gate : fondu apres le relachement de la note (ms)");
        addKnob (ids::releaseCurve, "Curve", "Courbe du release");
        addKnob (ids::volume, "Volume", "Volume (dB)");
        addKnob (ids::velocity, "Velocity", "Part du volume qui suit la velocite");

        if (auto* param = dynamic_cast<AudioParameterChoice*> (processor.apvts.getParameter (ids::length)))
            lengthBox.addItemList (param->choices, 1);
        lengthBox.setTooltip ("Duree du son : en temps (suit le tempo), Full (tout le sample) ou Free (en ms)");
        lengthAttachment = std::make_unique<AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, ids::length, lengthBox);
        addAndMakeVisible (lengthBox);

        auto setupToggle = [this] (TextButton& b, const char* id, int index, const char* tip)
        {
            b.setClickingTogglesState (false);
            b.setTooltip (String::fromUTF8 (tip));
            b.onClick = [this, id, index] { setChoice (id, index); };
            addAndMakeVisible (b);
        };
        setupToggle (oneShot, ids::mode, 0, "Le son joue sa forme en entier, quelle que soit la duree de la note");
        setupToggle (gate, ids::mode, 1, "La fin de la note MIDI coupe le son (avec le release)");
        setupToggle (mono, ids::voices, 0, "Chaque note coupe la precedente (comme une piste de Dovaky Beat)");
        setupToggle (poly, ids::voices, 1, "Plusieurs notes en meme temps (accords)");

        keyboard.setAvailableRange (36, 96);   // C1 a C6, sans defilement
        keyboard.setScrollButtonsVisible (false);
        keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, processor.getColour().withAlpha (0.7f));
        keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, processor.getColour().withAlpha (0.25f));
        addAndMakeVisible (keyboard);

        setSize (900, 600);
        refresh();
        startTimerHz (30);
    }

    SamplerEditor::~SamplerEditor()
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void SamplerEditor::addKnob (const char* id, const char* name, const char* tooltip)
    {
        auto& k = knobs[id];
        k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, knobWidth, 16);
        k.slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        k.slider.setTooltip (String::fromUTF8 (tooltip));
        k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, k.slider);
        k.label.setText (name, dontSendNotification);
        k.label.setJustificationType (Justification::centred);
        k.label.setFont (FontOptions (12.0f));
        k.label.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }

    Knob& SamplerEditor::knob (const char* id) { return knobs[id]; }

    void SamplerEditor::setChoice (const char* id, int index)
    {
        if (auto* param = processor.apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
            param->endChangeGesture();
        }
        refresh();
    }

    void SamplerEditor::refresh()
    {
        const auto name = processor.getSoundName();
        soundName.setText (name.isEmpty() ? String::fromUTF8 ("Aucun son") : name, dontSendNotification);
        status.setText (processor.getStatus(), dontSendNotification);

        const auto s = processor.currentSettings();
        oneShot.setToggleState (! s.gate, dontSendNotification);
        gate.setToggleState (s.gate, dontSendNotification);
        mono.setToggleState (! s.poly, dontSendNotification);
        poly.setToggleState (s.poly, dontSendNotification);

        // Free ms ne sert qu'en Length = Free ; Release qu'en Gate.
        const bool free = (int) processor.apvts.getRawParameterValue (ids::length)->load() == freeLengthChoice;
        knob (ids::lengthMs).slider.setEnabled (free);
        knob (ids::release).slider.setEnabled (s.gate);
        knob (ids::releaseCurve).slider.setEnabled (s.gate);

        const auto colour = processor.getColour();
        if (colour != shownColour)
        {
            shownColour = colour;
            for (auto& [id, k] : knobs)
                k.slider.setColour (Slider::rotarySliderFillColourId, colour);
            for (auto* b : { &oneShot, &gate, &mono, &poly })
                b->setColour (TextButton::buttonOnColourId, colour);
            keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, colour.withAlpha (0.7f));
            repaint();
        }
    }

    void SamplerEditor::timerCallback()
    {
        refresh();
        envelope.repaint();
    }

    void SamplerEditor::paint (Graphics& g)
    {
        g.fillAll (colours::background);
        g.setColour (processor.getColour());
        g.fillRect (0, 0, getWidth(), 3);

        for (auto& section : sections)
        {
            g.setColour (colours::panel);
            g.fillRoundedRectangle (section.area.toFloat(), 6.0f);
            g.setColour (colours::textDim);
            g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (section.title, section.area.withHeight (sectionTitle).reduced (pad, 0).translated (0, 3),
                        Justification::centredLeft);
        }
    }

    void SamplerEditor::paintOverChildren (Graphics& g)
    {
        if (! dragHover)
            return;
        g.setColour (processor.getColour().withAlpha (0.15f));
        g.fillRect (getLocalBounds());
        g.setColour (processor.getColour());
        g.drawRect (getLocalBounds(), 2);
    }

    void SamplerEditor::layoutSection (Rectangle<int> area, const String& sectionName, std::initializer_list<const char*> ids)
    {
        sections.push_back ({ area, sectionName });
        auto inner = area.reduced (pad / 2, 0).withTrimmedTop (sectionTitle);
        for (auto* id : ids)
        {
            if (String (id) == ids::length)
            {
                auto cell = inner.removeFromLeft (110);
                lengthBox.setBounds (cell.withSizeKeepingCentre (100, 26).translated (0, -6));
                continue;
            }
            auto cell = inner.removeFromLeft (knobWidth);
            auto& k = knob (id);
            k.label.setBounds (cell.removeFromTop (16));
            k.slider.setBounds (cell.reduced (2, 0));
        }
    }

    void SamplerEditor::resized()
    {
        sections.clear();
        auto r = getLocalBounds().reduced (12);
        r.removeFromTop (3);

        auto header = r.removeFromTop (44);
        title.setBounds (header.removeFromLeft (190).withTrimmedBottom (14));
        play.setBounds (header.removeFromRight (36).withSizeKeepingCentre (32, 32));
        header.removeFromRight (6);
        loadButton.setBounds (header.removeFromRight (130).withSizeKeepingCentre (130, 30));
        header.removeFromRight (10);
        soundName.setBounds (header.removeFromTop (24));
        status.setBounds (header);

        r.removeFromTop (6);
        envelope.setBounds (r.removeFromTop (170));
        r.removeFromTop (8);

        auto widthFor = [] (int knobsCount, int extra = 0) { return knobsCount * knobWidth + extra + pad; };

        auto row1 = r.removeFromTop (knobHeight + sectionTitle);
        layoutSection (row1.removeFromLeft (widthFor (4)), "SAMPLE", { ids::start, ids::root, ids::transpose, ids::fine });
        row1.removeFromLeft (8);
        layoutSection (row1.removeFromLeft (widthFor (5)), "ATTACK / DECAY",
                       { ids::attack, ids::attackCurve, ids::decay, ids::decayCurve, ids::sustain });
        row1.removeFromLeft (8);
        {
            sections.push_back ({ row1, "PLAY" });
            auto inner = row1.reduced (pad).withTrimmedTop (sectionTitle - 2);
            auto line1 = inner.removeFromTop (inner.getHeight() / 2).reduced (0, 6);
            oneShot.setBounds (line1.removeFromLeft (line1.getWidth() / 2).reduced (2, 0));
            gate.setBounds (line1.reduced (2, 0));
            auto line2 = inner.reduced (0, 6);
            mono.setBounds (line2.removeFromLeft (line2.getWidth() / 2).reduced (2, 0));
            poly.setBounds (line2.reduced (2, 0));
        }

        r.removeFromTop (8);
        auto row2 = r.removeFromTop (knobHeight + sectionTitle);
        layoutSection (row2.removeFromLeft (widthFor (3, 110)), "LENGTH", { ids::length, ids::lengthMs, ids::fade, ids::fadeCurve });
        row2.removeFromLeft (8);
        layoutSection (row2.removeFromLeft (widthFor (2)), "RELEASE (GATE)", { ids::release, ids::releaseCurve });
        row2.removeFromLeft (8);
        layoutSection (row2.removeFromLeft (widthFor (2)), "OUTPUT", { ids::volume, ids::velocity });
        help.setBounds (row2.reduced (14, 10));

        r.removeFromTop (10);
        keyboard.setBounds (r);
        keyboard.setKeyWidth (jmax (10.0f, (float) r.getWidth() / 36.0f));   // 36 touches blanches : C1 a C6
    }

    bool SamplerEditor::isInterestedInFileDrag (const StringArray& files)
    {
        for (auto& f : files)
            if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"))
                return true;
        return false;
    }

    void SamplerEditor::filesDropped (const StringArray& files, int, int)
    {
        dragHover = false;
        for (auto& f : files)
            if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg") && processor.loadSampleFile (File (f)))
                break;
        refresh();
        repaint();
    }
}
