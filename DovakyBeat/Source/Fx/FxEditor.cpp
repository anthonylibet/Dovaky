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
        constexpr int margin = 14, headerHeight = 34, barHeight = 28, rowGap = 6, footerHeight = 18, controlsWidth = 470;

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
        if (sample.get() == envelopeOf)
            return envelope;
        envelopeOf = sample.get();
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

    //== Fenetre ==================================================================
    FxEditor::FxEditor (FxProcessor& p) : juce::AudioProcessorEditor (p), processor (p)
    {
        setLookAndFeel (&look);
        setWantsKeyboardFocus (true);

        undoButton.onClick = [this] { processor.undo(); };
        redoButton.onClick = [this] { processor.redo(); };
        libraryButton.onClick = [this] { openLibrary(); };
        for (auto* b : { &undoButton, &redoButton, &libraryButton })
            addAndMakeVisible (b);

        recentBox.addItemList ({ "All sounds", "Last 7 days", "Last 30 days", "Last 6 months" }, 1);
        recentBox.setTooltip ("Recent sounds: the arrows and the dice only pick sounds downloaded in this period");
        recentAttachment = std::make_unique<ComboAttachment> (processor.apvts, "recent", recentBox);
        addAndMakeVisible (recentBox);

        normalizeButton.setClickingTogglesState (true);
        normalizeButton.setColour (juce::TextButton::buttonOnColourId, colours::accent.withAlpha (0.45f));
        normalizeButton.setColour (juce::TextButton::textColourOnId, colours::text);
        normalizeButton.setTooltip ("Every sound at the same loudness");
        normalizeAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "normalize", normalizeButton);
        addAndMakeVisible (normalizeButton);

        allStyle.setTooltip ("Style of every track");
        allStyle.onOpen = [this] { openStylePicker (-1); };
        addAndMakeVisible (allStyle);
        allTime.setTooltip ("Shortest and longest sounds, for every track: drag the two edges (double-click: any time)");
        allTime.onChange = [this] { processor.setSecondsRangeForAll (allTime.getMinimum(), allTime.getMaximum()); };
        allTime.onDone = [this] { for (int i = 0; i < numTracks; ++i) replaceIfNeeded (i); };
        addAndMakeVisible (allTime);

        for (int c = 0; c < numLoopChoices; ++c)
            loopBox.addItem (juce::String (barsForLoopChoice (c)) + (c == 0 ? " bar" : " bars"), c + 1);
        loopBox.setTooltip ("How often the FX come back (a longer sound doubles it for its track)");
        loopAttachment = std::make_unique<ComboAttachment> (processor.apvts, "loop", loopBox);
        addAndMakeVisible (loopBox);

        gridBox.addItemList ({ "Off", "1/16", "1/8", "1/4", "1 bar" }, 1);
        gridBox.setTooltip ("Grid the sounds snap to when you drag them (hold Shift to move freely)");
        gridBox.onChange = [this]
        {
            processor.setGridChoice (gridBox.getSelectedId() - 1);
            for (auto& r : rows)
                r.timeline->repaint();
        };
        addAndMakeVisible (gridBox);

        status.setFont (juce::Font (juce::FontOptions (12.5f)));
        status.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (status);

        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            r.power.setClickingTogglesState (true);
            r.power.setColour (juce::TextButton::textColourOnId, colours::background);
            r.power.setTooltip ("Track on / off");
            r.powerAttachment = std::make_unique<ButtonAttachment> (processor.apvts, FxProcessor::paramId (i, "on"), r.power);
            r.power.onStateChange = [this, i]
            {
                auto& row = rows[(size_t) i];
                row.power.setButtonText (row.power.getToggleState() ? "ON" : "OFF");
                if (row.timeline != nullptr)
                    row.timeline->repaint();
            };
            addAndMakeVisible (r.power);

            r.type.addItem (fxTypeName (fxAnyType), 1);
            r.type.addSeparator();
            for (int t = 0; t < numFxTypes; ++t)
                r.type.addItem (fxTypeName (t), t + 2);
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

            r.name.setFont (juce::Font (juce::FontOptions (14.0f)));
            r.name.setColour (juce::Label::textColourId, colours::text);
            r.name.setMinimumHorizontalScale (0.7f);
            r.name.getFile = [this, i] { return processor.getFile (i); };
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
                s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
                s->setPopupDisplayEnabled (true, true, nullptr);
                addAndMakeVisible (s);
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

            r.timing.setFont (juce::Font (juce::FontOptions (12.0f)));
            r.timing.setColour (juce::Label::textColourId, colours::textDim);
            r.timing.setInterceptsMouseClicks (false, false);
            addAndMakeVisible (r.timing);

            r.timeline = std::make_unique<FxTimeline> (processor, i);
            r.timeline->onDragged = [this, i] { updateTiming (i); };
            addAndMakeVisible (*r.timeline);
        }

        processor.addChangeListener (this);
        processor.getDatabase().addChangeListener (this);
        lastBpm = processor.getHostBpm();
        lastLoop = processor.getLoopBeats();
        refresh();
        setSize (1120, 690);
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
        juce::CallOutBox::launchAsynchronously (std::move (picker), box.getBounds(), this);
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
        gridBox.setSelectedId (processor.getGridChoice() + 1, juce::dontSendNotification);
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());

        auto message = processor.getStatus();
        if (message.isEmpty() && processor.getDatabase().getFolders().isEmpty())
            message = "No sample folder yet: click the folder icon at the top right.";
        status.setText (message, juce::dontSendNotification);

        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            const int type = processor.getType (i);
            const auto colour = typeColour (type);
            r.power.setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.85f));
            r.power.setButtonText (r.power.getToggleState() ? "ON" : "OFF");
            r.type.setSelectedId (type + 2, juce::dontSendNotification);
            r.type.setColour (juce::ComboBox::textColourId, type >= 0 ? colour : colours::text);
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
                tip = file.getFullPathName() + "\nDrag the name into Ableton to drop the sample.";
                if (const int st = processor.getPitch (i); st != 0)
                    tip << " It arrives at its own pitch: set Transpose to " << (st > 0 ? "+" : "") << st << " st on the clip.";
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
    juce::Rectangle<int> FxEditor::rowBounds (int track) const
    {
        auto r = getLocalBounds().reduced (margin, 0);
        r.removeFromTop (10 + headerHeight + 8 + barHeight + 8);
        r.removeFromBottom (footerHeight + 8);
        const int h = (r.getHeight() - (numTracks - 1) * rowGap) / numTracks;
        return r.withHeight (h).translated (0, track * (h + rowGap));
    }

    void FxEditor::paint (juce::Graphics& g)
    {
        g.fillAll (colours::background);
        const juce::Font logo (juce::FontOptions (20.0f, juce::Font::bold));
        const int logoWidth = juce::GlyphArrangement::getStringWidthInt (logo, "DOVAKY ") + 1;
        g.setFont (logo);
        g.setColour (colours::text);
        g.drawText ("DOVAKY", margin, 10, logoWidth, headerHeight, juce::Justification::centredLeft);
        g.setColour (colours::accent);
        g.drawText ("FX", margin + logoWidth, 10, 40, headerHeight, juce::Justification::centredLeft);

        auto caption = [&] (const juce::String& text, const juce::Component& c, int width)
        {
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (11.0f)));
            g.drawText (text, c.getX() - width - 6, c.getY(), width, c.getHeight(), juce::Justification::centredRight);
        };
        caption ("ALL TRACKS", allStyle, 80);
        caption ("REPEAT EVERY", loopBox, 90);
        caption ("GRID", gridBox, 40);

        for (int i = 0; i < numTracks; ++i)
        {
            const auto b = rowBounds (i).toFloat();
            g.setColour (colours::panel);
            g.fillRoundedRectangle (b, 8.0f);
            g.setColour (typeColour (processor.getType (i)));
            g.fillRoundedRectangle (b.withWidth (4.0f).reduced (0.0f, 10.0f), 2.0f);
            const auto& r = rows[(size_t) i];
            const int st = processor.getPitch (i);
            g.setFont (juce::Font (juce::FontOptions (10.5f)));
            for (auto [slider, text, lit] : { std::tuple<const juce::Slider*, juce::String, bool> { &r.pitch, st == 0 ? juce::String ("PITCH") : (st > 0 ? "+" : "") + juce::String (st) + " st", st != 0 },
                                              { &r.volume, "VOL", false } })
            {
                g.setColour (lit ? colours::text : colours::textDim);
                g.drawText (text, slider->getBounds().withY (slider->getBottom() - 3).withHeight (13).expanded (6, 0), juce::Justification::centred);
            }
        }
    }

    void FxEditor::resized()
    {
        auto area = getLocalBounds().reduced (margin, 0);
        area.removeFromTop (10);
        auto header = area.removeFromTop (headerHeight).reduced (0, 3);
        header.removeFromLeft (142);
        undoButton.setBounds (header.removeFromLeft (30));
        header.removeFromLeft (2);
        redoButton.setBounds (header.removeFromLeft (30));
        libraryButton.setBounds (header.removeFromRight (32));
        header.removeFromRight (8);
        normalizeButton.setBounds (header.removeFromRight (88));
        header.removeFromRight (8);
        recentBox.setBounds (header.removeFromRight (124));

        area.removeFromTop (8);
        auto bar = area.removeFromTop (barHeight).reduced (0, 1);
        bar.removeFromLeft (92);
        allStyle.setBounds (bar.removeFromLeft (190));
        bar.removeFromLeft (8);
        allTime.setBounds (bar.removeFromLeft (170));
        gridBox.setBounds (bar.removeFromRight (84));
        bar.removeFromRight (56);
        loopBox.setBounds (bar.removeFromRight (90));

        status.setBounds (getLocalBounds().reduced (margin, 4).removeFromBottom (footerHeight));

        for (int i = 0; i < numTracks; ++i)
        {
            auto& r = rows[(size_t) i];
            auto b = rowBounds (i).reduced (12, 7);
            auto left = b.removeFromLeft (controlsWidth);
            b.removeFromLeft (14);

            auto line1 = left.removeFromTop (24);
            r.power.setBounds (line1.removeFromLeft (44));
            line1.removeFromLeft (6);
            r.type.setBounds (line1.removeFromLeft (118));
            line1.removeFromLeft (6);
            r.time.setBounds (line1.removeFromRight (136));
            line1.removeFromRight (6);
            r.style.setBounds (line1);

            left.removeFromTop (6);
            for (auto* s : { &r.volume, &r.pitch })
            {
                auto knob = left.removeFromRight (46);
                s->setBounds (knob.withSizeKeepingCentre (38, 38).withY (knob.getY() - 1));
            }
            left.removeFromRight (8);
            r.name.setBounds (left.removeFromTop (20));
            left.removeFromTop (2);
            auto line3 = left.removeFromTop (24);
            for (auto* button : { &r.previous, &r.next, &r.dice })
            {
                button->setBounds (line3.removeFromLeft (28));
                line3.removeFromLeft (4);
            }
            line3.removeFromLeft (8);
            r.play.setBounds (line3.removeFromLeft (28));

            r.timing.setBounds (b.removeFromBottom (15));
            r.timeline->setBounds (b);
        }
        if (libraryPanel != nullptr)
            libraryPanel->setBounds (getLocalBounds());
    }

    juce::AudioProcessorEditor* FxProcessor::createEditor() { return new FxEditor (*this); }
}
