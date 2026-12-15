#include "SettingsPanel.h"
#include "TypeColoursPanel.h"
#include "BeatExporter.h"

namespace dovaky
{
    namespace
    {
        constexpr int cardWidth = 460, pad = 20, headingH = 22;

        juce::String thousands (int n)
        {
            auto s = juce::String (n);
            for (int i = s.length() - 3; i > 0; i -= 3)
                s = s.substring (0, i) + " " + s.substring (i);
            return s;
        }
    }

    SettingsPanel::SettingsPanel (DovakyBeatProcessor& p) : processor (p)
    {
        closeButton.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (closeButton);

        makeText (viewInfo, 12.0f, colours::textDim);
        makeText (libraryInfo, 13.5f, colours::text);
        makeText (spliceInfo, 12.0f, colours::textDim);
        makeText (normalizeInfo, 12.0f, colours::textDim);
        makeText (coloursInfo, 12.0f, colours::textDim);
        makeText (favouritesInfo, 13.0f, colours::text);
        makeText (bridgeInfo, 13.0f, colours::text);
        makeText (exportInfo, 12.0f, colours::textDim);
        makeText (instrumentInfo, 12.0f, colours::textDim);

        libraryButton.setButtonText (fr ("Manage the library…"));
        libraryButton.setTooltip (fr ("Watched folders, Splice, rescan, styles guessed by Claude"));
        libraryButton.onClick = [this] { if (onOpenLibrary) onOpenLibrary(); };

        normalizeButton.setClickingTogglesState (true);
        normalizeButton.setColour (juce::TextButton::buttonOnColourId, colours::accent);
        normalizeButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        normalizeButton.onClick = [this]
        {
            // Meme volume percu pour tous les samples (EBU R128 sur l'attaque), sans saturer
            if (auto* param = processor.apvts.getParameter ("normalize"))
                param->setValueNotifyingHost (normalizeButton.getToggleState() ? 1.0f : 0.0f);
            refresh();
            if (onChanged) onChanged();
        };

        coloursButton.setButtonText (fr ("Edit colours…"));
        coloursButton.onClick = [this] { if (onOpenColours) onOpenColours (coloursButton.getScreenBounds()); };

        clearFavourites.onClick = [this]
        {
            juce::Component::SafePointer<SettingsPanel> safe (this);
            juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, fr ("Clear the favourites?"),
                                                fr ("The stars of this Dovaky Beat are removed (the sounds stay on your disk)."),
                                                fr ("Clear"), fr ("Cancel"), this,
                                                juce::ModalCallbackFunction::create ([safe] (int result)
                                                {
                                                    if (safe == nullptr || result == 0)
                                                        return;
                                                    safe->processor.clearFavourites();
                                                    safe->refresh();
                                                    if (safe->onChanged) safe->onChanged();
                                                }));
        };

        exportButton.onClick = [this]
        {
            const auto folder = processor.getLastExport().folder;
            (folder.isDirectory() ? folder : defaultExportRoot()).revealToUser();
        };

        compactButton.setTooltip (fr ("One line per track; click a track's waveform for its sound settings. Smaller window."));
        classicButton.setTooltip (fr ("Two lines per track with every setting on the track. Bigger window."));
        for (auto* b : { &compactButton, &classicButton })
        {
            b->setColour (juce::TextButton::buttonOnColourId, colours::accent);
            b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b->setRadioGroupId (2001);
        }
        compactButton.onClick = [this] { if (onViewChanged && ! processor.isCompactView()) onViewChanged (true); };
        classicButton.onClick = [this] { if (onViewChanged && processor.isCompactView()) onViewChanged (false); };

        auto setAll = [this] (bool sampler)
        {
            for (int l = 0; l < numLanes; ++l)
                processor.setUseSampler (l, sampler);
            refresh();
            if (onChanged) onChanged();
        };
        allSimpler.setTooltip (fr ("Every track goes to Ableton with a Simpler (the original sample, set like the track)."));
        allSampler.setTooltip (fr ("Every one-shot / MIDI track goes to Ableton with a Dovaky Sampler: the exact shape of the track, "
                                   "plus attack / decay curves, sustain and release. Loops stay audio clips. "
                                   "Each track can also be set in its shape editor."));
        allSimpler.onClick = [setAll] { setAll (false); };
        allSampler.onClick = [setAll] { setAll (true); };

        for (auto* b : { &compactButton, &classicButton, &libraryButton, &normalizeButton, &coloursButton, &clearFavourites, &exportButton, &allSimpler, &allSampler })
            addAndMakeVisible (*b);

