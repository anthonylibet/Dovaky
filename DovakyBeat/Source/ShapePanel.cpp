#include "ShapePanel.h"

namespace dovaky
{
    namespace
    {
        constexpr float handleTolerance = 8.0f;

        juce::String msText (double ms)
        {
            return ms >= 1000.0 ? juce::String (ms / 1000.0, 2) + " s" : juce::String (juce::roundToInt (ms)) + " ms";
        }
    }

    //==============================================================================
    ShapeWaveView::ShapeWaveView (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (laneColour (laneIndex))
    {
    }

    ShapeWaveView::Geometry ShapeWaveView::computeGeometry() const
    {
        return computeShapeGeometry (processor, lane);
    }

    ShapeWaveView::Geometry computeShapeGeometry (DovakyBeatProcessor& processor, int lane)
    {
        ShapeWaveView::Geometry g;
        g.sample = processor.getSample (lane);
        if (g.sample == nullptr)
            return g;

        g.length = g.sample->buffer.getNumSamples();
        g.bpm = juce::jmax (1.0, processor.getHostBpm());
        if (auto* pitch = processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "pitch")))
            g.ratio = pitchToRatio (pitch->load() + processor.getTuneShift (lane));

        // Forme calculee a la frequence du sample : un echantillon "de sortie" = "ratio" echantillons sources.
        const auto settings = processor.getShapeSettings (lane);
        const double sr = g.sample->sampleRate;
        const auto shape = makeVoiceShape (settings, g.bpm, sr, sr, g.length, g.ratio);
        g.curve = settings.curve;
        g.startS = shape.start;
        if (shape.isActive())
        {
            g.endS = juce::jmin ((double) g.length, g.startS + shape.length * g.ratio);
            g.fadeS = juce::jmax (g.startS, g.endS - shape.fade * g.ratio);
        }
        else
        {
            g.endS = g.fadeS = g.length;
        }
        return g;
    }

    namespace
    {
        /** Min / max par colonne de pixels. */
        std::vector<std::pair<float, float>> computePeaks (const juce::AudioBuffer<float>& b, int width)
        {
            const int length = b.getNumSamples();
            std::vector<std::pair<float, float>> result ((size_t) juce::jmax (1, width), { 0.0f, 0.0f });
            for (int x = 0; x < width && length > 0; ++x)
            {
                const int from = juce::jmin (length - 1, (int) ((double) x / width * length));
                const int to = juce::jlimit (from + 1, length, (int) ((double) (x + 1) / width * length));
                float lo = 0.0f, hi = 0.0f;
                for (int ch = 0; ch < b.getNumChannels(); ++ch)
                {
                    const auto range = juce::FloatVectorOperations::findMinAndMax (b.getReadPointer (ch, from), to - from);
                    lo = juce::jmin (lo, range.getStart());
                    hi = juce::jmax (hi, range.getEnd());
                }
                result[(size_t) x] = { lo, hi };
            }
            return result;
        }

        /** Gain de l'enveloppe a un echantillon source donne. */
        float envelopeAt (double s, const ShapeWaveView::Geometry& g)
        {
            if (s < g.startS || s >= g.endS)
                return 0.0f;
            if (s < g.fadeS || g.endS - g.fadeS < 1.0)
                return 1.0f;
            return fadeCurveGain (g.curve, (float) ((g.endS - s) / (g.endS - g.fadeS)));
        }
    }

    //==============================================================================
    WaveThumbnail::WaveThumbnail (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (laneColour (laneIndex))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip (fr ("Forme du son : clique pour régler le début, la fin et le fondu"));
    }

    void WaveThumbnail::refreshIfChanged()
    {
        const auto g = computeShapeGeometry (processor, lane);
        const auto key = juce::String::toHexString ((juce::pointer_sized_int) g.sample.get()) + ":"
                       + juce::String (juce::roundToInt (g.startS)) + ":" + juce::String (juce::roundToInt (g.endS)) + ":"
                       + juce::String (juce::roundToInt (g.fadeS)) + ":" + juce::String (g.curve)
                       + (processor.isLoopMode (lane) ? ":loop" : ":shot");
        if (key != lastKey)
        {
            lastKey = key;
            const bool loop = processor.isLoopMode (lane);
            setMouseCursor (loop ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
            const double bpm = processor.getLoopBpm (lane);
            setTooltip (! loop ? fr ("Forme du son : clique pour régler le début, la fin et le fondu")
                               : (bpm > 0.0 ? fr ("Loop : ") + juce::String (bpm, bpm == std::floor (bpm) ? 0 : 1) + " BPM, "
                                                  + juce::String (processor.getLoopBeats (lane)) + fr (" temps, calée au tempo du projet")
                                            : fr ("Mode loop : pas de boucle chargée")));
            repaint();
        }
    }

    void WaveThumbnail::mouseUp (const juce::MouseEvent& e)
    {
        if (e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()) && onClick)
            onClick();
    }

    void WaveThumbnail::paint (juce::Graphics& gr)
    {
        const auto bounds = getLocalBounds().toFloat();
        const bool hover = isMouseOver (true);
        gr.setColour (hover ? colours::background.brighter (0.12f) : colours::background);
        gr.fillRoundedRectangle (bounds, 6.0f);
        gr.setColour (hover ? colour : colours::panelLight);
        gr.drawRoundedRectangle (bounds.reduced (0.5f), 6.0f, 1.0f);

        const auto g = computeShapeGeometry (processor, lane);
        const bool loop = processor.isLoopMode (lane);
        auto a = bounds.reduced (6.0f, 5.0f);
        if (! g.valid())
        {
            gr.setColour (colours::textDim);
            gr.setFont (juce::Font (juce::FontOptions (11.0f)));
            gr.drawText (fr ("pas de son"), a, juce::Justification::centred);
            return;
        }

        const int width = juce::jmax (1, (int) a.getWidth());
        if (peaksFor != g.sample.get() || peaksWidth != width)
        {
            peaks = computePeaks (g.sample->buffer, width);
            peaksFor = g.sample.get();
            peaksWidth = width;
        }

        float maxPeak = 0.01f;
        for (auto [lo, hi] : peaks)
            maxPeak = juce::jmax (maxPeak, -lo, hi);
        const float mid = a.getCentreY(), half = a.getHeight() * 0.5f / maxPeak;

        for (int x = 0; x < width; ++x)
        {
            const auto [lo, hi] = peaks[(size_t) x];
            const float px = a.getX() + (float) x;
            const double s = (x + 0.5) / width * g.length;
            gr.setColour (colours::textDim.withAlpha (0.28f));
            gr.drawVerticalLine ((int) px, mid - hi * half, mid - lo * half + 1.0f);
            const float env = loop ? 1.0f : envelopeAt (s, g);
            if (env > 0.0f)
            {
                gr.setColour (colour);
                gr.drawVerticalLine ((int) px, mid - hi * half * env, mid - lo * half * env + 1.0f);
            }
        }

        if (loop)
        {
            // Une graduation par temps
            const int beats = processor.getLoopBeats (lane);
            gr.setColour (colours::text.withAlpha (0.25f));
            for (int b = 1; b < beats && beats <= 64; ++b)
                gr.drawVerticalLine ((int) (a.getX() + (float) b / (float) beats * a.getWidth()), a.getY(), a.getBottom());
            return;
        }

        // Fin du son (si coupe) : petit trait
        if (g.endS < g.length - 1.0 || g.startS > 0.0)
        {
            gr.setColour (colours::text.withAlpha (0.7f));
            for (double s : { g.startS, g.endS })
                if (s > 0.0 && s < g.length - 1.0)
                    gr.drawVerticalLine ((int) (a.getX() + s / g.length * a.getWidth()), a.getY(), a.getBottom());
        }
    }

    juce::Rectangle<float> ShapeWaveView::waveArea() const
    {
        return getLocalBounds().toFloat().reduced (12.0f, 0.0f).withTrimmedTop (22.0f).withTrimmedBottom (20.0f);
    }

    float ShapeWaveView::sampleToX (double s, const Geometry& g) const
    {
        const auto a = waveArea();
        return a.getX() + (float) (s / juce::jmax (1, g.length)) * a.getWidth();
    }

    double ShapeWaveView::xToSample (float x, const Geometry& g) const
    {
        const auto a = waveArea();
        return juce::jlimit (0.0, (double) g.length, (double) ((x - a.getX()) / a.getWidth()) * g.length);
    }

    void ShapeWaveView::rebuildPeaks (const Geometry& g, int width)
    {
        peaksFor = g.sample.get();
        peaksWidth = width;
        peaks.assign ((size_t) juce::jmax (1, width), { 0.0f, 0.0f });
        const auto& b = g.sample->buffer;
        for (int x = 0; x < width; ++x)
        {
            const int from = (int) ((double) x / width * g.length);
            const int to = juce::jmax (from + 1, (int) ((double) (x + 1) / width * g.length));
            float lo = 0.0f, hi = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax (b.getReadPointer (ch, from), juce::jmin (to, g.length) - from);
                lo = juce::jmin (lo, range.getStart());
                hi = juce::jmax (hi, range.getEnd());
            }
            peaks[(size_t) x] = { lo, hi };
        }
    }

    void ShapeWaveView::paint (juce::Graphics& gr)
    {
        auto bounds = getLocalBounds().toFloat();
        gr.setColour (colours::background);
        gr.fillRoundedRectangle (bounds, 8.0f);

        const auto g = computeGeometry();
        const auto a = waveArea();
        if (! g.valid())
        {
            gr.setColour (colours::textDim);
            gr.setFont (juce::Font (juce::FontOptions (15.0f)));
            gr.drawText (fr ("Aucun son sur cette piste"), bounds, juce::Justification::centred);
            return;
        }

        const int width = juce::jmax (1, (int) a.getWidth());
        if (peaksFor != g.sample.get() || peaksWidth != width)
            rebuildPeaks (g, width);

        const double sr = g.sample->sampleRate;
        const double sourcePerBeat = 60.0 / g.bpm * sr * g.ratio;

        // Grille des temps (depuis le debut du son) : traits forts = temps, legers = double-croches
        gr.setFont (juce::Font (juce::FontOptions (10.0f)));
        for (int k = 0;; ++k)
        {
            const double s = g.startS + k * sourcePerBeat / 4.0;
            if (s > g.length || k > 400)
                break;
            const float x = sampleToX (s, g);
            const bool beat = k % 4 == 0;
            gr.setColour (colours::panelLight.withAlpha (beat ? 0.9f : 0.35f));
            gr.drawVerticalLine ((int) x, a.getY(), a.getBottom());
            if (beat && k > 0)
            {
                gr.setColour (colours::textDim);
                gr.drawText (juce::String (k / 4) + " t", (int) x + 3, (int) a.getY() + 2, 30, 12, juce::Justification::left);
            }
        }

        // Forme d'onde : originale en gris, resultat (avec l'enveloppe) en couleur
        const float mid = a.getCentreY(), half = a.getHeight() * 0.48f;
        for (int x = 0; x < width; ++x)
        {
            const auto [lo, hi] = peaks[(size_t) x];
            const float px = a.getX() + (float) x;
            const double s = (x + 0.5) / width * g.length;
            float gain = 0.0f;
            if (s >= g.startS && s <= g.endS)
                gain = s < g.fadeS ? 1.0f : fadeCurveGain (g.curve, (float) ((g.endS - s) / juce::jmax (1.0, g.endS - g.fadeS)));

            gr.setColour (colours::textDim.withAlpha (0.28f));
            gr.drawVerticalLine ((int) px, mid - hi * half, mid - lo * half + 1.0f);
            if (gain > 0.0f)
            {
                gr.setColour (colour.withAlpha (0.9f));
                gr.drawVerticalLine ((int) px, mid - hi * half * gain, mid - lo * half * gain + 1.0f);
            }
        }

        // Zones coupees
        const float startX = sampleToX (g.startS, g), endX = sampleToX (g.endS, g), fadeX = sampleToX (g.fadeS, g);
        gr.setColour (juce::Colours::black.withAlpha (0.35f));
        gr.fillRect (juce::Rectangle<float> (a.getX(), a.getY(), startX - a.getX(), a.getHeight()));
        gr.fillRect (juce::Rectangle<float> (endX, a.getY(), a.getRight() - endX, a.getHeight()));

        // Enveloppe
        juce::Path env;
        const float top = a.getY() + 6.0f, bottom = a.getBottom() - 2.0f;
        env.startNewSubPath (startX, top);
        env.lineTo (fadeX, top);
        for (int i = 1; i <= 48; ++i)
        {
            const float t = (float) i / 48.0f;
            env.lineTo (fadeX + (endX - fadeX) * t, bottom - (bottom - top) * fadeCurveGain (g.curve, 1.0f - t));
        }
        gr.setColour (colours::text);
        gr.strokePath (env, juce::PathStrokeType (2.0f));

        // Poignees
        auto drawLine = [&] (float x, const juce::String& label, bool alignRight)
        {
            gr.setColour (colours::text);
            gr.fillRect (juce::Rectangle<float> (x - 1.0f, a.getY() - 4.0f, 2.0f, a.getHeight() + 4.0f));
            gr.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
            const auto r = alignRight ? juce::Rectangle<float> (x - 64.0f, 2.0f, 60.0f, 16.0f)
                                      : juce::Rectangle<float> (x + 4.0f, 2.0f, 60.0f, 16.0f);
            gr.drawText (label, r, alignRight ? juce::Justification::right : juce::Justification::left);
        };
        drawLine (startX, fr ("Début"), false);
        drawLine (endX, "Fin", true);

        gr.setColour (colour);
        gr.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ fadeX, top }));
        gr.setColour (colours::text);
        gr.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ fadeX, top }), 1.5f);
        gr.setFont (juce::Font (juce::FontOptions (11.0f)));
        if (endX - fadeX > 40.0f || g.fadeS < g.endS - 1.0)
            gr.drawText ("Fondu", juce::Rectangle<float> (fadeX - 66.0f, top + 6.0f, 58.0f, 14.0f), juce::Justification::right);

        // Axe du temps (ms du sample d'origine)
        gr.setColour (colours::textDim);
        gr.setFont (juce::Font (juce::FontOptions (10.0f)));
        const double totalMs = g.length / sr * 1000.0;
        for (int i = 0; i <= 4; ++i)
        {
            const float x = a.getX() + a.getWidth() * (float) i / 4.0f;
            const auto r = i == 0 ? juce::Rectangle<int> ((int) x, (int) a.getBottom() + 4, 60, 14)
                         : i == 4 ? juce::Rectangle<int> ((int) x - 60, (int) a.getBottom() + 4, 60, 14)
                                  : juce::Rectangle<int> ((int) x - 30, (int) a.getBottom() + 4, 60, 14);
            gr.drawText (msText (totalMs * i / 4.0), r,
                         i == 0 ? juce::Justification::left : (i == 4 ? juce::Justification::right : juce::Justification::centred));
        }
    }

    ShapeWaveView::Handle ShapeWaveView::handleAt (juce::Point<float> p) const
    {
        const auto g = computeGeometry();
        if (! g.valid())
            return Handle::none;
        const auto a = waveArea();
        const float startX = sampleToX (g.startS, g), endX = sampleToX (g.endS, g), fadeX = sampleToX (g.fadeS, g);
        if (p.getDistanceFrom ({ fadeX, a.getY() + 6.0f }) < 11.0f)
            return Handle::fade;
        if (std::abs (p.x - endX) < handleTolerance)
            return Handle::end;
        if (std::abs (p.x - startX) < handleTolerance)
            return Handle::start;
        return Handle::none;
    }

    void ShapeWaveView::mouseMove (const juce::MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        setMouseCursor (h == Handle::none ? juce::MouseCursor::NormalCursor
                                          : (h == Handle::fade ? juce::MouseCursor::DraggingHandCursor
                                                               : juce::MouseCursor::LeftRightResizeCursor));
    }

    void ShapeWaveView::setParam (const juce::String& suffix, float value)
    {
        if (auto* param = processor.apvts.getParameter (DovakyBeatProcessor::paramId (lane, suffix.toRawUTF8())))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    void ShapeWaveView::gesture (const juce::String& suffix, bool begin)
    {
        if (auto* param = processor.apvts.getParameter (DovakyBeatProcessor::paramId (lane, suffix.toRawUTF8())))
        {
            if (begin) param->beginChangeGesture();
            else       param->endChangeGesture();
        }
    }

    void ShapeWaveView::mouseDown (const juce::MouseEvent& e)
    {
        dragging = handleAt (e.position);
        switch (dragging)
        {
            case Handle::start: gesture ("start", true); break;
            case Handle::end:   gesture ("len", true); gesture ("lenms", true); break;
            case Handle::fade:  gesture ("fade", true); break;
            case Handle::none:  break;
        }
    }

    void ShapeWaveView::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging != Handle::none)
            dragTo (e.position.x);
    }

    void ShapeWaveView::dragTo (float x)
    {
        const auto g = computeGeometry();
        if (! g.valid())
            return;
        const double sr = g.sample->sampleRate;
        const double s = xToSample (x, g);

        if (dragging == Handle::start)
        {
            const double limit = juce::jmin ((double) g.length - sr * 0.005, sr * 1.0);   // 1 s maximum
            setParam ("start", (float) (juce::jlimit (0.0, juce::jmax (0.0, limit), s) / sr * 1000.0));
        }
        else if (dragging == Handle::end)
        {
            const float pixelsToEnd = sampleToX (g.length, g) - x;
            if (pixelsToEnd < 4.0f)
            {
                setParam ("len", (float) fullLengthChoice);            // jusqu'a la fin du sample
            }
            else
            {
                const double seconds = juce::jmax (0.005, (s - g.startS) / g.ratio / sr);   // duree reellement entendue
                if (snapToTempo)
                {
                    const double beats = seconds * g.bpm / 60.0;
                    int best = 0;
                    double bestDistance = 1.0e9;
                    for (int c = 0; c < numTempoLengthChoices; ++c)
                    {
                        const double d = std::abs (std::log (beats / lengthChoiceBeats (c)));
                        if (d < bestDistance) { bestDistance = d; best = c; }
                    }
                    setParam ("len", (float) best);
                }
                else
                {
                    setParam ("lenms", (float) (seconds * 1000.0));
                    setParam ("len", (float) freeLengthChoice);
                }
            }
        }
        else if (dragging == Handle::fade)
        {
            const double span = juce::jmax (1.0, g.endS - g.startS);
            setParam ("fade", (float) juce::jlimit (0.0, 100.0, (g.endS - s) / span * 100.0));
        }
        repaint();
    }

    void ShapeWaveView::mouseUp (const juce::MouseEvent&)
    {
        if (dragging == Handle::none)
            return;
        switch (dragging)
        {
            case Handle::start: gesture ("start", false); break;
            case Handle::end:   gesture ("len", false); gesture ("lenms", false); break;
            case Handle::fade:  gesture ("fade", false); break;
            case Handle::none:  break;
        }
        dragging = Handle::none;
        processor.preview (lane);   // on entend tout de suite le resultat
    }

    void ShapeWaveView::mouseDoubleClick (const juce::MouseEvent&)
    {
        for (auto [suffix, value] : { std::pair<const char*, float> { "start", 0.0f }, { "len", (float) fullLengthChoice },
                                      { "fade", 0.0f }, { "curve", (float) curveLinear } })
            setParam (suffix, value);
        repaint();
    }

    //==============================================================================
    ShapePanel::ShapePanel (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (laneColour (laneIndex)), wave (p, laneIndex)
    {
        title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);

        info.setFont (juce::Font (juce::FontOptions (14.0f)));
        info.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (info);

        help.setFont (juce::Font (juce::FontOptions (12.5f)));
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setText (fr ("Tire les traits « Début » et « Fin » et le rond « Fondu ». Double-clic sur la forme d'onde : tout remettre à zéro. "
                          "Le son exporté vers Ableton (Session ou Arrangement) a exactement cette forme."),
                      juce::dontSendNotification);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        addAndMakeVisible (wave);

        curveLabel.setText ("COURBE DU FONDU", juce::dontSendNotification);
        curveLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        curveLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (curveLabel);

        for (int c = 0; c < numFadeCurves; ++c)
        {
            auto& b = curveButtons[(size_t) c];
            b.setButtonText (juce::String::fromUTF8 (fadeCurveName (c)));
            b.setRadioGroupId (2001);
            b.setClickingTogglesState (true);
            b.setColour (juce::TextButton::buttonOnColourId, colour.darker (0.2f));
            b.onClick = [this, c]
            {
                if (auto* param = processor.apvts.getParameter (DovakyBeatProcessor::paramId (lane, "curve")))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) c));
                processor.preview (lane);
            };
            addAndMakeVisible (b);
        }

        const int choice = (int) std::round (processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "len"))->load());
        wave.snapToTempo = choice != freeLengthChoice;
        snap.setButtonText (fr ("Caler la fin sur le tempo"));
        snap.setToggleState (wave.snapToTempo, juce::dontSendNotification);
        snap.setColour (juce::ToggleButton::textColourId, colours::text);
        snap.setColour (juce::ToggleButton::tickColourId, colour);
        snap.setTooltip (fr ("Activé : la fin tombe sur 1/16, 1/8, 1/4… 2 temps (suit le tempo). Désactivé : fin libre, en millisecondes."));
        snap.onClick = [this] { wave.snapToTempo = snap.getToggleState(); };
        addAndMakeVisible (snap);

        resetButton.setButtonText (fr ("Réinitialiser"));
        resetButton.onClick = [this] { resetShape(); };
        addAndMakeVisible (resetButton);

        play.setIconColour (colour);
        play.onClick = [this] { processor.preview (lane); };
        addAndMakeVisible (play);

        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close);

        updateTexts();
        startTimerHz (20);
    }

    ShapePanel::~ShapePanel()
    {
        stopTimer();
    }

    void ShapePanel::resetShape()
    {
        for (auto [suffix, value] : { std::pair<const char*, float> { "start", 0.0f }, { "len", (float) fullLengthChoice },
                                      { "fade", 0.0f }, { "curve", (float) curveLinear } })
            if (auto* param = processor.apvts.getParameter (DovakyBeatProcessor::paramId (lane, suffix)))
                param->setValueNotifyingHost (param->convertTo0to1 (value));
        wave.repaint();
    }

    void ShapePanel::updateTexts()
    {
        const auto file = processor.getSampleFile (lane);
        title.setText (fr ("Forme du son  ·  ") + processor.getLaneName (lane)
                           + (file != juce::File() ? fr ("  ·  ") + file.getFileNameWithoutExtension() : juce::String()),
                       juce::dontSendNotification);

        const auto s = processor.getShapeSettings (lane);
        const auto g = wave.computeGeometry();
        juce::String text;
        if (g.valid())
        {
            const double sr = g.sample->sampleRate;
            const double heardMs = (g.endS - g.startS) / g.ratio / sr * 1000.0;
            const int choice = (int) std::round (processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "len"))->load());
            juce::String duration;
            if (s.lengthBeats > 0.0 && g.endS < g.length)
                duration = juce::String::fromUTF8 (lengthChoiceName (choice)) + " (" + msText (heardMs) + fr (" à ")
                           + juce::String (juce::roundToInt (g.bpm)) + " BPM)";
            else if (s.lengthMs > 0.0 && g.endS < g.length)
                duration = fr ("libre, ") + msText (heardMs);
            else
                duration = fr ("jusqu'à la fin (") + msText (heardMs) + ")";

            text << fr ("Début ") << msText (s.startMs) << fr ("   ·   Durée ") << duration
                 << fr ("   ·   Fondu ") << juce::String (juce::roundToInt (s.fadePercent)) << " %";
        }
        if (text != lastInfo)
        {
            lastInfo = text;
            info.setText (text, juce::dontSendNotification);
        }

        for (int c = 0; c < numFadeCurves; ++c)
            curveButtons[(size_t) c].setToggleState (c == s.curve, juce::dontSendNotification);
    }

    void ShapePanel::timerCallback()
    {
        updateTexts();
        wave.repaint();
    }

    juce::Rectangle<int> ShapePanel::cardBounds() const
    {
        return getLocalBounds().withSizeKeepingCentre (juce::jmin (1100, getWidth() - 60), juce::jmin (520, getHeight() - 60));
    }

    void ShapePanel::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colours::black.withAlpha (0.6f));
        const auto card = cardBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (card, 12.0f);
        g.setColour (colour);
        g.fillRoundedRectangle (card.withHeight (5.0f).reduced (12.0f, 0.0f), 2.5f);
        g.setColour (colours::panelLight);
        g.drawRoundedRectangle (card, 12.0f, 1.0f);
    }

    void ShapePanel::resized()
    {
        auto r = cardBounds().reduced (24, 18);
        auto top = r.removeFromTop (36);
        close.setBounds (top.removeFromRight (36));
        title.setBounds (top);

        r.removeFromTop (4);
        info.setBounds (r.removeFromTop (22));
        r.removeFromTop (10);

        auto bottom = r.removeFromBottom (40);
        help.setBounds (r.removeFromBottom (38));
        r.removeFromBottom (8);
        wave.setBounds (r);

        curveLabel.setBounds (bottom.removeFromLeft (120));
        for (auto& b : curveButtons)
        {
            b.setBounds (bottom.removeFromLeft (96).reduced (0, 4));
            bottom.removeFromLeft (6);
        }
        bottom.removeFromLeft (18);
        snap.setBounds (bottom.removeFromLeft (230));
        play.setBounds (bottom.removeFromRight (40).reduced (2));
        bottom.removeFromRight (10);
        resetButton.setBounds (bottom.removeFromRight (130).reduced (0, 4));
    }

    void ShapePanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }
}
