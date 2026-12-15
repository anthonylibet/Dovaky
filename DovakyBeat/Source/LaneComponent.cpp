#include "LaneComponent.h"
#include "SoundBrowser.h"
#include "SampleClassifier.h"

namespace dovaky
{
    StepGrid::StepGrid (DovakyBeatProcessor& p, int laneIndex) : processor (p), lane (laneIndex) {}

    bool StepGrid::isWhole() const
    {
        return showsLoop() && processor.getLaneSteps (lane) > stepsForBars (processor.getPatternBars());
    }

    int StepGrid::numCells() const
    {
        return isWhole() ? processor.getLaneSteps (lane) : stepsPerBar;
    }

    juce::Rectangle<float> StepGrid::cellBounds (int cell) const
    {
        if (isWhole())
        {
            // Toute la boucle : des cases serrees, un trait entre les mesures
            const float w = (float) getWidth() / (float) juce::jmax (1, numCells());
            const float gap = w >= 6.0f ? 1.0f : 0.0f;
            return { (float) cell * w + gap * 0.5f, 0.0f, juce::jmax (0.5f, w - gap), (float) getHeight() };
        }
        constexpr float groupGap = 10.0f, gap = 4.0f;
        const float w = ((float) getWidth() - 3 * groupGap - 12 * gap) / (float) stepsPerBar;
        const float x = (float) cell * (w + gap) + (float) (cell / 4) * (groupGap - gap);
        return { x, 0.0f, w, (float) getHeight() };
    }

    int StepGrid::cellAt (juce::Point<int> pos) const
    {
        if (isWhole())
        {
            const int n = numCells();
            return juce::jlimit (0, n - 1, (int) std::floor ((float) pos.x * (float) n / (float) juce::jmax (1, getWidth())));
        }
        for (int c = 0; c < stepsPerBar; ++c)
        {
            const auto b = cellBounds (c);
            if ((float) pos.x >= b.getX() - 3.0f && (float) pos.x < b.getRight() + 3.0f)
                return c;
        }
        return -1;
    }

    void StepGrid::paintBarLines (juce::Graphics& g, int bars)
    {
        // Separateurs de mesures (et numeros si la place le permet)
        const float w = (float) getWidth() / (float) juce::jmax (1, bars);
        g.setFont (juce::Font (juce::FontOptions (9.5f)));
        for (int b = 0; b < bars; ++b)
        {
            const float x = (float) b * w;
            if (b > 0)
            {
                g.setColour (colours::text.withAlpha (b % 4 == 0 ? 0.35f : 0.16f));
                g.fillRect (x - 0.5f, 0.0f, 1.0f, (float) getHeight());
            }
            if (w >= 18.0f && (bars <= 16 || b % 4 == 0))
            {
                g.setColour (colours::textDim.withAlpha (0.7f));
                g.drawText (juce::String (b + 1), juce::Rectangle<float> (x + 3.0f, 1.0f, 24.0f, 11.0f), juce::Justification::topLeft);
            }
        }
    }

    void StepGrid::paintLoop (juce::Graphics& g, SampleData& sample)
    {
        const auto colour = processor.getLaneColour (lane);
        const int playing = processor.getLanePlayStep (lane);
        const auto& peaks = sample.overview();
        const int length = sample.buffer.getNumSamples();
        if (peaks.empty() || length <= 0)
            return;

        float maxPeak = 0.01f;
        for (auto v : peaks)
            maxPeak = juce::jmax (maxPeak, v);

        const bool whole = isWhole();
        const int cells = numCells();
        const int first = firstStep();
        const int slices = sample.numSlices();
        for (int c = 0; c < cells; ++c)
        {
            const int step = first + c;
            const bool plays = processor.getLoopStep (lane, step);
            const auto cell = cellBounds (c).reduced (0.0f, 2.0f);
            const float corner = whole ? 1.5f : 4.0f;

            g.setColour (plays ? colour.withAlpha (0.16f)
                               : ((c / 4) % 2 == 0 ? colours::cellOff : colours::cellOffAlt).darker (0.35f));
            g.fillRoundedRectangle (cell, corner);

            // Tranche de la loop jouee sur ce pas (la loop se repete si elle est plus courte que le pattern)
            const int slice = step % juce::jmax (1, slices);
            const int from = sample.sliceStart (slice);
            const int to = slice + 1 >= slices ? length : juce::jmax (from + 1, sample.sliceStart (slice + 1));
            const auto area = whole ? cell.reduced (0.0f, 3.0f) : cell.reduced (2.0f, 3.0f);
            const int width = juce::jmax (1, (int) area.getWidth());
            const float mid = area.getCentreY(), half = area.getHeight() * 0.5f / maxPeak;
            g.setColour (plays ? colour : colours::textDim.withAlpha (0.35f));
            for (int x = 0; x < width; ++x)
            {
                const auto a = (size_t) juce::jlimit (0, (int) peaks.size() - 1,
                                                      (int) ((juce::int64) (from + (juce::int64) (to - from) * x / width) * (juce::int64) peaks.size() / length));
                const auto b = (size_t) juce::jlimit ((int) a, (int) peaks.size() - 1,
                                                      (int) ((juce::int64) (from + (juce::int64) (to - from) * (x + 1) / width) * (juce::int64) peaks.size() / length));
                float v = 0.0f;
                for (auto i = a; i <= b; ++i)
                    v = juce::jmax (v, peaks[i]);
                const float h = juce::jmax (0.5f, v * half);
                g.drawVerticalLine ((int) area.getX() + x, mid - h, mid + h);
            }

            if (step == playing)
            {
                g.setColour (juce::Colours::white.withAlpha (plays ? 0.5f : 0.25f));
                if (whole)
                    g.fillRect (cellBounds (c).withTrimmedTop (2.0f).withTrimmedBottom (2.0f).withWidth (juce::jmax (2.0f, cellBounds (c).getWidth())));
                else
                    g.drawRoundedRectangle (cellBounds (c).reduced (1.0f, 3.0f), 4.0f, 2.0f);
            }
        }

        if (whole)
            paintBarLines (g, cells / stepsPerBar);
    }

