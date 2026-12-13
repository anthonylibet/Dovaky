#include "LaneComponent.h"
#include "SampleClassifier.h"

namespace dovaky
{
    StepGrid::StepGrid (DovakyBeatProcessor& p, int laneIndex) : processor (p), lane (laneIndex) {}

    juce::Rectangle<float> StepGrid::cellBounds (int cell) const
    {
        constexpr float groupGap = 10.0f, gap = 4.0f;
        const float w = ((float) getWidth() - 3 * groupGap - 12 * gap) / (float) stepsPerBar;
        const float x = (float) cell * (w + gap) + (float) (cell / 4) * (groupGap - gap);
        return { x, 0.0f, w, (float) getHeight() };
    }

    int StepGrid::cellAt (juce::Point<int> pos) const
    {
        for (int c = 0; c < stepsPerBar; ++c)
        {
            const auto b = cellBounds (c);
            if ((float) pos.x >= b.getX() - 3.0f && (float) pos.x < b.getRight() + 3.0f)
                return c;
        }
        return -1;
    }

    void StepGrid::paintLoop (juce::Graphics& g, SampleData& sample)
    {
        const auto colour = laneColour (lane);
        const int playing = processor.getPlayStep();
        const auto& peaks = sample.overview();
        const int length = sample.buffer.getNumSamples();
        if (peaks.empty() || length <= 0)
            return;

        float maxPeak = 0.01f;
        for (auto v : peaks)
            maxPeak = juce::jmax (maxPeak, v);

        const int slices = sample.numSlices();
        for (int c = 0; c < stepsPerBar; ++c)
        {
            const int step = currentBar * stepsPerBar + c;
            const bool plays = processor.getLoopStep (lane, step);
            const auto cell = cellBounds (c).reduced (0.0f, 2.0f);

            g.setColour (plays ? colour.withAlpha (0.16f)
                               : ((c / 4) % 2 == 0 ? colours::cellOff : colours::cellOffAlt).darker (0.35f));
            g.fillRoundedRectangle (cell, 4.0f);

            // Tranche de la loop jouee sur ce pas (la loop se repete si elle est plus courte que le pattern)
            const int slice = step % juce::jmax (1, slices);
            const int from = sample.sliceStart (slice);
            const int to = slice + 1 >= slices ? length : juce::jmax (from + 1, sample.sliceStart (slice + 1));
            const auto area = cell.reduced (2.0f, 3.0f);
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
                g.drawRoundedRectangle (cellBounds (c).reduced (1.0f, 3.0f), 4.0f, 2.0f);
            }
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

        const auto colour = laneColour (lane);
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
            processor.setLoopStep (lane, currentBar * stepsPerBar + cell, paintValue != stepOff);
        else
            processor.setStep (lane, currentBar * stepsPerBar + cell, paintValue);
        repaint();
    }

