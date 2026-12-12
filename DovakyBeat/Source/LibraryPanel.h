#pragma once

#include "SampleLibrary.h"
#include "Look.h"

namespace dovaky
{
    /** Fenetre "Bibliotheque" : dossiers surveilles (Splice...), rescan, compteurs. */
    class LibraryPanel : public juce::Component,
                         private juce::ChangeListener
    {
    public:
        explicit LibraryPanel (SampleLibrary& lib);
        ~LibraryPanel() override;

        std::function<void()> onClose;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
        void rebuild();

        SampleLibrary& library;
        juce::Label title, counts, help;
        juce::TextButton addButton, spliceButton, rescanButton;
        IconButton closeButton { IconButton::Icon::close, "Fermer" };
        juce::OwnedArray<juce::Label> folderLabels;
        juce::OwnedArray<IconButton> removeButtons;
        std::unique_ptr<juce::FileChooser> chooser;
    };
}
