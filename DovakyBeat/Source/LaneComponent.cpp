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
        const auto colour = juce::Colour (laneInfo (lane).colour);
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
        : processor (p), lane (laneIndex), colour (laneInfo (laneIndex).colour), grid (p, laneIndex)
    {
        sampleName.setFont (juce::Font (juce::FontOptions (14.0f)));
        sampleName.setColour (juce::Label::textColourId, colours::text);
        sampleName.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (sampleName);

        position.setFont (juce::Font (juce::FontOptions (11.5f)));
        position.setColour (juce::Label::textColourId, colours::textDim);
        position.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (position);

        prev.onClick = [this] { processor.stepSample (lane, -1); };
        next.onClick = [this] { processor.stepSample (lane, +1); };
        dice.onClick = [this] { processor.randomSample (lane); };
        play.onClick = [this] { processor.preview (lane); };
        lock.setClickingTogglesState (true);
        lock.setToggleState (processor.isLocked (lane), juce::dontSendNotification);
        lock.onClick = [this] { processor.setLocked (lane, lock.getToggleState()); };
        play.setIconColour (colour);

        for (auto* b : { (juce::Component*) &prev, (juce::Component*) &next, (juce::Component*) &dice,
                         (juce::Component*) &play, (juce::Component*) &lock })
            addAndMakeVisible (b);

        mute.setClickingTogglesState (true);
        mute.setTooltip ("Mute");
        mute.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffff4d6d));
        addAndMakeVisible (mute);

        filter.setTextToShowWhenEmpty (fr ("filtre (ex : 808, trap, pack…)"), colours::textDim);
        filter.setFont (juce::Font (juce::FontOptions (13.0f)));
        filter.setText (processor.getFilter (lane), juce::dontSendNotification);
        filter.setTooltip (fr ("Ne garder que les samples dont le chemin contient ces mots (nom du pack, style…)"));
        filter.onTextChange = [this] { processor.setFilter (lane, filter.getText()); refresh(); };
        filter.onReturnKey = [this] { processor.stepSample (lane, +1); };
        addAndMakeVisible (filter);

        for (auto* s : { &volume, &pitch })
        {
            s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 54, 14);
            s->setColour (juce::Slider::rotarySliderFillColourId, colour);
            s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            addAndMakeVisible (*s);
        }
        volume.setName ("vol");
        pitch.setName ("pitch");

        for (auto* l : { &volumeLabel, &pitchLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (11.0f)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            l->setJustificationType (juce::Justification::centred);
            addAndMakeVisible (*l);
        }
        volumeLabel.setText ("VOL", juce::dontSendNotification);
        pitchLabel.setText ("PITCH", juce::dontSendNotification);

        volumeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "vol"), volume);
        pitchAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "pitch"), pitch);
        muteAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
            processor.apvts, DovakyBeatProcessor::paramId (lane, "mute"), mute);
        volume.textFromValueFunction = [] (double v) { return juce::String (v, 1) + " dB"; };
        pitch.textFromValueFunction = [] (double v) { return (v > 0 ? "+" : "") + juce::String ((int) v) + " st"; };
        volume.updateText();
        pitch.updateText();

        addAndMakeVisible (grid);
        refresh();
    }

    void LaneComponent::refresh()
    {
        const auto file = processor.getSampleFile (lane);
        sampleName.setText (file == juce::File() ? fr ("— glisse un sample ici ou utilise les flèches —")
                                                 : file.getFileNameWithoutExtension(),
                            juce::dontSendNotification);
        sampleName.setTooltip (file.getFullPathName());

        int total = 0;
        const int index = processor.getLibraryPosition (lane, total);
        position.setText (total == 0 ? fr ("0 son")
                                     : (index >= 0 ? juce::String (index + 1) + " / " + juce::String (total)
                                                   : juce::String (total) + " sons"),
                          juce::dontSendNotification);

        lock.setToggleState (processor.isLocked (lane), juce::dontSendNotification);
        if (filter.getText() != processor.getFilter (lane) && ! filter.hasKeyboardFocus (true))
            filter.setText (processor.getFilter (lane), juce::dontSendNotification);
    }

    void LaneComponent::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 8.0f);

        g.setColour (colour);
        g.fillRoundedRectangle (r.withWidth (5.0f), 2.5f);

        g.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
        g.drawText (juce::String (laneInfo (lane).name).toUpperCase(), 18, 10, 120, 22, juce::Justification::centredLeft);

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
        auto r = getLocalBounds().reduced (12, 10);
        r.removeFromLeft (6);

        auto left = r.removeFromLeft (300);
        r.removeFromLeft (12);

        auto knobs = r.removeFromRight (128);
        r.removeFromRight (12);
        grid.setBounds (r.reduced (0, 12));

        auto knobW = knobs.getWidth() / 2;
        auto v = knobs.removeFromLeft (knobW);
        volumeLabel.setBounds (v.removeFromTop (14));
        volume.setBounds (v);
        pitchLabel.setBounds (knobs.removeFromTop (14));
        pitch.setBounds (knobs);

        auto top = left.removeFromTop (22);
        top.removeFromLeft (70);
        mute.setBounds (top.removeFromRight (28));
        top.removeFromRight (6);
        position.setBounds (top);

        left.removeFromTop (4);
        sampleName.setBounds (left.removeFromTop (22));
        left.removeFromTop (6);

        auto buttons = left.removeFromTop (28);
        for (auto* b : { &prev, &next, &dice, &play, &lock })
        {
            b->setBounds (buttons.removeFromLeft (34));
            buttons.removeFromLeft (5);
        }
        left.removeFromTop (8);
        filter.setBounds (left.removeFromTop (26));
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
