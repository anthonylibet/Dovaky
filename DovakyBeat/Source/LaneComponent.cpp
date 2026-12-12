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

    void StepGrid::paint (juce::Graphics& g)
    {
        const auto colour = laneColour (lane);
        const int playing = processor.getPlayStep();

        for (int c = 0; c < stepsPerBar; ++c)
        {
            const int step = currentBar * stepsPerBar + c;
            const auto state = processor.getStep (lane, step);
            auto r = cellBounds (c).reduced (0.0f, 2.0f);

            juce::Colour fill = (c / 4) % 2 == 0 ? colours::cellOff : colours::cellOffAlt;
            if (state == stepOn)     fill = colour.withMultipliedBrightness (0.75f);
            if (state == stepAccent) fill = colour.brighter (0.25f);

            g.setColour (fill);
            g.fillRoundedRectangle (r, 4.0f);

            if (state == stepAccent)
            {
                g.setColour (juce::Colours::white.withAlpha (0.9f));
                g.fillRoundedRectangle (r.removeFromTop (4.0f).reduced (4.0f, 0.0f), 2.0f);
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
        processor.setStep (lane, currentBar * stepsPerBar + cell, paintValue);
        repaint();
    }

    void StepGrid::mouseDown (const juce::MouseEvent& e)
    {
        const int cell = cellAt (e.getPosition());
        if (cell < 0)
            return;

        const auto current = processor.getStep (lane, currentBar * stepsPerBar + cell);
        if (e.mods.isPopupMenu() || e.mods.isShiftDown())
            paintValue = current == stepAccent ? stepOn : stepAccent;
        else
            paintValue = current == stepOff ? stepOn : stepOff;

        lastPainted = -1;
        apply (cell);
    }

    void StepGrid::mouseDrag (const juce::MouseEvent& e)
    {
        apply (cellAt (e.getPosition()));
    }

    //==============================================================================
    LaneComponent::LaneComponent (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (laneColour (laneIndex)), grid (p, laneIndex)
    {
        for (int c = 0; c < numCategories; ++c)
            category.addItem (juce::String::fromUTF8 (categoryInfo (c).label), c + 1);
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
        category.setColour (juce::ComboBox::textColourId, colour);
        category.setColour (juce::ComboBox::backgroundColourId, colours::background);
        category.setTooltip (fr ("Type de son de cette piste"));
        category.onChange = [this] { processor.setCategory (lane, category.getSelectedId() - 1); refresh(); };
        addAndMakeVisible (category);

        style.setTooltip (fr ("Style : tags Splice, ou deviné d'après le nom de la banque"));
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
        shapeButton.setIconColour (colour);
        shapeButton.onClick = [this] { if (onEditShape) onEditShape (lane); };
        addAndMakeVisible (shapeButton);

        samePack.setClickingTogglesState (true);
        samePack.onClick = [this] { processor.setSamePack (lane, samePack.getToggleState()); refresh(); };
        addAndMakeVisible (samePack);
        play.setIconColour (colour);
        for (auto* b : { &prev, &next, &dice, &play, &lock })
            addAndMakeVisible (*b);

        mute.setClickingTogglesState (true);
        mute.setTooltip ("Mute");
        mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff4d6d));
        addAndMakeVisible (mute);

        filter.setTextToShowWhenEmpty (fr ("filtre : punchy, 909…"), colours::textDim);
        filter.setFont (juce::Font (juce::FontOptions (12.5f)));
        filter.setText (processor.getFilter (lane), juce::dontSendNotification);
        filter.setTooltip (fr ("Ne garder que les sons dont les tags ou le chemin contiennent tous ces mots"));
        filter.onTextChange = [this] { processor.setFilter (lane, filter.getText()); refresh(); };
        filter.onReturnKey = [this] { processor.randomSample (lane); };
        addAndMakeVisible (filter);

        for (auto* s : { &volume, &pitch, &length, &fade })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s->setPopupDisplayEnabled (true, true, nullptr);
            s->setColour (juce::Slider::rotarySliderFillColourId, colour);
            addAndMakeVisible (*s);
        }
        volume.setName ("vol");
        pitch.setName ("pitch");
        length.setName ("len");
        fade.setName ("fade");
        length.setTooltip (fr ("Durée : coupe le son après 1/16 de temps… 2 temps, ou le laisse entier (ex. kick court : 1/2 temps)"));
        fade.setTooltip (fr ("Fondu : le son s'éteint progressivement sur cette part de sa durée"));

        for (auto* l : { &volumeLabel, &pitchLabel, &lengthLabel, &fadeLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (10.0f)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            l->setJustificationType (juce::Justification::centred);
            addAndMakeVisible (*l);
        }
        volumeLabel.setText ("VOL", juce::dontSendNotification);
        pitchLabel.setText ("PITCH", juce::dontSendNotification);
        lengthLabel.setText (fr ("DURÉE"), juce::dontSendNotification);
        fadeLabel.setText ("FONDU", juce::dontSendNotification);

        volumeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "vol"), volume);
        pitchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "pitch"), pitch);
        lengthAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "len"), length);
        fadeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "fade"), fade);
        muteAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "mute"), mute);
        volume.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        pitch.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + " st"; };
        length.textFromValueFunction = [this] (double v)
        {
            const int choice = (int) std::round (v);
            if (choice == freeLengthChoice)
                return fr ("Libre · ") + juce::String (juce::roundToInt (processor.getShapeSettings (lane).lengthMs)) + " ms";
            return juce::String::fromUTF8 (lengthChoiceName (choice));
        };
        fade.textFromValueFunction = [] (double v) { return juce::String ((int) v) + " %"; };

        addAndMakeVisible (grid);
        refresh();
    }

    void LaneComponent::rebuildStyles()
    {
        const auto current = processor.getStyle (lane);
        const auto styles = processor.getDatabase().getStyles (processor.getCategory (lane));

        juce::StringArray ids { juce::String() };
        juce::StringArray labels { fr ("Tous styles") };
        for (auto& [name, count] : styles)
        {
            ids.add (name);
            labels.add (name + "  (" + juce::String (count) + ")");
        }
        if (current.isNotEmpty() && ! ids.contains (current))
        {
            ids.add (current);
            labels.add (current + "  (0)");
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
        category.setSelectedId (processor.getCategory (lane) + 1, juce::dontSendNotification);
        rebuildStyles();

        const auto file = processor.getSampleFile (lane);
        SampleEntry entry;
        const bool known = file != juce::File() && processor.getDatabase().getEntry (file, entry);

        if (file == juce::File())
        {
            sampleName.setText (fr ("— glisse un son ici ou utilise les flèches —"), juce::dontSendNotification);
            sampleName.setTooltip ({});
        }
        else
        {
            sampleName.setText (file.getFileNameWithoutExtension() + (known && entry.pack.isNotEmpty() ? fr ("  ·  ") + entry.pack : juce::String()),
                                juce::dontSendNotification);
            juce::String tip = file.getFullPathName();
            if (known)
            {
                tip << "\n" << fr ("Banque : ") << entry.pack;
                tip << "\n" << fr ("Styles : ") << (entry.styles.isEmpty() ? fr ("inconnu") : entry.styles.joinIntoString (", "));
                tip << "\n" << fr ("Tags : ") << (entry.tags.isEmpty() ? juce::String ("-") : entry.tags.joinIntoString (", "));
                tip << "\n" << (entry.source == "splice" ? fr ("Infos : app Splice") : fr ("Infos : déduites du nom"));
            }
            sampleName.setTooltip (tip);
        }

        int total = 0;
        const int index = processor.getLibraryPosition (lane, total);
        position.setText (total == 0 ? fr ("0 son")
                                     : (index >= 0 ? juce::String (index + 1) + " / " + juce::String (total)
                                                   : juce::String (total) + " sons"),
                          juce::dontSendNotification);

        lock.setToggleState (processor.isLocked (lane), juce::dontSendNotification);
        updateShapeIndicator();

        const auto pack = processor.getLanePack (lane);
        samePack.setToggleState (processor.isSamePack (lane), juce::dontSendNotification);
        samePack.setEnabled (pack.isNotEmpty() || processor.isSamePack (lane));
        samePack.setTooltip (pack.isEmpty()
            ? fr ("Rester dans le même pack (son hors bibliothèque : pack inconnu)")
            : fr ("Rester dans le pack « ") + pack + fr (" » : ◀ ▶ et 🎲 ne choisissent que dans ce pack")
              + (processor.isSamePack (lane) && total > 0 ? fr (" (") + juce::String (total) + fr (" sons)") : juce::String()));
        if (filter.getText() != processor.getFilter (lane) && ! filter.hasKeyboardFocus (true))
            filter.setText (processor.getFilter (lane), juce::dontSendNotification);
    }

    void LaneComponent::updateShapeIndicator()
    {
        const bool shaped = ! processor.getShapeSettings (lane).isNeutral();
        if (shapeButton.getToggleState() != shaped)
            shapeButton.setToggleState (shaped, juce::dontSendNotification);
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

        auto knobs = r.removeFromRight (204);
        r.removeFromRight (10);
        grid.setBounds (r.reduced (0, 4));

        const int knobW = knobs.getWidth() / 4;
        std::pair<juce::Label*, juce::Slider*> pairs[] = { { &lengthLabel, &length }, { &fadeLabel, &fade },
                                                           { &volumeLabel, &volume }, { &pitchLabel, &pitch } };
        for (auto& [label, slider] : pairs)
        {
            auto k = knobs.removeFromLeft (knobW);
            label->setBounds (k.removeFromTop (12));
            slider->setBounds (k);
        }

        const int rowH = juce::jmin (28, (left.getHeight() - 6) / 2);
        auto top = left.removeFromTop (rowH);
        category.setBounds (top.removeFromLeft (112));
        top.removeFromLeft (8);
        mute.setBounds (top.removeFromRight (28));
        top.removeFromRight (6);
        position.setBounds (top.removeFromRight (56));
        top.removeFromRight (4);
        samePack.setBounds (top.removeFromRight (28));
        top.removeFromRight (4);
        shapeButton.setBounds (top.removeFromRight (28));
        top.removeFromRight (6);
        sampleName.setBounds (top);

        left.removeFromTop (6);
        auto bottom = left.removeFromTop (rowH);
        for (auto* b : { &prev, &next, &dice, &play, &lock })
        {
            b->setBounds (bottom.removeFromLeft (30));
            bottom.removeFromLeft (4);
        }
        bottom.removeFromLeft (4);
        style.setBounds (bottom.removeFromLeft (128));
        bottom.removeFromLeft (6);
        filter.setBounds (bottom);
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
