#include "ShapePanel.h"
#include <numeric>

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
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex))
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
        g.attackS = juce::jlimit (g.startS, g.endS, g.startS + shape.fadeIn * g.ratio);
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
            const float attack = s < g.attackS ? (float) ((s - g.startS) / juce::jmax (1.0, g.attackS - g.startS)) : 1.0f;
            if (s < g.fadeS || g.endS - g.fadeS < 1.0)
                return attack;
            return attack * fadeCurveGain (g.curve, (float) ((g.endS - s) / (g.endS - g.fadeS)));
        }
    }

    //==============================================================================
    WaveThumbnail::WaveThumbnail (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex))
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setTooltip ("Sound shape: click to edit start, attack, length and fade");
    }

    void WaveThumbnail::refreshIfChanged()
    {
        const auto g = computeShapeGeometry (processor, lane);
        const auto key = juce::String::toHexString ((juce::pointer_sized_int) g.sample.get()) + ":"
                       + juce::String (juce::roundToInt (g.startS)) + ":" + juce::String (juce::roundToInt (g.endS)) + ":"
                       + juce::String (juce::roundToInt (g.fadeS)) + ":" + juce::String (g.curve) + ":"
                       + juce::String (juce::roundToInt (g.attackS))
                       + (processor.isLoopMode (lane) ? ":loop" : ":shot");
        if (key != lastKey)
        {
            lastKey = key;
            const bool loop = processor.isLoopMode (lane);
            setMouseCursor (loop && fixedTooltip.isEmpty() ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
            const double bpm = processor.getLoopBpm (lane);
            setTooltip (! loop ? juce::String ("Sound shape: click to edit start, attack, length and fade")
                               : (bpm > 0.0 ? "Loop: " + juce::String (bpm, bpm == std::floor (bpm) ? 0 : 1) + " BPM, "
                                                  + juce::String (processor.getLoopBeats (lane)) + " beats, synced to the project tempo"
                                            : juce::String ("Loop mode: no loop loaded")));
            if (fixedTooltip.isNotEmpty())
                setTooltip (fixedTooltip);
            repaint();
        }
    }

    void WaveThumbnail::mouseUp (const juce::MouseEvent& e)
    {
        if (! dragging && e.mouseWasClicked() && getLocalBounds().contains (e.getPosition()) && onClick)
            onClick();
        dragging = false;
    }

    void WaveThumbnail::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging || ! getDragFile || e.getDistanceFromDragStart() < 5)
            return;
        const auto file = getDragFile();
        if (! file.existsAsFile())
            return;
        dragging = true;
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this,
                                                                    [safe = juce::Component::SafePointer<WaveThumbnail> (this)]
                                                                    { if (safe != nullptr) safe->dragging = false; });
    }

    void WaveThumbnail::paint (juce::Graphics& gr)
    {
        colour = processor.getLaneColour (lane);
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
            gr.drawText ("no sound", a, juce::Justification::centred);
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
        return compact ? getLocalBounds().toFloat().reduced (10.0f, 0.0f).withTrimmedTop (37.0f).withTrimmedBottom (6.0f)
                       : getLocalBounds().toFloat().reduced (12.0f, 0.0f).withTrimmedTop (40.0f).withTrimmedBottom (20.0f);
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

    juce::String noteValueLabel (int thirtySeconds)
    {
        // 32 triples-croches = une ronde (une mesure en 4/4)
        if (thirtySeconds % 32 == 0)
            return juce::String (thirtySeconds / 32) + (thirtySeconds == 32 ? " bar" : " bars");
        const int g = std::gcd (thirtySeconds, 32);
        return juce::String (thirtySeconds / g) + "/" + juce::String (32 / g);
    }

    float ShapeWaveView::envelopeY (double s, const Geometry& g, float top, float bottom) const
    {
        return bottom - (bottom - top) * envelopeAt (s, g);
    }

    juce::Point<float> ShapeWaveView::curveHandle (const Geometry& g) const
    {
        const auto a = waveArea();
        const double mid = (g.fadeS + g.endS) * 0.5;
        return { sampleToX (mid, g), envelopeY (mid, g, a.getY() + 6.0f, a.getBottom() - 2.0f) };
    }

    bool ShapeWaveView::hasCurveHandle (const Geometry& g) const
    {
        return sampleToX (g.endS, g) - sampleToX (g.fadeS, g) > 24.0f;
    }

    void ShapeWaveView::paint (juce::Graphics& gr)
    {
        colour = processor.getLaneColour (lane);
        auto bounds = getLocalBounds().toFloat();
        gr.setColour (colours::background);
        gr.fillRoundedRectangle (bounds, 8.0f);

        const auto g = computeGeometry();
        const auto a = waveArea();
        if (! g.valid())
        {
            gr.setColour (colours::textDim);
            gr.setFont (juce::Font (juce::FontOptions (15.0f)));
            gr.drawText ("No sound on this track", bounds, juce::Justification::centred);
            return;
        }

        const int width = juce::jmax (1, (int) a.getWidth());
        if (peaksFor != g.sample.get() || peaksWidth != width)
            rebuildPeaks (g, width);

        const double sr = g.sample->sampleRate;
        const double sourcePerBeat = 60.0 / g.bpm * sr * g.ratio;

        // Grille en valeurs de notes depuis le debut du son (1/32 si on a la place, sinon 1/16),
        // avec les valeurs ecrites en haut : 1/16, 1/8, 3/16, 1/4... 1 bar.
        const double px32 = sampleToX (g.startS + sourcePerBeat / 8.0, g) - sampleToX (g.startS, g);
        const int stepIn32 = px32 >= 7.0 ? 1 : (px32 * 2.0 >= 7.0 ? 2 : (px32 * 4.0 >= 7.0 ? 4 : 8));
        gr.setColour (colours::panel.withAlpha (0.6f));
        gr.fillRect (juce::Rectangle<float> (a.getX(), a.getY() - 19.0f, a.getWidth(), 17.0f));
        gr.setFont (juce::Font (juce::FontOptions (10.5f)));
        float lastLabelRight = -1.0e9f;
        for (int k = stepIn32;; k += stepIn32)
        {
            const double s = g.startS + k * sourcePerBeat / 8.0;
            if (s > g.length || k > 4096)
                break;
            const float x = sampleToX (s, g);
            const float strength = k % 32 == 0 ? 1.0f : (k % 8 == 0 ? 0.8f : (k % 2 == 0 ? 0.45f : 0.22f));
            gr.setColour (colours::panelLight.withAlpha (strength));
            gr.drawVerticalLine ((int) x, a.getY(), a.getBottom());

            const auto label = noteValueLabel (k);
            const float w = (float) label.length() * 6.0f + 6.0f;
            if (x - w * 0.5f > lastLabelRight + 4.0f && (k % 2 == 0 || px32 >= 22.0))
            {
                gr.setColour (k % 8 == 0 ? colours::text.withAlpha (0.8f) : colours::textDim);
                gr.drawText (label, juce::Rectangle<float> (x - w * 0.5f, a.getY() - 17.0f, w, 13.0f), juce::Justification::centred);
                lastLabelRight = x + w * 0.5f;
            }
        }

        // Forme d'onde : originale en gris, resultat (avec l'enveloppe) en couleur
        const float mid = a.getCentreY(), half = a.getHeight() * 0.46f;
        for (int x = 0; x < width; ++x)
        {
            const auto [lo, hi] = peaks[(size_t) x];
            const float px = a.getX() + (float) x;
            const float gain = envelopeAt ((x + 0.5) / width * g.length, g);
            gr.setColour (colours::textDim.withAlpha (0.28f));
            gr.drawVerticalLine ((int) px, mid - hi * half, mid - lo * half + 1.0f);
            if (gain > 0.0f)
            {
                gr.setColour (colour.withAlpha (0.9f));
                gr.drawVerticalLine ((int) px, mid - hi * half * gain, mid - lo * half * gain + 1.0f);
            }
        }

        // Zones coupees
        const float startX = sampleToX (g.startS, g), endX = sampleToX (g.endS, g), fadeX = sampleToX (g.fadeS, g),
                    attackX = sampleToX (g.attackS, g);
        gr.setColour (juce::Colours::black.withAlpha (0.35f));
        gr.fillRect (juce::Rectangle<float> (a.getX(), a.getY(), startX - a.getX(), a.getHeight()));
        gr.fillRect (juce::Rectangle<float> (endX, a.getY(), a.getRight() - endX, a.getHeight()));

        // Enveloppe : attaque, plateau, fondu
        juce::Path env;
        const float top = a.getY() + 6.0f, bottom = a.getBottom() - 2.0f;
        env.startNewSubPath (startX, g.attackS > g.startS + 0.5 ? bottom : top);
        for (int i = 0; i <= 96; ++i)
        {
            const double s = g.startS + (g.endS - g.startS) * i / 96.0;
            env.lineTo (sampleToX (s, g), envelopeY (juce::jmin (s, g.endS - 0.5), g, top, bottom));
        }
        env.lineTo (endX, bottom);
        gr.setColour (colours::text);
        gr.strokePath (env, juce::PathStrokeType (2.0f));

        // Poignees
        auto drawLine = [&] (float x, const juce::String& label, bool alignRight)
        {
            gr.setColour (colours::text);
            gr.fillRect (juce::Rectangle<float> (x - 1.0f, 18.0f, 2.0f, a.getBottom() - 18.0f));
            gr.setFont (juce::Font (juce::FontOptions (11.5f, juce::Font::bold)));
            const auto r = alignRight ? juce::Rectangle<float> (x - 64.0f, 2.0f, 60.0f, 16.0f)
                                      : juce::Rectangle<float> (x + 4.0f, 2.0f, 60.0f, 16.0f);
            gr.drawText (label, r, alignRight ? juce::Justification::right : juce::Justification::left);
        };
        drawLine (startX, "Start", false);
        drawLine (endX, "End", true);

        auto drawDot = [&] (juce::Point<float> p, juce::Colour fill, const juce::String& label, bool labelLeft)
        {
            gr.setColour (fill);
            gr.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (p));
            gr.setColour (colours::text);
            gr.drawEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre (p), 1.5f);
            if (label.isNotEmpty())
            {
                gr.setFont (juce::Font (juce::FontOptions (11.0f)));
                gr.drawText (label, labelLeft ? juce::Rectangle<float> (p.x - 68.0f, p.y + 6.0f, 60.0f, 14.0f)
                                              : juce::Rectangle<float> (p.x + 8.0f, p.y + 6.0f, 60.0f, 14.0f),
                             labelLeft ? juce::Justification::right : juce::Justification::left);
            }
        };
        drawDot ({ attackX, top }, colours::text.withAlpha (0.9f), "Attack", false);
        drawDot ({ fadeX, top }, colour, "Fade", true);
        if (hasCurveHandle (g))
            drawDot (curveHandle (g), colours::background, {}, false);

        // Axe du temps (ms du sample d'origine)
        if (compact)
            return;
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
        const float startX = sampleToX (g.startS, g), endX = sampleToX (g.endS, g), fadeX = sampleToX (g.fadeS, g),
                    attackX = sampleToX (g.attackS, g), top = a.getY() + 6.0f;
        if (p.getDistanceFrom ({ fadeX, top }) < 11.0f)
            return Handle::fade;
        if (p.getDistanceFrom ({ attackX, top }) < 11.0f)
            return Handle::attack;
        if (hasCurveHandle (g) && p.getDistanceFrom (curveHandle (g)) < 11.0f)
            return Handle::curve;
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
                      : h == Handle::curve ? juce::MouseCursor::UpDownResizeCursor
                      : (h == Handle::fade || h == Handle::attack) ? juce::MouseCursor::DraggingHandCursor
                                                                    : juce::MouseCursor::LeftRightResizeCursor);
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

    juce::StringArray ShapeWaveView::paramsFor (Handle h)
    {
        switch (h)
        {
            case Handle::start:  return { "start" };
            case Handle::end:    return { "len", "lenms" };
            case Handle::fade:   return { "fade" };
            case Handle::attack: return { "attack" };
            case Handle::curve:  return { "fcurve" };
            case Handle::none:   break;
        }
        return {};
    }

    void ShapeWaveView::mouseDown (const juce::MouseEvent& e)
    {
        dragging = handleAt (e.position);
        dragStartCurve = processor.getShapeSettings (lane).curve;
        for (auto& id : paramsFor (dragging))
            gesture (id, true);
    }

    void ShapeWaveView::mouseDrag (const juce::MouseEvent& e)
    {
        if (dragging == Handle::curve)
        {
            // Vers le haut : le son tient puis tombe ; vers le bas : il chute vite
            setParam ("fcurve", juce::jlimit (-100.0f, 100.0f, (dragStartCurve - (float) e.getDistanceFromDragStartY() / 80.0f) * 100.0f));
            repaint();
        }
        else if (dragging != Handle::none)
        {
            dragTo (e.position.x, e.mods.isShiftDown() != snap);
        }
    }

    int ShapeWaveView::nearestTempoChoice (double beats)
    {
        int best = 0;
        double bestDistance = 1.0e9;
        for (int c = 0; c < numTempoLengthChoices; ++c)
        {
            const double d = std::abs (std::log (beats / lengthChoiceBeats (c)));
            if (d < bestDistance) { bestDistance = d; best = c; }
        }
        return best;
    }

    void ShapeWaveView::dragTo (float x, bool snap)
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
            const double seconds = juce::jmax (0.005, (s - g.startS) / g.ratio / sr);   // duree reellement entendue
            if (snap)
            {
                // Maj : la fin se cale sur la valeur de note la plus proche (1/32 ... 1 bar)
                setParam ("len", (float) nearestTempoChoice (seconds * g.bpm / 60.0));
            }
            else if (pixelsToEnd < 4.0f)
            {
                setParam ("len", (float) fullLengthChoice);            // jusqu'a la fin du sample
            }
            else
            {
                setParam ("lenms", (float) (seconds * 1000.0));
                setParam ("len", (float) freeLengthChoice);
            }
        }
        else if (dragging == Handle::fade)
        {
            const double span = juce::jmax (1.0, g.endS - g.startS);
            setParam ("fade", (float) juce::jlimit (0.0, 100.0, (g.endS - s) / span * 100.0));
        }
        else if (dragging == Handle::attack)
        {
            const double limit = juce::jmax (g.startS, g.fadeS);
            setParam ("attack", (float) ((juce::jlimit (g.startS, limit, s) - g.startS) / g.ratio / sr * 1000.0));
        }
        repaint();
    }

    void ShapeWaveView::mouseUp (const juce::MouseEvent&)
    {
        if (dragging == Handle::none)
            return;
        for (auto& id : paramsFor (dragging))
            gesture (id, false);
        dragging = Handle::none;
        processor.preview (lane);   // on entend tout de suite le resultat
    }

    void ShapeWaveView::mouseDoubleClick (const juce::MouseEvent& e)
    {
        if (handleAt (e.position) == Handle::curve)
        {
            setParam ("fcurve", 0.0f);   // double-clic sur la courbe : lineaire
            repaint();
            return;
        }
        resetShape (processor, lane);
        repaint();
    }

    void resetShape (DovakyBeatProcessor& processor, int lane)
    {
        for (auto [suffix, value] : { std::pair<const char*, float> { "start", 0.0f }, { "len", (float) fullLengthChoice },
                                      { "fade", 0.0f }, { "fcurve", 0.0f }, { "attack", 0.0f } })
            if (auto* param = processor.apvts.getParameter (DovakyBeatProcessor::paramId (lane, suffix)))
                param->setValueNotifyingHost (param->convertTo0to1 (value));
    }

    //==============================================================================
    ShapePanel::ShapePanel (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex)), wave (p, laneIndex)
    {
        title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);

        info.setFont (juce::Font (juce::FontOptions (14.0f)));
        info.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (info);

        help.setFont (juce::Font (juce::FontOptions (12.5f)));
        help.setMinimumHorizontalScale (1.0f);
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setText ("Drag the lines and dots; move the dot on the fade up / down to bend it. Shift + drag End: snap to the grid. "
                      "Double-click: reset. In Ableton the original sample is kept, this shape is set in its Simpler.",
                      juce::dontSendNotification);
        help.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (help);

        addAndMakeVisible (wave);

        lengthLabel.setText ("LENGTH", juce::dontSendNotification);
        lengthLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        lengthLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (lengthLabel);

        // Valeurs de note en un clic (et sample entier / duree libre)
        const int order[] = { 0, 1, 2, 3, 4, 5, 6, 7, fullLengthChoice, freeLengthChoice };
        for (int i = 0; i < numLengthChoices; ++i)
        {
            const int choice = order[i];
            auto& b = lengthButtons[(size_t) i];
            b.setButtonText (juce::String::fromUTF8 (lengthChoiceName (choice)));
            b.setColour (juce::TextButton::buttonOnColourId, colour.darker (0.2f));
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b.setTooltip (choice == fullLengthChoice ? juce::String ("Play the whole sample")
                        : choice == freeLengthChoice ? juce::String ("Free length in milliseconds (drag End)")
                                                     : "Cut the sound after a " + juce::String::fromUTF8 (lengthChoiceName (choice))
                                                           + " note (follows the tempo)");
            b.onClick = [this, choice]
            {
                if (choice == freeLengthChoice)
                {
                    // On garde la duree entendue : passer en libre ne change pas le son
                    const auto g = wave.computeGeometry();
                    if (g.valid())
                        wave.setParam ("lenms", (float) juce::jmax (5.0, (g.endS - g.startS) / g.ratio / g.sample->sampleRate * 1000.0));
                }
                wave.setParam ("len", (float) choice);
                processor.preview (lane);
            };
            lengthChoiceOf[(size_t) i] = choice;
            addAndMakeVisible (b);
        }


        exportLabel.setText ("ABLETON", juce::dontSendNotification);
        exportLabel.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
        exportLabel.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (exportLabel);
        exportInfo.setFont (juce::Font (juce::FontOptions (12.0f)));
        exportInfo.setColour (juce::Label::textColourId, colours::textDim);
        addAndMakeVisible (exportInfo);

        gateButton.setButtonText ("MIDI notes = shape length");
        gateButton.setTooltip ("Send to Ableton: each MIDI note lasts as long as the shape (e.g. a 1/8 note), "
                               "the Simpler is in Classic mode (the note holds the sound) and the fade becomes its Release. "
                               "Off: short notes, Simpler in One-Shot mode.");
        rootButton.setButtonText ("Root on C, real notes");
        rootButton.setTooltip ("Send to Ableton: the Simpler is transposed so that the sample sounds on C, "
                               "and the MIDI notes carry the real pitch played (e.g. F1 for a bass in F). "
                               "Uses the pitch detected in the sample.");
        samplerButton.setButtonText ("Dovaky Sampler");
        samplerButton.setTooltip ("Send to Ableton: the track gets a Dovaky Sampler instead of a Simpler "
                                  "(the exact shape of this track, plus attack / decay curves, sustain and release to tweak). "
                                  "The Simpler is used if the plugin is not installed.");
        for (auto* b : { &gateButton, &rootButton, &samplerButton })
        {
            b->setClickingTogglesState (true);
            b->setColour (juce::TextButton::buttonOnColourId, colour.darker (0.2f));
            b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            addAndMakeVisible (*b);
        }
        gateButton.onClick = [this] { processor.setGateNotes (lane, gateButton.getToggleState()); updateTexts(); };
        rootButton.onClick = [this] { processor.setRootOnC (lane, rootButton.getToggleState()); updateTexts(); };
        samplerButton.onClick = [this] { processor.setUseSampler (lane, samplerButton.getToggleState()); updateTexts(); };

        resetButton.setButtonText ("Reset");
        resetButton.onClick = [this] { resetShape (processor, lane); wave.repaint(); };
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

    void ShapePanel::updateTexts()
    {
        const auto file = processor.getSampleFile (lane);
        title.setText ("Sound shape  " + juce::String::fromUTF8 ("·") + "  " + processor.getLaneName (lane)
                           + (file != juce::File() ? "  " + juce::String::fromUTF8 ("·") + "  " + file.getFileNameWithoutExtension() : juce::String()),
                       juce::dontSendNotification);

        const auto s = processor.getShapeSettings (lane);
        const auto g = wave.computeGeometry();
        const int choice = (int) std::round (processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "len"))->load());
        juce::String text;
        if (g.valid())
        {
            const auto dot = juce::String::fromUTF8 ("   ·   ");
            const double sr = g.sample->sampleRate;
            const double heardMs = (g.endS - g.startS) / g.ratio / sr * 1000.0;
            juce::String duration;
            if (s.lengthBeats > 0.0 && g.endS < g.length)
                duration = juce::String::fromUTF8 (lengthChoiceName (choice)) + " (" + msText (heardMs) + " at "
                           + juce::String (juce::roundToInt (g.bpm)) + " BPM)";
            else if (s.lengthMs > 0.0 && g.endS < g.length)
                duration = "free, " + msText (heardMs);
            else
                duration = "full (" + msText (heardMs) + ")";

            text << "Start " << msText (s.startMs) << dot << "Attack " << msText (s.attackMs) << dot << "Length " << duration
                 << dot << "Fade " << juce::String (juce::roundToInt (s.fadePercent)) << " %";
        }
        if (text != lastInfo)
        {
            lastInfo = text;
            info.setText (text, juce::dontSendNotification);
        }

        for (size_t i = 0; i < lengthButtons.size(); ++i)
            lengthButtons[i].setToggleState (lengthChoiceOf[i] == choice, juce::dontSendNotification);

        gateButton.setToggleState (processor.isGateNotes (lane), juce::dontSendNotification);
        rootButton.setToggleState (processor.isRootOnC (lane), juce::dontSendNotification);
        samplerButton.setToggleState (processor.isUseSampler (lane), juce::dontSendNotification);
        const bool sampler = processor.isUseSampler (lane) && processor.getLaneMode (lane) != modeLoop;
        const juce::String instrument = sampler ? "Dovaky Sampler" : "Simpler";
        juce::StringArray parts;
        parts.add (processor.isGateNotes (lane) ? "notes as long as the shape, " + instrument + " in " + (sampler ? "Gate" : "Classic")
                                                : "short notes, " + instrument + " in One-Shot");
        if (processor.isRootOnC (lane))
        {
            const auto sample = processor.getSample (lane);
            const float detected = sample != nullptr ? sample->detectedPitch (isBassTuningCategory (processor.getCategory (lane))) : -1.0f;
            if (detected >= 0.0f)
            {
                const auto heard = detected + std::round (processor.apvts.getRawParameterValue (DovakyBeatProcessor::paramId (lane, "pitch"))->load()) + processor.getTuneShift (lane);
                parts.add ("plays " + juce::MidiMessage::getMidiNoteName ((int) std::round (heard), true, true, 3) + " in the MIDI");
            }
            else
            {
                parts.add ("no pitch found in this sample: notes on C3");
            }
        }
        const auto exportText = parts.joinIntoString (juce::String::fromUTF8 ("  ·  "));
        if (exportInfo.getText() != exportText)
            exportInfo.setText (exportText, juce::dontSendNotification);
    }

    void ShapePanel::timerCallback()
    {
        updateTexts();
        wave.repaint();
    }

    juce::Rectangle<int> ShapePanel::cardBounds() const
    {
        return getLocalBounds().withSizeKeepingCentre (juce::jmin (1140, getWidth() - 60), juce::jmin (620, getHeight() - 60));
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
        r.removeFromTop (8);

        // Valeurs de note en haut, au-dessus de la forme d'onde
        auto lengths = r.removeFromTop (32);
        lengthLabel.setBounds (lengths.removeFromLeft (64));
        for (size_t i = 0; i < lengthButtons.size(); ++i)
        {
            if (lengthChoiceOf[i] == fullLengthChoice)
                lengths.removeFromLeft (14);   // Full / Free a part des valeurs de note
            lengthButtons[i].setBounds (lengths.removeFromLeft (lengthChoiceOf[i] >= fullLengthChoice ? 64 : 58).reduced (0, 2));
            lengths.removeFromLeft (5);
        }
        r.removeFromTop (8);

        auto bottom = r.removeFromBottom (40);
        r.removeFromBottom (6);
        auto exportRow = r.removeFromBottom (30);
        exportLabel.setBounds (exportRow.removeFromLeft (64));
        gateButton.setBounds (exportRow.removeFromLeft (200).reduced (0, 2));
        exportRow.removeFromLeft (6);
        rootButton.setBounds (exportRow.removeFromLeft (170).reduced (0, 2));
        exportRow.removeFromLeft (6);
        samplerButton.setBounds (exportRow.removeFromLeft (130).reduced (0, 2));
        exportRow.removeFromLeft (14);
        exportInfo.setBounds (exportRow);
        r.removeFromBottom (10);
        wave.setBounds (r);

        play.setBounds (bottom.removeFromRight (40).reduced (2));
        bottom.removeFromRight (10);
        resetButton.setBounds (bottom.removeFromRight (110).reduced (0, 4));
        bottom.removeFromRight (20);
        help.setBounds (bottom);
    }

    void ShapePanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }
}