    void StepGrid::paintMidi (juce::Graphics& g)
    {
        const auto colour = processor.getLaneColour (lane);
        const auto clip = processor.getMidiClip (lane);
        auto area = getLocalBounds().toFloat().reduced (0.0f, 2.0f);
        g.setColour (colours::cellOff.darker (0.2f));
        g.fillRoundedRectangle (area, 4.0f);

        if (clip == nullptr || clip->notes.empty())
        {
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (clip == nullptr ? fr ("MIDI mode: click to write notes, or drop a .mid file")
                                        : fr ("No notes yet: click to open the MIDI editor"),
                        getLocalBounds(), juce::Justification::centred);
            return;
        }

        const double length = juce::jmax (0.25, clip->lengthBeats);
        const int bars = juce::jmax (1, (int) std::round (length / 4.0));   // mesures de 4 temps
        const int low = clip->lowestNote(), high = clip->highestNote();
        const int range = juce::jmax (12, high - low + 1);
        const int bottomNote = low - (range - (high - low + 1)) / 2;
        auto roll = area.reduced (2.0f, 4.0f).withTrimmedTop (bars <= 16 ? 9.0f : 0.0f);
        const float rowH = roll.getHeight() / (float) range;
        const float beatW = area.getWidth() / (float) length;

        // Temps (traits fins) quand ils sont assez espaces
        if (beatW >= 8.0f)
        {
            g.setColour (colours::text.withAlpha (0.06f));
            for (int b = 1; b < (int) std::ceil (length); ++b)
                if (b % 4 != 0)
                    g.fillRect ((float) b * beatW, area.getY(), 1.0f, area.getHeight());
        }
        // Les C, reperes de la hauteur
        g.setColour (colours::text.withAlpha (0.05f));
        for (int n = bottomNote; n < bottomNote + range; ++n)
            if (n % 12 == 0)
                g.fillRect (roll.getX(), roll.getBottom() - (float) (n - bottomNote + 1) * rowH, roll.getWidth(), rowH);

        paintBarLines (g, bars);

        const bool hasSample = processor.getSample (lane) != nullptr;
        for (const auto& n : clip->notes)
        {
            const float x = area.getX() + (float) (n.start * beatW);
            const float w = juce::jmax (2.0f, (float) (n.length * beatW) - 1.0f);
            const float y = roll.getBottom() - (float) (n.note - bottomNote + 1) * rowH;
            g.setColour ((hasSample ? colour : colours::textDim).withMultipliedBrightness (0.55f + 0.45f * (float) n.velocity / 127.0f));
            g.fillRoundedRectangle (x, y - juce::jmax (0.0f, 3.0f - rowH) * 0.5f, w, juce::jmax (3.0f, rowH - 1.0f), 1.5f);
        }

        // Tete de lecture, sur la longueur propre du clip
        if (processor.getPlayStep() >= 0)
        {
            const double pos = std::fmod (processor.getPlayPosition(), length);
            const float x = area.getX() + (float) ((pos < 0.0 ? pos + length : pos) * beatW);
            g.setColour (juce::Colours::white.withAlpha (0.6f));
            g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());
        }

