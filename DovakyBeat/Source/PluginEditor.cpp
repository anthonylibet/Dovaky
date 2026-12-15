#include "PluginEditor.h"
#include "Patterns.h"
#include "SampleClassifier.h"

namespace dovaky
{
    DragChip::DragChip (juce::String label, juce::String tooltip) : text (std::move (label))
    {
        setTooltip (tooltip);
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    }

    void DragChip::paint (juce::Graphics& g)
    {
        const bool enabled = ! files.isEmpty();
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (enabled ? (isMouseOver() ? colours::panelLight.brighter (0.15f) : colours::panelLight)
                             : colours::panel);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (enabled ? colours::accent : colours::panelLight);
        const float dash[] = { 4.0f, 3.0f };
        juce::Path outline;
        outline.addRoundedRectangle (r, 6.0f);
        juce::PathStrokeType (1.2f).createDashedStroke (outline, outline, dash, 2);
        g.fillPath (outline);

        g.setColour (enabled ? colours::text : colours::textDim);
        g.setFont (juce::Font (juce::FontOptions (13.0f, juce::Font::bold)));
        g.drawFittedText (text + (enabled ? "  (" + juce::String (files.size()) + ")" : juce::String()),
                          getLocalBounds().reduced (6, 2), juce::Justification::centred, 2);
    }

    void DragChip::mouseDrag (const juce::MouseEvent& e)
    {
        if (files.isEmpty() || dragging || e.getDistanceFromDragStart() < 4)
            return;

        juce::StringArray paths;
        for (auto& f : files)
            if (f.existsAsFile())
                paths.add (f.getFullPathName());

        if (paths.isEmpty())
            return;

        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles (paths, false, this, [this] { dragging = false; });
    }

