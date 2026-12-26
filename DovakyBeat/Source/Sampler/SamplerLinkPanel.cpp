#include "SamplerLinkPanel.h"

namespace dovaky::sampler
{
    using namespace juce;

    LinkPanel::LinkPanel (SamplerProcessor& owner) : processor (owner)
    {
        processor.watchLink (true);
        auto led = [this] (LedButton& b, const char* id, const char* tip)
        {
            b.setTooltip (tip);
            b.onClick = [this, id] { toggle (id); };
            addAndMakeVisible (b);
        };
        led (phaseLed, ids::linkPhase, "Each note of sound A starts in phase with the other sound");
        led (relayLed, ids::linkCut, "Handoff: the other sound first, then sound A. Reports a small latency that the host compensates");
        led (pitchLed, ids::linkPitch, "The start of sound A follows the pitch drop of the other sound, then joins its own note");
        setup (at, ids::linkAt, "Time", "When sound A takes over, after the hit of the other sound (also: drag the line on the waveform)", " ms");
        setup (fade, ids::linkFade, "Fade", "Length of the crossfade between the two sounds", " ms");
        setup (amount, ids::linkAmount, "Amount", "How much of the pitch drop sound A follows", " %");
        auto button = [this] (TextButton& b, const char* tip, std::function<void()> action)
        {
            b.setTooltip (tip);
            b.setColour (TextButton::buttonColourId, Colours::white.withAlpha (0.06f));
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.onClick = std::move (action);
            addAndMakeVisible (b);
        };
        button (lowOnly, "The handoff only cuts the lows (under 150 Hz): the attack of sound A stays", [this] { toggle (ids::linkLow); });
        button (tail, "The tail of the other sound fades out when sound A takes over (only while sound A plays)", [this] { toggle (ids::linkTail); });
        button (tune, "Tunes the end of the other sound to the note of sound A (changes its Transpose and Fine)", [this]
        {
            tuneMessage = processor.tuneLinked() ? "" : "no pitch";
            refresh();
        });
        refresh();
    }

    LinkPanel::~LinkPanel() { processor.watchLink (false); }

