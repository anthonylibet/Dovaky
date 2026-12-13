#include "LibraryPanel.h"

namespace dovaky
{
    namespace
    {
        void styleLabel (juce::Label& l, float size, juce::Colour c, bool bold = false)
        {
            l.setFont (juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)));
            l.setColour (juce::Label::textColourId, c);
            l.setJustificationType (juce::Justification::topLeft);
        }
    }

    LibraryPanel::LibraryPanel (SampleDatabase& db) : database (db)
    {
        title.setText (fr ("Sample library"), juce::dontSendNotification);
        styleLabel (title, 20.0f, colours::text, true);
        addAndMakeVisible (title);

        help.setText (fr ("The plugin scans your folders (Splice by default) and sorts the one-shots (drums, bass, vocals): kick, clap, snare, "
                          "hats, percs, 808… and the drum / top loops for LOOP mode. For sounds downloaded with the Splice app it uses "
                          "Splice's tags and genre; otherwise it guesses the style from the pack name. Automatic rescan "
                          "every 30 s: a sound downloaded in Splice shows up by itself."),
                      juce::dontSendNotification);
        styleLabel (help, 13.0f, colours::textDim);
        addAndMakeVisible (help);

        styleLabel (counts, 13.5f, colours::text, true);
        addAndMakeVisible (counts);
        addChildComponent (progress);
        progress.setColour (juce::ProgressBar::foregroundColourId, colours::accent);
        progress.setColour (juce::ProgressBar::backgroundColourId, colours::panelLight);

        foldersTitle.setText ("FOLDERS", juce::dontSendNotification);
        styleLabel (foldersTitle, 11.5f, colours::textDim, true);
        addAndMakeVisible (foldersTitle);

        addButton.setButtonText (fr ("+ Add a folder"));
        addButton.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (fr ("Choose a sample folder (e.g. your Splice folder)"),
                                                           juce::File::getSpecialLocation (juce::File::userHomeDirectory));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().isDirectory())
                                          database.addFolder (fc.getResult());
                                  });
        };
        addAndMakeVisible (addButton);

        spliceFolderButton.setButtonText (fr ("Find Splice"));
        spliceFolderButton.setTooltip (fr ("Adds ~/Splice or Documents/Splice if they exist"));
        spliceFolderButton.onClick = [this]
        {
            for (auto& f : SampleDatabase::defaultSpliceFolders())
                database.addFolder (f);
            rebuild();
        };
        addAndMakeVisible (spliceFolderButton);

        rescanButton.setButtonText ("Scan now");
        rescanButton.onClick = [this] { database.rescan(); };
        addAndMakeVisible (rescanButton);

        styleLabel (spliceLabel, 13.0f, colours::text);
        addAndMakeVisible (spliceLabel);
        spliceDbButton.setButtonText (fr ("Choose sounds.db…"));
        spliceDbButton.setTooltip (fr ("Splice app database (tags, genres). Usually found automatically; "
                                       "otherwise: Splice > Preferences > Download logs, then users/default/<you>/sounds.db"));
        spliceDbButton.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (fr ("Splice database (sounds.db)"),
                                                           juce::File::getSpecialLocation (juce::File::userHomeDirectory), "*.db");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          database.setSpliceDatabase (fc.getResult());
                                  });
        };
        addAndMakeVisible (spliceDbButton);

        claudeLabel.setText (fr ("Packs without a style: Claude can guess them from their names. Only the pack names "
                                 "are sent, with your Anthropic API key (stored on this computer)."),
                             juce::dontSendNotification);
        styleLabel (claudeLabel, 13.0f, colours::textDim);
        addAndMakeVisible (claudeLabel);

        apiKey.setPasswordCharacter ((juce::juce_wchar) 0x2022);
        apiKey.setTextToShowWhenEmpty (fr ("Anthropic API key (sk-ant-…)"), colours::textDim);
        apiKey.setText (database.getSettings().getValue ("claudeKey"), juce::dontSendNotification);
        apiKey.setFont (juce::Font (juce::FontOptions (13.0f)));
        addAndMakeVisible (apiKey);

        claudeButton.onClick = [this]
        {
            database.startClaudeStyles (apiKey.getText(),
                                        database.getSettings().getValue ("claudeModel", "claude-opus-5-5"));
            rebuild();
        };
        addAndMakeVisible (claudeButton);
        styleLabel (claudeStatus, 13.0f, colours::text);
        addAndMakeVisible (claudeStatus);

        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);

        database.addChangeListener (this);
        rebuild();
        startTimerHz (4);
    }

    LibraryPanel::~LibraryPanel()
    {
        database.removeChangeListener (this);
    }

    void LibraryPanel::timerCallback()
    {
        progressValue = database.getProgress();
        if (progress.isVisible() != database.isScanning())
        {
            progress.setVisible (database.isScanning());
            rebuild();
        }
    }

    void LibraryPanel::rebuild()
    {
        folderLabels.clear();
        removeButtons.clear();

        for (auto& folder : database.getFolders())
        {
            auto* l = folderLabels.add (new juce::Label());
            l->setText (folder.getFullPathName() + (folder.isDirectory() ? "" : fr ("   (not found)")), juce::dontSendNotification);
            l->setFont (juce::Font (juce::FontOptions (13.0f)));
            l->setColour (juce::Label::textColourId, folder.isDirectory() ? colours::text : juce::Colour (0xffff6b6b));
            l->setColour (juce::Label::backgroundColourId, colours::panelLight);
            l->setMinimumHorizontalScale (0.6f);
            addAndMakeVisible (l);

            auto* b = removeButtons.add (new IconButton (IconButton::Icon::close, fr ("Remove this folder")));
            b->onClick = [this, folder] { database.removeFolder (folder); };
            addAndMakeVisible (b);
        }

        const auto s = database.getStats();
        juce::String text;
        if (database.getFolders().isEmpty())
        {
            text = fr ("No folder: add your Splice folder.");
        }
        else
        {
            text << s.total << fr (" one-shots  ·  ");
            juce::StringArray parts;
            for (int c = 0; c < numCategories; ++c)
                if (s.perCategory[(size_t) c] > 0)
                    parts.add (juce::String (s.perCategory[(size_t) c]) + " " + categoryInfo (c).name);
            text << parts.joinIntoString (", ");
            if (s.loops > 0)
                text << fr ("  ·  ") << s.loops << " loops";
            if (s.total + s.loops > 0)
                text << "\n" << s.withStyle * 100 / (s.total + s.loops) << fr (" % with a style  ·  ") << s.fromSplice
                     << fr (" tagged by Splice  ·  ") << s.packs << " packs";
            if (database.isScanning())
                text << fr ("\nScanning…");
        }
        counts.setText (text, juce::dontSendNotification);

        if (s.spliceDatabase.existsAsFile())
            spliceLabel.setText (fr ("Splice database: ") + juce::String (s.spliceEntries) + fr (" known sounds  —  ")
                                     + s.spliceDatabase.getFullPathName(), juce::dontSendNotification);
        else
            spliceLabel.setText (s.spliceError.isNotEmpty() ? s.spliceError
                                                            : fr ("Splice database (sounds.db) not found: styles guessed from pack names."),
                                 juce::dontSendNotification);

        const bool running = database.isClaudeRunning();
        claudeButton.setEnabled (! running && s.packsWithoutStyle > 0);
        claudeButton.setButtonText (running ? fr ("Claude is working…")
                                            : fr ("Guess with Claude (") + juce::String (s.packsWithoutStyle) + " packs)");
        claudeStatus.setText (database.getClaudeStatus(), juce::dontSendNotification);

        resized();
    }

    void LibraryPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.65f));
        auto r = panelBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (r, 12.0f, 1.0f);

        // separateurs de sections
        g.setColour (colours::panelLight);
        for (auto* c : { (juce::Component*) &foldersTitle, (juce::Component*) &spliceLabel, (juce::Component*) &claudeLabel })
            g.fillRect (panelBounds().reduced (24, 0).withY (c->getY() - 8).withHeight (1));
    }

    void LibraryPanel::resized()
    {
        auto r = panelBounds().reduced (24, 18);

        auto top = r.removeFromTop (30);
        closeButton.setBounds (top.removeFromRight (30));
        title.setBounds (top);
        r.removeFromTop (4);
        help.setBounds (r.removeFromTop (54));
        r.removeFromTop (6);
        counts.setBounds (r.removeFromTop (40));
        progress.setBounds (r.removeFromTop (8));
        r.removeFromTop (18);

        // Claude (en bas)
        auto claude = r.removeFromBottom (110);
        claudeLabel.setBounds (claude.removeFromTop (36));
        claude.removeFromTop (6);
        auto row = claude.removeFromTop (30);
        claudeButton.setBounds (row.removeFromRight (260));
        row.removeFromRight (8);
        apiKey.setBounds (row);
        claude.removeFromTop (6);
        claudeStatus.setBounds (claude.removeFromTop (22));
        r.removeFromBottom (18);

        // Base Splice
        auto splice = r.removeFromBottom (30);
        spliceDbButton.setBounds (splice.removeFromRight (180));
        splice.removeFromRight (8);
        spliceLabel.setBounds (splice);
        r.removeFromBottom (18);

        // Dossiers
        foldersTitle.setBounds (r.removeFromTop (18));
        auto buttons = r.removeFromBottom (30);
        addButton.setBounds (buttons.removeFromLeft (180));
        buttons.removeFromLeft (8);
        spliceFolderButton.setBounds (buttons.removeFromLeft (150));
        buttons.removeFromLeft (8);
        rescanButton.setBounds (buttons.removeFromLeft (170));
        r.removeFromBottom (8);

        for (int i = 0; i < folderLabels.size(); ++i)
        {
            const bool fits = r.getHeight() >= 26;
            folderLabels[i]->setVisible (fits);
            removeButtons[i]->setVisible (fits);
            if (! fits)
                continue;
            auto line = r.removeFromTop (26);
            removeButtons[i]->setBounds (line.removeFromRight (26));
            line.removeFromRight (6);
            folderLabels[i]->setBounds (line);
            r.removeFromTop (4);
        }
    }
}
