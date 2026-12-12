#include "LibraryPanel.h"

namespace dovaky
{
    LibraryPanel::LibraryPanel (SampleLibrary& lib) : library (lib)
    {
        title.setText (fr ("Bibliothèque de sons"), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        addAndMakeVisible (title);

        help.setText (fr ("Dovaky Beat lit les samples téléchargés par Splice (et tout dossier que tu ajoutes). "
                          "Les kicks, claps et hats sont reconnus d'après leur nom, les boucles sont ignorées. "
                          "Les nouveaux téléchargements Splice apparaissent tout seuls (scan toutes les 15 s). "
                          "Tu peux aussi glisser un son depuis Splice directement sur une piste."),
                      juce::dontSendNotification);
        help.setFont (juce::Font (juce::FontOptions (13.0f)));
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        counts.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        addAndMakeVisible (counts);

        addButton.setButtonText (fr ("+ Ajouter un dossier"));
        addButton.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> (fr ("Choisis un dossier de samples (ex : ton dossier Splice)"),
                                                           juce::File::getSpecialLocation (juce::File::userHomeDirectory));
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                  [this] (const juce::FileChooser& fc)
                                  {
                                      const auto f = fc.getResult();
                                      if (f.isDirectory())
                                          library.addFolder (f);
                                  });
        };
        addAndMakeVisible (addButton);

        spliceButton.setButtonText (fr ("Chercher Splice"));
        spliceButton.setTooltip (fr ("Ajoute automatiquement ~/Splice ou Documents/Splice s'ils existent"));
        spliceButton.onClick = [this]
        {
            for (auto& f : SampleLibrary::defaultSpliceFolders())
                library.addFolder (f);
            rebuild();
        };
        addAndMakeVisible (spliceButton);

        rescanButton.setButtonText ("Rescanner");
        rescanButton.onClick = [this] { library.rescan(); };
        addAndMakeVisible (rescanButton);

        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);

        library.addChangeListener (this);
        rebuild();
    }

    LibraryPanel::~LibraryPanel()
    {
        library.removeChangeListener (this);
    }

    void LibraryPanel::rebuild()
    {
        folderLabels.clear();
        removeButtons.clear();

        for (auto& folder : library.getFolders())
        {
            auto* l = folderLabels.add (new juce::Label());
            l->setText (folder.getFullPathName() + (folder.isDirectory() ? "" : fr ("   (introuvable)")), juce::dontSendNotification);
            l->setFont (juce::Font (juce::FontOptions (13.5f)));
            l->setColour (juce::Label::textColourId, folder.isDirectory() ? colours::text : juce::Colour (0xffff6b6b));
            l->setColour (juce::Label::backgroundColourId, colours::panelLight);
            l->setMinimumHorizontalScale (0.6f);
            addAndMakeVisible (l);

            auto* b = removeButtons.add (new IconButton (IconButton::Icon::close, fr ("Retirer ce dossier")));
            b->onClick = [this, folder] { library.removeFolder (folder); };
            addAndMakeVisible (b);
        }

        juce::String text;
        if (library.isScanning())
            text << fr ("Scan en cours…  ");
        text << library.getCount (0) << " kicks  ·  " << library.getCount (1) << " claps  ·  " << library.getCount (2) << " hats";
        if (library.getFolders().isEmpty())
            text = fr ("Aucun dossier : ajoute ton dossier Splice.");
        counts.setText (text, juce::dontSendNotification);

        resized();
    }

    void LibraryPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        auto r = getLocalBounds().reduced (110, 50).toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 12.0f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (r, 12.0f, 1.0f);
    }

    void LibraryPanel::resized()
    {
        auto r = getLocalBounds().reduced (110, 50).reduced (24, 20);

        auto top = r.removeFromTop (30);
        closeButton.setBounds (top.removeFromRight (30));
        title.setBounds (top);

        r.removeFromTop (6);
        help.setBounds (r.removeFromTop (56));
        r.removeFromTop (8);
        counts.setBounds (r.removeFromTop (24));
        r.removeFromTop (10);

        auto buttons = r.removeFromBottom (32);
        addButton.setBounds (buttons.removeFromLeft (190));
        buttons.removeFromLeft (8);
        spliceButton.setBounds (buttons.removeFromLeft (150));
        buttons.removeFromLeft (8);
        rescanButton.setBounds (buttons.removeFromLeft (120));
        r.removeFromBottom (12);

        for (int i = 0; i < folderLabels.size(); ++i)
        {
            if (r.getHeight() < 28)
                break;
            auto row = r.removeFromTop (28);
            removeButtons[i]->setBounds (row.removeFromRight (28));
            row.removeFromRight (6);
            folderLabels[i]->setBounds (row);
            r.removeFromTop (6);
        }
    }
}