        if (! hasSample)
        {
            g.setColour (colours::text);
            g.setFont (juce::Font (juce::FontOptions (12.0f)));
            g.drawText (fr ("Pick a sound: the notes will play it, tuned on C"), getLocalBounds(), juce::Justification::centred);
        }
    }

    bool StepGrid::showsLoop() const
    {
        if (! processor.isLoopMode (lane))
            return false;
        const auto s = processor.getSample (lane);
        return s != nullptr && s->isLoop();
    }

    void StepGrid::paint (juce::Graphics& g)
    {
        if (processor.isMidiMode (lane))
        {
            paintMidi (g);
            return;
        }
        if (processor.isLoopMode (lane))
        {
            if (auto s = processor.getSample (lane); s != nullptr && s->isLoop())
                paintLoop (g, *s);
            else
            {
                g.setColour (colours::textDim);
                g.setFont (juce::Font (juce::FontOptions (12.0f)));
                g.drawText (juce::String ("Loop mode: pick a loop (arrows, dice or drag and drop)"),
                            getLocalBounds(), juce::Justification::centred);
            }
            return;
        }

        const auto colour = processor.getLaneColour (lane);
        const int playing = processor.getPlayStep();

        for (int c = 0; c < stepsPerBar; ++c)
        {
            const int step = currentBar * stepsPerBar + c;
            const auto state = processor.getStep (lane, step);
            auto r = cellBounds (c).reduced (0.0f, 2.0f);

            g.setColour ((c / 4) % 2 == 0 ? colours::cellOff : colours::cellOffAlt);
            g.fillRoundedRectangle (r, 4.0f);

            if (state != stepOff)
            {
                // La hauteur remplie = la velocite (case pleine a 127)
                const float v = (float) velocityForStep (state) / 127.0f;
                g.setColour (colour.withMultipliedBrightness (0.45f + 0.3f * v));
                g.fillRoundedRectangle (r.withTop (r.getBottom() - juce::jmax (4.0f, r.getHeight() * v)), 4.0f);

                if (step == velocityStep)
                {
                    g.setColour (juce::Colours::white);
                    g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
                    g.drawText (juce::String (velocityForStep (state)), r.withHeight (16.0f).translated (0.0f, 2.0f),
                                juce::Justification::centred);
                }
            }

            if (step == playing)
            {
                g.setColour (juce::Colours::white.withAlpha (state == stepOff ? 0.25f : 0.5f));
                g.drawRoundedRectangle (cellBounds (c).reduced (1.0f, 3.0f), 4.0f, 2.0f);
            }
        }
    }

    void StepGrid::apply (int cell)
    {
        if (cell < 0 || cell == lastPainted)
            return;
        lastPainted = cell;
        if (loopEditing)
            processor.setLoopStep (lane, firstStep() + cell, paintValue != stepOff);
        else
            processor.setStep (lane, currentBar * stepsPerBar + cell, paintValue);
        repaint();
    }

    void StepGrid::mouseDown (const juce::MouseEvent& e)
    {
        if (processor.isMidiMode (lane))
        {
            if (onEditMidi && ! e.mods.isPopupMenu())
                onEditMidi();   // les notes se changent dans l'editeur MIDI
            return;
        }
        const int cell = cellAt (e.getPosition());
        if (cell < 0)
            return;

        loopEditing = showsLoop();
        if (loopEditing)
        {
            // A l'envers d'un pattern : un clic coupe ce 1/16 de la loop, un second le rejoue.
            paintValue = processor.getLoopStep (lane, firstStep() + cell) ? stepOff : stepOn;
            lastPainted = -1;
            apply (cell);
            return;
        }

        const int step = currentBar * stepsPerBar + cell;
        const auto current = processor.getStep (lane, step);
        if (e.mods.isPopupMenu())
        {
            // Clic droit + glisser vers le haut / le bas : velocite de ce pas (pose a 127 s'il etait vide)
            velocityStep = step;
            velocityAtDown = current == stepOff ? (int) stepOn : velocityForStep (current);
            processor.setStep (lane, step, (uint8_t) velocityAtDown);
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
            repaint();
            return;
        }

        paintValue = current == stepOff ? stepOn : stepOff;
        lastPainted = -1;
        apply (cell);
    }

    void StepGrid::mouseDrag (const juce::MouseEvent& e)
    {
        if (velocityStep >= 0)
        {
            int v = juce::jlimit (1, 127, juce::roundToInt (velocityAtDown - e.getDistanceFromDragStartY() * velocityPerPixel));
            if (e.mods.isShiftDown())
                v = snapVelocity (v);   // 8 crans
            processor.setStep (lane, velocityStep, (uint8_t) v);
            repaint();
            return;
        }
        if (! processor.isMidiMode (lane))
            apply (cellAt (e.getPosition()));
    }

    void StepGrid::mouseUp (const juce::MouseEvent&)
    {
        if (velocityStep >= 0)
        {
            velocityStep = -1;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            repaint();
        }
    }

    void LaneComponent::openFilter()
    {
        auto popup = std::make_unique<FilterPopup> (processor.getFilter (lane), colour);
        juce::Component::SafePointer<LaneComponent> safe (this);
        popup->onChange = [safe] (const juce::String& text)
        {
            if (safe != nullptr) { safe->processor.setFilter (safe->lane, text); safe->refresh(); }
        };
        popup->onReturn = [safe] { if (safe != nullptr) { safe->processor.randomSample (safe->lane); safe->refresh(); } };
        juce::CallOutBox::launchAsynchronously (std::move (popup), filterButton.getScreenBounds(), nullptr);
    }

    void LaneComponent::openStylePicker (juce::Component* anchor)
    {
        if (anchor == nullptr)
            anchor = &style;
        const bool loop = processor.isLoopMode (lane);
        const int category = processor.getCategory (lane);
        auto& db = processor.getDatabase();
        auto picker = std::make_unique<StylePicker> (db.getStyleFamilies (category, loop), db.getFiles (category, {}, {}, {}, loop).size(),
                                                     processor.getStyle (lane), colour,
                                                     fr ("Style  \xc2\xb7  ") + processor.getLaneName (lane) + (loop ? " loops" : ""));
        juce::Component::SafePointer<LaneComponent> safe (this);
        picker->onChange = [safe] (const juce::String& filter)
        {
            if (safe == nullptr)
                return;
            safe->processor.setStyle (safe->lane, filter);   // compteur et selecteur a jour pendant le choix
            safe->refresh();
        };
        picker->onClose = [safe] (const juce::String&, bool changed)
        {
            if (safe == nullptr || ! changed)
                return;
            safe->processor.randomSample (safe->lane);       // un son du (des) style(s) choisi(s)
            safe->refresh();
        };
        auto* top = getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (picker), top->getLocalArea (anchor->getParentComponent(), anchor->getBounds()), top);
    }

    LaneComponent::LaneComponent (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex)), thumbnail (p, laneIndex), grid (p, laneIndex)
    {
        rebuildCategories();
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
        category.setColour (juce::ComboBox::textColourId, colour);
        category.setColour (juce::ComboBox::backgroundColourId, colours::background);
        category.setTooltip (fr ("Sound type of this track"));
        category.onChange = [this] { processor.setCategory (lane, category.getSelectedId() - 1); refresh(); };
        addAndMakeVisible (category);

        style.setTooltip (fr ("Style: Splice tags, or guessed from the pack name"));
        style.onOpen = [this] { openStylePicker(); };
        addAndMakeVisible (style);

        sampleName.setFont (juce::Font (juce::FontOptions (13.5f)));
        sampleName.setColour (juce::Label::textColourId, colours::text);
        sampleName.setMinimumHorizontalScale (0.6f);
        sampleName.getFile = [this] { return processor.getSampleFile (lane); };
        addAndMakeVisible (sampleName);

        position.setFont (juce::Font (juce::FontOptions (11.0f)));
        position.setColour (juce::Label::textColourId, colours::textDim);
        position.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (position);

        prev.onClick = [this] { processor.stepSample (lane, -1); };
        next.onClick = [this] { processor.stepSample (lane, +1); };
        dice.onClick = [this] { processor.randomSample (lane); };
        play.onClick = [this] { processor.preview (lane); };
        lock.setClickingTogglesState (true);
        lock.onClick = [this] { processor.setLocked (lane, lock.getToggleState()); };
        thumbnail.onClick = [this]
        {
            if (compact)
            {
                if (onOpenSound) onOpenSound (lane);
            }
            else if (onEditShape && ! processor.isLoopMode (lane))
            {
                onEditShape (lane);
            }
        };
        thumbnail.getDragFile = [this] { return compact ? processor.getSampleFile (lane) : juce::File(); };
        grid.onEditMidi = [this] { if (onEditMidi) onEditMidi (lane); };
        addAndMakeVisible (thumbnail);

        samePack.setClickingTogglesState (true);
        samePack.onClick = [this] { processor.setSamePack (lane, samePack.getToggleState()); refresh(); };
        addAndMakeVisible (samePack);
        similar.setClickingTogglesState (true);
        similar.onClick = [this] { processor.setSimilar (lane, similar.getToggleState()); refresh(); };
        addAndMakeVisible (similar);
        play.setIconColour (colour);
        for (auto* b : { &prev, &next, &dice, &play, &lock })
            addAndMakeVisible (*b);

        filterButton.onClick = [this] { openFilter(); };
        addAndMakeVisible (filterButton);

        tune.setIconColour (colour);
        tune.setClickingTogglesState (true);
        tune.onClick = [this] { processor.setTuned (lane, tune.getToggleState()); updateTuneButton(); };
        addAndMakeVisible (tune);

        modeButton.setTooltip (fr ("Track mode (click to change):\n"
                                   "SHOT: a one-shot sound triggered by the pattern.\n"
                                   "LOOP: a loop synced to the tempo; the grid shows its waveform, click a 1/16 to mute it.\n"
                                   "MIDI: drop a .mid file: its notes play the sound, tuned on C."));
        modeButton.setColour (juce::TextButton::buttonOnColourId, colour.withMultipliedBrightness (0.8f));
        modeButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        modeButton.onClick = [this] { openModeMenu(); };
        addAndMakeVisible (modeButton);

        star.setIconColour (juce::Colour (0xffffc23d));
        star.onClick = [this] { processor.toggleFavourite (lane); refresh(); };
        addAndMakeVisible (star);
        favouritesButton.setClickingTogglesState (true);
        favouritesButton.onClick = [this] { processor.setFavouritesOnly (lane, favouritesButton.getToggleState()); refresh(); };
        addAndMakeVisible (favouritesButton);

        mute.setClickingTogglesState (true);
        mute.setTooltip ("Mute");
        mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff4d6d));
        addAndMakeVisible (mute);
        solo.setClickingTogglesState (true);
        solo.setTooltip ("Solo: only the solo tracks play (Ableton export ignores solo)");
        solo.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffffc23d));
        solo.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        addAndMakeVisible (solo);


        for (auto* s : { &volume, &pitch })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s->setPopupDisplayEnabled (true, true, nullptr);
            s->setColour (juce::Slider::rotarySliderFillColourId, colour);
            addAndMakeVisible (*s);
        }
        volume.setName ("vol");
        pitch.setName ("pitch");

        for (auto* l : { &volumeLabel, &pitchLabel, &shapeLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (10.0f)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            l->setJustificationType (juce::Justification::centred);
            addAndMakeVisible (*l);
        }
        volumeLabel.setText ("VOL", juce::dontSendNotification);
        pitchLabel.setText ("PITCH", juce::dontSendNotification);
        shapeLabel.setText ("SHAPE", juce::dontSendNotification);
        shapeLabel.setInterceptsMouseClicks (false, false);

        volumeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "vol"), volume);
        pitchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "pitch"), pitch);
        muteAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "mute"), mute);
        soloAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "solo"), solo);
        volume.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        pitch.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + " st"; };

        grip.setColour (colour);
        grip.setTooltip (fr ("Drag this track into Ableton: it arrives like with Send to Ableton "
                             "(sound, Simpler or audio loop, levels, colour)."));
        grip.makeFile = [this] { return processor.prepareLaneDrag (lane); };
        addAndMakeVisible (grip);

        addAndMakeVisible (grid);
        refresh();
    }

    void LaneComponent::rebuildCategories()
    {
        // Les types (loops) ne sont proposes qu'en mode loop.
        const bool loop = processor.isLoopMode (lane);
        if (category.getNumItems() > 0 && categoriesForLoop == loop)
            return;
        categoriesForLoop = loop;
        category.clear (juce::dontSendNotification);
        for (int c = 0; c < numCategories; ++c)
            if (isLaneCategory (c) && (loop || ! isLoopOnlyCategory (c)))
                category.addItem (juce::String::fromUTF8 (categoryInfo (c).label), c + 1);
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
    }

    namespace
    {
        juce::String displayNames (const juce::StringArray& styles)
        {
            juce::StringArray names;
            for (auto& st : styles)
                names.add (styleDisplayName (st));
            return names.joinIntoString (", ");
        }
    }

    void LaneComponent::rebuildStyles()
    {
        // Le selecteur affiche seulement le(s) nom(s) ; le panneau montre les familles et les nombres de sons.
        const auto current = processor.getStyle (lane);
        const auto label = styleFilterLabel (current);
        if (style.getText() != label)
            style.setText (label, juce::dontSendNotification);

        juce::StringArray names;
        for (auto& p : styleFilterParts (current))
            names.add (p.startsWith ("family:") ? p.fromFirstOccurrenceOf ("family:", false, false) : styleDisplayName (p));
        style.setTooltip (names.isEmpty() ? fr ("Style: every style. Click to choose one or several styles")
                                          : fr ("Styles: ") + names.joinIntoString (", ") + fr (" (sounds of any of them). Click to change"));
    }

    void LaneComponent::applyColour()
    {
        category.setColour (juce::ComboBox::textColourId, colour);
        play.setIconColour (colour);
        tune.setIconColour (colour);
        modeButton.setColour (juce::TextButton::buttonOnColourId, colour.withMultipliedBrightness (0.8f));
        grip.setColour (colour);
        for (auto* s : { &volume, &pitch })
            s->setColour (juce::Slider::rotarySliderFillColourId, colour);
        for (auto* b : { &lock, &favouritesButton })
            b->setOnColour (compact ? colour.withAlpha (0.38f) : colours::accent.withAlpha (0.35f));
        play.setCornerRadius (compact ? 100.0f : 5.0f);
        thumbnail.repaint();
        grid.repaint();
        repaint();
    }

    void LaneComponent::refresh()
    {
        // Couleur du type de son (elle change avec le type, ou dans Settings > Track colours)
        if (const auto c = processor.getLaneColour (lane); c != colour)
        {
            colour = c;
            applyColour();
        }
        rebuildCategories();
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
        const int mode = processor.getLaneMode (lane);
        modeButton.setToggleState (mode != modeShot, juce::dontSendNotification);
        modeButton.setButtonText (laneModeName (mode));
        shapeLabel.setText (mode == modeLoop ? "LOOP" : "SHAPE", juce::dontSendNotification);
        rebuildStyles();

        const auto file = processor.getSampleFile (lane);
        SampleEntry entry;
        const bool known = file != juce::File() && processor.getDatabase().getEntry (file, entry);

        if (file == juce::File())
        {
            sampleName.setText (juce::String::fromUTF8 ("\u2014 drop a sound here or use the arrows \u2014"), juce::dontSendNotification);
            sampleName.setTooltip ({});
        }
        else
        {
            sampleName.setText (file.getFileNameWithoutExtension(), juce::dontSendNotification);   // le pack est dans l'infobulle
            juce::String tip = file.getFullPathName();
            if (known)
            {
                tip << "\n" << fr ("Pack: ") << entry.pack;
                tip << "\n" << fr ("Styles: ") << (entry.styles.isEmpty() ? juce::String ("unknown") : displayNames (entry.styles));
                tip << "\n" << fr ("Tags: ") << (entry.tags.isEmpty() ? juce::String ("-") : entry.tags.joinIntoString (", "));
                tip << "\n" << (entry.source == "splice" ? fr ("Info: Splice app") : fr ("Info: guessed from the name"));
            }
            tip << "\n" << fr ("Drag the name into Ableton to drop the original sample.");
            sampleName.setTooltip (tip);
        }
        if (mode == modeMidi)
        {
            const auto clip = processor.getMidiClip (lane);
            juce::String tip = clip == nullptr ? fr ("MIDI mode: drop a .mid file on this track")
                                               : fr ("MIDI: ") + clip->name + " (" + juce::String (clip->bars()) + (clip->bars() > 1 ? " bars, " : " bar, ")
                                                     + juce::String ((int) clip->notes.size()) + " notes)";
            if (file != juce::File())
                tip << "\n" << (processor.isMidiRootDetected (lane)
                                    ? fr ("Sound pitch: ") + juce::MidiMessage::getMidiNoteName (juce::roundToInt (processor.getMidiRoot (lane)), true, true, 3)
                                          + fr (", moved to C so the notes are in tune")
                                    : fr ("Sound pitch unknown: played as if it were a C"));
            sampleName.setTooltip (tip + "\n\n" + sampleName.getTooltip());
        }

        const bool fav = processor.isFavourite (lane);
        star.setToggleState (fav, juce::dontSendNotification);
        star.setEnabled (file != juce::File());
        star.setTooltip (fav ? fr ("In your favourites (click to remove)")
                             : fr ("Keep this sound in the favourites, then keep searching"));
        const int favCount = processor.getFavourites (lane).size();
        favouritesButton.setToggleState (processor.isFavouritesOnly (lane), juce::dontSendNotification);
        favouritesButton.setTooltip (processor.isFavouritesOnly (lane)
            ? fr ("Favourites only: ◀ ▶ and 🎲 browse your ") + juce::String (favCount) + fr (" favourite sounds of this type. Click to turn off.")
            : fr ("Favourites only: ◀ ▶ and 🎲 browse the sounds you starred (") + juce::String (favCount) + fr (" for this type)"));

        int total = 0;
        const int index = processor.getLibraryPosition (lane, total);
        const auto unit = processor.isLoopMode (lane) ? juce::String (" loops") : juce::String (" sounds");
        position.setText (total == 0 ? (processor.isLoopMode (lane) ? juce::String ("0 loops") : juce::String ("0 sounds"))
                                     : (index >= 0 ? juce::String (index + 1) + " / " + juce::String (total)
                                                   : juce::String (total) + unit),
                          juce::dontSendNotification);

        lock.setToggleState (processor.isLocked (lane), juce::dontSendNotification);
        updateShapeIndicator();

        const auto pack = processor.getLanePack (lane);
        samePack.setToggleState (processor.isSamePack (lane), juce::dontSendNotification);
        samePack.setEnabled (pack.isNotEmpty() || processor.isSamePack (lane));
        samePack.setTooltip (pack.isEmpty()
            ? fr ("Stay in the same pack (sound outside the library: unknown pack)")
            : fr ("Stay in the pack “") + pack + fr ("”: ◀ ▶ and 🎲 only pick from this pack")
              + (processor.isSamePack (lane) && total > 0 ? fr (" (") + juce::String (total) + fr (" sounds)") : juce::String()));
        const auto reference = processor.getSimilarReference (lane);
        similar.setToggleState (reference != juce::File(), juce::dontSendNotification);
        similar.setEnabled (known || reference != juce::File());
        similar.setTooltip (reference == juce::File()
            ? fr ("Similar sounds: click to make ◀ ▶ and 🎲 pick the sounds that sound closest to this one")
            : fr ("Similar to “") + reference.getFileNameWithoutExtension()
              + fr ("”: ◀ ▶ go from the closest to the farthest, 🎲 picks one of the 12 closest. Click to turn off."));
        const auto words = processor.getFilter (lane).trim();
        filterButton.setToggleState (words.isNotEmpty(), juce::dontSendNotification);
        filterButton.setTooltip (words.isEmpty() ? fr ("Word filter (e.g. punchy, 909)")
                                                 : fr ("Filter: “") + words + fr ("” (click to edit)"));
        updateTuneButton();
    }

    void LaneComponent::updateTuneButton()
    {
        const auto info = processor.getTuningInfo (lane);
        tune.setEnabled (info.available || info.enabled);
        if (tune.getToggleState() != info.enabled)
            tune.setToggleState (info.enabled, juce::dontSendNotification);
        tune.setTooltip (info.description);

        const float normDb = processor.getNormalizeGainDb (lane);
        const auto volumeTip = processor.isNormalizing() && processor.getSampleFile (lane) != juce::File()
                                   ? fr ("Track volume. Sample normalization: ")
                                         + (normDb >= 0.0f ? "+" : "") + juce::String (normDb, 1) + " dB"
                                   : juce::String ("Track volume");
        if (volume.getTooltip() != volumeTip)
            volume.setTooltip (volumeTip);
    }

    void LaneComponent::updateShapeIndicator()
    {
        thumbnail.refreshIfChanged();
        updateTuneButton();
    }

    void LaneComponent::setCompact (bool compactView)
    {
        compact = compactView;
        for (juce::Component* c : { (juce::Component*) &style, (juce::Component*) &sampleName, (juce::Component*) &position,
                                    (juce::Component*) &samePack, (juce::Component*) &similar, (juce::Component*) &filterButton,
                                    (juce::Component*) &tune, (juce::Component*) &modeButton, (juce::Component*) &pitch,
                                    (juce::Component*) &volumeLabel, (juce::Component*) &pitchLabel, (juce::Component*) &shapeLabel })
            c->setVisible (! compact);
        thumbnail.setFixedTooltip (compact ? fr ("Click: this sound's settings (shape, search, Ableton). Drag: the original sample into Ableton")
                                           : juce::String());
        applyColour();
        resized();
        repaint();
    }

    void LaneComponent::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, compact ? 7.0f : 8.0f);

        g.setColour (colour);
        if (compact)
        {
            g.fillRoundedRectangle (r.withWidth (3.0f), 1.5f);
            // fonds des groupes de boutons (fleches / favoris + verrou)
            g.setColour (colours::background);
            for (auto group : { prev.getBounds().getUnion (dice.getBounds()), star.getBounds().getUnion (lock.getBounds()) })
                g.fillRoundedRectangle (group.expanded (2).toFloat(), 6.0f);
        }
        else
        {
            g.fillRoundedRectangle (r.withWidth (5.0f), 2.5f);
        }

        if (dragHover)
        {
            g.setColour (colour.withAlpha (0.18f));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (colour);
            g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);
        }
    }

    void LaneComponent::resized()
    {
        if (compact)
        {
            // Une ligne : [grip] (play) [type v] [vignette] [< > de] [* *= verrou] [grille .........] (vol) M S
            auto r = getLocalBounds().withTrimmedLeft (4).withTrimmedRight (8);
            grip.setBounds (r.removeFromLeft (14).reduced (0, 6));
            r.removeFromLeft (2);
            play.setBounds (r.removeFromLeft (28).withSizeKeepingCentre (28, 28));
            r.removeFromLeft (8);
            category.setBounds (r.removeFromLeft (108).withSizeKeepingCentre (108, 28));
            r.removeFromLeft (8);
            thumbnail.setBounds (r.removeFromLeft (100).reduced (0, 7));
            r.removeFromLeft (10);
            auto seg = r.removeFromLeft (3 * 25).withSizeKeepingCentre (3 * 25, 24);
            for (juce::Component* b : { &prev, &next, &dice })
                b->setBounds (seg.removeFromLeft (25));
            r.removeFromLeft (10);
            seg = r.removeFromLeft (3 * 26).withSizeKeepingCentre (3 * 26, 24);
            for (juce::Component* b : { &star, &favouritesButton, &lock })
                b->setBounds (seg.removeFromLeft (26));
            r.removeFromLeft (12);

            solo.setBounds (r.removeFromRight (24).withSizeKeepingCentre (24, 24));
            r.removeFromRight (3);
            mute.setBounds (r.removeFromRight (24).withSizeKeepingCentre (24, 24));
            r.removeFromRight (8);
            volume.setBounds (r.removeFromRight (34).withSizeKeepingCentre (34, 34));
            r.removeFromRight (10);
            grid.setBounds (r.reduced (0, 6));
            return;
        }

        auto r = getLocalBounds().reduced (10, 8);
        grip.setBounds (r.getX() - 1, r.getY(), 16, r.getHeight());   // a cote de la bande de couleur
        r.removeFromLeft (16);

        auto left = r.removeFromLeft (440);
        r.removeFromLeft (12);

        // Mute et Solo empiles tout a droite
        auto muteSolo = r.removeFromRight (26);
        r.removeFromRight (10);
        const int msH = juce::jmin (26, (muteSolo.getHeight() - 4) / 2);
        muteSolo = muteSolo.withSizeKeepingCentre (muteSolo.getWidth(), msH * 2 + 4);
        mute.setBounds (muteSolo.removeFromTop (msH));
        solo.setBounds (muteSolo.removeFromBottom (msH));

        auto knobs = r.removeFromRight (102);
        r.removeFromRight (8);
        auto shapeArea = r.removeFromRight (124);
        r.removeFromRight (10);
        grid.setBounds (r.reduced (0, 4));

        shapeLabel.setBounds (shapeArea.removeFromTop (12));
        shapeArea.removeFromTop (3);
        thumbnail.setBounds (shapeArea.reduced (0, 1));

        const int knobW = knobs.getWidth() / 2;
        std::pair<juce::Label*, juce::Slider*> pairs[] = { { &volumeLabel, &volume }, { &pitchLabel, &pitch } };
        for (auto& [label, slider] : pairs)
        {
            auto k = knobs.removeFromLeft (knobW);
            label->setBounds (k.removeFromTop (12));
            slider->setBounds (k);
        }

        const int rowH = juce::jmin (28, (left.getHeight() - 6) / 2);
        auto top = left.removeFromTop (rowH);
        category.setBounds (top.removeFromLeft (104));
        top.removeFromLeft (6);
        modeButton.setBounds (top.removeFromLeft (46));
        top.removeFromLeft (8);
        position.setBounds (top.removeFromRight (56));
        top.removeFromRight (4);
        tune.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        star.setBounds (top.removeFromRight (26));
        top.removeFromRight (4);
        sampleName.setBounds (top);

        left.removeFromTop (6);
        auto bottom = left.removeFromTop (rowH);
        for (juce::Component* b : { &prev, &next, &dice, &similar, &samePack, &favouritesButton, &play, &lock })
        {
            b->setBounds (bottom.removeFromLeft (30));
            bottom.removeFromLeft (4);
        }
        bottom.removeFromLeft (4);
        filterButton.setBounds (bottom.removeFromRight (30));
        bottom.removeFromRight (4);
        bottom.removeFromRight (6);
        style.setBounds (bottom);
    }

    bool LaneComponent::isInterestedInFileDrag (const juce::StringArray& files)
    {
        return files.size() == 1 && (isMidiFile (juce::File (files[0])) || isAudioFile (juce::File (files[0])));
    }

    void LaneComponent::filesDropped (const juce::StringArray& files, int, int)
    {
        dragHover = false;
        repaint();
        if (files.isEmpty())
            return;
        const juce::File file (files[0]);
        if (isMidiFile (file))
            processor.loadMidi (lane, file);   // la piste passe en mode MIDI
        else
            processor.loadSample (lane, file);
        refresh();
        grid.repaint();
    }

    void LaneComponent::chooseMidiFile()
    {
        const auto current = processor.getMidiFile (lane);
        midiChooser = std::make_unique<juce::FileChooser> (fr ("MIDI file for this track"),
                                                           current != juce::File() ? current.getParentDirectory()
                                                                                   : juce::File::getSpecialLocation (juce::File::userMusicDirectory),
                                                           "*.mid;*.midi");
        juce::Component::SafePointer<LaneComponent> safe (this);
        midiChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe] (const juce::FileChooser& chooser)
                                  {
                                      if (safe == nullptr || chooser.getResult() == juce::File())
                                          return;
                                      safe->processor.loadMidi (safe->lane, chooser.getResult());
                                      safe->refresh();
                                      safe->grid.repaint();
                                  });
    }

    void LaneComponent::openModeMenu (juce::Component* target)
    {
        if (target == nullptr)
            target = &modeButton;
        const int mode = processor.getLaneMode (lane);
        const auto clip = processor.getMidiClip (lane);
        juce::PopupMenu menu;
        menu.addSectionHeader (fr ("Track mode"));
        menu.addItem (1, fr ("One-shot  (pattern steps)"), true, mode == modeShot);
        menu.addItem (2, fr ("Loop  (tempo-synced loop)"), true, mode == modeLoop);
        menu.addItem (3, clip != nullptr ? fr ("MIDI  (") + clip->name + ")" : fr ("MIDI  (write notes)"), true, mode == modeMidi);
        menu.addSeparator();
        menu.addItem (5, fr ("Edit the MIDI notes…"));
        menu.addItem (4, clip != nullptr ? fr ("Load another MIDI file…") : fr ("Load a MIDI file…"));
        menu.addItem (6, fr ("Import the MIDI clip selected in Ableton"));

        juce::Component::SafePointer<LaneComponent> safe (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [safe, clip] (int result)
        {
            if (safe == nullptr || result == 0)
                return;
            auto& p = safe->processor;
            if (result == 4)
            {
                safe->chooseMidiFile();
                return;
            }
            if (result == 6)
            {
                p.importAbletonClip (safe->lane);
                return;
            }
            if ((result == 3 || result == 5) && clip == nullptr)
            {
                // Pas encore de clip : un clip vide de la longueur du motif, a remplir dans l'editeur
                p.applyMidiClip (safe->lane, MidiClip::fromNotes ({}, p.getLaneName (safe->lane), p.getPatternBars() * 4.0));
            }
            if (result == 5 || ((result == 3) && clip == nullptr))
            {
                if (! p.isMidiMode (safe->lane))
                    p.setLaneMode (safe->lane, modeMidi);
                safe->refresh();
                safe->grid.repaint();
                if (safe->onEditMidi)
                    safe->onEditMidi (safe->lane);
                return;
            }
            p.setLaneMode (safe->lane, result == 1 ? modeShot : result == 2 ? modeLoop : modeMidi);
            safe->refresh();
            safe->grid.repaint();
        });
    }

}
