#include "FxEditor.h"
#include "../SampleClassifier.h"

namespace dovaky::fxp
{
    juce::Colour typeColour (int type)
    {
        static const juce::uint32 c[numFxTypes] = { 0xff5ec8ff, 0xffffb15e, 0xffff6b81, 0xffa98bff,
                                                    0xff4fd6b8, 0xffe8d95a, 0xffff9bd2, 0xffb9c4d6 };
        return juce::Colour (type >= 0 && type < numFxTypes ? c[type] : 0xff8f95a8);
    }

    namespace
    {
        // Une ligne en haut, les six pistes, puis les choix en un clic en bas
        constexpr int width = 960, margin = 12, header = 28, gap = 8, rowHeight = 88, rowGap = 6, bottom = 44,
                      controlsWidth = 468, knobWidth = 52;
        constexpr int height = margin + 3 + header + gap + numTracks * rowHeight + (numTracks - 1) * rowGap + gap + bottom + margin;

        juce::String numberText (double v, int decimals)
        {
            auto s = juce::String (v, decimals);
            if (s.containsChar ('.'))
                s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd (".");
            return s;
        }

        juce::String barsText (double beats)
        {
            const auto n = numberText (beats / 4.0, 1);
            return n + (n == "1" ? " bar" : " bars");
        }

        /** "bar 5, beat 1", "bar 3, beat 2.25". */
        juce::String positionText (double beat)
        {
            const double rounded = std::round (beat * 100.0) / 100.0;
            const int bar = (int) std::floor (rounded / 4.0);
            return "bar " + juce::String (bar + 1) + ", beat " + numberText (rounded - bar * 4.0 + 1.0, 2);
        }

        bool snapFor (const FxProcessor& p, const juce::ModifierKeys& mods)
        {
            return gridBeats (p.getGridChoice()) > 0.0 && ! mods.isShiftDown();
        }
    }

    //== Duree mini / maxi ========================================================
    TimeRange::TimeRange()
    {
        setTooltip ("Shortest and longest sounds to pick: drag the two edges (double-click: any time)");
    }

    double TimeRange::proportionFor (double seconds) { return std::pow (juce::jlimit (0.0, 1.0, seconds / maxRangeSeconds), 0.4); }

    double TimeRange::secondsAt (double proportion)
    {
        const double s = maxRangeSeconds * std::pow (juce::jlimit (0.0, 1.0, proportion), 2.5);
        const double step = s < 2.0 ? 0.1 : s < 10.0 ? 0.5 : 1.0;
        return std::round (s / step) * step;
    }

    void TimeRange::setRange (double minimum, double maximum, bool mixedValues)
    {
        if (dragged != none)
            return;
        low = minimum;
        high = maximum;
        mixed = mixedValues;
        repaint();
    }

    juce::String TimeRange::getText() const
    {
        if (mixed && dragged == none)
            return "Mixed times";
        const auto lowText = numberText (low, 1), highText = numberText (high, 1);
        if (low <= 0.0 && high <= 0.0)
            return "Any time";
        if (high <= 0.0)
            return "> " + lowText + " s";
        if (low <= 0.0)
            return "< " + highText + " s";
        return lowText + juce::String::fromUTF8 (" \xe2\x80\x93 ") + highText + " s";
    }

    float TimeRange::xOf (Edge edge) const
    {
        const double p = edge == left ? proportionFor (low) : high <= 0.0 ? 1.0 : proportionFor (high);
        return xMin() + (float) p * (xMax() - xMin());
    }

    TimeRange::Edge TimeRange::edgeAt (float x) const
    {
        const float toLeft = std::abs (x - xOf (left)), toRight = std::abs (x - xOf (right));
        if (std::abs (toLeft - toRight) < 0.5f)          // les deux bords au meme endroit : celui qui peut bouger
            return x < area().getCentreX() ? right : left;
        return toLeft < toRight ? left : right;
    }

    void TimeRange::mouseMove (const juce::MouseEvent& e)
    {
        const auto edge = edgeAt (e.position.x);
        if (edge != hovered)
        {
            hovered = edge;
            repaint();
        }
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    }

    void TimeRange::mouseExit (const juce::MouseEvent&)
    {
        hovered = none;
        repaint();
    }

    void TimeRange::mouseDown (const juce::MouseEvent& e)
    {
        lowAtDown = low;
        highAtDown = high;
        dragged = edgeAt (e.position.x);
    }

