#include "FxPanel.h"
#include "SampleClassifier.h"

namespace dovaky
{
    juce::Colour fxColour (int type)
    {
        static const juce::Colour c[numFxTypes] = { juce::Colour (0xff5ec8ff), juce::Colour (0xffffb15e), juce::Colour (0xffff6b81) };
        return c[juce::jlimit (0, numFxTypes - 1, type)];
    }

    namespace
    {
        juce::String barsText (double beats)
        {
            const double bars = beats / 4.0;
            const auto n = std::abs (bars - std::round (bars)) < 0.05 ? juce::String ((int) std::round (bars)) : juce::String (bars, 1);
            return n + (n == "1" ? " bar" : " bars");
        }

        /** "bar 5, beat 1" (+ ".3" pour un 1/16 entre deux temps). */
        juce::String positionText (int step)
        {
            juce::String s = "bar " + juce::String (step / stepsPerBar + 1) + ", beat " + juce::String ((step % stepsPerBar) / 4 + 1);
            if (step % 4 != 0)
                s << "." << (step % 4 + 1);
            return s;
        }
    }

    //==============================================================================
    FxTimeline::FxTimeline (DovakyBeatProcessor& p, int slotIndex) : processor (p), slot (slotIndex)
    {
        setRepaintsOnMouseActivity (false);
        setTooltip (fxAlignsOnEnd (fxSlotType (slot)) ? "Click where the riser must land (snaps to the beat, Shift = 1/16)"
                                         : "Click where it starts (snaps to the beat, Shift = 1/16)");
    }

    const std::vector<float>& FxTimeline::envelopeFor (const SampleData::Ptr& sample)
    {
        if (sample.get() == envelopeOf)
            return envelope;
        envelopeOf = sample.get();
        envelope.assign (400, 0.0f);
        if (sample == nullptr)
            return envelope;
        const auto& b = sample->buffer;
        const int n = b.getNumSamples();
        float top = 1.0e-6f;
        for (size_t i = 0; i < envelope.size(); ++i)
        {
            const int from = (int) ((juce::int64) n * (juce::int64) i / (juce::int64) envelope.size());
            const int to = (int) ((juce::int64) n * (juce::int64) (i + 1) / (juce::int64) envelope.size());
            float peak = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                if (to > from)
                    peak = juce::jmax (peak, b.getMagnitude (ch, from, to - from));
            envelope[i] = peak;
            top = juce::jmax (top, peak);
        }
        for (auto& v : envelope)
            v /= top;
        return envelope;
    }

    int FxTimeline::stepAt (float x, bool fine) const
    {
        const auto t = processor.getFxTiming (slot);
        const auto a = area();
        const int cycleSteps = juce::jmax (1, (int) std::round (t.cycle / beatsPerStep));
        const double beat = juce::jlimit (0.0, 1.0, (x - a.getX()) / (double) a.getWidth()) * t.cycle;
        int step = fine ? (int) std::round (beat / beatsPerStep) : 4 * (int) std::round (beat);
        return ((step % cycleSteps) + cycleSteps) % cycleSteps;
    }

    void FxTimeline::setFromMouse (const juce::MouseEvent& e)
    {
        const int step = stepAt ((float) e.position.x, e.mods.isShiftDown());
        if (step != processor.getFxPosition (slot))
            processor.setFxPosition (slot, step);
    }

