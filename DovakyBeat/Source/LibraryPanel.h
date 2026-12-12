#pragma once

#include "SampleDatabase.h"
#include "Look.h"

namespace dovaky
{
    /** Fenetre "Bibliotheque" : dossiers analyses, base Splice, statistiques, styles via Claude. */
    class LibraryPanel : public juce::Component,
                         private juce::ChangeListener,
                         private juce::Timer
    {
    public:
        explicit LibraryPanel (SampleDatabase& db);
        ~LibraryPanel() override;

        std::function<void()> onClose;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
        void timerCallback() override;
        void rebuild();
        juce::Rectangle<int> panelBounds() const { return getLocalBounds().reduced (70, 30); }

        SampleDatabase& database;
        juce::Label title, help, counts, spliceLabel, claudeLabel, claudeStatus, foldersTitle;
        juce::TextButton addButton, spliceFolderButton, rescanButton, spliceDbButton, claudeButton;
        juce::TextEditor apiKey;
        IconButton closeButton { IconButton::Icon::close, "Fermer" };
        juce::OwnedArray<juce::Label> folderLabels;
        juce::OwnedArray<IconButton> removeButtons;
        std::unique_ptr<juce::FileChooser> chooser;
        double progressValue = 0.0;
        juce::ProgressBar progress { progressValue };
    };
}
