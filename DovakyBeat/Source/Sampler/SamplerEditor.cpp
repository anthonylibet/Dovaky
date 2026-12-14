#include "SamplerEditor.h"
#include "../SampleClassifier.h"

namespace dovaky::sampler
{
    using namespace juce;

    namespace
    {
        constexpr int knobWidth = 60;
        constexpr float handleRadius = 5.0f, curveRadius = 4.5f, lineGrab = 5.0f, pointGrab = 10.0f;

        String msText (double ms)
        {
            if (ms >= 1000.0)
                return String (ms / 1000.0, 2) + " s";
            return String (ms, ms < 10.0 ? 1 : 0) + " ms";
        }

        String curveText (float value)
        {
            const int v = roundToInt (value);
            return v == 0 ? String ("straight") : (v > 0 ? "+" : "") + String (v);
        }

        bool isCurve (EnvelopeView::Handle h)
        {
            using H = EnvelopeView::Handle;
            return h == H::attackCurve || h == H::decayCurve || h == H::fadeCurve || h == H::releaseCurve;
        }
    }

    // ---------------------------------------------------------------- forme d'onde + enveloppe

    EnvelopeView::EnvelopeView (SamplerProcessor& p) : processor (p)
    {
        setTooltip (fr ("Drag the points on the curve: start, attack, decay / sustain, end, fade (and release in Gate).\n"
                        "Drag a diamond up or down to bend that part; double-click it to make it straight.\n"
                        "Shift while dragging the end: note values. Click elsewhere to listen."));
    }

    float EnvelopeView::param (const char* id) const { return processor.apvts.getRawParameterValue (id)->load(); }