        refresh();
        startTimer (2000);   // bibliotheque en cours d'analyse, script Ableton lance entre-temps
    }

    SettingsPanel::~SettingsPanel() = default;

    juce::Label& SettingsPanel::makeText (juce::Label& label, float size, juce::Colour colour)
    {
        label.setFont (juce::Font (juce::FontOptions (size)));
        label.setColour (juce::Label::textColourId, colour);
        label.setJustificationType (juce::Justification::topLeft);
        label.setMinimumHorizontalScale (1.0f);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
        return label;
    }

    void SettingsPanel::refresh()
    {
        const bool compactView = processor.isCompactView();
        compactButton.setToggleState (compactView, juce::dontSendNotification);
        classicButton.setToggleState (! compactView, juce::dontSendNotification);
        viewInfo.setText (fr ("Compact: one line per track, the sound settings open from its waveform. "
                              "The window changes size at once (if your host keeps the old size, close and reopen the plugin window)."),
                          juce::dontSendNotification);

        auto& db = processor.getDatabase();
        const auto stats = db.getStats();
        const int folders = db.getFolders().size();
        libraryInfo.setText (thousands (stats.total - stats.loops) + fr (" one-shots  ·  ") + thousands (stats.loops) + fr (" loops  ·  ")
                                 + thousands (stats.packs) + fr (" packs"),
                             juce::dontSendNotification);
        juce::String splice = juce::String (folders) + (folders == 1 ? fr (" watched folder. ") : fr (" watched folders. "));
        if (stats.spliceError.isNotEmpty())
            splice << fr ("Splice: ") << stats.spliceError;
        else if (stats.spliceEntries > 0)
            splice << fr ("Splice tags read for ") << thousands (stats.fromSplice) << fr (" sounds.");
        else
            splice << fr ("Splice app not found: types and styles come from the file names.");
        spliceInfo.setText (splice, juce::dontSendNotification);

        const bool normalizing = processor.isNormalizing();
        normalizeButton.setToggleState (normalizing, juce::dontSendNotification);
        normalizeButton.setButtonText (normalizing ? fr ("Normalize loudness: ON") : fr ("Normalize loudness: OFF"));
        normalizeInfo.setText (fr ("Every sample at the same perceived loudness (measured on its attack, never clipping). "
                                   "The gain is also applied in Ableton (Simpler or clip gain)."),
                               juce::dontSendNotification);

        coloursInfo.setText (fr ("One colour per sound type, on the tracks and in Ableton."), juce::dontSendNotification);

        const int favs = processor.getFavouritesCount();
        favouritesInfo.setText (favs == 0 ? fr ("No favourite yet in this Dovaky Beat: click ☆ on a track to keep its sound aside.")
                                          : thousands (favs) + (favs > 1 ? fr (" favourite sounds") : fr (" favourite sound"))
                                                + fr (" in this Dovaky Beat (saved with the Live set). The ★ filter next to the star "
                                                      "makes ◀ ▶ 🎲 browse them."),
                                juce::dontSendNotification);
        clearFavourites.setEnabled (favs > 0);

        const bool alive = isAbletonBridgeAlive();
        bridgeInfo.setText (alive ? fr ("● Ableton script connected: Send to Ableton creates the tracks directly.")
                                  : fr ("● No Ableton script: install it (included installer), then in Live: Preferences > "
                                        "Link, Tempo & MIDI > Control Surface: DovakyBeat."),
                            juce::dontSendNotification);
        bridgeInfo.setColour (juce::Label::textColourId, alive ? juce::Colour (0xff7be38a) : colours::textDim);
        int samplers = 0;
        for (int l = 0; l < numLanes; ++l)
            samplers += processor.isUseSampler (l) ? 1 : 0;
        instrumentInfo.setText (samplers == 0 ? fr ("Instrument in Ableton: Simpler on every track.")
                                : samplers == numLanes ? fr ("Instrument in Ableton: Dovaky Sampler on every track (loops: audio clips).")
                                : fr ("Instrument in Ableton: Dovaky Sampler on ") + juce::String (samplers) + fr (" track(s), Simpler on the others."),
                                juce::dontSendNotification);
        const auto last = processor.getLastExport().folder;
        exportInfo.setText (fr ("Exports (MIDI, samples, audio): ") + (last.isDirectory() ? last : defaultExportRoot()).getFullPathName(),
                            juce::dontSendNotification);
        repaint();
    }

    juce::Rectangle<int> SettingsPanel::cardBounds() const
    {
        const int width = cardWidth * columns + (columns - 1) * pad * 2;
        return getLocalBounds().removeFromRight (width + 16).reduced (0, 12).withTrimmedRight (16);
    }

    void SettingsPanel::resized()
    {
        auto rowOf = [] (juce::Rectangle<int>& s, int h) { auto row = s.removeFromTop (h); s.removeFromTop (6); return row; };
        struct Def { juce::String title; int height; std::function<void (juce::Rectangle<int>)> layout; };
        const std::vector<Def> defs {
            { fr ("VIEW"), 74, [&] (juce::Rectangle<int> s)
              {
                  auto buttons = rowOf (s, 30);
                  compactButton.setBounds (buttons.removeFromLeft (120));
                  buttons.removeFromLeft (6);
                  classicButton.setBounds (buttons.removeFromLeft (120));
                  viewInfo.setBounds (s);
              } },
            { fr ("SAMPLE LIBRARY"), 98, [&] (juce::Rectangle<int> s)
              {
                  libraryInfo.setBounds (rowOf (s, 20));
                  spliceInfo.setBounds (rowOf (s, 32));
                  libraryButton.setBounds (rowOf (s, 30).withWidth (200));
              } },
            { fr ("LOUDNESS"), 76, [&] (juce::Rectangle<int> s)
              {
                  normalizeButton.setBounds (rowOf (s, 30).withWidth (220));
                  normalizeInfo.setBounds (s);
              } },
            { fr ("TRACK COLOURS"), 90, [&] (juce::Rectangle<int> s)
              {
                  coloursInfo.setBounds (rowOf (s, 18));
                  swatchArea = rowOf (s, 24);
                  coloursButton.setBounds (rowOf (s, 30).withWidth (160));
              } },
            { fr ("FAVOURITES"), 76, [&] (juce::Rectangle<int> s)
              {
                  favouritesInfo.setBounds (rowOf (s, 34));
                  clearFavourites.setBounds (rowOf (s, 30).withWidth (180));
              } },
            { fr ("ABLETON"), 184, [&] (juce::Rectangle<int> s)
              {
                  bridgeInfo.setBounds (rowOf (s, 34));
                  instrumentInfo.setBounds (rowOf (s, 18));
                  auto buttons = rowOf (s, 30);
                  allSimpler.setBounds (buttons.removeFromLeft (170));
                  buttons.removeFromLeft (8);
                  allSampler.setBounds (buttons.removeFromLeft (220));
                  exportInfo.setBounds (rowOf (s, 32));
                  exportButton.setBounds (rowOf (s, 30).withWidth (200));
              } } };
        constexpr int sectionGap = 18;
        auto heightOf = [&] (size_t from, size_t to)
        {
            int h = 0;
            for (size_t i = from; i < to; ++i)
                h += headingH + defs[i].height + (i + 1 < to ? sectionGap : 0);
            return h;
        };

        // Une colonne si tout tient en hauteur, sinon deux colonnes equilibrees
        const int available = getHeight() - 24 - 32 - 42;
        size_t split = defs.size();
        columns = 1;
        if (heightOf (0, defs.size()) > available)
        {
            columns = 2;
            int best = std::numeric_limits<int>::max();
            for (size_t k = 1; k < defs.size(); ++k)
            {
                const int tallest = juce::jmax (heightOf (0, k), heightOf (k, defs.size()));
                if (tallest < best) { best = tallest; split = k; }
            }
        }

        sections.clear();
        auto card = cardBounds();
        auto area = card.reduced (pad, 16);
        closeButton.setBounds (area.getRight() - 28, area.getY(), 28, 28);
        area.removeFromTop (42);
        const int columnWidth = columns == 1 ? area.getWidth() : (area.getWidth() - pad * 2) / 2;
        auto column = area.removeFromLeft (columnWidth);
        for (size_t i = 0; i < defs.size(); ++i)
        {
            if (i == split)
            {
                area.removeFromLeft (pad * 2);
                column = area;
            }
            auto s = column.removeFromTop (headingH + defs[i].height);
            sections.push_back ({ defs[i].title, s, i == 0 || i == split });
            s.removeFromTop (headingH);
            defs[i].layout (s);
            column.removeFromTop (sectionGap);
        }
    }

    void SettingsPanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.55f));
        const auto card = cardBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (card, 12.0f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (card, 12.0f, 1.0f);

        g.setColour (colours::text);
        g.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        g.drawText ("Settings", card.reduced ((float) pad, 16.0f).withHeight (28.0f), juce::Justification::centredLeft);

        for (size_t i = 0; i < sections.size(); ++i)
        {
            const auto& s = sections[i];
            if (! s.columnStart)
            {
                g.setColour (colours::panelLight);
                g.fillRect ((float) s.bounds.getX(), (float) s.bounds.getY() - 10.0f, (float) s.bounds.getWidth(), 1.0f);
            }
            g.setColour (colours::accent);
            g.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
            g.drawText (s.title, s.bounds.withHeight (headingH - 6), juce::Justification::centredLeft);
        }

        // Apercu des couleurs des types
        const auto types = TypeColoursPanel::categories();
        if (! types.empty() && ! swatchArea.isEmpty())
        {
            const float w = juce::jmin (24.0f, ((float) swatchArea.getWidth() + 4.0f) / (float) types.size() - 4.0f);
            float x = (float) swatchArea.getX();
            for (int c : types)
            {
                g.setColour (categoryColour (c));
                g.fillRoundedRectangle (x, (float) swatchArea.getY() + 2.0f, w, (float) swatchArea.getHeight() - 4.0f, 4.0f);
                x += w + 4.0f;
            }
        }
    }

    void SettingsPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }
}