    void LinkPanel::setup (Knob& k, const char* id, const char* name, const char* tip, const char* suffix)
    {
        k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, 60, 14);
        k.slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        k.slider.setColour (Slider::textBoxTextColourId, colours::text);
        k.slider.setTooltip (tip);
        k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, k.slider);
        k.slider.setTextValueSuffix (suffix);
        k.label.setText (name, dontSendNotification);
        k.label.setJustificationType (Justification::centred);
        k.label.setFont (FontOptions (10.0f));
        k.label.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }

    void LinkPanel::toggle (const char* id)
    {
        if (auto* p = processor.apvts.getParameter (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getValue() > 0.5f ? 0.0f : 1.0f);
            p->endChangeGesture();
        }
        processor.updateLatency();
        processor.updateLink();
        refresh();
    }

    void LinkPanel::refresh()
    {
        const auto colour = processor.getColour();
        const bool on = processor.linkParam (ids::linkOn);
        const bool phase = processor.linkParam (ids::linkPhase), relay = processor.linkParam (ids::linkCut), pitch = processor.linkParam (ids::linkPitch);
        phaseLed.setLed (phase, phase, colour);
        relayLed.setLed (relay, relay, colour);
        pitchLed.setLed (pitch, pitch, colour);
        for (auto [k, lit] : { std::pair<Knob*, bool> { &at, relay }, { &fade, relay }, { &amount, pitch } })
        {
            k->slider.setColour (Slider::rotarySliderFillColourId, colour);
            k->slider.setAlpha (lit && on ? 1.0f : 0.45f);
        }
        for (auto [b, id] : { std::pair<TextButton*, const char*> { &lowOnly, ids::linkLow }, { &tail, ids::linkTail } })
        {
            b->setColour (TextButton::buttonOnColourId, colour);
            b->setToggleState (processor.linkParam (id), dontSendNotification);
            b->setAlpha (relay && on ? 1.0f : 0.45f);
        }
        tune.setEnabled (processor.linkedSampler() != nullptr);
        phaseLed.setAlpha (on ? 1.0f : 0.45f);
        relayLed.setAlpha (on ? 1.0f : 0.45f);
        pitchLed.setAlpha (on ? 1.0f : 0.45f);

        auto db = [] (float v) { return (v >= 0.05f ? "+" : "") + String (v, 1); };
        const auto texts = std::array<String, 4> {
            phase && on ? String (roundToInt (processor.shownNoteDegrees())) + String::fromUTF8 ("°") : String ("-"),
            MidiMessage::getMidiNoteName (processor.shownNote(), true, true, 3),
            db (processor.lowsWithLink (on)) + " dB", "without " + db (processor.lowsWithLink (false)) };
        if (texts[0] != phaseText || texts[1] != noteText || texts[2] != lowsText || texts[3] != beforeText)
        {
            phaseText = texts[0];
            noteText = texts[1];
            lowsText = texts[2];
            beforeText = texts[3];
            repaint();
        }
    }

    void LinkPanel::resized()
    {
        auto r = getLocalBounds();
        auto head = r.removeFromTop (18);
        r.removeFromTop (2);
        const int widths[] = { 66, 176, 112 };
        LedButton* leds[] = { &phaseLed, &relayLed, &pitchLed };
        std::array<Rectangle<int>, 4> columns;
        for (int i = 0; i < 4; ++i)
        {
            const int w = i < 3 ? widths[i] : r.getWidth();
            columns[(size_t) i] = r.removeFromLeft (w);
            auto title = head.removeFromLeft (w);
            if (i < 3)
                leds[i]->setBounds (title.removeFromLeft (16).withSizeKeepingCentre (16, 16));
            titles[(size_t) i] = title.withTrimmedLeft (i < 3 ? 3 : 0);
        }
        auto place = [] (Knob& k, Rectangle<int> cell)
        {
            k.label.setBounds (cell.removeFromTop (13));
            k.slider.setBounds (cell);
        };
        phaseBox = columns[0];
        place (at, columns[1].removeFromLeft (54));
        place (fade, columns[1].removeFromLeft (54));
        auto buttons = columns[1].removeFromLeft (60).withSizeKeepingCentre (58, 46);
        lowOnly.setBounds (buttons.removeFromTop (21));
        buttons.removeFromTop (4);
        tail.setBounds (buttons.removeFromTop (21));
        place (amount, columns[2].removeFromLeft (54));
        tune.setBounds (columns[2].removeFromLeft (46).withSizeKeepingCentre (44, 21));
        lowsBox = columns[3];
    }

    void LinkPanel::paint (Graphics& g)
    {
        g.setColour (colours::textDim);
        g.setFont (FontOptions (10.5f, Font::bold));
        const char* names[] = { "PHASE", "HANDOFF", "PITCH", "LOWS" };
        for (int i = 0; i < 4; ++i)
            g.drawText (names[i], titles[(size_t) i], Justification::centredLeft);
        auto twoLines = [&] (Rectangle<int> box, const String& main, const String& small, Colour colour)
        {
            auto area = box.withSizeKeepingCentre (box.getWidth(), 36);
            g.setColour (colour);
            g.setFont (FontOptions (14.0f, Font::bold));
            g.drawFittedText (main, area.removeFromTop (20), Justification::centredLeft, 1, 0.7f);
            g.setColour (colours::textDim);
            g.setFont (FontOptions (10.0f));
            g.drawFittedText (small, area, Justification::centredLeft, 1, 0.7f);
        };
        twoLines (phaseBox.withTrimmedLeft (4), phaseText, noteText, colours::text);
        const float v = processor.lowsWithLink (processor.linkParam (ids::linkOn));
        twoLines (lowsBox, lowsText, tuneMessage.isNotEmpty() ? tuneMessage : beforeText,
                  v < -1.0f ? Colour (0xffff6b5e) : v > 0.5f ? Colour (0xff5fd38d) : colours::text);
    }
}