    void StepGrid::mouseDown (const juce::MouseEvent& e)
    {
        const int cell = cellAt (e.getPosition());
        if (cell < 0)
            return;

        loopEditing = showsLoop();
        if (loopEditing)
        {
            // A l'envers d'un pattern : un clic coupe ce 1/16 de la loop, un second le rejoue.
            paintValue = processor.getLoopStep (lane, currentBar * stepsPerBar + cell) ? stepOff : stepOn;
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

    //==============================================================================
    namespace
    {
        /** Petite fenetre du filtre par mots (ouverte par le bouton entonnoir). */
        class FilterPopup : public juce::Component
        {
        public:
            FilterPopup (const juce::String& text, juce::Colour colour)
            {
                title.setText (fr ("Word filter"), juce::dontSendNotification);
                title.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
                title.setColour (juce::Label::textColourId, colour);
                addAndMakeVisible (title);

                help.setText (fr ("Only keeps sounds whose tags or path contain all of these words "
                                  "(e.g. punchy 909). Enter: pick a random sound."), juce::dontSendNotification);
                help.setFont (juce::Font (juce::FontOptions (12.0f)));
                help.setColour (juce::Label::textColourId, colours::textDim);
                help.setJustificationType (juce::Justification::topLeft);
                addAndMakeVisible (help);

                editor.setText (text, juce::dontSendNotification);
                editor.setTextToShowWhenEmpty (fr ("punchy, 909, analog…"), colours::textDim);
                editor.setFont (juce::Font (juce::FontOptions (14.0f)));
                editor.onTextChange = [this] { if (onChange) onChange (editor.getText()); };
                editor.onReturnKey = [this] { if (onReturn) onReturn(); dismiss(); };
                editor.onEscapeKey = [this] { dismiss(); };
                addAndMakeVisible (editor);

                clear.setButtonText (juce::String ("Clear"));
                clear.onClick = [this] { editor.setText ({}, juce::sendNotification); editor.grabKeyboardFocus(); };
                addAndMakeVisible (clear);
                setSize (330, 128);
            }

            std::function<void (const juce::String&)> onChange;
            std::function<void()> onReturn;

            void visibilityChanged() override
            {
                if (isShowing())
                    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<juce::TextEditor> (&editor)]
                                                     { if (safe != nullptr) safe->grabKeyboardFocus(); });
            }

            void resized() override
            {
                auto r = getLocalBounds().reduced (4);
                title.setBounds (r.removeFromTop (20));
                r.removeFromTop (4);
                auto row = r.removeFromTop (30);
                clear.setBounds (row.removeFromRight (74));
                row.removeFromRight (6);
                editor.setBounds (row);
                r.removeFromTop (6);
                help.setBounds (r);
            }

        private:
            void dismiss()
            {
                if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
                    box->dismiss();
            }

            juce::Label title, help;
            juce::TextEditor editor;
            juce::TextButton clear;
        };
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

    void LaneComponent::openStylePicker()
    {
        const bool loop = processor.isLoopMode (lane);
        const int category = processor.getCategory (lane);
        auto& db = processor.getDatabase();
        auto picker = std::make_unique<StylePicker> (db.getStyleFamilies (category, loop), db.getFiles (category, {}, {}, {}, loop).size(),
                                                     processor.getStyle (lane), colour,
                                                     fr ("Style  \xc2\xb7  ") + processor.getLaneName (lane) + (loop ? " loops" : ""));
        juce::Component::SafePointer<LaneComponent> safe (this);
        picker->onPick = [safe] (const juce::String& filter)
        {
            if (safe == nullptr)
                return;
            safe->processor.setStyle (safe->lane, filter);
            safe->processor.randomSample (safe->lane);
            safe->refresh();
        };
        auto* top = getTopLevelComponent();
        juce::CallOutBox::launchAsynchronously (std::move (picker), top->getLocalArea (this, style.getBounds()), top);
    }

    LaneComponent::LaneComponent (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (laneColour (laneIndex)), thumbnail (p, laneIndex), grid (p, laneIndex)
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
        style.onChange = [this]
        {
            const int index = style.getSelectedItemIndex();
            if (index < 0 || index >= styleIds.size())
                return;
            processor.setStyle (lane, styleIds[index]);
            processor.randomSample (lane);
            refresh();
        };
        addAndMakeVisible (style);

        sampleName.setFont (juce::Font (juce::FontOptions (13.5f)));
        sampleName.setColour (juce::Label::textColourId, colours::text);
        sampleName.setMinimumHorizontalScale (0.6f);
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
        thumbnail.onClick = [this] { if (onEditShape && ! processor.isLoopMode (lane)) onEditShape (lane); };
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

        loopButton.setClickingTogglesState (true);
        loopButton.setTooltip (fr ("SHOT / LOOP: click to switch.\n"
                                   "SHOT: a one-shot sound triggered by the pattern.\n"
                                   "LOOP: a loop synced to the tempo; the grid shows its waveform, "
                                   "click a 1/16 to mute it."));
        loopButton.setColour (juce::TextButton::buttonOnColourId, colour.withMultipliedBrightness (0.8f));
        loopButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        loopButton.onClick = [this]
        {
            processor.setLoopMode (lane, loopButton.getToggleState());
            loopButton.setButtonText (loopButton.getToggleState() ? "LOOP" : "SHOT");
            refresh();
            grid.repaint();
        };
        addAndMakeVisible (loopButton);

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
            if (loop || ! isLoopOnlyCategory (c))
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
        const auto current = processor.getStyle (lane);
        const auto families = processor.getDatabase().getStyleFamilies (processor.getCategory (lane), processor.isLoopMode (lane));

        // Familles (choisir la famille = tous ses styles), puis leurs styles en retrait.
        juce::StringArray ids { juce::String() };
        juce::StringArray labels { juce::String ("All styles") };
        for (auto& f : families)
        {
            ids.add (familyFilter (f.family));
            labels.add (f.family.toUpperCase() + "  (" + juce::String (f.count) + ")");
            if (f.styles.size() == 1 && f.styles[0].second == f.count)
                continue;   // un seul style : la famille suffit
            for (auto& [name, count] : f.styles)
            {
                ids.add (name);
                labels.add (juce::String (juce::CharPointer_UTF8 ("    \xc2\xb7 ")) + styleDisplayName (name) + "  (" + juce::String (count) + ")");
            }
        }
        if (current.isNotEmpty() && ! ids.contains (current))
        {
            ids.add (current);
            labels.add (styleFilterLabel (current) + "  (0)");
        }

        if (ids != styleIds || style.getNumItems() != labels.size())
        {
            styleIds = ids;
            style.clear (juce::dontSendNotification);
            for (int i = 0; i < labels.size(); ++i)
                style.addItem (labels[i], i + 1);
        }
        else
        {
            for (int i = 0; i < labels.size(); ++i)
                style.changeItemText (i + 1, labels[i]);
        }
        style.setSelectedItemIndex (juce::jmax (0, styleIds.indexOf (current)), juce::dontSendNotification);
    }

    void LaneComponent::refresh()
    {
        rebuildCategories();
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
        loopButton.setToggleState (processor.isLoopMode (lane), juce::dontSendNotification);
        loopButton.setButtonText (processor.isLoopMode (lane) ? "LOOP" : "SHOT");
        shapeLabel.setText (processor.isLoopMode (lane) ? "LOOP" : "SHAPE", juce::dontSendNotification);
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
            sampleName.setText (file.getFileNameWithoutExtension() + (known && entry.pack.isNotEmpty() ? fr ("  ·  ") + entry.pack : juce::String()),
                                juce::dontSendNotification);
            juce::String tip = file.getFullPathName();
            if (known)
            {
                tip << "\n" << fr ("Pack: ") << entry.pack;
                tip << "\n" << fr ("Styles: ") << (entry.styles.isEmpty() ? juce::String ("unknown") : displayNames (entry.styles));
                tip << "\n" << fr ("Tags: ") << (entry.tags.isEmpty() ? juce::String ("-") : entry.tags.joinIntoString (", "));
                tip << "\n" << (entry.source == "splice" ? fr ("Info: Splice app") : fr ("Info: guessed from the name"));
            }
            sampleName.setTooltip (tip);
        }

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

    void LaneComponent::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 8.0f);

