#include "PluginEditor.h"
#include "Patterns.h"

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
          midiChip (fr ("Glisser MIDI"), fr ("Glisse vers Ableton : 1 clip MIDI par piste (maintiens Cmd/Ctrl en lâchant pour avoir une piste par fichier)")),
          audioChip (fr ("Glisser Audio"), fr ("Glisse vers Ableton : 1 boucle audio de 4 mesures par piste (maintiens Cmd/Ctrl en lâchant pour avoir une piste par fichier)"))
    {
        setLookAndFeel (&look);

        transport.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        transport.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (transport);

        presets.setTextWhenNothingSelected ("Rythmes");
        presets.setTooltip (fr ("Motif de départ pour Kick / Clap / Hat (les pistes 4 à 6 ne bougent pas)"));
        int id = 1;
        for (auto& preset : patternPresets())
            presets.addItem (preset.name, id++);
        presets.onChange = [this]
        {
            const int index = presets.getSelectedItemIndex();
            if (index < 0)
                return;
            const auto& preset = patternPresets()[(size_t) index];
            auto pattern = processor.getPattern();
            applyPreset (pattern, preset);
            processor.setPattern (pattern);
            if (auto* param = processor.apvts.getParameter ("swing"))
                param->setValueNotifyingHost (param->convertTo0to1 (preset.swing * 100.0f));
            presets.setSelectedItemIndex (-1, juce::dontSendNotification);
            refreshAll();
        };
        addAndMakeVisible (presets);

        randomPatternButton.setButtonText (fr ("Rythme au hasard"));
        randomPatternButton.setTooltip (fr ("Nouveau motif de 4 mesures pour Kick / Clap / Hat, et pour les pistes 4 à 6 si elles ont déjà des coups"));
        randomPatternButton.onClick = [this]
        {
            processor.randomizePattern();
            refreshAll();
        };
        addAndMakeVisible (randomPatternButton);

        randomKitButton.setButtonText (fr ("Kit au hasard"));
        randomKitButton.setTooltip (fr ("Nouveaux sons (dans le style choisi) pour les pistes non verrouillées"));
        randomKitButton.onClick = [this] { processor.randomKit(); };
        addAndMakeVisible (randomKitButton);

        libraryButton.setButtonText (fr ("Bibliothèque"));
        libraryButton.onClick = [this] { openLibrary(); };
        addAndMakeVisible (libraryButton);

        swing.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        swing.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 16);
        swing.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        swing.setTooltip (fr ("Swing : décale les double-croches paires (100 % = triolet)"));
        swingAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, "swing", swing);
        swing.textFromValueFunction = [] (double v) { return juce::String ((int) v) + " %"; };
        swing.updateText();
        addAndMakeVisible (swing);
        swingLabel.setText ("SWING", juce::dontSendNotification);
        swingLabel.setFont (juce::Font (juce::FontOptions (11.0f)));
        swingLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (swingLabel);

        barLabel.setText ("MESURE", juce::dontSendNotification);
        barLabel.setFont (juce::Font (juce::FontOptions (12.0f, juce::Font::bold)));
        barLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (barLabel);

        for (int b = 0; b < numBars; ++b)
        {
            auto& button = barButtons[(size_t) b];
            button.setButtonText (juce::String (b + 1));
            button.setRadioGroupId (1001);
            button.setClickingTogglesState (true);
            button.onClick = [this, b] { setBar (b); };
            addAndMakeVisible (button);
        }
        barButtons[0].setToggleState (true, juce::dontSendNotification);

        copyBarButton.setButtonText (fr ("Copier sur les 4 mesures"));
        copyBarButton.setTooltip (fr ("Recopie la mesure affichée sur les trois autres"));
        copyBarButton.onClick = [this] { processor.copyBarToAll (currentBar); refreshAll(); };
        addAndMakeVisible (copyBarButton);

        clearButton.setButtonText ("Effacer");
        clearButton.onClick = [this] { processor.clearPattern(); refreshAll(); };
        addAndMakeVisible (clearButton);

        for (int l = 0; l < numLanes; ++l)
            addAndMakeVisible (laneComponents.add (new LaneComponent (processor, l)));

        exportButton.setButtonText (fr ("Créer les pistes dans Ableton"));
        exportButton.setColour (juce::TextButton::buttonColourId, colours::accent);
        exportButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
        exportButton.setTooltip (fr ("Exporte samples + MIDI (4 mesures) et crée dans Ableton une piste Simpler par piste utilisée"));
        exportButton.onClick = [this] { processor.exportToAbleton(); updateExportChips(); };
        addAndMakeVisible (exportButton);

        target.addItem (fr ("Session (clips)"), 1);
        target.addItem (fr ("Arrangement"), 2);
        target.setSelectedId (processor.getExportTarget() == "arrangement" ? 2 : 1, juce::dontSendNotification);
        target.setTooltip (fr ("Où placer les clips dans Ableton"));
        target.onChange = [this] { processor.setExportTarget (target.getSelectedId() == 2 ? "arrangement" : "session"); };
        addAndMakeVisible (target);

        status.setFont (juce::Font (juce::FontOptions (13.0f)));
        status.setColour (juce::Label::textColourId, colours::textDim);
        status.setJustificationType (juce::Justification::centredLeft);
        status.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (status);

        addAndMakeVisible (midiChip);
        addAndMakeVisible (audioChip);

        openFolderButton.setButtonText ("Dossier");
        openFolderButton.setTooltip (fr ("Ouvrir le dossier du dernier export"));
        openFolderButton.onClick = [this]
        {
            const auto folder = processor.getLastExport().folder;
            if (folder.isDirectory())
                folder.revealToUser();
            else
                defaultExportRoot().revealToUser();
        };
        addAndMakeVisible (openFolderButton);

        processor.addChangeListener (this);
        processor.getDatabase().addChangeListener (this);

        setSize (1200, 760);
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

    DovakyBeatEditor::~DovakyBeatEditor()
    {
        processor.removeChangeListener (this);
        processor.getDatabase().removeChangeListener (this);
        libraryPanel.reset();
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
            text = fr ("Compose ton beat, puis clique « Créer les pistes dans Ableton ».");
        status.setText (text, juce::dontSendNotification);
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

    void DovakyBeatEditor::timerCallback()
    {
        const auto bpm = processor.getHostBpm();
        transport.setText (juce::String (bpm, 1) + " BPM   " + (processor.isHostPlaying() ? fr ("▶ lecture") : fr ("■ arrêt")),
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

    void DovakyBeatEditor::paint (juce::Graphics& g)
    {
        g.fillAll (colours::background);

        g.setColour (colours::text);
        g.setFont (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)));
        g.drawText ("DOVAKY", 20, 16, 100, 28, juce::Justification::centredLeft);
        g.setColour (colours::accent);
        g.drawText ("BEAT", 112, 16, 70, 28, juce::Justification::centredLeft);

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
        auto r = getLocalBounds().reduced (16, 12);

        auto header = r.removeFromTop (40);
        header.removeFromLeft (180);
        libraryButton.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (16);
        auto swingArea = header.removeFromRight (130);
        swingLabel.setBounds (swingArea.removeFromLeft (44));
        swing.setBounds (swingArea);
        header.removeFromRight (16);
        randomKitButton.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (8);
        randomPatternButton.setBounds (header.removeFromRight (150).reduced (0, 4));
        header.removeFromRight (8);
        presets.setBounds (header.removeFromRight (130).reduced (0, 4));
        header.removeFromRight (8);
        transport.setBounds (header);

        r.removeFromTop (10);
        auto bars = r.removeFromTop (30);
        barLabel.setBounds (bars.removeFromLeft (64));
        for (auto& b : barButtons)
        {
            b.setBounds (bars.removeFromLeft (40));
            bars.removeFromLeft (6);
        }
        bars.removeFromLeft (10);
        copyBarButton.setBounds (bars.removeFromLeft (200));
        bars.removeFromLeft (8);
        clearButton.setBounds (bars.removeFromLeft (90));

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
        exportButton.setBounds (row.removeFromLeft (300));
        row.removeFromLeft (10);
        target.setBounds (row.removeFromLeft (160).reduced (0, 6));
        row.removeFromLeft (16);
        openFolderButton.setBounds (row.removeFromRight (90).reduced (0, 6));
        row.removeFromRight (8);
        audioChip.setBounds (row.removeFromRight (150));
        row.removeFromRight (8);
        midiChip.setBounds (row.removeFromRight (150));
        footer.removeFromTop (6);
        status.setBounds (footer);

        if (libraryPanel != nullptr)
            libraryPanel->setBounds (getLocalBounds());
    }
}

juce::AudioProcessorEditor* dovaky::DovakyBeatProcessor::createEditor()
{
    return new DovakyBeatEditor (*this);
}