    //==============================================================================
    DovakyBeatEditor::DovakyBeatEditor (DovakyBeatProcessor& p)
        : juce::AudioProcessorEditor (p), processor (p),
          midiChip ("Drag MIDI", "Drag into Ableton: one MIDI clip per track (hold Cmd/Ctrl when dropping to get one track per file)"),
          audioChip ("Drag Audio", "Drag into Ableton: one audio loop per track (hold Cmd/Ctrl when dropping to get one track per file)")
    {
        setLookAndFeel (&look);

        transport.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        transport.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (transport);


        randomKitButton.setLabel ("Random kit");
        randomKitButton.onClick = [this] { processor.randomKit(); updateAllStyle(); };
        addAndMakeVisible (randomKitButton);
        undoButton.setTooltip (juce::String::fromUTF8 ("Undo (steps, sounds, settings, Random kit\u2026)"));
        redoButton.setTooltip ("Redo");
        undoButton.onClick = [this] { undo(); };
        redoButton.onClick = [this] { redo(); };
        addAndMakeVisible (undoButton);
        addAndMakeVisible (redoButton);
        allStyleBox.onOpen = [this] { openAllStylePicker(); };
        addAndMakeVisible (allStyleBox);

        settingsButton.setButtonText ("Settings");
        settingsButton.setTooltip ("Sample library, loudness, track colours, favourites, Ableton");
        settingsButton.onClick = [this] { openSettings(); };
        addAndMakeVisible (settingsButton);
        gearButton.onClick = [this] { openSettings(); };
        addChildComponent (gearButton);
        kitLabel.setText ("KIT", juce::dontSendNotification);
        kitLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        kitLabel.setColour (juce::Label::textColourId, colours::textDim);
        kitLabel.setJustificationType (juce::Justification::centredRight);
        addChildComponent (kitLabel);

        swing.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        swing.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 16);
        swing.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        swing.setTooltip ("Swing: delays every second 16th note (100 % = triplet feel)");
        swingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, "swing", swing);
        swing.textFromValueFunction = [] (double v) { return juce::String ((int) v) + " %"; };
        swing.updateText();
        addAndMakeVisible (swing);
        swingLabel.setText ("SWING", juce::dontSendNotification);
        swingLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
        swingLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (swingLabel);

        fxButton.setTooltip ("Risers, downlifters and impacts played with the beat, snapped to the grid");
        fxButton.onClick = [this] { openFxPanel(); };
        addAndMakeVisible (fxButton);

        lengthBox.addItemList ({ "1 bar", "2 bars", "4 bars" }, 1);
        lengthBox.setTooltip ("Pattern length: the sequencer loops over 1, 2 or 4 bars, and the export has the same length");
        lengthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, "length", lengthBox);
        addAndMakeVisible (lengthBox);
        for (int i = 0; i < (int) lengthButtons.size(); ++i)
        {
            auto& b = lengthButtons[(size_t) i];
            const int bars = barsForLengthChoice (i);
            b.setButtonText (juce::String (bars) + (bars == 1 ? " bar" : " bars"));
            b.setTooltip ("Pattern length: the sequencer loops over 1, 2 or 4 bars, and the export has the same length");
            b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a3560));
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
            b.onClick = [this, i]
            {
                if (auto* param = processor.apvts.getParameter ("length"))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) i));
                updateLoopLength();
            };
            addChildComponent (b);
        }

        recentBox.addItemList ({ "All sounds", "Last 7 days", "Last 30 days", "Last 6 months" }, 1);
        recentBox.setTooltip (fr ("Recent sounds: ◀ ▶ and 🎲 only pick sounds downloaded in this period "
                                  "(all sounds if none matches). ◀ ▶ always go from the newest to the oldest, "
                                  "and 🎲 picks recent sounds more often."));
        recentAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, "recent", recentBox);
        recentBox.onChange = [this] { for (auto* lane : laneComponents) lane->refresh(); };
        addAndMakeVisible (recentBox);

        keyLabel.setText ("KEY", juce::dontSendNotification);
        keyLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        keyLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (keyLabel);

        keyBox.addItemList (keyChoiceNames(), 1);
        keyBox.setTooltip ("Project key, used by the tune button (note icon) of kick, 808, tom, bass and vocal tracks. "
                           "Auto: the key set in Ableton (Live 11 and later, with the DovakyBeat script).");
        keyAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (processor.apvts, "key", keyBox);
        keyBox.onChange = [this] { processor.refreshTuning(); updateKeyStatus(); };
        addAndMakeVisible (keyBox);


        keyStatus.setFont (juce::Font (juce::FontOptions (12.0f)));
        keyStatus.setMinimumHorizontalScale (0.75f);
        addAndMakeVisible (keyStatus);

        for (int b = 0; b < numBars; ++b)
        {
            auto& button = barButtons[(size_t) b];
            button.setButtonText (juce::String (b + 1));
            button.setTooltip ("Show bar " + juce::String (b + 1));
            button.setRadioGroupId (1001);
            button.setClickingTogglesState (true);
            button.onClick = [this, b] { setBar (b); };
            addAndMakeVisible (button);
        }
        barButtons[0].setToggleState (true, juce::dontSendNotification);

        copyBarButton.setButtonText ("Copy to all");
        copyBarButton.setTooltip ("Copy the bar shown to all the other bars");
        copyBarButton.onClick = [this] { processor.copyBarToAll (currentBar); refreshAll(); };
        addAndMakeVisible (copyBarButton);

        clearButton.setButtonText ("Clear");
        clearButton.setTooltip ("Clear the pattern (and unmute every loop 16th)");
        clearButton.onClick = [this] { processor.clearPattern(); refreshAll(); };
        addAndMakeVisible (clearButton);

        for (int l = 0; l < numLanes; ++l)
        {
            auto* laneComponent = laneComponents.add (new LaneComponent (processor, l));
            laneComponent->onEditShape = [this] (int lane) { openShapeEditor (lane); };
            laneComponent->onEditMidi = [this] (int lane) { openMidiEditor (lane); };
            laneComponent->onOpenSound = [this] (int lane) { openSoundPanel (lane); };
            addAndMakeVisible (laneComponent);
        }

        exportButton.setButtonText ("Send to Ableton");
        exportButton.setColour (juce::TextButton::buttonColourId, colours::accent);
        exportButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
        exportButton.setTooltip ("Exports the original samples + MIDI and creates the tracks in Ableton "
                                 "(one Simpler per sound; a loop becomes a sliced Simpler)");
        exportButton.onClick = [this] { startExport(); };
        addAndMakeVisible (exportButton);

        target.addItem ("Session", 1);
        target.addItem ("Arrangement", 2);
        target.setSelectedId (processor.getExportTarget() == "arrangement" ? 2 : 1, juce::dontSendNotification);
        target.setTooltip ("Where the clips go in Ableton");
        target.onChange = [this] { processor.setExportTarget (target.getSelectedId() == 2 ? "arrangement" : "session"); };
        addAndMakeVisible (target);

        unlinkButton.setButtonText ("Unlink");
        unlinkButton.onClick = [this] { processor.unlinkAll(); updateLinkButton(); };
        addAndMakeVisible (unlinkButton);
        updateLinkButton();

        buildUpButton.setButtonText ("Build-up");
        buildUpButton.setColour (juce::TextButton::buttonColourId, colours::panelLight);
        buildUpButton.setTooltip ("Creates a build-up in Ableton from the current kit: accelerating snare roll, "
                                  "opening high-pass filter, growing reverb and rising pitch. "
                                  "Everything resets at the end of the clip for a clean drop.");
        buildUpButton.onClick = [this]
        {
            processor.exportToAbleton (buildUpBarsForChoice (buildUpBars.getSelectedItemIndex()));
            updateExportChips();
        };
        addAndMakeVisible (buildUpButton);

        for (int i = 0; i < numBuildUpChoices; ++i)
            buildUpBars.addItem (juce::String (buildUpBarsForChoice (i)) + " bars", i + 1);
        buildUpBars.setSelectedItemIndex (1, juce::dontSendNotification);
        buildUpBars.setTooltip ("Build-up length");
        addAndMakeVisible (buildUpBars);

        status.setFont (juce::Font (juce::FontOptions (13.0f)));
        status.setColour (juce::Label::textColourId, colours::textDim);
        status.setJustificationType (juce::Justification::centredLeft);
        status.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (status);

        bridgeStatus.setFont (juce::Font (juce::FontOptions (12.5f)));
        bridgeStatus.setJustificationType (juce::Justification::centredLeft);
        bridgeStatus.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (bridgeStatus);

        addAndMakeVisible (midiChip);
        addAndMakeVisible (audioChip);


        processor.addChangeListener (this);
        processor.getDatabase().addChangeListener (this);

        applyView();
        updateBridgeStatus();
        updateKeyStatus();
        shownBars = -1;
        updateLoopLength();
        refreshAll();
        updateExportChips();
        startTimerHz (30);
    }

    void DovakyBeatEditor::openLibrary()
    {
        libraryPanel = std::make_unique<LibraryPanel> (processor.getDatabase());
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        libraryPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->libraryPanel.reset(); });
        };
        addAndMakeVisible (*libraryPanel);
        libraryPanel->setBounds (getLocalBounds());
    }

    void DovakyBeatEditor::openSettings()
    {
        settingsPanel = std::make_unique<SettingsPanel> (processor);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        settingsPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->settingsPanel.reset(); });
        };
        settingsPanel->onOpenLibrary = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->settingsPanel.reset(); safe->openLibrary(); } });
        };
        settingsPanel->onOpenColours = [safe] (juce::Rectangle<int> screenArea)
        {
            if (safe == nullptr)
                return;
            auto panel = std::make_unique<TypeColoursPanel> (safe->processor.getDatabase().getSettings(), catKick);
            panel->onChange = [safe]
            {
                if (safe == nullptr)
                    return;
                safe->refreshAll();
                safe->repaint();
                if (safe->settingsPanel != nullptr)
                    safe->settingsPanel->repaint();
            };
            juce::CallOutBox::launchAsynchronously (std::move (panel), safe->getLocalArea (nullptr, screenArea), safe.getComponent());
        };
        settingsPanel->onChanged = [safe] { if (safe != nullptr) safe->refreshAll(); };
        settingsPanel->onViewChanged = [safe] (bool compactView)
        {
            juce::MessageManager::callAsync ([safe, compactView] { if (safe != nullptr) safe->setCompactView (compactView); });
        };
        addAndMakeVisible (*settingsPanel);
        settingsPanel->setBounds (getLocalBounds());
    }

    void DovakyBeatEditor::openTypeColours (int category)
    {
        auto panel = std::make_unique<TypeColoursPanel> (processor.getDatabase().getSettings(), category);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        panel->onChange = [safe] { if (safe != nullptr) { safe->refreshAll(); safe->repaint(); } };
        juce::CallOutBox::launchAsynchronously (std::move (panel), settingsButton.getBounds(), this);
    }

    void DovakyBeatEditor::openFxPanel()
    {
        fxPanel = std::make_unique<FxPanel> (processor);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        fxPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->fxPanel.reset(); });
        };
        addAndMakeVisible (*fxPanel);
        fxPanel->setBounds (getLocalBounds());
    }

    void DovakyBeatEditor::updateFxButton()
    {
        juce::StringArray on;
        for (int s = 0; s < numFxSlots; ++s)
            if (processor.isFxEnabled (s) && processor.getFxSample (s) != nullptr)
                on.addIfNotAlreadyThere (fxTypeName (fxSlotType (s)));
        const auto label = on.isEmpty() ? juce::String::fromUTF8 ("FX  (riser, impact\u2026)")
                                         : juce::String::fromUTF8 ("FX  \u00b7  ") + on.joinIntoString (", ");
        if (fxButton.getButtonText() != label)
            fxButton.setButtonText (label);
        fxButton.setColour (juce::TextButton::buttonColourId, on.isEmpty() ? colours::panelLight : colours::accent.withAlpha (0.35f));
    }

    void DovakyBeatEditor::openShapeEditor (int lane)
    {
        shapePanel = std::make_unique<ShapePanel> (processor, lane);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        shapePanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->shapePanel.reset(); });
        };
        addAndMakeVisible (*shapePanel);
        shapePanel->setBounds (getLocalBounds());
    }

    void DovakyBeatEditor::openSoundPanel (int lane)
    {
        soundPanel = std::make_unique<SoundPanel> (processor, lane);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        soundPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->soundPanel.reset(); });
        };
        soundPanel->onChanged = [safe] { if (safe != nullptr) safe->refreshAll(); };
        soundPanel->onOpenStyle = [safe, lane] (juce::Component& anchor)
        {
            if (safe != nullptr)
                safe->laneComponents[lane]->openStylePicker (&anchor);
        };
        soundPanel->onModeMenu = [safe, lane] (juce::Component& menuTarget)
        {
            if (safe != nullptr)
                safe->laneComponents[lane]->openModeMenu (&menuTarget);
        };
        soundPanel->onEditMidi = [safe, lane] { if (safe != nullptr) safe->openMidiEditor (lane); };
        addAndMakeVisible (*soundPanel);
        soundPanel->setBounds (getLocalBounds());
        if (isShowing())
            soundPanel->grabKeyboardFocus();
    }

    void DovakyBeatEditor::setCompactView (bool compactView)
    {
        processor.setCompactView (compactView);
        applyView();
    }

    void DovakyBeatEditor::applyView()
    {
        compact = processor.isCompactView();
        for (auto* lane : laneComponents)
            lane->setCompact (compact);
        lengthBox.setVisible (! compact);
        settingsButton.setVisible (! compact);
        gearButton.setVisible (compact);
        kitLabel.setVisible (compact);
        for (auto& b : lengthButtons)
            b.setVisible (compact);
        shapePanel.reset();
        soundPanel.reset();
        // L'hote suit le changement de taille (VST3 / AU) ; sinon, fermer et rouvrir la fenetre du plugin.
        setSize (compact ? 1040 : 1320, compact ? 560 : 800);
        resized();
        repaint();
        if (settingsPanel != nullptr)
            settingsPanel->toFront (false);
    }

    void DovakyBeatEditor::openMidiEditor (int lane)
    {
        midiPanel = std::make_unique<MidiEditorPanel> (processor, lane);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        midiPanel->onClose = [safe]
        {
            juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->midiPanel.reset(); });
        };
        addAndMakeVisible (*midiPanel);
        midiPanel->setBounds (getLocalBounds());
    }

    DovakyBeatEditor::~DovakyBeatEditor()
    {
        processor.removeChangeListener (this);
        processor.getDatabase().removeChangeListener (this);
        libraryPanel.reset();
        shapePanel.reset();
        soundPanel.reset();
        midiPanel.reset();
        fxPanel.reset();
        settingsPanel.reset();
        setLookAndFeel (nullptr);
    }

    void DovakyBeatEditor::setBar (int bar)
    {
        currentBar = bar;
        for (auto* lane : laneComponents)
            lane->setBar (bar);
    }

    void DovakyBeatEditor::refreshAll()
    {
        for (auto* lane : laneComponents)
        {
            lane->refresh();
            lane->repaintGrid();
        }

        auto text = processor.getExportStatus();
        if (text.isEmpty())
            text = juce::String::fromUTF8 ("Build your beat, then click \u201cSend to Ableton\u201d.");
        status.setText (text, juce::dontSendNotification);
        updateAllStyle();
        updateFxButton();
        if (soundPanel != nullptr)
            soundPanel->refresh();
    }

    void DovakyBeatEditor::updateAllStyle()
    {
        bool mixed = false;
        const auto style = processor.getStyleForAll (mixed);
        const auto label = mixed ? juce::String ("Mixed styles") : styleFilterLabel (style);
        if (allStyleBox.getText() != label)
            allStyleBox.setText (label, juce::dontSendNotification);
        allStyleBox.setTooltip (mixed ? fr ("Tracks have different styles. Click to give one or several styles to every track")
                                      : fr ("Style of every track. Click to change it for all tracks at once"));
    }

    void DovakyBeatEditor::openAllStylePicker()
    {
        auto& db = processor.getDatabase();
        bool mixed = false;
        const auto current = processor.getStyleForAll (mixed);
        auto picker = std::make_unique<StylePicker> (db.getStyleFamilies (anyCategory), db.getFiles (anyCategory).size(),
                                                     mixed ? juce::String() : current, colours::accent,
                                                     fr ("Style  \xc2\xb7  all tracks"));
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        picker->onChange = [safe] (const juce::String& filter)
        {
            if (safe == nullptr)
                return;
            safe->processor.setStyleForAll (filter);
            safe->refreshAll();
        };
        picker->onClose = [safe] (const juce::String&, bool changed)
        {
            if (safe == nullptr || ! changed)
                return;
            safe->processor.randomKit();   // nouveaux sons dans ce style (le kit d'avant reste accessible)
            safe->refreshAll();
        };
        juce::CallOutBox::launchAsynchronously (std::move (picker), allStyleBox.getBounds(), this);
    }

    void DovakyBeatEditor::updateExportChips()
    {
        const auto& last = processor.getLastExport();
        midiChip.setFiles (last.ok ? last.midiFiles : juce::Array<juce::File>());
        audioChip.setFiles (last.ok ? last.loopFiles : juce::Array<juce::File>());
    }

    void DovakyBeatEditor::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        refreshAll();
        updateExportChips();
    }

    void DovakyBeatEditor::updateKeyStatus()
    {
        bool fromAbleton = false;
        const auto key = processor.getProjectKey (fromAbleton);
        juce::String text;
        if (! fromAbleton)
            text = {};
        else if (key.valid())
            text = juce::String::fromUTF8 ("\u2192 ") + key.name();
        else
            text = juce::String::fromUTF8 ("\u2192 unknown (no Ableton script)");
        if (keyStatus.getText() != text)
        {
            keyStatus.setText (text, juce::dontSendNotification);
            keyStatus.setColour (juce::Label::textColourId, key.valid() ? colours::text : colours::textDim);
            keyStatus.setTooltip (key.valid() ? juce::String ("Key set in Ableton (Live's Scale selector)")
                                              : juce::String ("Ableton gave no key: pick one in the list, "
                                                              "or install the DovakyBeat script (Live 11 and later)."));
        }
    }

    void DovakyBeatEditor::startExport()
    {
        if (! processor.hasLinks())
        {
            processor.exportToAbleton();
            updateExportChips();
            return;
        }

        const auto names = processor.getLinkedTrackNames();
        auto options = juce::MessageBoxOptions()
                           .withIconType (juce::MessageBoxIconType::QuestionIcon)
                           .withTitle ("Linked tracks in Ableton")
                           .withMessage ("This beat already created tracks in Ableton (" + names.joinIntoString (", ")
                                         + ").\n\nUpdate: new sample, notes and volume in those tracks "
                                           "(your effects and settings stay).\n"
                                           "New tracks: the old ones stay as they are, the link moves to the new ones.")
                           .withButton ("Update")
                           .withButton ("New tracks")
                           .withButton ("Cancel")
                           .withAssociatedComponent (this);
        juce::Component::SafePointer<DovakyBeatEditor> safe (this);
        juce::AlertWindow::showAsync (options, [safe] (int result)
        {
            if (safe == nullptr || (result != 1 && result != 2))
                return;
            safe->processor.exportToAbleton (0, result == 1);
            safe->updateExportChips();
        });
    }

    void DovakyBeatEditor::updateLinkButton()
    {
        const bool linked = processor.hasLinks();
        unlinkButton.setEnabled (linked);
        const auto tip = linked ? "Linked tracks: " + processor.getLinkedTrackNames().joinIntoString (", ")
                                      + ". Click to break the link: the next export will create new tracks."
                                : juce::String ("No linked track: the next export creates new tracks in Ableton.");
        if (unlinkButton.getTooltip() != tip)
            unlinkButton.setTooltip (tip);
    }

    void DovakyBeatEditor::undo()
    {
        processor.undo();
        refreshAll();
    }

    void DovakyBeatEditor::redo()
    {
        processor.redo();
        refreshAll();
    }

    bool DovakyBeatEditor::keyPressed (const juce::KeyPress& key)
    {
        if (key == juce::KeyPress::escapeKey && soundPanel != nullptr)
        {
            soundPanel.reset();
            return true;
        }
        if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
        {
            undo();
            return true;
        }
        if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
            || key == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0))
        {
            redo();
            return true;
        }
        return false;
    }

    void DovakyBeatEditor::timerCallback()
    {
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());
        updateLinkButton();
        updateLoopLength();
        updateKeyStatus();
        for (auto* laneComponent : laneComponents)
            laneComponent->updateShapeIndicator();

        // Script Ableton actif ? (il met a jour un fichier temoin toutes les 2 s)
        if (--bridgeCheckCountdown <= 0)
            updateBridgeStatus();

        const auto bpm = processor.getHostBpm();
        transport.setText (juce::String (bpm, 1) + " BPM   " + juce::String::fromUTF8 (processor.isHostPlaying() ? "\u25b6 playing" : "\u25a0 stopped"),
                           juce::dontSendNotification);

        const int step = processor.getPlayStep();
        if (step != lastPlayStep)
        {
            if (step / stepsPerBar != lastPlayStep / stepsPerBar || (step < 0) != (lastPlayStep < 0))
                repaint (barButtons[0].getBounds().getUnion (barButtons[numBars - 1].getBounds()).expanded (0, 6));
            lastPlayStep = step;
            for (auto* lane : laneComponents)
                lane->repaintGrid();
        }
    }

    void DovakyBeatEditor::updateLoopLength()
    {
        // Longueur de la boucle : les mesures au-dela ne sont pas jouees
        const int bars = processor.getPatternBars();
        if (bars == shownBars)
            return;
        shownBars = bars;
        for (int b = 0; b < numBars; ++b)
            barButtons[(size_t) b].setEnabled (b < bars);
        copyBarButton.setEnabled (bars > 1);
        for (int i = 0; i < (int) lengthButtons.size(); ++i)
            lengthButtons[(size_t) i].setToggleState (barsForLengthChoice (i) == bars, juce::dontSendNotification);
        if (currentBar >= bars)
        {
            barButtons[0].setToggleState (true, juce::dontSendNotification);
            setBar (0);
        }
        repaint();
    }

    void DovakyBeatEditor::updateBridgeStatus()
    {
        bridgeCheckCountdown = 30;
        const int state = isAbletonBridgeAlive() ? 1 : 0;
        if (state == bridgeState)
            return;
        bridgeState = state;
        bridgeStatus.setText (juce::String::fromUTF8 (state == 1 ? "\u25cf  Ableton connected" : "\u25cf  No Ableton script"),
                              juce::dontSendNotification);
        bridgeStatus.setColour (juce::Label::textColourId, state == 1 ? juce::Colour (0xff7be38a) : colours::textDim);
        bridgeStatus.setTooltip (state == 1
            ? juce::String ("The DovakyBeat script is running in Ableton: \"Send to Ableton\" creates the tracks directly.")
            : juce::String ("To create the tracks automatically: install the script (included installer), then in Live "
                            "Preferences > Link, Tempo & MIDI > Control Surface: DovakyBeat. Without it, drag the MIDI / Audio files."));
    }

    void DovakyBeatEditor::paint (juce::Graphics& g)
    {
        g.fillAll (colours::background);

        if (compact)
        {
            g.setColour (colours::text);
            g.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
            g.drawText ("DOVAKY", 14, 10, 80, 32, juce::Justification::centredLeft);
            g.setColour (colours::accent);
            g.drawText ("BEAT", 90, 10, 60, 32, juce::Justification::centredLeft);

            // Regle des temps au-dessus de la grille, legende du volume
            if (auto* first = laneComponents.getFirst())
            {
                const auto grid = first->getGridBounds() + first->getPosition();
                const auto vol = first->getVolumeBounds() + first->getPosition();
                const int y = first->getY() - 16;
                g.setColour (colours::textDim);
                g.setFont (juce::Font (juce::FontOptions (10.5f, juce::Font::bold)));
                for (int beat = 0; beat < 4; ++beat)
                    g.drawText (juce::String (beat + 1), grid.getX() + grid.getWidth() * beat / 4 + 2, y, 20, 14, juce::Justification::centredLeft);
                g.drawText ("VOL", vol.getX() - 4, y, vol.getWidth() + 8, 14, juce::Justification::centred);
                g.drawText ("DRAG", midiChip.getX() - 44, midiChip.getY(), 38, midiChip.getHeight(), juce::Justification::centredRight);
            }
        }
        else
        {
            g.setColour (colours::text);
            g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
            g.drawText ("DOVAKY", 20, 16, 100, 28, juce::Justification::centredLeft);
            g.setColour (colours::accent);
            g.drawText ("BEAT", 112, 16, 70, 28, juce::Justification::centredLeft);
        }

        // Indicateur de la mesure en cours de lecture sous les boutons de mesure
        const int step = processor.getPlayStep();
        if (step >= 0)
        {
            const auto& b = barButtons[(size_t) (step / stepsPerBar)];
            g.setColour (colours::accent);
            g.fillRoundedRectangle (b.getBounds().toFloat().withY ((float) b.getBottom() + 2.0f).withHeight (3.0f), 1.5f);
        }
    }

    void DovakyBeatEditor::resized()
    {
        if (compact)
            resizedCompact();
        else
            resizedClassic();

        for (juce::Component* panel : { (juce::Component*) libraryPanel.get(), (juce::Component*) shapePanel.get(),
                                        (juce::Component*) soundPanel.get(), (juce::Component*) midiPanel.get(),
                                        (juce::Component*) fxPanel.get(), (juce::Component*) settingsPanel.get() })
            if (panel != nullptr)
                panel->setBounds (getLocalBounds());
    }

    void DovakyBeatEditor::resizedCompact()
    {
        auto r = getLocalBounds().reduced (12, 10);

        // Ligne 1 : logo, annuler / retablir | KIT : recents, style, Random kit | KEY | reglages
        auto header = r.removeFromTop (32);
        header.removeFromLeft (146);
        undoButton.setBounds (header.removeFromLeft (30).reduced (0, 2));
        header.removeFromLeft (2);
        redoButton.setBounds (header.removeFromLeft (30).reduced (0, 2));
        header.removeFromLeft (14);
        gearButton.setBounds (header.removeFromRight (32).reduced (0, 1));
        header.removeFromRight (10);
        keyStatus.setBounds (header.removeFromRight (keyStatus.getText().isEmpty() ? 0 : 104));
        keyBox.setBounds (header.removeFromRight (112).reduced (0, 2));
        header.removeFromRight (4);
        keyLabel.setBounds (header.removeFromRight (32));
        header.removeFromRight (12);
        randomKitButton.setBounds (header.removeFromRight (122).reduced (0, 2));
        header.removeFromRight (8);
        allStyleBox.setBounds (header.removeFromRight (148).reduced (0, 2));
        header.removeFromRight (4);
        recentBox.setBounds (header.removeFromRight (118).reduced (0, 2));
        header.removeFromRight (4);
        kitLabel.setBounds (header.removeFromRight (30));
        header.removeFromRight (8);
        transport.setBounds (header);

        // Ligne 2 : longueur, mesures, copier / effacer, swing | FX
        r.removeFromTop (8);
        auto bars = r.removeFromTop (30);
        for (auto& b : lengthButtons)
            b.setBounds (bars.removeFromLeft (62));
        bars.removeFromLeft (14);
        for (auto& b : barButtons)
        {
            b.setBounds (bars.removeFromLeft (32));
            bars.removeFromLeft (3);
        }
        bars.removeFromLeft (11);
        copyBarButton.setBounds (bars.removeFromLeft (100));
        bars.removeFromLeft (6);
        clearButton.setBounds (bars.removeFromLeft (62));
        bars.removeFromLeft (20);
        swingLabel.setBounds (bars.removeFromLeft (44));
        swing.setBounds (bars.removeFromLeft (92).expanded (0, 3));
        fxButton.setBounds (bars.removeFromRight (216));

        // Regle des temps (dessinee), puis les pistes
        r.removeFromTop (22);
        auto footer = r.removeFromBottom (62);
        const int gap = 4;
        const int laneH = juce::jmin (50, (r.getHeight() - (numLanes - 1) * gap) / numLanes);
        for (auto* lane : laneComponents)
        {
            lane->setBounds (r.removeFromTop (laneH));
            r.removeFromTop (gap);
        }

        // Pied : envoyer (+ destination), delier, build-up, script Ableton | glisser MIDI / audio ; message
        footer.removeFromTop (6);
        auto row = footer.removeFromTop (36);
        exportButton.setBounds (row.removeFromLeft (150));
        row.removeFromLeft (4);
        target.setBounds (row.removeFromLeft (112).reduced (0, 3));
        row.removeFromLeft (8);
        unlinkButton.setBounds (row.removeFromLeft (68).reduced (0, 4));
        row.removeFromLeft (12);
        buildUpButton.setBounds (row.removeFromLeft (84).reduced (0, 4));
        row.removeFromLeft (4);
        buildUpBars.setBounds (row.removeFromLeft (90).reduced (0, 4));
        row.removeFromLeft (12);
        audioChip.setBounds (row.removeFromRight (104).reduced (0, 2));
        row.removeFromRight (6);
        midiChip.setBounds (row.removeFromRight (104).reduced (0, 2));
        row.removeFromRight (50);
        bridgeStatus.setBounds (row);
        footer.removeFromTop (4);
        status.setBounds (footer);
    }

    void DovakyBeatEditor::resizedClassic()
    {
        auto r = getLocalBounds().reduced (16, 12);

        // Ligne 1 : logo, transport | les sons : kit au hasard, normaliser, tonalite | reglages
        auto header = r.removeFromTop (40);
        header.removeFromLeft (180);
        settingsButton.setBounds (header.removeFromRight (100).reduced (0, 4));
        header.removeFromRight (12);
        redoButton.setBounds (header.removeFromRight (32).reduced (0, 4));
        header.removeFromRight (2);
        undoButton.setBounds (header.removeFromRight (32).reduced (0, 4));
        header.removeFromRight (16);
        keyStatus.setBounds (header.removeFromRight (120));
        header.removeFromRight (6);
        keyBox.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (4);
        keyLabel.setBounds (header.removeFromRight (36));
        header.removeFromRight (16);
        randomKitButton.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (14);
        allStyleBox.setBounds (header.removeFromRight (170).reduced (0, 4));
        header.removeFromRight (8);
        recentBox.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (12);
        transport.setBounds (header);

        // Ligne 2 : le sequenceur : longueur, mesures, copier / effacer, swing
        r.removeFromTop (10);
        auto bars = r.removeFromTop (30);
        lengthBox.setBounds (bars.removeFromLeft (96));
        bars.removeFromLeft (14);
        for (auto& b : barButtons)
        {
            b.setBounds (bars.removeFromLeft (40));
            bars.removeFromLeft (6);
        }
        bars.removeFromLeft (8);
        copyBarButton.setBounds (bars.removeFromLeft (104));
        bars.removeFromLeft (6);
        clearButton.setBounds (bars.removeFromLeft (66));
        bars.removeFromLeft (24);
        swingLabel.setBounds (bars.removeFromLeft (44));
        swing.setBounds (bars.removeFromLeft (92).expanded (0, 4));
        fxButton.setBounds (bars.removeFromRight (240));

        r.removeFromTop (12);
        auto footer = r.removeFromBottom (86);

        const int gap = 8;
        const int laneH = (r.getHeight() - (numLanes - 1) * gap) / numLanes;
        for (auto* lane : laneComponents)
        {
            lane->setBounds (r.removeFromTop (laneH));
            r.removeFromTop (gap);
        }

        footer.removeFromTop (12);
        auto row = footer.removeFromTop (44);
        exportButton.setBounds (row.removeFromLeft (190));
        row.removeFromLeft (8);
        unlinkButton.setBounds (row.removeFromLeft (76).reduced (0, 6));
        row.removeFromLeft (10);
        target.setBounds (row.removeFromLeft (136).reduced (0, 6));
        row.removeFromLeft (16);
        buildUpButton.setBounds (row.removeFromLeft (100).reduced (0, 6));
        row.removeFromLeft (6);
        buildUpBars.setBounds (row.removeFromLeft (100).reduced (0, 6));
        row.removeFromLeft (16);
        bridgeStatus.setBounds (row.removeFromLeft (190));
        audioChip.setBounds (row.removeFromRight (150));
        row.removeFromRight (8);
        midiChip.setBounds (row.removeFromRight (150));
        footer.removeFromTop (6);
        status.setBounds (footer);
    }
}

juce::AudioProcessorEditor* dovaky::DovakyBeatProcessor::createEditor()
{
    return new DovakyBeatEditor (*this);
}