        g.setColour (colour);
        g.fillRoundedRectangle (r.withWidth (5.0f), 2.5f);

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
        auto r = getLocalBounds().reduced (10, 8);
        r.removeFromLeft (6);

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
        loopButton.setBounds (top.removeFromLeft (46));
        top.removeFromLeft (8);
        position.setBounds (top.removeFromRight (56));
        top.removeFromRight (4);
        tune.setBounds (top.removeFromRight (28));
        top.removeFromRight (6);
        sampleName.setBounds (top);

        left.removeFromTop (6);
        auto bottom = left.removeFromTop (rowH);
        for (juce::Component* b : { &prev, &next, &dice, &similar, &samePack, &play, &lock })
        {
            b->setBounds (bottom.removeFromLeft (30));
            bottom.removeFromLeft (4);
        }
        bottom.removeFromLeft (4);
        filterButton.setBounds (bottom.removeFromRight (30));
        bottom.removeFromRight (6);
        style.setBounds (bottom);
    }

    bool LaneComponent::isInterestedInFileDrag (const juce::StringArray& files)
    {
        return files.size() == 1 && isAudioFile (juce::File (files[0]));
    }

    void LaneComponent::filesDropped (const juce::StringArray& files, int, int)
    {
        dragHover = false;
        repaint();
        if (! files.isEmpty())
            processor.loadSample (lane, juce::File (files[0]));
    }
}