    void FxTimeline::paint (juce::Graphics& g)
    {
        const auto colour = fxColour (fxSlotType (slot));
        const auto t = processor.getFxTiming (slot);
        const auto sample = processor.getFxSample (slot);
        const bool on = processor.isFxEnabled (slot) && sample != nullptr;
        const auto a = area();
        const double pattern = stepsForBars (processor.getPatternBars()) * beatsPerStep;
        const double cycle = juce::jmax (pattern, t.cycle);
        auto xOf = [&] (double beat) { return a.getX() + (float) (beat / cycle) * a.getWidth(); };

        g.setColour (colours::cellOff.darker (0.35f));
        g.fillRoundedRectangle (a, 5.0f);

        // Repetitions du motif (une sur deux plus claire), mesures, temps
        for (int rep = 0; rep * pattern < cycle - 1.0e-6; ++rep)
            if (rep % 2 == 1)
            {
                g.setColour (colours::cellOff.withAlpha (0.55f));
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (rep * pattern), a.getY(), xOf ((rep + 1) * pattern), a.getBottom()));
            }
        const float beatWidth = a.getWidth() / (float) cycle;
        const int totalBars = (int) std::round (cycle / 4.0);
        const int labelEvery = beatWidth * 4.0f >= 22.0f ? 1 : (beatWidth * 8.0f >= 22.0f ? 2 : 4);
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        for (int beat = 0; beat < (int) std::round (cycle); ++beat)
        {
            const float x = xOf (beat);
            const bool bar = beat % 4 == 0;
            const bool repStart = std::abs (std::fmod ((double) beat, pattern)) < 1.0e-6;
            if (beat > 0 && (bar || beatWidth >= 5.0f))
            {
                g.setColour (juce::Colours::white.withAlpha (repStart ? 0.32f : (bar ? 0.16f : 0.06f)));
                g.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            }
            if (bar && (beat / 4) % labelEvery == 0)
            {
                g.setColour (colours::textDim);
                g.drawText (juce::String (beat / 4 + 1), juce::Rectangle<float> (x + 2.0f, 0.0f, 30.0f, 13.0f), juce::Justification::centredLeft);
            }
        }
        juce::ignoreUnused (totalBars);

        if (sample != nullptr && t.length > 0.0)
        {
            // Le FX : son enveloppe, a cheval sur la fin du cycle s'il le faut
            const auto& env = envelopeFor (sample);
            const auto fill = colour.withAlpha (on ? 0.85f : 0.3f);
            const float mid = a.getCentreY(), half = a.getHeight() * 0.42f;
            juce::Path shape;
            const int x0 = (int) std::floor (a.getX()), x1 = (int) std::ceil (a.getRight());
            for (int x = x0; x < x1; ++x)
            {
                const double beat = (x + 0.5 - a.getX()) / a.getWidth() * cycle;
                double into = std::fmod (beat - t.start, cycle);
                if (into < 0.0)
                    into += cycle;
                if (into >= t.length)
                    continue;
                const auto i = juce::jlimit<size_t> (0, env.size() - 1, (size_t) (into / t.length * (double) env.size()));
                const float h = juce::jmax (1.0f, env[i] * half);
                shape.addRectangle ((float) x, mid - h, 1.0f, 2.0f * h);
            }
            g.setColour (colour.withAlpha (on ? 0.16f : 0.07f));
            const double end = t.start + t.length;
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (t.start), a.getY(), xOf (juce::jmin (end, cycle)), a.getBottom()));
            if (end > cycle)
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), a.getY(), xOf (end - cycle), a.getBottom()));
            g.setColour (fill);
            g.fillPath (shape);
        }
        else
        {
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText ("No sound: pick one with the arrows or the dice", a, juce::Justification::centred);
        }

        // Le pas choisi : arrivee du riser, debut du downlifter / de l'impact
        const int cycleSteps = juce::jmax (1, (int) std::round (cycle / beatsPerStep));
        const int step = processor.getFxPosition (slot) % cycleSteps;
        const float mx = xOf (step * beatsPerStep);
        g.setColour (on ? colour : colour.withAlpha (0.5f));
        g.fillRect (juce::Rectangle<float> (mx - 1.0f, a.getY(), 2.0f, a.getHeight()));
        juce::Path tri;
        tri.addTriangle (mx - 5.0f, a.getY(), mx + 5.0f, a.getY(), mx, a.getY() + 7.0f);
        g.fillPath (tri);

        // Tete de lecture
        if (processor.isHostPlaying())
        {
            double ph = std::fmod (processor.getPlayPosition(), cycle);
            if (ph < 0.0)
                ph += cycle;
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.fillRect (juce::Rectangle<float> (xOf (ph) - 0.75f, a.getY(), 1.5f, a.getHeight()));
        }

        g.setColour (colours::panelLight.brighter (0.2f));
        g.drawRoundedRectangle (a, 5.0f, 1.0f);
    }

    //==============================================================================
    FxPanel::FxPanel (DovakyBeatProcessor& p) : processor (p)
    {
        title.setText ("FX", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);

        help.setText (fr ("Risers, downlifters and impacts from your library, played with the beat when the host plays (space bar). "
                          "Impact and downlifter start on the chosen step, the riser lands on it: click the timeline to choose. "
                          "Drag a sound name into Ableton to drop the sample."),
                      juce::dontSendNotification);
        help.setFont (juce::Font (juce::FontOptions (12.5f)));
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        for (int s = 0; s < numFxSlots; ++s)
        {
            auto& c = slots[(size_t) s];
            const int type = fxSlotType (s);
            const auto colour = fxColour (type);

            c.power.setClickingTogglesState (true);
            c.power.setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.85f));
            c.power.setColour (juce::TextButton::textColourOnId, colours::background);
            c.power.setTooltip ("Play this FX with the beat");
            c.power.onClick = [this, s]
            {
                const bool want = slots[(size_t) s].power.getToggleState();
                if (want && processor.getFxSample (s) == nullptr)
                    processor.randomFx (s);
                processor.setFxEnabled (s, want && processor.getFxSample (s) != nullptr);
            };
            addAndMakeVisible (c.power);

            c.style.setTooltip ("Style of the sounds the arrows and the dice pick");
            c.style.onOpen = [this, s] { openStylePicker (s); };
            addAndMakeVisible (c.style);

            c.length.addItem ("Any length", 1);
            for (int i = 1; i < numFxLengthChoices; ++i)
            {
                const int bars = fxLengthBarsForChoice (i);
                c.length.addItem (juce::String::fromUTF8 ("≈ ") + juce::String (bars) + (bars == 1 ? " bar" : " bars"), i + 1);
            }
            c.length.setTooltip ("Only sounds of about this length (at the project tempo)");
            c.length.onChange = [this, s]
            {
                processor.setFxLengthChoice (s, slots[(size_t) s].length.getSelectedId() - 1);
                const auto candidates = processor.fxCandidates (s);
                if (! candidates.isEmpty() && ! candidates.contains (processor.getFxFile (s)))
                    processor.randomFx (s);
                refresh();
            };
            // Impacts : sons courts, pas de filtre de duree
            if (type != fxImpact)
                addAndMakeVisible (c.length);

            c.name.setFont (juce::Font (juce::FontOptions (13.5f)));
            c.name.setColour (juce::Label::textColourId, colours::text);
            c.name.setMinimumHorizontalScale (0.7f);
            c.name.getFile = [this, s] { return processor.getFxFile (s); };
            addAndMakeVisible (c.name);

            c.timing.setFont (juce::Font (juce::FontOptions (12.0f)));
            c.timing.setColour (juce::Label::textColourId, colours::textDim);
            c.timing.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (c.timing);

            c.previous.onClick = [this, s] { processor.stepFx (s, -1); processor.previewFx (s); };
            c.next.onClick = [this, s] { processor.stepFx (s, 1); processor.previewFx (s); };
            c.dice.onClick = [this, s] { processor.randomFx (s); processor.previewFx (s); };
            c.play.onClick = [this, s]
            {
                if (processor.isFxPreviewing (s))
                    processor.stopFx (s);
                else
                    processor.previewFx (s);
            };
            c.play.setIconColour (colour);
            for (auto* b : { &c.previous, &c.next, &c.dice, &c.play })
                addAndMakeVisible (b);

            c.volume.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            c.volume.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            c.volume.setPopupDisplayEnabled (true, true, nullptr);
            c.volume.setRange (-30.0, 6.0, 0.1);
            c.volume.setDoubleClickReturnValue (true, 0.0);
            c.volume.setColour (juce::Slider::rotarySliderFillColourId, colour);
            c.volume.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
            c.volume.setValue (processor.getFxVolumeDb (s), juce::dontSendNotification);
            c.volume.onValueChange = [this, s] { processor.setFxVolumeDb (s, (float) slots[(size_t) s].volume.getValue()); };
            c.volume.setTooltip ("Volume of this FX");
            addAndMakeVisible (c.volume);

            c.timeline = std::make_unique<FxTimeline> (processor, s);
            addAndMakeVisible (*c.timeline);
        }

        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);

        processor.addChangeListener (this);
        lastBpm = processor.getHostBpm();
        lastBars = processor.getPatternBars();
        refresh();
        startTimerHz (30);
    }

    FxPanel::~FxPanel()
    {
        processor.removeChangeListener (this);
    }

    void FxPanel::openStylePicker (int slot)
    {
        const int type = fxSlotType (slot);
        auto& db = processor.getDatabase();
        auto picker = std::make_unique<StylePicker> (db.getFxStyleFamilies (type), db.getFxFiles (type).size(),
                                                     processor.getFxStyle (slot), fxColour (type),
                                                     fr ("Style  \xc2\xb7  ") + fxSlotName (slot));
        juce::Component::SafePointer<FxPanel> safe (this);
        picker->onChange = [safe, slot] (const juce::String& filter)
        {
            if (safe != nullptr)
                safe->processor.setFxStyle (slot, filter);
        };
        picker->onClose = [safe, slot] (const juce::String&, bool changed)
        {
            if (safe == nullptr || ! changed)
                return;
            safe->processor.randomFx (slot);   // un son du (des) style(s) choisi(s)
            safe->processor.previewFx (slot);
        };
        auto* top = getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (picker), top->getLocalArea (this, slots[(size_t) slot].style.getBounds()), top);
    }

    juce::String FxPanel::timingText (int slot) const
    {
        const auto t = processor.getFxTiming (slot);
        if (processor.getFxSample (slot) == nullptr)
            return {};
        const int cycleSteps = juce::jmax (1, (int) std::round (t.cycle / beatsPerStep));
        const auto where = positionText (processor.getFxPosition (slot) % cycleSteps);
        const auto verb = fxAlignsOnEnd (fxSlotType (slot)) ? juce::String ("Lands on ") : juce::String ("Starts on ");
        return verb + where + juce::String::fromUTF8 ("  ·  ") + barsText (t.length) + " long"
             + juce::String::fromUTF8 ("  ·  once every ") + barsText (t.cycle);
    }

    void FxPanel::refresh()
    {
        for (int s = 0; s < numFxSlots; ++s)
        {
            auto& c = slots[(size_t) s];
            const bool on = processor.isFxEnabled (s);
            c.power.setToggleState (on, juce::dontSendNotification);
            c.power.setButtonText (on ? "ON" : "OFF");
            const auto file = processor.getFxFile (s);
            c.name.setText (file == juce::File() ? juce::String::fromUTF8 ("— no sound —") : file.getFileNameWithoutExtension(),
                            juce::dontSendNotification);
            c.name.setTooltip (file == juce::File() ? juce::String()
                                                    : file.getFullPathName() + fr ("\nDrag the name into Ableton to drop the sample."));
            const auto styleLabel = styleFilterLabel (processor.getFxStyle (s));
            if (c.style.getText() != styleLabel)
                c.style.setText (styleLabel, juce::dontSendNotification);
            c.length.setSelectedId (processor.getFxLengthChoice (s) + 1, juce::dontSendNotification);
            if (! c.volume.isMouseButtonDown())
                c.volume.setValue (processor.getFxVolumeDb (s), juce::dontSendNotification);
            c.timing.setText (timingText (s), juce::dontSendNotification);
            c.timeline->repaint();
        }
    }

    void FxPanel::timerCallback()
    {
        const double bpm = processor.getHostBpm();
        const int bars = processor.getPatternBars();
        if (std::abs (bpm - lastBpm) > 0.01 || bars != lastBars)
        {
            // Le tempo change la duree des FX en mesures, donc le cycle
            lastBpm = bpm;
            lastBars = bars;
            refresh();
        }
        for (int s = 0; s < numFxSlots; ++s)
        {
            auto& c = slots[(size_t) s];
            // Ecoute en cours : le bouton play devient stop
            const bool previewing = processor.isFxPreviewing (s);
            if (previewing != c.shownPreviewing)
            {
                c.shownPreviewing = previewing;
                c.play.setIcon (previewing ? IconButton::Icon::stop : IconButton::Icon::play);
                c.play.setTooltip (previewing ? "Stop" : "Listen");
            }
            if (processor.isHostPlaying())
                c.timeline->repaint();
        }
    }

    juce::Rectangle<int> FxPanel::slotBounds (int slot) const
    {
        auto r = cardBounds().reduced (22, 0);
        r.removeFromTop (84);
        const int h = (r.getHeight() - 16 - (numFxSlots - 1) * 6) / numFxSlots;
        return r.removeFromTop (h).translated (0, slot * (h + 6));
    }

    void FxPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }

    void FxPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.65f));
        auto card = cardBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (card, 12.0f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (card, 12.0f, 1.0f);

        for (int s = 0; s < numFxSlots; ++s)
        {
            const auto b = slotBounds (s).toFloat();
            const auto colour = fxColour (fxSlotType (s));
            g.setColour (colours::panelLight.withAlpha (0.55f));
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (colour);
            g.fillRoundedRectangle (b.withWidth (4.0f).reduced (0.0f, 10.0f), 2.0f);
            g.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
            g.drawText (fxSlotName (s).toUpperCase(), juce::Rectangle<float> (b.getX() + 74.0f, b.getY() + 8.0f, 120.0f, 24.0f),
                        juce::Justification::centredLeft);
            // etiquette du potard de volume
            const auto knob = slots[(size_t) s].volume.getBounds().toFloat();
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (10.0f)));
            g.drawText ("VOL", knob.withY (knob.getBottom() - 2.0f).withHeight (12.0f), juce::Justification::centred);
        }
    }

    void FxPanel::resized()
    {
        auto card = cardBounds().reduced (22, 16);
        auto top = card.removeFromTop (30);
        closeButton.setBounds (top.removeFromRight (30));
        title.setBounds (top.removeFromLeft (60));
        help.setBounds (card.removeFromTop (36).withTrimmedRight (20));

        for (int s = 0; s < numFxSlots; ++s)
        {
            auto& c = slots[(size_t) s];
            auto b = slotBounds (s).reduced (12, 7);
            b.removeFromLeft (4);
            auto left = b.removeFromLeft (420);
            b.removeFromLeft (14);

            auto line1 = left.removeFromTop (24);
            c.power.setBounds (line1.removeFromLeft (52));
            line1.removeFromLeft (130);                          // nom de l'emplacement (dessine)
            if (fxSlotType (s) != fxImpact)
            {
                c.length.setBounds (line1.removeFromRight (104));
                line1.removeFromRight (6);
            }
            c.style.setBounds (line1);

            left.removeFromTop (5);
            auto knob = left.removeFromRight (52);
            c.volume.setBounds (knob.withSizeKeepingCentre (40, 40).translated (0, -5));
            left.removeFromRight (8);
            c.name.setBounds (left.removeFromTop (20));
            left.removeFromTop (3);
            auto line3 = left.removeFromTop (26);
            for (auto* button : { &c.previous, &c.next, &c.dice })
            {
                button->setBounds (line3.removeFromLeft (26));
                line3.removeFromLeft (4);
            }
            line3.removeFromLeft (8);
            c.play.setBounds (line3.removeFromLeft (26));

            c.timing.setBounds (b.removeFromBottom (16));
            c.timeline->setBounds (b);
        }
    }
}