    void TimeRange::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragged == none || e.getDistanceFromDragStart() < 2)
            return;
        // Le bord suit la souris depuis la ou il etait : un clic ne le deplace pas
        const double from = dragged == left ? proportionFor (lowAtDown) : highAtDown <= 0.0 ? 1.0 : proportionFor (highAtDown);
        const double seconds = secondsAt (from + e.getDistanceFromDragStartX() / (double) (xMax() - xMin()));
        mixed = false;
        if (dragged == left)
            low = juce::jmin (seconds, high <= 0.0 ? maxRangeSeconds - 1.0 : high);
        else
            high = seconds >= maxRangeSeconds ? 0.0 : juce::jmax (0.1, seconds, low);
        repaint();
        if (onChange)
            onChange();
    }

    void TimeRange::mouseUp (const juce::MouseEvent&)
    {
        const bool changed = std::abs (low - lowAtDown) > 1.0e-6 || std::abs (high - highAtDown) > 1.0e-6;
        dragged = none;
        repaint();
        if (changed && onDone)
            onDone();
    }

    void TimeRange::mouseDoubleClick (const juce::MouseEvent&)
    {
        if (low <= 0.0 && high <= 0.0 && ! mixed)
            return;
        low = high = 0.0;
        mixed = false;
        repaint();
        if (onChange)
            onChange();
    }

    void TimeRange::paint (juce::Graphics& g)
    {
        const auto a = area();
        g.setColour (colours::cellOff);
        g.fillRoundedRectangle (a, 5.0f);
        const bool all = (low <= 0.0 && high <= 0.0) || mixed;
        g.setColour (all ? colours::textDim : colours::text);
        g.setFont (juce::Font (juce::FontOptions (12.0f)));
        g.drawText (getText(), a.withTrimmedBottom (7.0f), juce::Justification::centred);

        // La plage, en bas : une barre entre deux poignees
        const float y = a.getBottom() - 5.0f, x0 = xOf (left), x1 = xOf (right);
        g.setColour (colours::cellOffAlt.brighter (0.15f));
        g.fillRoundedRectangle ({ xMin(), y - 1.0f, xMax() - xMin(), 2.0f }, 1.0f);
        g.setColour (colour.withAlpha (mixed ? 0.25f : all ? 0.55f : 1.0f));
        g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (x0, y - 1.0f, juce::jmax (x0 + 1.0f, x1), y + 1.0f), 1.0f);
        for (const auto edge : { left, right })
        {
            const bool lit = dragged == edge || (dragged == none && hovered == edge);
            const float radius = lit ? 4.0f : 3.0f;
            g.fillEllipse (juce::Rectangle<float> (2.0f * radius, 2.0f * radius).withCentre ({ edge == left ? x0 : x1, y }));
        }
    }

    //== Frise ====================================================================
    FxTimeline::FxTimeline (FxProcessor& p, int trackIndex) : processor (p), track (trackIndex) {}

    const std::vector<float>& FxTimeline::envelopeFor (const SampleData::Ptr& sample)
    {
        const auto serial = sample != nullptr ? sample->serial : 0;
        if (serial == envelopeOf)
            return envelope;
        envelopeOf = serial;
        envelope.assign (800, 0.0f);
        if (sample == nullptr)
            return envelope;
        const auto& b = sample->buffer;
        const auto n = (juce::int64) b.getNumSamples(), points = (juce::int64) envelope.size();
        float top = 1.0e-6f;
        for (juce::int64 i = 0; i < points; ++i)
        {
            const int from = (int) (n * i / points), to = (int) (n * (i + 1) / points);
            float peak = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                if (to > from)
                    peak = juce::jmax (peak, b.getMagnitude (ch, from, to - from));
            envelope[(size_t) i] = peak;
            top = juce::jmax (top, peak);
        }
        for (auto& v : envelope)
            v /= top;
        return envelope;
    }

    bool FxTimeline::isOverSound (float x) const
    {
        const auto a = area();
        const auto t = processor.timingAt (track, shownPosition());
        if (t.length <= 0.0)
            return false;
        // Un son court reste facile a attraper : 6 px de plus de chaque cote
        const double slack = 6.0 / a.getWidth() * t.cycle;
        const double into = wrapBeat ((x - a.getX()) / a.getWidth() * t.cycle - t.start + slack, t.cycle);
        return into <= t.length + 2.0 * slack;
    }

    double FxTimeline::positionAfterDrag (double from, double deltaBeats, bool snap) const
    {
        const double cycle = processor.timingAt (track, from).cycle;
        double beat = from + deltaBeats;
        if (const double grid = gridBeats (processor.getGridChoice()); snap && grid > 0.0)
            beat = std::round (beat / grid) * grid;
        return wrapBeat (beat, cycle);
    }

    void FxTimeline::mouseMove (const juce::MouseEvent& e)
    {
        const bool over = isOverSound (e.position.x);
        if (over != hovered)
        {
            hovered = over;
            repaint();
        }
        setMouseCursor (over ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    void FxTimeline::mouseExit (const juce::MouseEvent&)
    {
        hovered = false;
        repaint();
    }

    void FxTimeline::mouseDown (const juce::MouseEvent& e)
    {
        dragging = false;
        grabbed = e.mods.isLeftButtonDown() && ! e.mods.isPopupMenu() && isOverSound (e.position.x);
        grabPosition = dragPosition = processor.getPosition (track);
    }

    void FxTimeline::mouseDrag (const juce::MouseEvent& e)
    {
        if (! grabbed || (! dragging && std::abs (e.getDistanceFromDragStartX()) < 3))
            return;
        dragging = true;
        const double beats = e.getDistanceFromDragStartX() / (double) area().getWidth() * processor.timingAt (track, grabPosition).cycle;
        dragPosition = positionAfterDrag (grabPosition, beats, snapFor (processor, e.mods));
        repaint();
        if (onDragged)
            onDragged();
    }

    void FxTimeline::mouseUp (const juce::MouseEvent&)
    {
        const bool moved = dragging;
        dragging = grabbed = false;
        if (moved)
            processor.setPosition (track, dragPosition);   // le son se deplace une fois lache, comme un clip dans Ableton
        repaint();
    }

    void FxTimeline::paint (juce::Graphics& g)
    {
        const int type = processor.getType (track);
        const auto colour = typeColour (type);
        const double position = shownPosition();
        const auto t = processor.timingAt (track, position);
        const auto sample = processor.getSample (track);
        const bool on = processor.isEnabled (track);
        const auto a = area();
        const double cycle = t.cycle;
        auto xOf = [&] (double beat) { return a.getX() + (float) (beat / cycle) * a.getWidth(); };

        g.setColour (colours::cellOff.darker (0.35f));
        g.fillRoundedRectangle (a, 5.0f);

        // Traits : la grille choisie si elle est lisible, les mesures toujours
        const float beatWidth = a.getWidth() / (float) cycle;
        const double grid = gridBeats (processor.getGridChoice());
        const double fine = grid > 0.0 && (float) grid * beatWidth >= 5.0f ? grid : beatWidth >= 5.0f ? 1.0 : 4.0;
        for (int i = 1; i * fine < cycle - 1.0e-6; ++i)
        {
            const double beat = i * fine;
            const bool bar = std::abs (std::remainder (beat, 4.0)) < 1.0e-6, whole = std::abs (std::remainder (beat, 1.0)) < 1.0e-6;
            g.setColour (juce::Colours::white.withAlpha (bar ? 0.2f : whole ? 0.08f : 0.035f));
            g.fillRect (juce::Rectangle<float> (std::round (xOf (beat)), a.getY(), 1.0f, a.getHeight()));
        }
        const int labelEvery = beatWidth * 4.0f >= 22.0f ? 1 : beatWidth * 8.0f >= 22.0f ? 2 : 4;
        g.setFont (juce::Font (juce::FontOptions (10.5f)));
        g.setColour (colours::textDim);
        for (int bar = 0; bar * 4 < cycle - 1.0e-6; bar += labelEvery)
            g.drawText (juce::String (bar + 1), juce::Rectangle<float> (xOf (bar * 4) + 2.0f, 0.0f, 30.0f, 13.0f), juce::Justification::centredLeft);

        if (sample != nullptr && t.length > 0.0)
        {
            const bool lit = hovered || dragging;
            const double end = t.start + t.length;
            g.setColour (colour.withAlpha (on ? (lit ? 0.26f : 0.16f) : (lit ? 0.14f : 0.07f)));
            g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (t.start), a.getY(), xOf (juce::jmin (end, cycle)), a.getBottom()));
            if (end > cycle)   // a cheval sur la fin du cycle
                g.fillRect (juce::Rectangle<float>::leftTopRightBottom (a.getX(), a.getY(), xOf (end - cycle), a.getBottom()));

            const auto& env = envelopeFor (sample);
            const float mid = a.getCentreY(), half = a.getHeight() * 0.44f;
            juce::RectangleList<float> shape;
            const float pixel = 0.5f;
            const int count = (int) (a.getWidth() / pixel);
            for (int i = 0; i < count; ++i)
            {
                const double into = wrapBeat ((i + 0.5) / count * cycle - t.start, cycle);
                if (into >= t.length)
                    continue;
                const auto k = juce::jmin (env.size() - 1, (size_t) (into / t.length * (double) env.size()));
                const float h = juce::jmax (0.5f, env[k] * half);
                shape.addWithoutMerging ({ a.getX() + (float) i * pixel, mid - h, pixel, 2.0f * h });
            }
            g.setColour (colour.withAlpha (on ? 0.9f : 0.32f));
            g.fillRectList (shape);

            // Le repere : l'arrivee du riser, le debut des autres
            double at = wrapBeat (position, cycle);
            if (alignsOnEnd (type) && at <= 0.0)
                at = cycle;   // il arrive au bout du cycle : le repere est a sa fin, pas de l'autre cote
            const float mx = juce::jlimit (a.getX() + 1.0f, a.getRight() - 1.0f, xOf (at));
            g.setColour (on ? colour.brighter (0.2f) : colour.withAlpha (0.5f));
            g.fillRect (juce::Rectangle<float> (mx - 1.0f, a.getY(), 2.0f, a.getHeight()));
            juce::Path tri;
            tri.addTriangle (mx - 5.0f, a.getY(), mx + 5.0f, a.getY(), mx, a.getY() + 7.0f);
            g.fillPath (tri);
        }

        if (processor.isHostPlaying())
        {
            g.setColour (juce::Colours::white.withAlpha (0.9f));
            g.fillRect (juce::Rectangle<float> (xOf (wrapBeat (processor.getPlayPosition(), cycle)) - 0.75f, a.getY(), 1.5f, a.getHeight()));
        }
        g.setColour (colours::panelLight.brighter (0.2f));
        g.drawRoundedRectangle (a, 5.0f, 1.0f);
    }

    //== Reglages =================================================================
    FxSettingsPanel::FxSettingsPanel (FxProcessor& p)
        : processor (p), normalizeAttachment (p.apvts, "normalize", normalize)
    {
        asHeard.onClick = [this] { processor.setDraggingOriginal (false); refresh(); };
        original.onClick = [this] { processor.setDraggingOriginal (true); refresh(); };
        asHeard.setConnectedEdges (juce::Button::ConnectedOnRight);
        original.setConnectedEdges (juce::Button::ConnectedOnLeft);
        normalize.setClickingTogglesState (true);
        library.onClick = [this]
        {
            if (onLibrary)
                onLibrary();
            if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                box->dismiss();
        };
        for (auto* b : { &asHeard, &original, &normalize, &library })
        {
            b->setColour (juce::TextButton::buttonOnColourId, colours::accent);
            b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            addAndMakeVisible (b);
        }
        setSize (300, 192);
        refresh();
    }

    void FxSettingsPanel::refresh()
    {
        asHeard.setToggleState (! processor.isDraggingOriginal(), juce::dontSendNotification);
        original.setToggleState (processor.isDraggingOriginal(), juce::dontSendNotification);
        repaint();
    }

    void FxSettingsPanel::resized()
    {
        auto r = getLocalBounds().reduced (14, 12);
        dragTitle = r.removeFromTop (18);
        r.removeFromTop (6);
        auto choice = r.removeFromTop (26);
        asHeard.setBounds (choice.removeFromLeft (choice.getWidth() / 2));
        original.setBounds (choice);
        r.removeFromTop (6);
        dragNote = r.removeFromTop (32);
        r.removeFromTop (10);
        auto line = r.removeFromTop (26);
        normalize.setBounds (line.removeFromLeft (90));
        normalizeNote = line.withTrimmedLeft (10);
        r.removeFromTop (12);
        library.setBounds (r.removeFromTop (26));
    }

    void FxSettingsPanel::paint (juce::Graphics& g)
    {
        g.setColour (colours::text);
        g.setFont (juce::Font (juce::FontOptions (13.5f, juce::Font::bold)));
        g.drawText ("Dragging a sound into Ableton", dragTitle, juce::Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (11.5f)));
        g.drawFittedText (processor.isDraggingOriginal() ? "The file of your library, untouched."
                                                         : "A new file as long as the timeline, with the position, pitch, length and volume.",
                          dragNote, juce::Justification::topLeft, 2, 1.0f);
        g.drawFittedText ("Every sound at the same loudness", normalizeNote, juce::Justification::centredLeft, 1, 1.0f);
    }

    //== Fenetre ==================================================================
    FxEditor::FxEditor (FxProcessor& p) : juce::AudioProcessorEditor (p), processor (p)
    {
        setLookAndFeel (&look);
        setWantsKeyboardFocus (true);

        undoButton.onClick = [this] { processor.undo(); };
        redoButton.onClick = [this] { processor.redo(); };
        settingsButton.onClick = [this]
        {
            auto panel = std::make_unique<FxSettingsPanel> (processor);
            panel->onLibrary = [safe = juce::Component::SafePointer<FxEditor> (this)] { if (safe != nullptr) safe->openLibrary(); };
            juce::CallOutBox::launchAsynchronously (std::move (panel), settingsButton.getScreenBounds(), nullptr);
        };
        for (auto* b : { &undoButton, &redoButton, &settingsButton })
            addAndMakeVisible (b);

        recentBox.addItemList ({ "All sounds", "Last 7 days", "Last 30 days", "Last 6 months" }, 1);
        recentBox.setTooltip ("Recent sounds: the arrows and the dice only pick sounds downloaded in this period");
        recentAttachment = std::make_unique<ComboAttachment> (processor.apvts, "recent", recentBox);
        addAndMakeVisible (recentBox);

        allStyle.setTooltip ("Style of every track");
        allStyle.onOpen = [this] { openStylePicker (-1); };
        addAndMakeVisible (allStyle);
        allTime.setTooltip ("Shortest and longest sounds, for every track: drag the two edges (double-click: any time)");
        allTime.onChange = [this] { processor.setSecondsRangeForAll (allTime.getMinimum(), allTime.getMaximum()); };
        allTime.onDone = [this] { for (int i = 0; i < numTracks; ++i) replaceIfNeeded (i); };
        addAndMakeVisible (allTime);

        // Repeat et Grid : un clic, comme la duree et les modes du sampler
        for (int c = 0; c < numLoopChoices; ++c)
        {
            auto& b = loopButtons[(size_t) c];
            b.setButtonText (juce::String (barsForLoopChoice (c)));
            b.setTooltip ("How often, in bars, the FX come back (a longer sound doubles it for its track)");
            b.onClick = [this, c] { setParam ("loop", (float) c); refresh(); };
        }
        static const char* gridNames[numGridChoices] = { "Off", "1/16", "1/8", "1/4", "1 bar" };
        for (int c = 0; c < numGridChoices; ++c)
        {
            auto& b = gridButtons[(size_t) c];
            b.setButtonText (gridNames[c]);
            b.setTooltip ("Grid the sounds snap to when you drag them (hold Shift to move freely)");
            b.onClick = [this, c] { processor.setGridChoice (c); refresh(); };
        }
        auto addChoice = [this] (juce::TextButton& b)
        {
            b.setColour (juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
            b.setColour (juce::TextButton::buttonOnColourId, colours::accent);
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            addAndMakeVisible (b);
        };
        for (auto& b : loopButtons)
            addChoice (b);
        for (auto& b : gridButtons)
            addChoice (b);

        status.setFont (juce::Font (juce::FontOptions (11.0f)));
        status.setJustificationType (juce::Justification::centredRight);
        status.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (status);

        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            r.power.setTooltip ("Track on / off");
            r.power.onClick = [this, i] { setParam (FxProcessor::paramId (i, "on"), processor.isEnabled (i) ? 0.0f : 1.0f); refresh(); };
            addAndMakeVisible (r.power);

            r.type.addItem (fxTypeName (fxAnyType), 1);
            r.type.addSeparator();
            for (int t = 0; t < numFxTypes; ++t)
                r.type.addItem (fxTypeName (t), t + 2);
            r.type.setColour (juce::ComboBox::backgroundColourId, colours::background);
            r.type.setTooltip ("Type of FX this track picks");
            r.type.onChange = [this, i]
            {
                const auto before = processor.getFile (i);
                processor.setType (i, rows[(size_t) i].type.getSelectedId() - 2);
                if (processor.getFile (i) != before)
                    processor.preview (i);
            };
            addAndMakeVisible (r.type);

            r.style.setTooltip ("Style of the sounds this track picks");
            r.style.onOpen = [this, i] { openStylePicker (i); };
            addAndMakeVisible (r.style);

            r.time.onChange = [this, i] { processor.setSecondsRange (i, rows[(size_t) i].time.getMinimum(), rows[(size_t) i].time.getMaximum()); };
            r.time.onDone = [this, i] { replaceIfNeeded (i); };
            addAndMakeVisible (r.time);

            r.name.setFont (juce::Font (juce::FontOptions (13.5f)));
            r.name.setColour (juce::Label::textColourId, colours::text);
            r.name.setMinimumHorizontalScale (0.7f);
            r.name.getFile = [this, i] { return processor.fileToDrag (i); };
            addAndMakeVisible (r.name);

            r.previous.onClick = [this, i] { processor.stepSound (i, -1); processor.preview (i); };
            r.next.onClick = [this, i] { processor.stepSound (i, 1); processor.preview (i); };
            r.dice.onClick = [this, i] { processor.randomSound (i); processor.preview (i); };
            r.play.onClick = [this, i]
            {
                if (processor.isPreviewing (i))
                    processor.stopPreview (i);
                else
                    processor.preview (i);
            };
            for (auto* b : { &r.previous, &r.next, &r.dice, &r.play })
                addAndMakeVisible (b);

            for (auto* s : { &r.pitch, &r.volume })
            {
                s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobWidth, 14);
                s->setColour (juce::Slider::textBoxTextColourId, colours::text);
                addAndMakeVisible (s);
            }
            for (auto [label, text] : { std::pair<juce::Label*, const char*> { &r.pitchLabel, "Pitch" }, { &r.volumeLabel, "Volume" } })
            {
                label->setText (text, juce::dontSendNotification);
                label->setJustificationType (juce::Justification::centred);
                label->setFont (juce::Font (juce::FontOptions (10.0f)));
                label->setColour (juce::Label::textColourId, colours::textDim);
                label->setInterceptsMouseClicks (false, false);
                addAndMakeVisible (label);
            }
            r.pitch.setTooltip ("Pitch in semitones: lower = longer, higher = shorter (a riser still lands on its spot)");
            r.volume.setTooltip ("Volume of this track");
            r.pitchAttachment = std::make_unique<SliderAttachment> (processor.apvts, FxProcessor::paramId (i, "pitch"), r.pitch);
            r.volumeAttachment = std::make_unique<SliderAttachment> (processor.apvts, FxProcessor::paramId (i, "vol"), r.volume);
            r.pitch.textFromValueFunction = [] (double v) { const int st = juce::roundToInt (v); return (st > 0 ? "+" : "") + juce::String (st) + " st"; };
            r.volume.textFromValueFunction = [] (double v) { return v <= -47.9 ? juce::String ("-inf") : juce::String (v, 1) + " dB"; };
            r.pitch.setDoubleClickReturnValue (true, 0.0);
            r.volume.setDoubleClickReturnValue (true, 0.0);
            r.pitch.updateText();
            r.volume.updateText();
            r.pitch.onValueChange = [this] { refresh(); };

            r.timing.setFont (juce::Font (juce::FontOptions (11.0f)));
            r.timing.setColour (juce::Label::textColourId, colours::textDim);
            r.timing.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (r.timing);

            for (int c = 0; c < numFitChoices; ++c)
            {
                r.fit.addItem (fitName (c), c + 1);
                if (c == fitNearest)
                    r.fit.addSeparator();
            }
            r.fit.setTooltip ("Length on the tempo: the sound is stretched to these bars, its pitch does not change");
            r.fit.setColour (juce::ComboBox::backgroundColourId, juce::Colours::transparentBlack);
            r.fitAttachment = std::make_unique<ComboAttachment> (processor.apvts, FxProcessor::paramId (i, "fit"), r.fit);
            r.fit.onChange = [this] { refresh(); };
            addAndMakeVisible (r.fit);

            r.timeline = std::make_unique<FxTimeline> (processor, i);
            r.timeline->onDragged = [this, i] { updateTiming (i); };
            addAndMakeVisible (*r.timeline);
        }

        processor.addChangeListener (this);
        processor.getDatabase().addChangeListener (this);
        lastBpm = processor.getHostBpm();
        lastLoop = processor.getLoopBeats();
        refresh();
        setSize (width, height);
        startTimerHz (30);
    }

    FxEditor::~FxEditor()
    {
        processor.removeChangeListener (this);
        processor.getDatabase().removeChangeListener (this);
        libraryPanel.reset();
        setLookAndFeel (nullptr);
    }

    void FxEditor::openLibrary()
    {
        libraryPanel = std::make_unique<LibraryPanel> (processor.getDatabase());
        juce::Component::SafePointer<FxEditor> safe (this);
        libraryPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->libraryPanel.reset(); });
        };
        addAndMakeVisible (*libraryPanel);
        libraryPanel->setBounds (getLocalBounds());
    }

    void FxEditor::replaceIfNeeded (int track)
    {
        if (! processor.soundFits (track))
            processor.randomSound (track);
    }

    void FxEditor::openStylePicker (int track)
    {
        auto& db = processor.getDatabase();
        const bool all = track < 0;
        const int type = all ? fxAnyType : processor.getType (track);
        bool mixed = false;
        const auto current = all ? processor.getStyleForAll (mixed) : processor.getStyle (track);
        auto picker = std::make_unique<StylePicker> (db.getFxStyleFamilies (type), db.getFxFiles (type).size(), current,
                                                     all ? colours::accent : typeColour (type),
                                                     fr ("Style  \xc2\xb7  ") + (all ? juce::String ("all tracks") : juce::String (fxTypeName (type))));
        juce::Component::SafePointer<FxEditor> safe (this);
        picker->onChange = [safe, track, all] (const juce::String& filter)
        {
            if (safe == nullptr)
                return;
            if (all)
                safe->processor.setStyleForAll (filter);
            else
                safe->processor.setStyle (track, filter);
        };
        picker->onClose = [safe, track, all] (const juce::String&, bool changed)
        {
            if (safe == nullptr || ! changed)
                return;
            if (all)
            {
                for (int i = 0; i < numTracks; ++i)
                    safe->replaceIfNeeded (i);
                return;
            }
            safe->processor.randomSound (track);   // un son du (des) style(s) choisi(s)
            safe->processor.preview (track);
        };
        auto& box = all ? allStyle : rows[(size_t) track].style;
        StylePicker::open (std::move (picker), box);
    }

    void FxEditor::updateTiming (int track)
    {
        auto& r = rows[(size_t) track];
        juce::String text;
        if (processor.getSample (track) != nullptr)
        {
            const double position = r.timeline->shownPosition();
            const auto t = processor.timingAt (track, position);
            const double seconds = t.length * 60.0 / juce::jmax (1.0, processor.getHostBpm());
            text << (alignsOnEnd (processor.getType (track)) ? "Lands on " : "Starts on ") << positionText (wrapBeat (position, t.cycle))
                 << juce::String::fromUTF8 ("  \xc2\xb7  ") << numberText (seconds, 1) << " s, " << barsText (t.length);
            if (t.cycle > processor.getLoopBeats() + 0.01)
                text << juce::String::fromUTF8 ("  \xc2\xb7  every ") << barsText (t.cycle);
        }
        r.timing.setText (text, juce::dontSendNotification);
    }

    void FxEditor::refresh()
    {
        auto setBoxText = [] (juce::ComboBox& box, const juce::String& text)
        {
            if (box.getText() != text)
                box.setText (text, juce::dontSendNotification);
        };
        bool mixed = false;
        const auto style = processor.getStyleForAll (mixed);
        setBoxText (allStyle, mixed ? juce::String ("Mixed styles") : styleFilterLabel (style));
        double low = 0.0, high = 0.0;
        processor.getSecondsRangeForAll (low, high, mixed);
        allTime.setRange (low, high, mixed);
        for (int c = 0; c < numGridChoices; ++c)
            gridButtons[(size_t) c].setToggleState (c == processor.getGridChoice(), juce::dontSendNotification);
        for (int c = 0; c < numLoopChoices; ++c)
            loopButtons[(size_t) c].setToggleState (std::abs (barsForLoopChoice (c) * 4.0 - processor.getLoopBeats()) < 0.01, juce::dontSendNotification);
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());

        auto message = processor.getStatus();
        if (message.isEmpty() && processor.getDatabase().getFolders().isEmpty())
            message = "No sample folder yet: open the settings.";
        status.setText (message, juce::dontSendNotification);

        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            const int type = processor.getType (i);
            const auto colour = typeColour (type);
            const bool on = processor.isEnabled (i);
            r.power.setLed (on, true, colour);
            for (auto* c : { (juce::Component*) &r.name, (juce::Component*) &r.time, (juce::Component*) &r.style, (juce::Component*) &r.pitch, (juce::Component*) &r.volume,
                             (juce::Component*) &r.fit })
                c->setAlpha (on ? 1.0f : 0.45f);
            r.type.setSelectedId (type + 2, juce::dontSendNotification);
            r.type.setColour (juce::ComboBox::textColourId, type >= 0 ? colour : colours::text);
            r.fit.setColour (juce::ComboBox::textColourId, processor.getFit (i) > 0 ? colour : colours::textDim);
            setBoxText (r.style, styleFilterLabel (processor.getStyle (i)));
            r.time.setColour (colour);
            r.time.setRange (processor.getMinSeconds (i), processor.getMaxSeconds (i));
            r.play.setIconColour (colour);
            for (auto* s : { &r.pitch, &r.volume })
                s->setColour (juce::Slider::rotarySliderFillColourId, colour);

            const auto file = processor.getFile (i);
            const bool loaded = processor.getSample (i) != nullptr;
            r.name.setText (file == juce::File() ? juce::String::fromUTF8 ("\xe2\x80\x94 no sound \xe2\x80\x94")
                                                 : file.getFileNameWithoutExtension() + (loaded ? "" : "  (file not found)"),
                            juce::dontSendNotification);
            r.name.setColour (juce::Label::textColourId, loaded ? colours::text : colours::textDim);
            juce::String tip;
            if (loaded)
            {
                tip = file.getFullPathName() + "\nDrag the name into Ableton: ";
                tip << (processor.isDraggingOriginal() ? "the original sample (see Settings)."
                                                       : "it arrives as you hear it, in a file as long as the timeline (see Settings).");
            }
            r.name.setTooltip (tip);
            updateTiming (i);
            r.timeline->repaint();
        }
        repaint();
    }

    void FxEditor::timerCallback()
    {
        const double bpm = processor.getHostBpm(), loop = processor.getLoopBeats();
        for (int i = 0; i < numTracks; ++i)
            if (rows[(size_t) i].power.isLit() != processor.isEnabled (i))   // automation, annuler
                refresh();
        if (std::abs (bpm - lastBpm) > 0.01 || std::abs (loop - lastLoop) > 0.01)
        {
            // Le tempo change la duree des FX en mesures
            lastBpm = bpm;
            lastLoop = loop;
            refresh();
        }
        if (undoButton.isEnabled() != processor.canUndo() || redoButton.isEnabled() != processor.canRedo())
        {
            undoButton.setEnabled (processor.canUndo());
            redoButton.setEnabled (processor.canRedo());
        }
        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            if (const bool previewing = processor.isPreviewing (i); previewing != r.shownPreviewing)
            {
                r.shownPreviewing = previewing;
                r.play.setIcon (previewing ? IconButton::Icon::stop : IconButton::Icon::play);
                r.play.setTooltip (previewing ? "Stop" : "Listen");
            }
            if (processor.isHostPlaying() || wasPlaying)
                r.timeline->repaint();
        }
        wasPlaying = processor.isHostPlaying();
    }

    bool FxEditor::keyPressed (const juce::KeyPress& key)
    {
        if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        {
            processor.undo();
            return true;
        }
        if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
            || key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0))
        {
            processor.redo();
            return true;
        }
        return false;   // le reste (barre d'espace...) va a l'hote
    }

    //== Dessin et disposition ====================================================
    void FxEditor::setParam (const juce::String& id, float value)
    {
        if (auto* param = processor.apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 (value));
            param->endChangeGesture();
        }
    }

    juce::Rectangle<int> FxEditor::rowBounds (int track) const
    {
        constexpr int top = margin + 3 + header + gap;
        return { margin, top + track * (rowHeight + rowGap), getWidth() - 2 * margin, rowHeight };
    }

    void FxEditor::paint (juce::Graphics& g)
    {
        g.fillAll (colours::background);
        g.setColour (colours::accent);
        g.fillRect (0, 0, getWidth(), 3);

        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("All tracks", margin + 4, allStyle.getY(), 80, allStyle.getHeight(), juce::Justification::centredLeft);

        for (int i = 0; i < numTracks; ++i)
        {
            const auto b = rowBounds (i).toFloat();
            g.setColour (colours::panel);
            g.fillRoundedRectangle (b, 8.0f);
        }
        g.setColour (colours::panel);
        g.fillRoundedRectangle (playBlock.toFloat(), 8.0f);
        g.setColour (juce::Colours::white.withAlpha (0.06f));
        for (auto& track : { loopTrack, gridTrack })
            g.fillRoundedRectangle (track.toFloat(), 7.0f);
        g.setColour (colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (12.5f, juce::Font::bold)));
        for (auto [text, track] : { std::pair<const char*, juce::Rectangle<int>> { "REPEAT", loopTrack }, { "GRID", gridTrack } })
            g.drawText (text, track.withX (track.getX() - 70).withWidth (60), juce::Justification::centredRight);
        g.setFont (juce::Font (juce::FontOptions (12.5f)));
        g.drawText ("bars", loopTrack.withX (loopTrack.getRight() + 8).withWidth (40), juce::Justification::centredLeft);
    }

    void FxEditor::resized()
    {
        auto r = getLocalBounds().reduced (margin);
        r.removeFromTop (3);

        // En haut : le choix des sons de toutes les pistes, un message, annuler / retablir, reglages
        auto top = r.removeFromTop (header);
        settingsButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (4);
        redoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        undoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (6);
        top.removeFromLeft (76);
        allStyle.setBounds (top.removeFromLeft (180));
        top.removeFromLeft (6);
        allTime.setBounds (top.removeFromLeft (134));
        top.removeFromLeft (6);
        recentBox.setBounds (top.removeFromLeft (118));
        top.removeFromLeft (10);
        status.setBounds (top);

        for (int i = 0; i < numTracks; ++i)
        {
            auto& row = rows[(size_t) i];
            auto b = rowBounds (i).reduced (10, 7);
            auto left = b.removeFromLeft (controlsWidth);
            b.removeFromLeft (12);

            for (auto [slider, label] : { std::pair<juce::Slider*, juce::Label*> { &row.volume, &row.volumeLabel }, { &row.pitch, &row.pitchLabel } })
            {
                auto knob = left.removeFromRight (knobWidth);
                label->setBounds (knob.removeFromTop (13));
                slider->setBounds (knob);
            }
            left.removeFromRight (10);

            left = left.withSizeKeepingCentre (left.getWidth(), 28 + 8 + 26);
            auto line1 = left.removeFromTop (28);
            row.power.setBounds (line1.removeFromLeft (18).withSizeKeepingCentre (18, 18));
            line1.removeFromLeft (4);
            row.type.setBounds (line1.removeFromLeft (102));
            line1.removeFromLeft (6);
            for (auto* button : { &row.play, &row.dice, &row.next, &row.previous })
                button->setBounds (line1.removeFromRight (27).withSizeKeepingCentre (26, 26));
            line1.removeFromRight (6);
            row.style.setBounds (line1);

            left.removeFromTop (8);
            left.removeFromLeft (24);
            row.time.setBounds (left.removeFromRight (108));
            left.removeFromRight (8);
            row.name.setBounds (left);

            auto under = b.removeFromBottom (18);
            row.fit.setBounds (under.removeFromRight (112));
            row.timing.setBounds (under);
            row.timeline->setBounds (b);
        }

        playBlock = getLocalBounds().reduced (margin).removeFromBottom (bottom);
        auto play = playBlock.reduced (12, 0).withSizeKeepingCentre (playBlock.getWidth() - 24, 28);
        play.removeFromLeft (62);
        loopTrack = play.removeFromLeft (6 * 38 + 4);
        gridTrack = play.removeFromRight (5 * 48 + 4);
        auto place = [] (auto& buttons, juce::Rectangle<int> track)
        {
            track = track.reduced (2);
            const int count = (int) buttons.size();
            for (int c = 0; c < count; ++c)
            {
                const int x0 = track.getX() + track.getWidth() * c / count, x1 = track.getX() + track.getWidth() * (c + 1) / count;
                buttons[(size_t) c].setBounds (x0, track.getY(), x1 - x0, track.getHeight());
            }
        };
        place (loopButtons, loopTrack);
        place (gridButtons, gridTrack);
        if (libraryPanel != nullptr)
            libraryPanel->setBounds (getLocalBounds());
    }

    juce::AudioProcessorEditor* FxProcessor::createEditor() { return new FxEditor (*this); }
}