    void EnvelopeView::setParam (const char* id, float value)
    {
        if (auto* p = dynamic_cast<RangedAudioParameter*> (processor.apvts.getParameter (id)))
            p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().snapToLegalValue (value)));
    }

    void EnvelopeView::configureVoice() const
    {
        const auto sample = processor.getSample();
        if (sample == nullptr)
        {
            voice.stop();
            return;
        }
        const auto s = processor.currentSettings();
        // Le temps entendu est compte a la frequence du sample : 1 echantillon entendu = 1 / rate seconde.
        Engine::configure (voice, s.rootNote, 1.0f, sample, s, processor.getBpm(), sample->sampleRate);
    }

    EnvelopeView::Geometry EnvelopeView::computeGeometry() const
    {
        Geometry g;
        g.area = getLocalBounds().toFloat().reduced (10.0f, 6.0f).withTrimmedTop (18.0f);
        configureVoice();
        const auto sample = voice.sample;
        if (sample == nullptr)
            return g;

        const auto s = processor.currentSettings();
        const double frames = sample->buffer.getNumSamples();
        g.rate = sample->sampleRate;
        g.increment = voice.increment;
        g.start = voice.shape.start;
        g.attackEnd = voice.shape.fadeIn;
        g.decayEnd = g.attackEnd + voice.decayLength;
        g.sustain = (voice.decayLength > 0 || voice.sustain < 1.0f) ? voice.sustain : 1.0f;
        const double remaining = juce::jmax (1.0, (frames - g.start) / g.increment);
        g.end = voice.shape.length >= 0 ? (double) voice.shape.length : remaining;
        g.hasLength = (s.shape.lengthBeats > 0.0 || s.shape.lengthMs > 0.0) && g.end < remaining - 1.0;
        g.fadeStart = voice.shape.length >= 0 ? (double) (voice.shape.length - voice.shape.fade) : g.end;

        double sounding = g.end;
        if (s.gate)
        {
            // Note d'exemple : tenue 300 ms (ou jusqu'aux 2/3 du son s'il est plus court) ; elle se deplace.
            const double held = noteOffMs >= 0.0 ? noteOffMs * 0.001 * g.rate : juce::jmin (0.3 * g.rate, g.end * 0.66);
            g.noteOff = juce::jlimit (0.0, g.end, held);
            g.releaseEnd = g.noteOff + voice.releaseLength;
            sounding = juce::jmin (g.end, g.releaseEnd);
        }
        if (voice.sustain <= 0.0f && voice.decayLength > 0)
            sounding = juce::jmin (sounding, g.decayEnd);

        // Vue : ce qu'on entend, avec de la marge pour tirer la fin plus loin
        g.total = frozenTotal > 0.0 ? frozenTotal
                                    : juce::jmax (g.start + sounding * g.increment * 1.25,
                                                  g.start + 0.05 * g.rate,
                                                  g.start + g.end * g.increment * (g.hasLength ? 1.15 : 1.0),
                                                  g.start + g.decayEnd * g.increment * 1.08);   // le point du decay reste visible
        return g;
    }

    float EnvelopeView::envelopeAt (const Geometry& g, double heard) const
    {
        if (heard < 0.0 || voice.sample == nullptr)
            return 0.0f;
        float v = voice.shapeGain ((int) heard);
        if (v < 0.0f)
            return 0.0f;
        if (g.noteOff >= 0.0 && heard >= g.noteOff)
        {
            const double length = juce::jmax (1.0, g.releaseEnd - g.noteOff);
            const double done = heard - g.noteOff;
            if (done >= length)
                return 0.0f;
            v *= fadeCurveGain (voice.releaseCurve, (float) ((length - done) / length));
        }
        return v;
    }

    bool EnvelopeView::isAvailable (const Geometry& g, Handle h) const
    {
        if (voice.sample == nullptr)
            return false;
        auto wide = [&] (double from, double to) { return g.xForHeard (to) - g.xForHeard (from) > 18.0f; };
        switch (h)
        {
            case Handle::attackCurve:  return wide (0.0, g.attackEnd);
            case Handle::decayCurve:   return wide (g.attackEnd, g.decayEnd) && g.sustain < 0.98f;
            case Handle::fadeCurve:    return wide (g.fadeStart, g.end);
            case Handle::noteOff:
            case Handle::release:      return g.noteOff >= 0.0;
            case Handle::releaseCurve: return g.noteOff >= 0.0 && wide (g.noteOff, g.releaseEnd);
            case Handle::none:         return false;
            default:                   return true;
        }
    }

    Point<float> EnvelopeView::handlePosition (const Geometry& g, Handle h) const
    {
        auto onCurve = [&] (double heard) { return Point<float> (g.xForHeard (heard), g.yFor (envelopeAt (g, heard))); };
        switch (h)
        {
            case Handle::start:        return { g.xForSource (g.start), g.area.getBottom() - 9.0f };
            case Handle::attack:       return onCurve (juce::jmax (0.0, g.attackEnd - 1.0));
            case Handle::attackCurve:  return onCurve (g.attackEnd * 0.5);
            case Handle::decay:        return { g.xForHeard (g.decayEnd), g.yFor (g.sustain) };
            case Handle::decayCurve:
                // Au milieu de la partie entendue du decay (avant le fondu de fin)
                return onCurve ((g.attackEnd + juce::jmin (g.decayEnd, g.fadeStart > g.attackEnd ? g.fadeStart : g.decayEnd)) * 0.5);
            case Handle::end:          return { g.xForHeard (g.end), g.area.getBottom() - 9.0f };
            case Handle::fade:         return onCurve (g.fadeStart);
            case Handle::fadeCurve:    return onCurve ((g.fadeStart + g.end) * 0.5);
            case Handle::noteOff:      return { g.xForHeard (g.noteOff), g.area.getY() + 9.0f };
            case Handle::release:      return { g.xForHeard (g.releaseEnd), g.area.getBottom() };
            case Handle::releaseCurve: return onCurve ((g.noteOff + g.releaseEnd) * 0.5);
            case Handle::none:
            default:                   return {};
        }
    }

    EnvelopeView::Handle EnvelopeView::handleAt (Point<float> p) const
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return Handle::none;
        // Les losanges d'abord (petits), puis les points, puis les lignes (debut, fin, note d'exemple)
        for (auto h : { Handle::attackCurve, Handle::decayCurve, Handle::fadeCurve, Handle::releaseCurve,
                        Handle::attack, Handle::decay, Handle::fade, Handle::release })
            if (isAvailable (g, h) && handlePosition (g, h).getDistanceFrom (p) <= pointGrab)
                return h;
        for (auto h : { Handle::start, Handle::end, Handle::noteOff })
            if (isAvailable (g, h) && std::abs (handlePosition (g, h).x - p.x) <= lineGrab && g.area.expanded (0.0f, 6.0f).contains (p))
                return h;
        return Handle::none;
    }

    const char* EnvelopeView::curveParam (Handle h)
    {
        switch (h)
        {
            case Handle::attackCurve:  return ids::attackCurve;
            case Handle::decayCurve:   return ids::decayCurve;
            case Handle::fadeCurve:    return ids::fadeCurve;
            case Handle::releaseCurve: return ids::releaseCurve;
            default:                   return nullptr;
        }
    }

    String EnvelopeView::describe (Handle h) const
    {
        switch (h)
        {
            case Handle::start:   return "Start " + msText (param (ids::start));
            case Handle::attack:  return "Attack " + msText (param (ids::attack));
            case Handle::decay:   return "Decay " + msText (param (ids::decay)) + fr ("  ·  Sustain ") + String (roundToInt (param (ids::sustain))) + " %";
            case Handle::end:
            {
                const int choice = roundToInt (param (ids::length));
                return "Length " + (choice == freeLengthChoice ? msText (param (ids::lengthMs)) : String::fromUTF8 (lengthChoiceName (choice)))
                       + fr ("   (Shift: note values)");
            }
            case Handle::fade:    return "Fade " + String (roundToInt (param (ids::fade))) + fr (" % of the length");
            case Handle::noteOff:
            {
                const auto g = computeGeometry();
                return fr ("Example note held ") + msText (g.noteOff / g.rate * 1000.0) + fr (" (display only)");
            }
            case Handle::release: return "Release " + msText (param (ids::release));
            case Handle::attackCurve: case Handle::decayCurve: case Handle::fadeCurve: case Handle::releaseCurve:
                return "Curve " + curveText (param (curveParam (h)));
            case Handle::none:
            default:              return {};
        }
    }

    void EnvelopeView::dragHandleTo (Handle h, Point<float> p, bool snap)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return;
        const double heard = g.heardAt (p.x);
        auto toMs = [&] (double samples) { return (float) (samples / g.rate * 1000.0); };
        switch (h)
        {
            case Handle::start:
                setParam (ids::start, toMs (juce::jmax (0.0, g.sourceAt (p.x))));
                break;
            case Handle::attack:
                setParam (ids::attack, toMs (juce::jmax (0.0, heard)));
                break;
            case Handle::decay:
                setParam (ids::decay, toMs (juce::jmax (0.0, heard - g.attackEnd)));
                setParam (ids::sustain, g.gainAt (p.y) * 100.0f);
                break;
            case Handle::end:
            {
                const double ms = juce::jmax (5.0, heard / g.rate * 1000.0);
                if (snap)
                {
                    // La valeur de note la plus proche (au tempo)
                    const double beats = ms / 60000.0 * juce::jmax (1.0, processor.getBpm());
                    int best = 0;
                    for (int c = 0; c < fullLengthChoice; ++c)
                        if (std::abs (std::log (lengthChoiceBeats (c) / beats)) < std::abs (std::log (lengthChoiceBeats (best) / beats)))
                            best = c;
                    setParam (ids::length, (float) best);
                }
                else
                {
                    setParam (ids::length, (float) freeLengthChoice);
                    setParam (ids::lengthMs, (float) ms);
                }
                break;
            }
            case Handle::fade:
                if (g.end > 0.0)
                    setParam (ids::fade, (float) juce::jlimit (0.0, 100.0, (g.end - heard) / g.end * 100.0));
                break;
            case Handle::noteOff:
                noteOffMs = juce::jmax (0.0, heard / g.rate * 1000.0);
                break;
            case Handle::release:
                setParam (ids::release, juce::jmax (1.0f, toMs (heard - g.noteOff)));
                break;
            case Handle::attackCurve: case Handle::decayCurve: case Handle::fadeCurve: case Handle::releaseCurve:
            {
                // Vers le haut : la courbe se bombe (monte vite / reste haut plus longtemps)
                const float centre = handlePosition (g, h).y;
                setParam (curveParam (h), juce::jlimit (-100.0f, 100.0f, param (curveParam (h)) + (centre - p.y) * 0.9f));
                break;
            }
            case Handle::none:
            default:
                break;
        }
        dragText = describe (h);
        repaint();
    }

    void EnvelopeView::mouseMove (const MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        if (h != hover)
        {
            hover = h;
            setMouseCursor (h == Handle::none ? MouseCursor::PointingHandCursor
                            : isCurve (h)     ? MouseCursor::UpDownResizeCursor
                            : (h == Handle::decay) ? MouseCursor::DraggingHandCursor
                                                   : MouseCursor::LeftRightResizeCursor);
            repaint();
        }
    }

    void EnvelopeView::mouseExit (const MouseEvent&)
    {
        if (hover != Handle::none)
        {
            hover = Handle::none;
            repaint();
        }
    }

    void EnvelopeView::mouseDown (const MouseEvent& e)
    {
        dragging = handleAt (e.position);
        if (dragging == Handle::none)
        {
            processor.previewNote (processor.currentSettings().rootNote);
            return;
        }
        frozenTotal = computeGeometry().total;   // la vue ne bouge pas pendant le reglage
        if (auto* id = curveParam (dragging))
            curveAtDown = param (id);
        for (auto* id : { ids::start, ids::attack, ids::decay, ids::sustain, ids::length, ids::lengthMs, ids::fade, ids::release,
                          ids::attackCurve, ids::decayCurve, ids::fadeCurve, ids::releaseCurve })
            if (auto* p = processor.apvts.getParameter (id))
                p->beginChangeGesture();
        dragText = describe (dragging);
        repaint();
    }

    void EnvelopeView::mouseDrag (const MouseEvent& e)
    {
        if (dragging == Handle::none)
            return;
        if (auto* id = curveParam (dragging))
        {
            setParam (id, jlimit (-100.0f, 100.0f, curveAtDown - (float) e.getDistanceFromDragStartY() * 0.9f));
            dragText = describe (dragging);
            repaint();
            return;
        }
        dragHandleTo (dragging, e.position, e.mods.isShiftDown());
    }

    void EnvelopeView::mouseUp (const MouseEvent&)
    {
        if (dragging == Handle::none)
            return;
        for (auto* id : { ids::start, ids::attack, ids::decay, ids::sustain, ids::length, ids::lengthMs, ids::fade, ids::release,
                          ids::attackCurve, ids::decayCurve, ids::fadeCurve, ids::releaseCurve })
            if (auto* p = processor.apvts.getParameter (id))
                p->endChangeGesture();
        dragging = Handle::none;
        frozenTotal = 0.0;
        dragText = {};
        repaint();
    }

    void EnvelopeView::mouseDoubleClick (const MouseEvent& e)
    {
        if (auto* id = curveParam (handleAt (e.position)))
        {
            setParam (id, 0.0f);   // droite
            repaint();
        }
    }

    void EnvelopeView::updatePeaks (const SampleData& sample, double total, int columns) const
    {
        if (peaks.sample == &sample && peaks.total == total && peaks.columns == columns)
            return;
        peaks.sample = &sample;
        peaks.total = total;
        peaks.columns = columns;
        peaks.mins.assign ((size_t) columns, 0.0f);
        peaks.maxs.assign ((size_t) columns, 0.0f);
        peaks.rms.assign ((size_t) columns, 0.0f);

        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        float peak = 0.0f;
        for (int ch = 0; ch < channels; ++ch)
            peak = jmax (peak, b.getMagnitude (ch, 0, frames));
        peaks.displayGain = peak > 1.0e-4f ? jlimit (1.0f, 8.0f, 0.95f / peak) : 1.0f;   // un son calme remplit la vue

        // Vrais minimum / maximum et RMS de chaque colonne de pixels (physiques)
        const double perColumn = total / columns;
        for (int c = 0; c < columns; ++c)
        {
            const int from = (int) (c * perColumn);
            const int to = jmin (frames, jmax (from + 1, (int) ((c + 1) * perColumn)));
            if (from >= frames)
                break;
            float lo = 1.0f, hi = -1.0f;
            double squares = 0.0;
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* d = b.getReadPointer (ch);
                for (int i = from; i < to; ++i)
                {
                    lo = jmin (lo, d[i]);
                    hi = jmax (hi, d[i]);
                    squares += (double) d[i] * d[i];
                }
            }
            peaks.mins[(size_t) c] = lo * peaks.displayGain;
            peaks.maxs[(size_t) c] = hi * peaks.displayGain;
            peaks.rms[(size_t) c] = (float) std::sqrt (squares / jmax (1, (to - from) * channels)) * peaks.displayGain;
        }
    }

    void EnvelopeView::paintWave (Graphics& g, const Geometry& geo, const SampleData& sample, float scale) const
    {
        const auto accent = processor.getColour();
        const auto& area = geo.area;
        const float midY = area.getCentreY(), halfH = area.getHeight() * 0.5f;
        const int frames = sample.buffer.getNumSamples();
        auto heardGain = [&] (double pos) { return pos < geo.start ? 0.0f : envelopeAt (geo, (pos - geo.start) / geo.increment); };

        const int columns = jmax (1, roundToInt (area.getWidth() * scale));
        if (geo.total / columns >= 1.5)
        {
            updatePeaks (sample, geo.total, columns);
            const float w = 1.0f / scale;
            RectangleList<float> raw, rawRms, heard, heardRms;
            for (int c = 0; c < columns; ++c)
            {
                const float lo = jlimit (-1.0f, 1.0f, peaks.mins[(size_t) c]), hi = jlimit (-1.0f, 1.0f, peaks.maxs[(size_t) c]);
                if (hi < lo)
                    continue;
                const float rms = jmin (peaks.rms[(size_t) c], jmax (std::abs (lo), std::abs (hi)));
                const float x = area.getX() + c * w;
                raw.addWithoutMerging ({ x, midY - hi * halfH, w, jmax (w, (hi - lo) * halfH) });
                rawRms.addWithoutMerging ({ x, midY - rms * halfH, w, jmax (w, 2.0f * rms * halfH) });
                const float env = heardGain ((c + 0.5) * geo.total / columns);
                if (env > 0.001f)
                {
                    heard.addWithoutMerging ({ x, midY - hi * env * halfH, w, jmax (w, (hi - lo) * env * halfH) });
                    heardRms.addWithoutMerging ({ x, midY - rms * env * halfH, w, jmax (w, 2.0f * rms * env * halfH) });
                }
            }
            g.setColour (colours::cellOffAlt);
            g.fillRectList (raw);
            g.setColour (colours::cellOffAlt.brighter (0.3f));
            g.fillRectList (rawRms);
            g.setColour (accent.withAlpha (0.5f));
            g.fillRectList (heard);
            g.setColour (accent.withAlpha (0.95f));
            g.fillRectList (heardRms);
            return;
        }

        // Tres zoome : la vraie courbe, echantillon par echantillon
        const auto& b = sample.buffer;
        const float gain = peaks.displayGain;
        Path raw, heard;
        const int last = jmin (frames - 1, (int) std::ceil (geo.total));
        for (int i = 0; i <= last; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                v += b.getSample (ch, i);
            v = jlimit (-1.0f, 1.0f, v / b.getNumChannels() * gain);
            const float x = geo.xForSource (i);
            const float yRaw = midY - v * halfH, yHeard = midY - v * heardGain (i) * halfH;
            if (i == 0) { raw.startNewSubPath (x, yRaw); heard.startNewSubPath (x, yHeard); }
            else        { raw.lineTo (x, yRaw); heard.lineTo (x, yHeard); }
        }
        g.setColour (colours::cellOffAlt.brighter (0.3f));
        g.strokePath (raw, PathStrokeType (1.0f));
        g.setColour (accent);
        g.strokePath (heard, PathStrokeType (1.5f));
    }

    void EnvelopeView::paint (Graphics& g)
    {
        auto bounds = getLocalBounds().toFloat();
        g.setColour (colours::panel);
        g.fillRoundedRectangle (bounds, 6.0f);

        const auto sample = processor.getSample();
        const auto accent = processor.getColour();
        if (sample == nullptr || sample->buffer.getNumSamples() < 2)
        {
            g.setColour (colours::textDim);
            g.setFont (FontOptions (15.0f));
            g.drawText (fr ("Drop a sound here, or pick one with ◀ ▶ 🎲"), getLocalBounds(), Justification::centred);
            return;
        }

        const auto geo = computeGeometry();
        const auto& area = geo.area;
        const float scale = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        const bool gateMode = geo.noteOff >= 0.0;

        // Grille des doubles croches (au tempo), a partir du debut du son
        {
            const double sixteenth = 60.0 / jmax (1.0, processor.getBpm()) / 4.0 * geo.rate;
            if (geo.xForHeard (sixteenth) - geo.xForHeard (0.0) > 6.0f)
                for (int k = 1;; ++k)
                {
                    const float x = geo.xForHeard (k * sixteenth);
                    if (x > area.getRight())
                        break;
                    g.setColour (Colours::white.withAlpha (k % 4 == 0 ? 0.08f : 0.035f));
                    g.fillRect (x, area.getY(), 1.0f, area.getHeight());
                }
        }

        paintWave (g, geo, *sample, scale);

        // Avant le debut : en retrait
        const float startX = geo.xForSource (geo.start);
        g.setColour (colours::panel.withAlpha (0.55f));
        g.fillRect (area.withRight (startX));

        // L'enveloppe
        Path curve;
        curve.startNewSubPath (startX, area.getBottom());
        const float step = 1.0f / scale;
        for (float x = startX; x <= area.getRight(); x += step)
            curve.lineTo (x, geo.yFor (envelopeAt (geo, geo.heardAt (x))));
        Path fill (curve);
        fill.lineTo (area.getRight(), area.getBottom());
        fill.closeSubPath();
        g.setColour (accent.withAlpha (0.08f));
        g.fillPath (fill);
        g.setColour (colours::text.withAlpha (0.92f));
        g.strokePath (curve, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));

        // Lignes : debut, fin, note d'exemple (Gate)
        auto vline = [&] (Handle h, Colour c, bool dashed)
        {
            const float x = handlePosition (geo, h).x;
            g.setColour (c.withAlpha (hover == h || dragging == h ? 1.0f : 0.75f));
            if (dashed)
            {
                const float dashes[] = { 4.0f, 4.0f };
                g.drawDashedLine (Line<float> (x, area.getY(), x, area.getBottom()), dashes, 2, 1.2f);
            }
            else
            {
                g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());
            }
            auto grip = Rectangle<float> (9.0f, 16.0f).withCentre (handlePosition (geo, h));
            g.fillRoundedRectangle (grip, 3.0f);
        };
        vline (Handle::start, accent, false);
        vline (Handle::end, geo.hasLength ? colours::text : colours::textDim, ! geo.hasLength);
        if (gateMode)
        {
            vline (Handle::noteOff, colours::textDim, true);
            g.setColour (colours::textDim);
            g.setFont (FontOptions (11.0f));
            g.drawText ("note off", Rectangle<float> (handlePosition (geo, Handle::noteOff).x + 7.0f, area.getY() + 2.0f, 60.0f, 14.0f),
                        Justification::centredLeft);
        }

        // Points et losanges
        for (auto h : { Handle::attack, Handle::decay, Handle::fade, Handle::release })
            if (isAvailable (geo, h))
            {
                const auto p = handlePosition (geo, h);
                const float r = hover == h || dragging == h ? handleRadius + 1.5f : handleRadius;
                g.setColour (colours::background);
                g.fillEllipse (Rectangle<float> (2 * r + 3.0f, 2 * r + 3.0f).withCentre (p));
                g.setColour (h == Handle::release ? colours::text : accent);
                g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (p));
            }
        for (auto h : { Handle::attackCurve, Handle::decayCurve, Handle::fadeCurve, Handle::releaseCurve })
            if (isAvailable (geo, h))
            {
                const auto p = handlePosition (geo, h);
                const float r = hover == h || dragging == h ? curveRadius + 1.5f : curveRadius;
                Path d;
                d.addQuadrilateral (p.x, p.y - r, p.x + r, p.y, p.x, p.y + r, p.x - r, p.y);
                g.setColour (colours::background);
                g.fillPath (d);
                g.setColour (colours::text);
                g.strokePath (d, PathStrokeType (1.4f));
            }

        // Infos
        const auto s = processor.currentSettings();
        g.setFont (FontOptions (12.0f));
        g.setColour (colours::textDim);
        const double heardMs = jmin (geo.end, gateMode ? geo.releaseEnd : geo.end) / geo.rate * 1000.0;
        g.drawText (s.gate ? fr ("Gate: releasing the note cuts the sound (release ") + msText (s.releaseMs) + ")"
                           : fr ("One-shot: the whole shape plays, whatever the note length"),
                    getLocalBounds().reduced (10, 3).removeFromTop (16), Justification::centredLeft);
        g.drawText (fr ("Heard ") + msText (heardMs) + fr ("  ·  sample ") + String (sample->lengthSeconds(), 2) + " s",
                    getLocalBounds().reduced (10, 3).removeFromTop (16), Justification::centredRight);

        if (dragText.isNotEmpty())
        {
            g.setFont (FontOptions (13.0f, Font::bold));
            auto box = Rectangle<float> (jmin (area.getWidth() - 20.0f, 360.0f), 22.0f).withCentre ({ area.getCentreX(), area.getY() + 16.0f });
            g.setColour (colours::background.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (colours::text);
            g.drawText (dragText, box, Justification::centred);
        }

        // Voix qui jouent
        g.setColour (colours::text);
        for (auto pos : processor.playPositions())
            if (pos >= 0.0 && pos < geo.total)
                g.fillRect (geo.xForSource (pos) - 0.5f, area.getY(), 1.5f, area.getHeight());
    }

    // ---------------------------------------------------------------- editeur

    SamplerEditor::SamplerEditor (SamplerProcessor& p)
        : AudioProcessorEditor (p), processor (p), envelope (p),
          keyboard (p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&look);

        title.setText ("DOVAKY SAMPLER", dontSendNotification);
        title.setFont (FontOptions (17.0f, Font::bold));
        title.setColour (Label::textColourId, colours::text);
        addAndMakeVisible (title);

        soundName.setFont (FontOptions (15.0f));
        soundName.setColour (Label::textColourId, colours::text);
        soundName.setMinimumHorizontalScale (0.6f);
        soundName.getFile = [this] { return processor.getSampleFile(); };
        addAndMakeVisible (soundName);
        position.setFont (FontOptions (12.0f));
        position.setColour (Label::textColourId, colours::textDim);
        position.setJustificationType (Justification::centredRight);
        addAndMakeVisible (position);
        status.setFont (FontOptions (12.0f));
        status.setColour (Label::textColourId, colours::textDim);
        status.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (status);

        // Choix du son : comme une piste de Dovaky Beat
        for (int c = 0; c < numCategories; ++c)
            if (isLaneCategory (c) && ! isLoopOnlyCategory (c))
                category.addItem (String::fromUTF8 (categoryInfo (c).label), c + 1);
        category.setTooltip ("Sound type");
        category.setColour (ComboBox::backgroundColourId, colours::background);
        category.onChange = [this] { processor.setCategory (category.getSelectedId() - 1); };
        addAndMakeVisible (category);

        style.onOpen = [this] { openStylePicker(); };
        addAndMakeVisible (style);

        prev.onClick = [this] { processor.stepSample (-1); };
        next.onClick = [this] { processor.stepSample (+1); };
        dice.onClick = [this] { processor.randomSample(); };
        play.onClick = [this] { processor.previewNote (processor.currentSettings().rootNote); };
        samePack.setClickingTogglesState (true);
        samePack.onClick = [this] { processor.setSamePack (samePack.getToggleState()); };
        similar.setClickingTogglesState (true);
        similar.onClick = [this] { processor.setSimilar (similar.getToggleState()); };
        filterButton.onClick = [this] { openFilter(); };
        star.setIconColour (Colour (0xffffc23d));
        star.onClick = [this] { processor.toggleFavourite(); };
        favouritesButton.setClickingTogglesState (true);
        favouritesButton.onClick = [this] { processor.setFavouritesOnly (favouritesButton.getToggleState()); };
        for (auto* b : { &prev, &next, &dice, &play, &samePack, &similar, &filterButton, &star, &favouritesButton })
            addAndMakeVisible (*b);

        const auto recentNames = recentChoiceNames();
        for (int i = 0; i < recentNames.size(); ++i)
            recent.addItem (i == 0 ? String ("All sounds") : "Last " + recentNames[i], i + 1);
        recent.setTooltip (fr ("Newest sounds: ◀ ▶ and 🎲 only pick sounds downloaded in this period (all sounds if none)"));
        recent.onChange = [this] { processor.setRecentChoice (recent.getSelectedId() - 1); };
        addAndMakeVisible (recent);

        rootOnC.setClickingTogglesState (true);
        rootOnC.setColour (TextButton::textColourOnId, Colours::black);
        rootOnC.onClick = [this] { processor.setRootOnC (rootOnC.getToggleState()); };
        addAndMakeVisible (rootOnC);

        loadButton.setTooltip ("Load a sound from a file");
        loadButton.onClick = [this]
        {
            chooser = std::make_unique<FileChooser> ("Load a sound", processor.getSampleFile(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
            chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                                  [this] (const FileChooser& fc)
                                  {
                                      if (fc.getResult().existsAsFile())
                                          processor.loadLibrarySample (fc.getResult());
                                  });
        };
        addAndMakeVisible (loadButton);

        addAndMakeVisible (envelope);

        lengthLabel.setText ("LENGTH", dontSendNotification);
        lengthLabel.setFont (FontOptions (11.0f, Font::bold));
        lengthLabel.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (lengthLabel);
        for (int c = 0; c < numLengthChoices; ++c)
        {
            auto& b = lengthButtons[(size_t) c];
            b.setButtonText (String::fromUTF8 (lengthChoiceName (c)));
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.setTooltip (c == fullLengthChoice ? String ("Play the whole sample")
                        : c == freeLengthChoice ? String ("Free length in milliseconds (drag the end on the curve)")
                                                : "Cut the sound after a " + String::fromUTF8 (lengthChoiceName (c)) + " note (follows the tempo)");
            b.onClick = [this, c]
            {
                if (c == freeLengthChoice)
                {
                    // On garde la duree entendue : passer en libre ne change pas le son
                    const auto g = envelope.computeGeometry();
                    if (auto* param = processor.apvts.getParameter (ids::lengthMs))
                        param->setValueNotifyingHost (param->convertTo0to1 ((float) jlimit (5.0, 10000.0, g.end / g.rate * 1000.0)));
                }
                setChoice (ids::length, c);
            };
            addAndMakeVisible (b);
        }

        auto setupToggle = [this] (TextButton& b, const char* id, int index, const String& tip)
        {
            b.setTooltip (tip);
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.onClick = [this, id, index] { setChoice (id, index); };
            addAndMakeVisible (b);
        };
        setupToggle (oneShot, ids::mode, 0, "The sound plays its whole shape, whatever the MIDI note length");
        setupToggle (gate, ids::mode, 1, "The end of the MIDI note cuts the sound (with the release)");
        setupToggle (mono, ids::voices, 0, "Each note cuts the previous one (like a Dovaky Beat track)");
        setupToggle (poly, ids::voices, 1, "Several notes at once (chords)");

        addKnob (ids::start, "Start", "Start of the sound in the sample (ms)");
        addKnob (ids::attack, "Attack", "Rise at the start of the note (ms)");
        addKnob (ids::decay, "Decay", "After the attack: fall to the sustain level (ms)");
        addKnob (ids::sustain, "Sustain", "Level held after the decay");
        addKnob (ids::lengthMs, "Free ms", "Length of the sound in milliseconds (switches Length to Free)");
        addKnob (ids::fade, "Fade", "Fade out at the end (part of the length)");
        addKnob (ids::release, "Release", "Gate: fade after the note is released (ms)");
        addKnob (ids::root, "Root", "Note that plays the sample at its own pitch");
        addKnob (ids::transpose, "Transpose", "Semitones");
        addKnob (ids::fine, "Fine", "Cents");
        addKnob (ids::volume, "Volume", "Volume (dB)");
        addKnob (ids::velocity, "Velocity", "How much of the volume follows the velocity");
        knob (ids::lengthMs).slider.onDragStart = [this] { setChoice (ids::length, freeLengthChoice); };

        help.setText (fr ("Drag the points on the curve · drag a ◇ up / down to bend it (double-click: straight) · "
                          "Shift on the end: note values · drag the sound name into Ableton"), dontSendNotification);
        help.setFont (FontOptions (11.5f));
        help.setColour (Label::textColourId, colours::textDim);
        help.setJustificationType (Justification::centred);
        addAndMakeVisible (help);

        keyboard.setAvailableRange (36, 96);   // C1 a C6, sans defilement
        keyboard.setScrollButtonsVisible (false);
        addAndMakeVisible (keyboard);

        processor.addChangeListener (this);
        // Un sampler tout neuf : un son tire au hasard, comme une piste de Dovaky Beat
        if (processor.getSample() == nullptr && processor.getSampleFile() == File())
            processor.randomSample();
        setSize (1000, 640);
        applyColour();
        refreshBrowser();
        refreshControls();
        startTimerHz (30);
    }

    SamplerEditor::~SamplerEditor()
    {
        processor.removeChangeListener (this);
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void SamplerEditor::addKnob (const char* id, const char* name, const char* tooltip)
    {
        auto& k = knobs[id];
        k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, knobWidth, 14);
        k.slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        k.slider.setColour (Slider::textBoxTextColourId, colours::text);
        k.slider.setTooltip (String::fromUTF8 (tooltip));
        k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, k.slider);
        const String key (id);
        k.slider.setTextValueSuffix (key == ids::start || key == ids::attack || key == ids::decay || key == ids::lengthMs || key == ids::release ? " ms"
                                     : key == ids::sustain || key == ids::fade || key == ids::velocity ? " %"
                                     : key == ids::volume ? " dB" : key == ids::transpose ? " st" : key == ids::fine ? " ct" : "");
        k.label.setText (name, dontSendNotification);
        k.label.setJustificationType (Justification::centred);
        k.label.setFont (FontOptions (11.0f));
        k.label.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }

    void SamplerEditor::setChoice (const char* id, int index)
    {
        if (auto* param = processor.apvts.getParameter (id))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
            param->endChangeGesture();
        }
        refreshControls();
    }

    void SamplerEditor::openStylePicker()
    {
        auto& db = processor.getDatabase();
        const int cat = processor.getCategory();
        auto picker = std::make_unique<StylePicker> (db.getStyleFamilies (cat, false), db.getFiles (cat).size(),
                                                     processor.getStyle(), processor.getColour(),
                                                     fr ("Style  ·  ") + String::fromUTF8 (categoryInfo (cat).label));
        Component::SafePointer<SamplerEditor> safe (this);
        picker->onChange = [safe] (const String& filter) { if (safe != nullptr) safe->processor.setStyle (filter); };
        picker->onClose = [safe] (const String&, bool changed)
        {
            if (safe != nullptr && changed)
                safe->processor.randomSample();   // un son du (des) style(s) choisi(s)
        };
        // Le panneau est plus large que le plugin : il s'ouvre sur l'ecran
        CallOutBox::launchAsynchronously (std::move (picker), style.getScreenBounds(), nullptr);
    }

    void SamplerEditor::openFilter()
    {
        auto popup = std::make_unique<FilterPopup> (processor.getFilter(), processor.getColour());
        Component::SafePointer<SamplerEditor> safe (this);
        popup->onChange = [safe] (const String& text) { if (safe != nullptr) safe->processor.setFilter (text); };
        popup->onReturn = [safe] { if (safe != nullptr) safe->processor.randomSample(); };
        CallOutBox::launchAsynchronously (std::move (popup), filterButton.getScreenBounds(), nullptr);
    }

    void SamplerEditor::applyColour()
    {
        const auto colour = processor.getColour();
        shownColour = colour;
        for (auto& [id, k] : knobs)
            k.slider.setColour (Slider::rotarySliderFillColourId, colour);
        for (auto* b : { &oneShot, &gate, &mono, &poly, &rootOnC })
            b->setColour (TextButton::buttonOnColourId, colour);
        for (auto& b : lengthButtons)
            b.setColour (TextButton::buttonOnColourId, colour.darker (0.2f));
        category.setColour (ComboBox::textColourId, colour);
        play.setIconColour (colour);
        keyboard.setColour (MidiKeyboardComponent::keyDownOverlayColourId, colour.withAlpha (0.7f));
        keyboard.setColour (MidiKeyboardComponent::mouseOverKeyOverlayColourId, colour.withAlpha (0.25f));
        repaint();
    }

    void SamplerEditor::refreshBrowser()
    {
        if (processor.getColour() != shownColour)
            applyColour();

        category.setSelectedId (processor.getCategory() + 1, dontSendNotification);
        recent.setSelectedId (processor.getRecentChoice() + 1, dontSendNotification);

        const auto currentStyle = processor.getStyle();
        style.setText (styleFilterLabel (currentStyle), dontSendNotification);
        StringArray names;
        for (auto& part : styleFilterParts (currentStyle))
            names.add (part.startsWith ("family:") ? part.fromFirstOccurrenceOf ("family:", false, false) : styleDisplayName (part));
        style.setTooltip (names.isEmpty() ? fr ("Style: every style. Click to choose one or several styles")
                                          : fr ("Styles: ") + names.joinIntoString (", ") + fr (" (sounds of any of them). Click to change"));

        auto& db = processor.getDatabase();
        const auto file = processor.getSampleFile();
        SampleEntry entry;
        const bool known = file != File() && db.getEntry (file, entry);
        if (processor.getSample() == nullptr)
        {
            soundName.setText (fr ("— no sound: use ◀ ▶ 🎲 or drop a file —"), dontSendNotification);
            soundName.setTooltip ({});
        }
        else
        {
            soundName.setText (file != File() ? file.getFileNameWithoutExtension() : processor.getSoundName(), dontSendNotification);
            String tip = file.getFullPathName();
            if (known)
            {
                StringArray styles;
                for (auto& st : entry.styles)
                    styles.add (styleDisplayName (st));
                tip << "\n" << fr ("Pack: ") << entry.pack
                    << "\n" << fr ("Styles: ") << (styles.isEmpty() ? String ("unknown") : styles.joinIntoString (", "))
                    << "\n" << fr ("Tags: ") << (entry.tags.isEmpty() ? String ("-") : entry.tags.joinIntoString (", "));
            }
            tip << "\n" << fr ("Drag the name into Ableton to drop the original sample.");
            soundName.setTooltip (tip);
        }

        int total = 0;
        const int index = processor.getLibraryPosition (total);
        position.setText (total == 0 ? String ("0 sounds")
                                     : (index >= 0 ? String (index + 1) + " / " + String (total) : String (total) + " sounds"),
                          dontSendNotification);

        const auto pack = processor.getPack();
        samePack.setToggleState (processor.isSamePack(), dontSendNotification);
        samePack.setEnabled (pack.isNotEmpty() || processor.isSamePack());
        samePack.setTooltip (pack.isEmpty() ? fr ("Stay in the same pack (sound outside the library: unknown pack)")
                                            : fr ("Stay in the pack “") + pack + fr ("”: ◀ ▶ and 🎲 only pick from this pack"));
        const auto reference = processor.getSimilarReference();
        similar.setToggleState (reference != File(), dontSendNotification);
        similar.setEnabled (known || reference != File());
        similar.setTooltip (reference == File()
            ? fr ("Similar sounds: click to make ◀ ▶ and 🎲 pick the sounds that sound closest to this one")
            : fr ("Similar to “") + reference.getFileNameWithoutExtension()
              + fr ("”: ◀ ▶ go from the closest to the farthest, 🎲 picks one of the 12 closest. Click to turn off."));
        const auto words = processor.getFilter().trim();
        filterButton.setToggleState (words.isNotEmpty(), dontSendNotification);
        filterButton.setTooltip (words.isEmpty() ? fr ("Word filter (e.g. punchy, 909)") : fr ("Filter: “") + words + fr ("” (click to edit)"));
        const bool fav = processor.isFavourite();
        star.setToggleState (fav, dontSendNotification);
        star.setEnabled (file != File());
        star.setTooltip (fav ? fr ("In your favourites (click to remove)") : fr ("Keep this sound in the favourites, then keep searching"));
        favouritesButton.setToggleState (processor.isFavouritesOnly(), dontSendNotification);
        favouritesButton.setTooltip (fr ("Favourites only: ◀ ▶ and 🎲 browse the sounds you starred (")
                                     + String (processor.favouriteCount()) + fr (" for this type)"));

        rootOnC.setToggleState (processor.isRootOnC(), dontSendNotification);
        const float pitch = processor.getDetectedPitch();
        rootOnC.setTooltip (fr ("On C: Transpose puts the pitch of the sound on the root note, so C3 plays a C (bass, 808...).\n")
                            + (pitch >= 0.0f ? fr ("Pitch of this sound: ") + MidiMessage::getMidiNoteName (roundToInt (pitch), true, true, 3)
                                             : fr ("Pitch of this sound: unknown")));
        status.setText (processor.getStatus(), dontSendNotification);
        envelope.repaint();
    }

    void SamplerEditor::refreshControls()
    {
        const auto s = processor.currentSettings();
        oneShot.setToggleState (! s.gate, dontSendNotification);
        gate.setToggleState (s.gate, dontSendNotification);
        mono.setToggleState (! s.poly, dontSendNotification);
        poly.setToggleState (s.poly, dontSendNotification);
        const int choice = roundToInt (processor.apvts.getRawParameterValue (ids::length)->load());
        for (int c = 0; c < numLengthChoices; ++c)
            lengthButtons[(size_t) c].setToggleState (c == choice, dontSendNotification);
        knob (ids::release).slider.setEnabled (s.gate);
        knob (ids::lengthMs).slider.setAlpha (choice == freeLengthChoice ? 1.0f : 0.5f);
        if (status.getText() != processor.getStatus())
            status.setText (processor.getStatus(), dontSendNotification);
    }

    void SamplerEditor::timerCallback()
    {
        refreshControls();
        envelope.repaint();
    }

    void SamplerEditor::paint (Graphics& g)
    {
        g.fillAll (colours::background);
        g.setColour (processor.getColour());
        g.fillRect (0, 0, getWidth(), 3);
        for (auto& group : knobGroups)
        {
            g.setColour (colours::panel);
            g.fillRoundedRectangle (group.toFloat(), 6.0f);
        }
    }

    void SamplerEditor::paintOverChildren (Graphics& g)
    {
        if (! dragHover)
            return;
        g.setColour (processor.getColour().withAlpha (0.15f));
        g.fillRect (getLocalBounds());
        g.setColour (processor.getColour());
        g.drawRect (getLocalBounds(), 2);
    }

    void SamplerEditor::layoutKnobs (Rectangle<int>& row, std::initializer_list<const char*> knobIds)
    {
        auto group = row.removeFromLeft ((int) knobIds.size() * knobWidth + 8);
        knobGroups.push_back (group);
        auto inner = group.reduced (4, 4);
        for (auto* id : knobIds)
        {
            auto cell = inner.removeFromLeft (knobWidth);
            auto& k = knob (id);
            k.label.setBounds (cell.removeFromTop (14));
            k.slider.setBounds (cell);
        }
        row.removeFromLeft (8);
    }

    void SamplerEditor::resized()
    {
        knobGroups.clear();
        auto r = getLocalBounds().reduced (12);
        r.removeFromTop (3);

        // Ligne 1 : nom du plugin, son (a glisser), position dans la bibliotheque, chargement d'un fichier
        auto row1 = r.removeFromTop (32);
        title.setBounds (row1.removeFromLeft (170));
        loadButton.setBounds (row1.removeFromRight (84).reduced (0, 2));
        row1.removeFromRight (8);
        position.setBounds (row1.removeFromRight (90));
        soundName.setBounds (row1);
        r.removeFromTop (6);

        // Ligne 2 : choix du son, comme une piste de Dovaky Beat
        auto row2 = r.removeFromTop (30);
        category.setBounds (row2.removeFromLeft (120));
        row2.removeFromLeft (6);
        style.setBounds (row2.removeFromLeft (170));
        row2.removeFromLeft (8);
        for (auto* b : { &prev, &next, &dice, &play })
            b->setBounds (row2.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        row2.removeFromLeft (12);
        for (auto* b : { &samePack, &similar, &filterButton, &star, &favouritesButton })
            b->setBounds (row2.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        row2.removeFromLeft (10);
        recent.setBounds (row2.removeFromLeft (130));
        row2.removeFromLeft (8);
        rootOnC.setBounds (row2.removeFromLeft (62).reduced (0, 1));
        row2.removeFromLeft (10);
        status.setBounds (row2);
        r.removeFromTop (8);

        // Clavier en bas, puis les potards, la duree, l'aide
        keyboard.setBounds (r.removeFromBottom (78));
        keyboard.setKeyWidth (jmax (10.0f, (float) keyboard.getWidth() / 36.0f));   // 36 touches blanches : C1 a C6
        r.removeFromBottom (8);

        auto knobsRow = r.removeFromBottom (76);
        layoutKnobs (knobsRow, { ids::start, ids::attack, ids::decay, ids::sustain, ids::lengthMs, ids::fade, ids::release });
        layoutKnobs (knobsRow, { ids::root, ids::transpose, ids::fine });
        layoutKnobs (knobsRow, { ids::volume, ids::velocity });
        r.removeFromBottom (8);

        auto lengths = r.removeFromBottom (28);
        lengthLabel.setBounds (lengths.removeFromLeft (58));
        for (int c = 0; c < numLengthChoices; ++c)
        {
            if (c == fullLengthChoice)
                lengths.removeFromLeft (10);
            lengthButtons[(size_t) c].setBounds (lengths.removeFromLeft (c >= fullLengthChoice ? 50 : 46).reduced (0, 1));
            lengths.removeFromLeft (4);
        }
        poly.setBounds (lengths.removeFromRight (58).reduced (0, 1));
        mono.setBounds (lengths.removeFromRight (58).reduced (0, 1));
        lengths.removeFromRight (12);
        gate.setBounds (lengths.removeFromRight (58).reduced (0, 1));
        oneShot.setBounds (lengths.removeFromRight (78).reduced (0, 1));
        r.removeFromBottom (6);

        help.setBounds (r.removeFromBottom (16));
        r.removeFromBottom (4);
        envelope.setBounds (r);
    }

    bool SamplerEditor::isInterestedInFileDrag (const StringArray& files)
    {
        for (auto& f : files)
            if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg"))
                return true;
        return false;
    }

    void SamplerEditor::filesDropped (const StringArray& files, int, int)
    {
        dragHover = false;
        for (auto& f : files)
            if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg") && processor.loadLibrarySample (File (f)))
                break;
        repaint();
    }
}
