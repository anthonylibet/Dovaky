#include "FxPanel.h"

namespace dovaky
{
    juce::Colour fxColour (int slot)
    {
        static const juce::Colour c[numFxTypes] = { juce::Colour (0xff5ec8ff), juce::Colour (0xffffb15e), juce::Colour (0xffff6b81) };
        return c[juce::jlimit (0, numFxTypes - 1, slot)];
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
        setTooltip (fxAlignsOnEnd (slot) ? "Click where the riser must land (snaps to the beat, Shift = 1/16)"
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
        const auto colour = fxColour (slot);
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
            g.drawText ("No sound: pick one with the arrows, the dice or the list below", a, juce::Justification::centred);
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
                          "Impact and downlifter start on the chosen step, the riser lands on it. The pattern repeats as many times "
                          "as the sound needs (once every 2, 4, 8… bars)."),
                      juce::dontSendNotification);
        help.setFont (juce::Font (juce::FontOptions (12.5f)));
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        for (int s = 0; s < numFxTypes; ++s)
        {
            auto& c = slots[(size_t) s];
            const auto colour = fxColour (s);

            c.power.setClickingTogglesState (true);
            c.power.setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.85f));
            c.power.setColour (juce::TextButton::textColourOnId, colours::background);
            c.power.setTooltip ("Play this FX with the beat");
            c.power.onClick = [this, s]
            {
                selectSlot (s);
                const bool want = slots[(size_t) s].power.getToggleState();
                if (want && processor.getFxSample (s) == nullptr)
                    processor.randomFx (s);
                processor.setFxEnabled (s, want && processor.getFxSample (s) != nullptr);
            };
            addAndMakeVisible (c.power);

            c.name.setFont (juce::Font (juce::FontOptions (13.5f)));
            c.name.setColour (juce::Label::textColourId, colours::text);
            c.name.setMinimumHorizontalScale (0.7f);
            c.name.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (c.name);

            c.timing.setFont (juce::Font (juce::FontOptions (12.0f)));
            c.timing.setColour (juce::Label::textColourId, colours::textDim);
            c.timing.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (c.timing);

            c.previous.onClick = [this, s] { selectSlot (s); processor.stepFx (s, -1); processor.previewFx (s); };
            c.next.onClick = [this, s] { selectSlot (s); processor.stepFx (s, 1); processor.previewFx (s); };
            c.dice.onClick = [this, s] { selectSlot (s); processor.randomFx (s); processor.previewFx (s); };
            c.play.onClick = [this, s] { selectSlot (s); processor.previewFx (s); };
            c.play.setIconColour (colour);
            for (auto* b : { &c.previous, &c.next, &c.dice, &c.play })
                addAndMakeVisible (b);

            c.length.addItem ("Any length", 1);
            for (int i = 1; i < numFxLengthChoices; ++i)
            {
                const int bars = fxLengthBarsForChoice (i);
                c.length.addItem (juce::String::fromUTF8 ("≈ ") + juce::String (bars) + (bars == 1 ? " bar" : " bars"), i + 1);
            }
            c.length.setTooltip ("Only sounds of about this length (at the project tempo)");
            c.length.onChange = [this, s]
            {
                selectSlot (s);
                processor.setFxLengthChoice (s, slots[(size_t) s].length.getSelectedId() - 1);
                const auto candidates = processor.fxCandidates (s);
                if (! candidates.isEmpty() && ! candidates.contains (processor.getFxFile (s)))
                    processor.randomFx (s);
                rebuildList();
                refresh();
            };
            // Impacts : sons courts, pas de filtre de duree
            if (s != fxImpact)
                addAndMakeVisible (c.length);

            c.volume.setSliderStyle (juce::Slider::LinearHorizontal);
            c.volume.setRange (-30.0, 6.0, 0.5);
            c.volume.setDoubleClickReturnValue (true, 0.0);
            c.volume.setTextBoxStyle (juce::Slider::TextBoxRight, false, 56, 18);
            c.volume.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            c.volume.setColour (juce::Slider::trackColourId, colour.withAlpha (0.7f));
            c.volume.setColour (juce::Slider::thumbColourId, colour);
            c.volume.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String (v, 1) + " dB"; };
            c.volume.setValue (processor.getFxVolumeDb (s), juce::dontSendNotification);
            c.volume.updateText();
            c.volume.onValueChange = [this, s] { processor.setFxVolumeDb (s, (float) slots[(size_t) s].volume.getValue()); };
            c.volume.setTooltip ("FX volume");
            addAndMakeVisible (c.volume);

            c.timeline = std::make_unique<FxTimeline> (processor, s);
            c.timeline->onPick = [this, s] { selectSlot (s); };
            addAndMakeVisible (*c.timeline);
        }

        listTitle.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        listTitle.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (listTitle);

        showAll.setTooltip (fr ("Also list the other FX (whooshes, sweeps, transitions…) of this length"));
        showAll.setColour (juce::ToggleButton::textColourId, colours::textDim);
        showAll.setColour (juce::ToggleButton::tickColourId, colours::accent);
        showAll.onClick = [this] { rebuildList(); };
        addAndMakeVisible (showAll);

        list.setModel (this);
        list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, colours::background.withAlpha (0.6f));
        list.setOutlineThickness (0);
        addAndMakeVisible (list);

        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);

        processor.addChangeListener (this);
        lastBpm = processor.getHostBpm();
        lastBars = processor.getPatternBars();
        refresh();
        rebuildList();
        startTimerHz (30);
    }

    FxPanel::~FxPanel()
    {
        processor.removeChangeListener (this);
        list.setModel (nullptr);
    }

    void FxPanel::selectSlot (int slot)
    {
        slot = juce::jlimit (0, numFxTypes - 1, slot);
        if (slot == selected)
            return;
        selected = slot;
        rebuildList();
        repaint();
    }

    juce::String FxPanel::timingText (int slot) const
    {
        const auto t = processor.getFxTiming (slot);
        if (processor.getFxSample (slot) == nullptr)
            return {};
        const int cycleSteps = juce::jmax (1, (int) std::round (t.cycle / beatsPerStep));
        const auto where = positionText (processor.getFxPosition (slot) % cycleSteps);
        const auto verb = fxAlignsOnEnd (slot) ? juce::String ("Lands on ") : juce::String ("Starts on ");
        return verb + where + juce::String::fromUTF8 ("  ·  ") + barsText (t.length) + " long"
             + juce::String::fromUTF8 ("  ·  once every ") + barsText (t.cycle);
    }

    void FxPanel::refresh()
    {
        for (int s = 0; s < numFxTypes; ++s)
        {
            auto& c = slots[(size_t) s];
            const bool on = processor.isFxEnabled (s);
            c.power.setToggleState (on, juce::dontSendNotification);
            c.power.setButtonText (on ? "ON" : "OFF");
            const auto file = processor.getFxFile (s);
            c.name.setText (file == juce::File() ? juce::String::fromUTF8 ("— no sound —") : file.getFileNameWithoutExtension(),
                            juce::dontSendNotification);
            c.name.setTooltip (file.getFullPathName());
            c.length.setSelectedId (processor.getFxLengthChoice (s) + 1, juce::dontSendNotification);
            if (! c.volume.isMouseButtonDown())
                c.volume.setValue (processor.getFxVolumeDb (s), juce::dontSendNotification);
            c.timing.setText (timingText (s), juce::dontSendNotification);
            c.timeline->repaint();
        }
        list.repaint();
    }

    void FxPanel::rebuildList()
    {
        rows.clear();
        const bool all = showAll.getToggleState();
        auto& db = processor.getDatabase();
        for (auto& file : processor.fxCandidates (selected, all))
        {
            Row row;
            row.file = file;
            row.name = file.getFileNameWithoutExtension();
            SampleEntry entry;
            if (db.getEntry (file, entry))
            {
                row.pack = entry.pack;
                row.seconds = entry.seconds;
            }
            row.type = all ? db.getFxType (file) : selected;
            rows.push_back (row);
        }
        const int bars = fxLengthBarsForChoice (processor.getFxLengthChoice (selected));
        juce::String text = juce::String (all ? "ALL FX" : juce::String (fxTypeName (selected)).toUpperCase() + "S");
        if (bars > 0)
            text << juce::String::fromUTF8 ("  ·  ≈ ") << bars << (bars == 1 ? " BAR" : " BARS");
        text << juce::String::fromUTF8 ("  ·  ") << (int) rows.size() << " SOUNDS";
        listTitle.setText (text, juce::dontSendNotification);
        list.updateContent();
        list.repaint();

        const int current = [this]
        {
            const auto file = processor.getFxFile (selected);
            for (size_t i = 0; i < rows.size(); ++i)
                if (rows[i].file == file)
                    return (int) i;
            return -1;
        }();
        if (current >= 0)
            list.scrollToEnsureRowIsOnscreen (current);
    }

    void FxPanel::timerCallback()
    {
        const double bpm = processor.getHostBpm();
        const int bars = processor.getPatternBars();
        if (std::abs (bpm - lastBpm) > 0.01 || bars != lastBars)
        {
            // Le tempo change la duree des FX en mesures, donc le cycle et le filtre de duree
            const bool bpmChanged = std::abs (bpm - lastBpm) > 0.5;
            lastBpm = bpm;
            lastBars = bars;
            refresh();
            if (bpmChanged)
                rebuildList();
        }
        if (processor.isHostPlaying())
            for (auto& c : slots)
                c.timeline->repaint();
    }

    void FxPanel::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool)
    {
        if (row < 0 || row >= (int) rows.size())
            return;
        const auto& r = rows[(size_t) row];
        const bool current = r.file == processor.getFxFile (selected);
        if (current)
        {
            g.setColour (fxColour (selected).withAlpha (0.22f));
            g.fillRect (0, 0, width, height);
        }
        else if (row % 2 == 1)
        {
            g.setColour (juce::Colours::white.withAlpha (0.025f));
            g.fillRect (0, 0, width, height);
        }

        auto area = juce::Rectangle<int> (0, 0, width, height).reduced (10, 0);
        const double bpm = juce::jmax (1.0, processor.getHostBpm());
        juce::String length;
        if (r.seconds > 0.0f)
            length = juce::String (r.seconds, 1) + juce::String::fromUTF8 (" s  ·  ") + barsText (r.seconds * bpm / 60.0);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.setColour (colours::textDim);
        g.drawText (length, area.removeFromRight (130), juce::Justification::centredRight);
        if (r.type >= 0 && showAll.getToggleState())
        {
            g.setColour (fxColour (r.type));
            g.drawText (fxTypeName (r.type), area.removeFromRight (90), juce::Justification::centredLeft);
        }
        else if (showAll.getToggleState())
        {
            g.drawText ("Other FX", area.removeFromRight (90), juce::Justification::centredLeft);
        }
        g.drawText (r.pack, area.removeFromRight (juce::jmin (300, area.getWidth() / 2)), juce::Justification::centredLeft, true);
        g.setColour (current ? colours::text : colours::text.withAlpha (0.85f));
        g.setFont (juce::Font (juce::FontOptions (13.0f, current ? juce::Font::bold : juce::Font::plain)));
        g.drawText (r.name, area.reduced (0, 0).withTrimmedRight (10), juce::Justification::centredLeft, true);
    }

    void FxPanel::listBoxItemClicked (int row, const juce::MouseEvent&)
    {
        if (row < 0 || row >= (int) rows.size())
            return;
        if (processor.loadFx (selected, rows[(size_t) row].file))
            processor.previewFx (selected);
        refresh();
    }

    juce::Rectangle<int> FxPanel::slotBounds (int slot) const
    {
        auto r = cardBounds().reduced (22, 0);
        r.removeFromTop (86);
        return r.removeFromTop (118).translated (0, slot * 128);
    }

    void FxPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()))
        {
            if (onClose)
                onClose();
            return;
        }
        for (int s = 0; s < numFxTypes; ++s)
            if (slotBounds (s).contains (e.getPosition()))
                selectSlot (s);
    }

    void FxPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.65f));
        auto card = cardBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (card, 12.0f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (card, 12.0f, 1.0f);

        for (int s = 0; s < numFxTypes; ++s)
        {
            const auto b = slotBounds (s).toFloat();
            const auto colour = fxColour (s);
            g.setColour (s == selected ? colours::panelLight.brighter (0.06f) : colours::panelLight.withAlpha (0.55f));
            g.fillRoundedRectangle (b, 8.0f);
            if (s == selected)
            {
                g.setColour (colour.withAlpha (0.8f));
                g.drawRoundedRectangle (b.reduced (0.5f), 8.0f, 1.5f);
            }
            g.setColour (colour);
            g.fillRoundedRectangle (b.withWidth (4.0f).reduced (0.0f, 10.0f), 2.0f);
            g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
            g.drawText (juce::String (fxTypeName (s)).toUpperCase(), juce::Rectangle<float> (b.getX() + 76.0f, b.getY() + 10.0f, 130.0f, 26.0f),
                        juce::Justification::centredLeft);
        }

        if (rows.empty())
        {
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawFittedText (juce::String ("No ") + fxTypeName (selected)
                                  + " of this length in your library. Choose another length, tick \"All FX types\", "
                                    "or download risers / impacts in Splice (they show up by themselves).",
                              list.getBounds().reduced (40, 0), juce::Justification::centred, 3);
        }
    }

    void FxPanel::resized()
    {
        auto card = cardBounds().reduced (22, 16);
        auto top = card.removeFromTop (30);
        closeButton.setBounds (top.removeFromRight (30));
        title.setBounds (top.removeFromLeft (60));
        help.setBounds (card.removeFromTop (40).withTrimmedRight (20));

        for (int s = 0; s < numFxTypes; ++s)
        {
            auto& c = slots[(size_t) s];
            auto b = slotBounds (s).reduced (14, 10);
            b.removeFromLeft (4);
            auto left = b.removeFromLeft (340);
            b.removeFromLeft (16);

            auto line1 = left.removeFromTop (26);
            c.power.setBounds (line1.removeFromLeft (52));
            c.length.setBounds (line1.removeFromRight (110));
            left.removeFromTop (6);
            c.name.setBounds (left.removeFromTop (22));
            left.removeFromTop (8);
            auto line3 = left.removeFromTop (28);
            for (auto* button : { &c.previous, &c.next, &c.dice })
            {
                button->setBounds (line3.removeFromLeft (28));
                line3.removeFromLeft (4);
            }
            line3.removeFromLeft (8);
            c.play.setBounds (line3.removeFromLeft (28));
            line3.removeFromLeft (12);
            c.volume.setBounds (line3);

            c.timing.setBounds (b.removeFromBottom (18));
            b.removeFromBottom (2);
            c.timeline->setBounds (b);
        }

        auto bottom = cardBounds().reduced (22, 16);
        bottom.setTop (slotBounds (numFxTypes - 1).getBottom() + 14);
        auto header = bottom.removeFromTop (24);
        showAll.setBounds (header.removeFromRight (140));
        listTitle.setBounds (header);
        bottom.removeFromTop (4);
        list.setBounds (bottom);
    }
}
