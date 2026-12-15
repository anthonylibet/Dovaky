#include "SamplerEditor.h"
#include "../SampleClassifier.h"

namespace dovaky::sampler
{
    using namespace juce;

    namespace
    {
        constexpr int knobWidth = 60;
        /** Durees proposees par le sampler (1/8T, 1/8. et 1 bar restent possibles via Dovaky Beat, sans bouton). */
        bool lengthShown (int choice) { return choice != 2 && choice != 4 && choice != 7; }
        constexpr float handleRadius = 5.0f, curveRadius = 4.5f, lineGrab = 5.0f, pointGrab = 10.0f;
        constexpr float headerHeight = 22.0f;
        constexpr double zeroSnapReachMs = 20.0;   // l'aimant cherche un passage a zero a moins de 20 ms

        String msText (double ms)
        {
            if (ms >= 1000.0)
                return String (ms / 1000.0, 2) + " s";
            return String (ms, ms < 10.0 ? 1 : 0) + " ms";
        }

    namespace layout
    {
        constexpr int width = 820, margin = 12, row1 = 30, row2 = 28, curveHeight = 205, mainBlock = 136,
                      sectionBar = 26, panel = 112, keys = 72, gap = 8;
    }

        String curveText (float value)
        {
            const int v = roundToInt (value);
            return v == 0 ? String ("straight") : (v > 0 ? "+" : "") + String (v);
        }

        bool isCurve (EnvelopeView::Handle h)
        {
            using H = EnvelopeView::Handle;
            return h == H::attackCurve || h == H::decayCurve || h == H::releaseCurve || h == H::pitchCurve;
        }
    }

    // ---------------------------------------------------------------- forme d'onde + enveloppe

    EnvelopeView::EnvelopeView (SamplerProcessor& p) : processor (p)
    {
        setTooltip (fr ("Mouse wheel: zoom  ·  Shift + wheel: scroll  ·  double-click the background: whole sound"));

        zeroSnap.setTooltip (fr ("Snap: the start and the end land where the wave crosses zero (no click)"));
        zeroSnap.setClickingTogglesState (true);
        zeroSnap.setToggleState (processor.isZeroSnap(), dontSendNotification);
        zeroSnap.setColour (TextButton::textColourOnId, Colours::black);
        zeroSnap.onClick = [this]
        {
            processor.setZeroSnap (zeroSnap.getToggleState());
            if (zeroSnap.getToggleState())
                snapStartToZero();
        };
        ampButton.setTooltip ("Volume envelope");
        pitchButton.setTooltip (fr ("Pitch: the pitch of the sample over time (grey), what the root note plays (colour) "
                                    "and the pitch envelope (white, drag its points)"));
        for (auto* b : { &ampButton, &pitchButton })
        {
            b->setRadioGroupId (1);
            b->setClickingTogglesState (true);
            b->setColour (TextButton::textColourOnId, Colours::black);
        }
        ampButton.setToggleState (true, dontSendNotification);
        ampButton.onClick = [this] { setPitchView (false); };
        pitchButton.onClick = [this] { setPitchView (true); };
        ampButton.setConnectedEdges (Button::ConnectedOnRight);
        pitchButton.setConnectedEdges (Button::ConnectedOnLeft);
        for (auto* b : { &zeroSnap, &ampButton, &pitchButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        refreshButtons();
    }

    void EnvelopeView::resized()
    {
        auto top = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        zeroSnap.setBounds (top.removeFromRight (44));
        top.removeFromRight (8);
        pitchButton.setBounds (top.removeFromRight (44));
        ampButton.setBounds (top.removeFromRight (40));
    }

    void EnvelopeView::setPitchView (bool on)
    {
        pitchView = on;
        ampButton.setToggleState (! on, dontSendNotification);
        pitchButton.setToggleState (on, dontSendNotification);
        hover = Handle::none;
        repaint();
        if (onViewChanged != nullptr)
            onViewChanged();
    }

    const std::vector<PitchPoint>& EnvelopeView::pitchTrack() const
    {
        const auto sample = processor.getSample();
        if (sample.get() != trackedSample)
        {
            trackedSample = sample.get();
            track = sample != nullptr ? trackPitch (*sample) : std::vector<PitchPoint>();
        }
        return track;
    }

    double EnvelopeView::Geometry::warped (double heard) const
    {
        if (warp.size() < 2 || heard <= 0.0)
            return heard;
        if (heard >= warpLength)
            return warp.back() + (heard - warpLength);
        const double f = heard / warpLength * (double) (warp.size() - 1);
        const auto i = juce::jmin (warp.size() - 2, (size_t) f);
        return warp[i] + (warp[i + 1] - warp[i]) * (f - (double) i);
    }

    double EnvelopeView::Geometry::unwarped (double w) const
    {
        if (warp.size() < 2 || w <= 0.0)
            return w;
        if (w >= warp.back())
            return warpLength + (w - warp.back());
        const auto it = std::upper_bound (warp.begin(), warp.end(), w);
        const auto i = (size_t) juce::jmax<std::ptrdiff_t> (0, (it - warp.begin()) - 1);
        const double span = juce::jmax (1.0e-12, warp[juce::jmin (i + 1, warp.size() - 1)] - warp[i]);
        return ((double) i + (w - warp[i]) / span) * warpLength / (double) (warp.size() - 1);
    }

    void EnvelopeView::refreshButtons()
    {
        const auto sample = processor.getSample();
        if (sample.get() != shownSample)
        {
            shownSample = sample.get();
            zoomStart = zoomLength = 0.0;
        }
        zeroSnap.setToggleState (processor.isZeroSnap(), dontSendNotification);
        for (auto* b : { &zeroSnap, &ampButton, &pitchButton })
            b->setColour (TextButton::buttonOnColourId, processor.getColour());
    }

    float EnvelopeView::param (const char* id) const { return processor.apvts.getRawParameterValue (processor.pid (id))->load(); }

    void EnvelopeView::setParam (const char* id, float value)
    {
        if (auto* p = dynamic_cast<RangedAudioParameter*> (processor.apvts.getParameter (processor.pid (id))))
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
        g.area = getLocalBounds().toFloat().reduced (10.0f, 6.0f).withTrimmedTop (headerHeight);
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
        if (voice.pitchLength > 0 && std::abs (voice.pitchAmount) > 1.0e-6f)
        {
            // Temps "a vitesse normale" sous l'enveloppe de hauteur (somme des vitesses)
            constexpr int steps = 256;
            g.warpLength = voice.pitchLength;
            g.warp.resize (steps + 1);
            g.warp[0] = 0.0;
            const double step = g.warpLength / steps;
            for (int k = 1; k <= steps; ++k)
            {
                const double a = std::exp2 (voice.pitchSemitones ((k - 1) * step) / 12.0), b = std::exp2 (voice.pitchSemitones (k * step - 1.0e-9) / 12.0);
                g.warp[(size_t) k] = g.warp[(size_t) k - 1] + 0.5 * (a + b) * step;
            }
        }
        const double remaining = juce::jmax (1.0, g.heardForSource (frames));
        g.hasLength = voice.shape.length >= 0;
        g.end = g.hasLength ? (double) voice.shape.length : remaining;

        // Le release part de la fin de la duree, ou (Gate) du relachement de la note s'il vient avant
        if (g.hasLength)
            g.releaseStart = g.end;
        if (s.gate)
        {
            // Note d'exemple : tenue 300 ms (ou jusqu'aux 2/3 du son s'il est plus court) ; elle se deplace.
            const double held = noteOffMs >= 0.0 ? noteOffMs * 0.001 * g.rate : juce::jmin (0.3 * g.rate, g.end * 0.66);
            g.noteOff = juce::jlimit (0.0, g.end, held);
            g.releaseStart = g.releaseStart >= 0.0 ? juce::jmin (g.releaseStart, g.noteOff) : g.noteOff;
        }
        if (g.releaseStart >= 0.0)
            g.releaseEnd = g.releaseStart + voice.releaseLength;

        // Vue d'ensemble : tout le sample (un peu de marge pour attraper la fin) ; seul l'utilisateur zoome (molette)
        g.total = frames * 1.05;
        g.viewStart = 0.0;
        g.viewLength = g.total;
        if (zoomLength > 0.0)
        {
            const double maxView = juce::jmax (frames, g.total);
            g.viewLength = juce::jlimit (16.0, maxView, zoomLength);
            g.viewStart = juce::jlimit (0.0, juce::jmax (0.0, maxView - g.viewLength), zoomStart);
        }

        // Vue Pitch : l'echelle des notes couvre la hauteur du sample, celle qu'on entend, et l'enveloppe
        g.rootNote = (float) s.rootNote;
        if (pitchView)
        {
            const auto& points = pitchTrack();
            float lo = 1000.0f, hi = -1000.0f;
            std::vector<float> notes;
            for (auto& p : points)
                if (p.note >= 0.0f)
                {
                    notes.push_back (p.note);
                    const float heard = p.note + s.transpose + (p.position >= g.start ? voice.pitchSemitones (g.heardForSource (p.position)) : 0.0f);
                    lo = juce::jmin (lo, p.note, heard);
                    hi = juce::jmax (hi, p.note, heard);
                }
            float base = processor.getDetectedPitch();
            if (base < 0.0f && ! notes.empty())
            {
                std::nth_element (notes.begin(), notes.begin() + (std::ptrdiff_t) (notes.size() / 2), notes.end());
                base = notes[notes.size() / 2];
            }
            g.basePitch = base >= 0.0f ? base + s.transpose : g.rootNote;
            for (float n : { g.basePitch, g.basePitch + s.pitchEnvSemitones })
            {
                lo = juce::jmin (lo, n);
                hi = juce::jmax (hi, n);
            }
            lo -= 2.0f;
            hi += 2.0f;
            if (hi - lo < 12.0f)
            {
                const float centre = (lo + hi) * 0.5f;
                lo = centre - 6.0f;
                hi = centre + 6.0f;
            }
            if (frozenPitchHigh > frozenPitchLow)
            {
                // Pendant un reglage, l'echelle ne bouge pas... sauf pour grandir quand on va plus loin (+24 st...)
                frozenPitchLow = juce::jmin (frozenPitchLow, lo);
                frozenPitchHigh = juce::jmax (frozenPitchHigh, hi);
                lo = frozenPitchLow;
                hi = frozenPitchHigh;
            }
            g.pitchLow = lo;
            g.pitchHigh = hi;
        }
        return g;
    }

    float EnvelopeView::envelopeAt (const Geometry& g, double heard) const
    {
        if (heard < 0.0 || voice.sample == nullptr)
            return 0.0f;
        float v = voice.shapeGain ((int) heard);
        if (v < 0.0f)
            return 0.0f;
        if (g.releaseStart >= 0.0 && heard >= g.releaseStart)
        {
            const double length = juce::jmax (1.0, g.releaseEnd - g.releaseStart);
            const double done = heard - g.releaseStart;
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
            case Handle::noteOff:      return g.noteOff >= 0.0;
            case Handle::release:      return g.releaseStart >= 0.0;
            case Handle::releaseCurve: return g.releaseStart >= 0.0 && wide (g.releaseStart, g.releaseEnd);
            case Handle::pitchAmount:
            case Handle::pitchTime:    return pitchView;
            case Handle::pitchCurve:   return pitchView && std::abs (voice.pitchAmount) > 0.05f && wide (0.0, voice.pitchLength);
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
                // Au milieu de la partie entendue du decay (avant le release)
                return onCurve ((g.attackEnd + juce::jmin (g.decayEnd, g.releaseStart > g.attackEnd ? g.releaseStart : g.decayEnd)) * 0.5);
            case Handle::end:          return { g.xForHeard (g.end), g.area.getBottom() - 9.0f };
            case Handle::noteOff:      return { g.xForHeard (g.noteOff), g.area.getY() + 9.0f };
            case Handle::release:      return { g.xForHeard (g.releaseEnd), g.area.getBottom() };
            case Handle::releaseCurve: return onCurve ((g.releaseStart + g.releaseEnd) * 0.5);
            case Handle::pitchAmount:  return { g.xForHeard (0.0), g.yForNote (g.basePitch + voice.pitchAmount) };
            case Handle::pitchTime:    return { g.xForHeard (voice.pitchLength), g.yForNote (g.basePitch) };
            case Handle::pitchCurve:
            {
                const double at = voice.pitchLength * 0.5;
                return { g.xForHeard (at), g.yForNote (g.basePitch + voice.pitchSemitones (at)) };
            }
            case Handle::none:
            default:                   return {};
        }
    }

    EnvelopeView::Handle EnvelopeView::handleAt (Point<float> p) const
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr || ! g.area.expanded (8.0f).contains (p))
            return Handle::none;
        // Les losanges d'abord (petits), puis les points, puis les lignes (debut, fin, note d'exemple)
        const auto points = pitchView ? std::initializer_list<Handle> { Handle::pitchCurve, Handle::pitchAmount, Handle::pitchTime }
                                      : std::initializer_list<Handle> { Handle::attackCurve, Handle::decayCurve, Handle::releaseCurve,
                                                                        Handle::attack, Handle::decay, Handle::release };
        for (auto h : points)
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
            case Handle::releaseCurve: return ids::releaseCurve;
            case Handle::pitchCurve:   return ids::pitchCurve;
            default:                   return nullptr;
        }
    }

    String EnvelopeView::describe (Handle h) const
    {
        switch (h)
        {
            case Handle::start:   return "Start " + msText (param (ids::start)) + (processor.isZeroSnap() ? fr ("  (snap)") : String());
            case Handle::attack:  return "Attack " + msText (param (ids::attack));
            case Handle::decay:   return "Decay " + msText (param (ids::decay)) + fr ("  ·  Sustain ") + String (roundToInt (param (ids::sustain))) + " %";
            case Handle::end:
            {
                const int choice = roundToInt (param (ids::length));
                return "Length " + (choice == freeLengthChoice ? msText (param (ids::lengthMs)) : String::fromUTF8 (lengthChoiceName (choice)))
                       + fr ("   (Shift: note values)");
            }
            case Handle::noteOff:
            {
                const auto g = computeGeometry();
                return fr ("Example note held ") + msText (g.noteOff / g.rate * 1000.0) + fr (" (display only)");
            }
            case Handle::release: return "Release " + msText (param (ids::release));
            case Handle::pitchAmount:
            {
                const float v = param (ids::pitchEnv);
                return fr ("Pitch envelope ") + (v > 0.0f ? "+" : "") + String (v, 1) + fr (" st   (Shift: semitones)");
            }
            case Handle::pitchTime: return fr ("Pitch envelope time ") + msText (param (ids::pitchTime));
            case Handle::attackCurve: case Handle::decayCurve: case Handle::releaseCurve: case Handle::pitchCurve:
                return "Curve " + curveText (param (curveParam (h)));
            case Handle::none:
            default:              return {};
        }
    }

    double EnvelopeView::snapSource (double sourcePos) const
    {
        const auto sample = processor.getSample();
        if (! processor.isZeroSnap() || sample == nullptr)
            return sourcePos;
        return nearestZeroCrossing (*sample, sourcePos, zeroSnapReachMs * 0.001 * sample->sampleRate);
    }

    void EnvelopeView::snapStartToZero()
    {
        const auto sample = processor.getSample();
        if (sample == nullptr || ! processor.isZeroSnap())
            return;
        const double pos = param (ids::start) * 0.001 * sample->sampleRate;
        if (pos <= 0.0)
            return;
        if (auto* p = processor.apvts.getParameter (processor.pid (ids::start)))
        {
            p->beginChangeGesture();
            setParam (ids::start, (float) (snapSource (pos) / sample->sampleRate * 1000.0));
            p->endChangeGesture();
        }
        repaint();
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
                setParam (ids::start, toMs (juce::jmax (0.0, snapSource (juce::jmax (0.0, g.sourceAt (p.x))))));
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
                if (snap)
                {
                    // La valeur de note la plus proche (au tempo)
                    const double beats = juce::jmax (5.0, heard / g.rate * 1000.0) / 60000.0 * juce::jmax (1.0, processor.getBpm());
                    int best = 0;
                    for (int c = 0; c < fullLengthChoice; ++c)
                        if (lengthShown (c) && std::abs (std::log (lengthChoiceBeats (c) / beats)) < std::abs (std::log (lengthChoiceBeats (best) / beats)))
                            best = c;
                    setParam (ids::length, (float) best);
                }
                else
                {
                    // Aimant : la fin sur un passage a zero (compte dans le sample, a la vitesse de la note)
                    const double source = snapSource (g.sourceForHeard (juce::jmax (0.0, heard)));
                    setParam (ids::length, (float) freeLengthChoice);
                    setParam (ids::lengthMs, (float) juce::jmax (5.0, g.heardForSource (source) / g.rate * 1000.0));
                }
                break;
            }
            case Handle::noteOff:
                noteOffMs = juce::jmax (0.0, heard / g.rate * 1000.0);
                break;
            case Handle::release:
                setParam (ids::release, juce::jmax (1.0f, toMs (heard - g.releaseStart)));
                break;
            case Handle::pitchAmount:
            {
                float amount = g.noteAt (p.y) - g.basePitch;
                if (snap)
                    amount = (float) roundToInt (amount);
                setParam (ids::pitchEnv, juce::jlimit (-48.0f, 48.0f, amount));
                break;
            }
            case Handle::pitchTime:
                setParam (ids::pitchTime, juce::jmax (1.0f, toMs (heard)));
                break;
            case Handle::attackCurve: case Handle::decayCurve: case Handle::releaseCurve: case Handle::pitchCurve:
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

    void EnvelopeView::zoomBy (double factor, float x)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr || factor <= 0.0)
            return;
        const double frames = voice.sample->buffer.getNumSamples();
        const double extent = juce::jmax (frames, g.total);
        const double anchor = g.sourceAt (x);
        const double length = juce::jlimit (16.0, extent, g.viewLength / factor);
        if (length >= g.total && factor < 1.0)
        {
            zoomToFit();   // revenu a la vue d'ensemble
            return;
        }
        const double fraction = (anchor - g.viewStart) / g.viewLength;   // le point sous la souris ne bouge pas
        zoomLength = length;
        zoomStart = juce::jlimit (0.0, juce::jmax (0.0, extent - length), anchor - fraction * length);
        repaint();
    }

    void EnvelopeView::scrollBy (double fraction)
    {
        if (! isZoomed() || voice.sample == nullptr)
            return;
        const auto g = computeGeometry();
        const double extent = juce::jmax ((double) voice.sample->buffer.getNumSamples(), g.total);
        zoomStart = juce::jlimit (0.0, juce::jmax (0.0, extent - g.viewLength), g.viewStart + fraction * g.viewLength);
        repaint();
    }

    void EnvelopeView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
    {
        const bool horizontal = std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
        if (e.mods.isShiftDown() || horizontal)
        {
            const float delta = horizontal ? wheel.deltaX : wheel.deltaY;
            scrollBy (-(double) delta * (wheel.isReversed ? -1.0 : 1.0) * 0.5);
            return;
        }
        const float delta = wheel.deltaY * (wheel.isReversed ? -1.0f : 1.0f);
        if (std::abs (delta) > 0.0f)
            zoomBy (std::pow (2.0, (double) delta * 2.0), e.position.x);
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
        {
            const auto g = computeGeometry();   // la vue ne bouge pas pendant le reglage
            frozenPitchLow = g.pitchLow;
            frozenPitchHigh = g.pitchHigh;
        }
        if (auto* id = curveParam (dragging))
            curveAtDown = param (id);
        for (auto* id : { ids::start, ids::attack, ids::decay, ids::sustain, ids::length, ids::lengthMs, ids::release,
                          ids::attackCurve, ids::decayCurve, ids::releaseCurve, ids::pitchEnv, ids::pitchTime, ids::pitchCurve })
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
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
        for (auto* id : { ids::start, ids::attack, ids::decay, ids::sustain, ids::length, ids::lengthMs, ids::release,
                          ids::attackCurve, ids::decayCurve, ids::releaseCurve, ids::pitchEnv, ids::pitchTime, ids::pitchCurve })
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                p->endChangeGesture();
        dragging = Handle::none;
        frozenPitchLow = frozenPitchHigh = 0.0f;
        dragText = {};
        repaint();
    }

    void EnvelopeView::mouseDoubleClick (const MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        if (auto* id = curveParam (h))
        {
            setParam (id, 0.0f);   // droite
            repaint();
        }
        else if (h == Handle::none && isZoomed())
        {
            zoomToFit();
        }
    }

    void EnvelopeView::updatePeaks (const SampleData& sample, double from, double length, int columns) const
    {
        if (peaks.sample == &sample && peaks.from == from && peaks.length == length && peaks.columns == columns)
            return;
        const bool sameSample = peaks.sample == &sample;
        peaks.sample = &sample;
        peaks.from = from;
        peaks.length = length;
        peaks.columns = columns;
        peaks.mins.assign ((size_t) columns, 0.0f);
        peaks.maxs.assign ((size_t) columns, 0.0f);
        peaks.rms.assign ((size_t) columns, 0.0f);

        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        if (! sameSample)
        {
            float peak = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                peak = jmax (peak, b.getMagnitude (ch, 0, frames));
            peaks.displayGain = peak > 1.0e-4f ? jlimit (1.0f, 8.0f, 0.95f / peak) : 1.0f;   // un son calme remplit la vue
        }

        // Vrais minimum / maximum et RMS de chaque colonne de pixels (physiques)
        const double perColumn = length / columns;
        for (int c = 0; c < columns; ++c)
        {
            const int a = (int) (from + c * perColumn);
            const int to = jmin (frames, jmax (a + 1, (int) (from + (c + 1) * perColumn)));
            if (a >= frames)
                break;
            if (to <= 0)
                continue;
            const int lo0 = jmax (0, a);
            float lo = 1.0f, hi = -1.0f;
            double squares = 0.0;
            for (int ch = 0; ch < channels; ++ch)
            {
                const float* d = b.getReadPointer (ch);
                for (int i = lo0; i < to; ++i)
                {
                    lo = jmin (lo, d[i]);
                    hi = jmax (hi, d[i]);
                    squares += (double) d[i] * d[i];
                }
            }
            peaks.mins[(size_t) c] = lo * peaks.displayGain;
            peaks.maxs[(size_t) c] = hi * peaks.displayGain;
            peaks.rms[(size_t) c] = (float) std::sqrt (squares / jmax (1, (to - lo0) * channels)) * peaks.displayGain;
        }
    }

    void EnvelopeView::paintWave (Graphics& g, const Geometry& geo, const SampleData& sample, float scale) const
    {
        const auto accent = processor.getColour();
        const auto& area = geo.area;
        const float midY = area.getCentreY(), halfH = area.getHeight() * 0.5f;
        const int frames = sample.buffer.getNumSamples();
        auto heardGain = [&] (double pos) { return pos < geo.start ? 0.0f : envelopeAt (geo, geo.heardForSource (pos)); };

        const int columns = jmax (1, roundToInt (area.getWidth() * scale));
        if (geo.viewLength / columns >= 1.5)
        {
            updatePeaks (sample, geo.viewStart, geo.viewLength, columns);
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
                const float env = heardGain (geo.viewStart + (c + 0.5) * geo.viewLength / columns);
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

        // Tres zoome : la vraie courbe, echantillon par echantillon (avec ses points quand on voit chacun)
        updatePeaks (sample, 0.0, (double) frames, 1);   // gain d'affichage du son
        const auto& b = sample.buffer;
        const float gain = peaks.displayGain;
        g.setColour (Colours::white.withAlpha (0.12f));
        g.fillRect (area.getX(), midY, area.getWidth(), 1.0f);   // le zero
        Path raw, heard;
        const int first = jmax (0, (int) std::floor (geo.viewStart) - 1);
        const int last = jmin (frames - 1, (int) std::ceil (geo.viewStart + geo.viewLength) + 1);
        const bool dots = geo.xForSource (1.0) - geo.xForSource (0.0) > 6.0f;
        for (int i = first; i <= last; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                v += b.getSample (ch, i);
            v = jlimit (-1.0f, 1.0f, v / b.getNumChannels() * gain);
            const float x = geo.xForSource (i);
            const float yRaw = midY - v * halfH, yHeard = midY - v * heardGain (i) * halfH;
            if (i == first) { raw.startNewSubPath (x, yRaw); heard.startNewSubPath (x, yHeard); }
            else            { raw.lineTo (x, yRaw); heard.lineTo (x, yHeard); }
            if (dots)
            {
                g.setColour (accent);
                g.fillEllipse (x - 2.0f, yHeard - 2.0f, 4.0f, 4.0f);
            }
        }
        g.setColour (colours::cellOffAlt.brighter (0.3f));
        g.strokePath (raw, PathStrokeType (1.0f));
        g.setColour (accent);
        g.strokePath (heard, PathStrokeType (1.5f));
    }

    void EnvelopeView::paintHandles (Graphics& g, const Geometry& geo, std::initializer_list<Handle> points,
                                     std::initializer_list<Handle> curves) const
    {
        const auto accent = processor.getColour();
        for (auto h : points)
            if (isAvailable (geo, h))
            {
                const auto p = handlePosition (geo, h);
                const float r = hover == h || dragging == h ? handleRadius + 1.5f : handleRadius;
                g.setColour (colours::background);
                g.fillEllipse (Rectangle<float> (2 * r + 3.0f, 2 * r + 3.0f).withCentre (p));
                g.setColour (h == Handle::release || h == Handle::pitchTime ? colours::text : accent);
                g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (p));
            }
        for (auto h : curves)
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
    }

    void EnvelopeView::paintPitch (Graphics& g, const Geometry& geo) const
    {
        const auto accent = processor.getColour();
        const auto& area = geo.area;
        const auto s = processor.currentSettings();

        // Lignes des notes : chaque demi-ton si la place le permet, les Do plus marques, noms a gauche
        const float perSemitone = area.getHeight() / jmax (0.01f, geo.pitchHigh - geo.pitchLow);
        g.setFont (FontOptions (10.5f));
        for (int n = (int) std::ceil (geo.pitchLow); n <= (int) std::floor (geo.pitchHigh); ++n)
        {
            const bool isC = n % 12 == 0;
            if (! isC && perSemitone < 7.0f)
                continue;
            const float y = geo.yForNote ((float) n);
            g.setColour (Colours::white.withAlpha (isC ? 0.12f : 0.045f));
            g.fillRect (area.getX(), y, area.getWidth(), 1.0f);
            if (isC || perSemitone >= 13.0f)
            {
                g.setColour (colours::textDim.withAlpha (isC ? 0.9f : 0.55f));
                g.drawText (MidiMessage::getMidiNoteName (n, true, true, 3), Rectangle<float> (area.getX() + 3.0f, y - 12.0f, 40.0f, 11.0f),
                            Justification::centredLeft);
            }
        }

        // La note racine (ce que le sampler doit jouer quand on joue la racine), si elle est dans la vue
        if (geo.rootNote > geo.pitchLow && geo.rootNote < geo.pitchHigh)
        {
            const float y = geo.yForNote (geo.rootNote);
            const float dashes[] = { 6.0f, 4.0f };
            g.setColour (colours::text.withAlpha (0.35f));
            g.drawDashedLine (Line<float> (area.getX(), y, area.getRight(), y), dashes, 2, 1.0f);
            g.setColour (colours::textDim);
            g.drawText ("root " + MidiMessage::getMidiNoteName ((int) geo.rootNote, true, true, 3),
                        Rectangle<float> (area.getRight() - 64.0f, y - 13.0f, 60.0f, 12.0f), Justification::centredRight);
        }

        // Reperes depuis la hauteur de base : +-12, +-24, +-36 demi-tons (pour lire l'enveloppe de hauteur)
        g.setFont (FontOptions (10.0f));
        for (int k = -48; k <= 48; k += 12)
        {
            const float n = geo.basePitch + (float) k;
            if (k == 0 || n <= geo.pitchLow + 0.3f || n >= geo.pitchHigh - 0.3f)
                continue;
            const float y = geo.yForNote (n);
            const float dashes[] = { 2.0f, 4.0f };
            g.setColour (colours::text.withAlpha (0.16f));
            g.drawDashedLine (Line<float> (area.getX() + 44.0f, y, area.getRight(), y), dashes, 2, 1.0f);
            g.setColour (colours::textDim.withAlpha (0.8f));
            g.drawText ((k > 0 ? "+" : "") + String (k) + " st", Rectangle<float> (area.getRight() - 46.0f, y - 12.0f, 42.0f, 11.0f),
                        Justification::centredRight);
        }

        // Hauteur du sample : en gris celle du fichier, en couleur ce que joue la note racine (Transpose + enveloppe)
        const auto& points = pitchTrack();
        Path file, heard;
        bool fileOpen = false, heardOpen = false;
        double last = -1.0;
        const double gap = points.size() > 1 ? (points[1].position - points[0].position) * 2.5 : 1.0e9;
        for (auto& p : points)
        {
            const bool jump = last >= 0.0 && p.position - last > gap;
            last = p.position;
            if (p.note < 0.0f || jump)
            {
                fileOpen = heardOpen = false;
                if (p.note < 0.0f)
                    continue;
            }
            const float x = geo.xForSource (p.position);
            const float yFile = geo.yForNote (p.note);
            if (fileOpen) file.lineTo (x, yFile); else file.startNewSubPath (x, yFile);
            fileOpen = true;

            const double h = geo.heardForSource (p.position);
            if (p.position < geo.start || envelopeAt (geo, h) < 0.02f)
            {
                heardOpen = false;
                continue;
            }
            const float yHeard = geo.yForNote (p.note + s.transpose + voice.pitchSemitones (h));
            if (heardOpen) heard.lineTo (x, yHeard); else heard.startNewSubPath (x, yHeard);
            heardOpen = true;
        }
        g.setColour (colours::textDim.withAlpha (0.8f));
        g.strokePath (file, PathStrokeType (1.3f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (heard, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));

        // L'enveloppe de hauteur, autour de la hauteur entendue de base
        const float startX = jmax (area.getX(), geo.xForHeard (0.0));
        Path env;
        env.startNewSubPath (startX, geo.yForNote (geo.basePitch + voice.pitchSemitones (jmax (0.0, geo.heardAt (startX)))));
        for (float x = startX + 1.0f; x <= area.getRight(); x += 1.0f)
            env.lineTo (x, geo.yForNote (geo.basePitch + voice.pitchSemitones (jmax (0.0, geo.heardAt (x)))));
        g.setColour (colours::text.withAlpha (0.92f));
        g.strokePath (env, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        if (std::abs (s.pitchEnvSemitones) > 0.005f)
        {
            // L'ecart au depart de l'enveloppe, ecrit a cote de son point
            const float y = geo.yForNote (geo.basePitch + s.pitchEnvSemitones);
            g.setColour (colours::text);
            g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText ((s.pitchEnvSemitones > 0.0f ? "+" : "") + String (s.pitchEnvSemitones, 2) + " st",
                        Rectangle<float> (startX + 10.0f, jlimit (area.getY(), area.getBottom() - 14.0f, y - 18.0f), 80.0f, 14.0f),
                        Justification::centredLeft);
        }
        if (points.empty() || std::none_of (points.begin(), points.end(), [] (const PitchPoint& p) { return p.note >= 0.0f; }))
        {
            g.setColour (colours::textDim);
            g.setFont (FontOptions (13.0f));
            g.drawText (fr ("No clear pitch in this sound (noise, hit…)"), area.reduced (20.0f).withHeight (24.0f), Justification::centred);
        }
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

        {
            // Tout ce qui suit la forme d'onde reste dans la zone (zoom)
            Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (area.expanded (8.0f, 6.0f).toNearestInt().getIntersection (getLocalBounds().withTrimmedTop ((int) headerHeight)));

            // Grille des doubles croches (au tempo), a partir du debut du son
            const double sixteenth = 60.0 / jmax (1.0, processor.getBpm()) / 4.0 * geo.rate;
            if (geo.xForHeard (sixteenth) - geo.xForHeard (0.0) > 6.0f)
                for (int k = jmax (1, (int) std::floor (geo.heardAt (area.getX()) / sixteenth));; ++k)
                {
                    const float x = geo.xForHeard (k * sixteenth);
                    if (x > area.getRight())
                        break;
                    g.setColour (Colours::white.withAlpha (k % 4 == 0 ? 0.08f : 0.035f));
                    g.fillRect (x, area.getY(), 1.0f, area.getHeight());
                }

            {
                Graphics::ScopedSaveState waveClip (g);
                g.reduceClipRegion (area.toNearestInt());
            {
                // Le son joue : avec les reglages des parties tonale / bruit
                const auto played = processor.getPlayedSample();
                paintWave (g, geo, played != nullptr ? *played : *sample, scale);
            }

                // Avant le debut : en retrait
                const float startX = geo.xForSource (geo.start);
                if (startX > area.getX())
                {
                    g.setColour (colours::panel.withAlpha (0.55f));
                    g.fillRect (area.withRight (startX));
                }

                if (pitchView)
                {
                    // La forme d'onde en fond, la hauteur par-dessus
                    g.setColour (colours::panel.withAlpha (0.72f));
                    g.fillRect (area);
                    paintPitch (g, geo);
                }
                else
                {
                    // L'enveloppe de volume
                    Path curve;
                    const float from = jmax (startX, area.getX());
                    curve.startNewSubPath (from, startX >= area.getX() ? area.getBottom() : geo.yFor (envelopeAt (geo, geo.heardAt (from))));
                    const float step = 1.0f / scale;
                    for (float x = from; x <= area.getRight(); x += step)
                        curve.lineTo (x, geo.yFor (envelopeAt (geo, geo.heardAt (x))));
                    Path fill (curve);
                    fill.lineTo (area.getRight(), area.getBottom());
                    fill.lineTo (from, area.getBottom());
                    fill.closeSubPath();
                    g.setColour (accent.withAlpha (0.08f));
                    g.fillPath (fill);
                    g.setColour (colours::text.withAlpha (0.92f));
                    g.strokePath (curve, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
                }
            }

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
            if (pitchView)
                paintHandles (g, geo, { Handle::pitchAmount, Handle::pitchTime }, { Handle::pitchCurve });
            else
                paintHandles (g, geo, { Handle::attack, Handle::decay, Handle::release },
                              { Handle::attackCurve, Handle::decayCurve, Handle::releaseCurve });

            // Voix qui jouent
            g.setColour (colours::text);
            for (auto pos : processor.playPositions())
                if (pos >= geo.viewStart && pos < geo.viewStart + geo.viewLength)
                    g.fillRect (geo.xForSource (pos) - 0.5f, area.getY(), 1.5f, area.getHeight());
        }

        // Infos (a gauche des boutons)
        const auto s = processor.currentSettings();
        auto header = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        header.setRight (ampButton.getX() - 10);
        g.setFont (FontOptions (12.0f));
        g.setColour (colours::textDim);
        String left;
        if (pitchView)
        {
            const float pitch = processor.getDetectedPitch();
            left = fr ("Pitch of the sample: ") + (pitch >= 0.0f ? MidiMessage::getMidiNoteName (roundToInt (pitch), true, true, 3)
                                                                   + " " + (roundToInt ((pitch - (float) roundToInt (pitch)) * 100.0f) >= 0 ? "+" : "")
                                                                   + String (roundToInt ((pitch - (float) roundToInt (pitch)) * 100.0f)) + " ct"
                                                                 : String ("unknown"))
                 + fr ("  ·  grey: the file, colour: what the root note plays");
        }
        else
        {
            left = s.gate ? fr ("Gate: the end of the note (or of the length) starts the release (") + msText (s.releaseMs) + ")"
                          : fr ("One-shot: the length plays, then the release (") + msText (s.releaseMs) + ")";
        }
        const double heardMs = (geo.releaseEnd >= 0.0 ? jmin (geo.releaseEnd, geo.heardForSource (sample->buffer.getNumSamples()))
                                                      : geo.end) / geo.rate * 1000.0;
        String info = fr ("Heard ") + msText (heardMs) + fr ("  ·  ") + String (sample->lengthSeconds(), 2) + " s";
        if (isZoomed())
            info << fr ("  ·  ×") << String (geo.total / geo.viewLength, geo.total / geo.viewLength < 10.0 ? 1 : 0);
        const int infoWidth = GlyphArrangement::getStringWidthInt (Font (FontOptions (12.0f)), info) + 8;
        g.drawText (left, header.withTrimmedRight (infoWidth), Justification::centredLeft, true);
        g.drawText (info, header, Justification::centredRight);

        if (dragText.isNotEmpty())
        {
            g.setFont (FontOptions (13.0f, Font::bold));
            auto box = Rectangle<float> (jmin (area.getWidth() - 20.0f, 360.0f), 22.0f).withCentre ({ area.getCentreX(), area.getY() + 16.0f });
            g.setColour (colours::background.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (colours::text);
            g.drawText (dragText, box, Justification::centred);
        }
    }

    // ---------------------------------------------------------------- editeur

    SamplerEditor::SamplerEditor (SamplerProcessor& p)
        : AudioProcessorEditor (p), processor (p), envelope (p),
          keyboard (p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&look);

        title.setText ("DOVAKY SAMPLER", dontSendNotification);
        title.setFont (FontOptions (15.0f, Font::bold));
        title.setColour (Label::textColourId, colours::text);
        addAndMakeVisible (title);

        soundName.setFont (FontOptions (13.5f));
        soundName.setColour (Label::textColourId, colours::text);
        soundName.setMinimumHorizontalScale (0.6f);
        soundName.getFile = [this] { return processor.getSampleFile(); };
        addAndMakeVisible (soundName);
        position.setFont (FontOptions (11.0f));
        position.setColour (Label::textColourId, colours::textDim);
        position.setJustificationType (Justification::centredRight);
        addAndMakeVisible (position);
        status.setFont (FontOptions (11.0f));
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


        addAndMakeVisible (envelope);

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
                    if (auto* param = processor.apvts.getParameter (processor.pid (ids::lengthMs)))
                        param->setValueNotifyingHost (param->convertTo0to1 ((float) jlimit (5.0, 10000.0, g.end / g.rate * 1000.0)));
                }
                setChoice (ids::length, c);
            };
            addChildComponent (b);
            b.setVisible (lengthShown (c));
        }

        auto setupToggle = [this] (TextButton& b, const char* id, int index, const String& tip)
        {
            b.setTooltip (tip);
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.onClick = [this, id, index] { setChoice (id, index); };
            addAndMakeVisible (b);
        };
        setupToggle (oneShot, ids::mode, 0, "The sound plays its length then its release, whatever the MIDI note length");
        setupToggle (gate, ids::mode, 1, "The end of the MIDI note starts the release (or the end of the length, if it comes first)");
        setupToggle (mono, ids::voices, 0, "Each note cuts the previous one (like a Dovaky Beat track)");
        setupToggle (poly, ids::voices, 1, "Several notes at once (chords)");

        addKnob (ids::start, "Start", "Start of the sound in the sample (ms)");
        addKnob (ids::attack, "Attack", "Rise at the start of the note (ms)");
        addKnob (ids::decay, "Decay", "After the attack: fall to the sustain level (ms)");
        addKnob (ids::sustain, "Sustain", "Level held after the decay");
        addKnob (ids::lengthMs, "Free ms", "Length of the sound in milliseconds (switches Length to Free)");
        addKnob (ids::release, "Release", "Fade after the end of the length, or of the note in Gate (ms)");
        addKnob (ids::pitchEnv, "Pitch env", "Pitch at the start of the note, back to normal over the time (semitones; "
                                             "e.g. +12 for the drop of an 808, +24 short for the punch of a kick). Edit it in the Pitch view");
        addKnob (ids::pitchTime, "Pitch time", "Time for the pitch envelope to come back to the note (ms)");
        addKnob (ids::glide, "Glide", "Mono: a note played while the previous one is held slides to its pitch (ms; 0: off)");
        addKnob (ids::root, "Root", "Note that plays the sample at its own pitch");
        addKnob (ids::transpose, "Transpose", "Semitones");
        addKnob (ids::fine, "Fine", "Cents");
        addKnob (ids::volume, "Volume", "Volume (dB)");
        addKnob (ids::velocity, "Velocity", "How much of the volume follows the velocity");
        addKnob (ids::hpf, "Low cut", "High-pass filter: removes the lows under this frequency (follows the notes; left end: off)");
        addKnob (ids::hpfRes, "Res", "Resonance of the low cut");
        addKnob (ids::lpf, "High cut", "Low-pass filter: removes the highs above this frequency (follows the notes; right end: off)");
        addKnob (ids::lpfRes, "Res", "Resonance of the high cut");
        addKnob (ids::keyTrack, "Key", "How much the filter frequencies follow the notes (100 %: one octave up = twice the frequency, from the root note)");
        addKnob (ids::noise, "Noise", "White noise that follows the volume of the sound (e.g. more snap on a snare)");
        addKnob (ids::noiseColour, "Colour", "Colour of the noise: dark (left) or bright (right)");
        addKnob (ids::noiseBass, "Bass follow", "How much the lows of the sound count for the volume the noise follows "
                                         "(0 %: only above ~250 Hz, the noise follows the crack and not the body)");
        addKnob (ids::tonalLevel, "Tonal", "Volume of the tonal part (notes, resonances, the ring of a drum)");
        addKnob (ids::tonalLow, "Low", "Tonal part: lows (200 Hz)");
        addKnob (ids::tonalMid, "Mid", "Tonal part: mids (1.5 kHz)");
        addKnob (ids::tonalHigh, "High", "Tonal part: highs (6 kHz)");
        addKnob (ids::noiseLevel, "Noisy", "Volume of the noise part (breath, wires of a snare, clicks)");
        addKnob (ids::noiseLow, "Low", "Noise part: lows (200 Hz)");
        addKnob (ids::noiseMid, "Mid", "Noise part: mids (1.5 kHz)");
        addKnob (ids::noiseHigh, "High", "Noise part: highs (6 kHz)");
        setupToggle (preFilter, ids::noiseRoute, 0, "The noise goes through the filter");
        setupToggle (postFilter, ids::noiseRoute, 1, "The noise is added after the filter");
        preFilter.setConnectedEdges (Button::ConnectedOnRight);
        postFilter.setConnectedEdges (Button::ConnectedOnLeft);
        partsOn.setTooltip ("Split the sound into its tonal part and its noise part (computed when you switch it on), "
                            "each with its volume and EQ");
        partsOn.setColour (TextButton::textColourOnId, Colours::black);
        partsOn.onClick = [this] { setChoice (ids::parts, partsOn.getToggleState() ? 0 : 1); };
        addAndMakeVisible (partsOn);

        // Les deux sons : A et le layer B (joue par les memes notes)
        for (auto* b : { &layerA, &layerB })
        {
            b->setColour (TextButton::textColourOnId, Colours::black);
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        layerA.setTooltip ("Edit sound A");
        layerB.setTooltip ("Edit sound B (the layer, played by the same notes as A)");
        layerA.setConnectedEdges (Button::ConnectedOnRight);
        layerB.setConnectedEdges (Button::ConnectedOnLeft);
        layerA.onClick = [this] { switchLayer (0); };
        layerB.onClick = [this] { switchLayer (1); };
        layerOn.setTooltip ("Play sound B with A (a full second sampler: its own sound, envelope, filter, pitch...)");
        layerOn.setColour (TextButton::textColourOnId, Colours::black);
        layerOn.onClick = [this] { setLayerOn (! processor.isLayerOn()); };
        addAndMakeVisible (layerOn);

        knob (ids::lengthMs).slider.onDragStart = [this] { setChoice (ids::length, freeLengthChoice); };
        knob (ids::start).slider.onDragEnd = [this] { envelope.snapStartToZero(); };
        envelope.onViewChanged = [this] { resized(); repaint(); };   // potards de l'enveloppe affichee (Amp ou Pitch)

        tonalSolo.setTooltip ("Hear only the tonal part");
        noiseSolo.setTooltip ("Hear only the noise part");
        for (auto* b : { &tonalSolo, &noiseSolo })
        {
            b->setColour (TextButton::textColourOnId, Colours::black);
            addAndMakeVisible (*b);
        }
        tonalSolo.onClick = [this] { setChoice (ids::tonalSolo, tonalSolo.getToggleState() ? 0 : 1); };
        noiseSolo.onClick = [this] { setChoice (ids::noiseSolo, noiseSolo.getToggleState() ? 0 : 1); };

        // Sections repliables sous les potards : une a la fois, cachees par defaut
        const char* tabNames[] = { "FILTER", "NOISE", "TONAL / NOISE" };
        const char* tabTips[] = { "Low cut / high cut filter that follows the notes",
                                  "White noise that follows the volume of the sound",
                                  "Split the sound into its tonal part and its noise part" };
        for (int i = 0; i < (int) sectionTabs.size(); ++i)
        {
            auto& b = sectionTabs[(size_t) i];
            b.setButtonText (tabNames[i]);
            b.setTooltip (tabTips[i]);
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.onClick = [this, i] { showSection (processor.getShownSection() == i ? -1 : i); };
            addAndMakeVisible (b);
        }
        keysButton.setTooltip ("Show or hide the keyboard (a click on the curve also plays the root note)");
        keysButton.setColour (TextButton::textColourOnId, Colours::black);
        keysButton.onClick = [this] { showKeyboard (! processor.isKeyboardShown()); };
        addAndMakeVisible (keysButton);

        // Volumes de A et B, a regler en direct quel que soit le son edite
        auto setupVolume = [this] (Slider& sl, const String& id, std::unique_ptr<AudioProcessorValueTreeState::SliderAttachment>& attachment)
        {
            sl.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
            sl.setTextBoxStyle (Slider::NoTextBox, true, 0, 0);
            sl.setPopupDisplayEnabled (true, true, this);
            sl.setTextValueSuffix (" dB");
            sl.setName ("vol");   // arc depuis le debut (pas depuis le milieu)
            attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, id, sl);
            addAndMakeVisible (sl);
        };
        setupVolume (volumeA, paramId (ids::volume, 0), volumeAAttachment);
        setupVolume (volumeB, paramId (ids::volume, 1), volumeBAttachment);

        undoButton.onClick = [this] { undo(); };
        redoButton.onClick = [this] { redo(); };
        for (auto* b : { &undoButton, &redoButton })
            addAndMakeVisible (*b);

        keyboard.setAvailableRange (36, 96);   // C1 a C6, sans defilement
        keyboard.setScrollButtonsVisible (false);
        addAndMakeVisible (keyboard);

        processor.addChangeListener (this);
        // Un sampler tout neuf : un son tire au hasard, comme une piste de Dovaky Beat
        if (processor.getSample() == nullptr && processor.getSampleFile() == File())
            processor.randomSample();
        setSize (layout::width, idealHeight());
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
        k.slider.setTextBoxStyle (Slider::TextBoxBelow, false, knobWidth + 16, 14);
        k.slider.setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
        k.slider.setColour (Slider::textBoxTextColourId, colours::text);
        k.slider.setTooltip (String::fromUTF8 (tooltip));
        k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, processor.pid (id), k.slider);
        const String key (id);
        k.slider.setTextValueSuffix (key == ids::start || key == ids::attack || key == ids::decay || key == ids::lengthMs || key == ids::release
                                     || key == ids::pitchTime || key == ids::glide ? " ms"
                                     : key == ids::sustain || key == ids::velocity ? " %"
                                     : key == ids::hpfRes || key == ids::lpfRes || key == ids::keyTrack || key == ids::noise || key == ids::noiseBass ? " %"
                                     : key == ids::volume || key == ids::tonalLevel || key == ids::tonalLow || key == ids::tonalMid
                                       || key == ids::tonalHigh || key == ids::noiseLevel || key == ids::noiseLow || key == ids::noiseMid
                                       || key == ids::noiseHigh ? " dB"
                                     : key == ids::transpose || key == ids::pitchEnv ? " st" : key == ids::fine ? " ct" : "");
        k.label.setText (name, dontSendNotification);
        k.label.setJustificationType (Justification::centred);
        k.label.setFont (FontOptions (10.0f));
        k.label.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (k.slider);
        addAndMakeVisible (k.label);
    }

    void SamplerEditor::switchLayer (int layer)
    {
        processor.setEditLayer (layer);
        for (auto& [id, k] : knobs)
        {
            k.attachment.reset();
            k.attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (processor.apvts, processor.pid (id.toRawUTF8()), k.slider);
        }
        envelope.zoomToFit();
        applyColour();
        refreshBrowser();
        refreshControls();
        repaint();
    }

    void SamplerEditor::setLayerOn (bool on)
    {
        if (auto* param = processor.apvts.getParameter (ids::layer))
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (on ? 1.0f : 0.0f);
            param->endChangeGesture();
        }
        refreshControls();
    }

    void SamplerEditor::setChoice (const char* id, int index)
    {
        if (auto* param = processor.apvts.getParameter (processor.pid (id)))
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
        for (auto* b : { &oneShot, &gate, &mono, &poly, &rootOnC, &preFilter, &postFilter, &partsOn, &tonalSolo, &noiseSolo, &keysButton })
            b->setColour (TextButton::buttonOnColourId, colour);
        for (auto& b : sectionTabs)
            b.setColour (TextButton::buttonOnColourId, colour);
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
        envelope.refreshButtons();
        envelope.repaint();
    }

    void SamplerEditor::refreshControls()
    {
        const auto s = processor.currentSettings();
        oneShot.setToggleState (! s.gate, dontSendNotification);
        gate.setToggleState (s.gate, dontSendNotification);
        mono.setToggleState (! s.poly, dontSendNotification);
        poly.setToggleState (s.poly, dontSendNotification);
        const int choice = roundToInt (processor.apvts.getRawParameterValue (processor.pid (ids::length))->load());
        for (int c = 0; c < numLengthChoices; ++c)
            lengthButtons[(size_t) c].setToggleState (c == choice, dontSendNotification);
        knob (ids::lengthMs).slider.setAlpha (choice == freeLengthChoice ? 1.0f : 0.5f);
        knob (ids::glide).slider.setEnabled (! s.poly);   // le glide est pour le Mono
        preFilter.setToggleState (! s.noisePostFilter, dontSendNotification);
        postFilter.setToggleState (s.noisePostFilter, dontSendNotification);
        const auto parts = processor.partsFor (processor.getEditLayer());
        partsOn.setToggleState (parts.on, dontSendNotification);
        for (auto* id : { ids::tonalLevel, ids::tonalLow, ids::tonalMid, ids::tonalHigh, ids::noiseLevel, ids::noiseLow, ids::noiseMid, ids::noiseHigh })
            knob (id).slider.setAlpha (parts.on ? 1.0f : 0.45f);
        for (auto* id : { ids::noiseColour, ids::noiseBass })
            knob (id).slider.setAlpha (s.noiseLevel > 0.0f ? 1.0f : 0.45f);
        const int edited = processor.getEditLayer();
        layerA.setToggleState (edited == 0, dontSendNotification);
        layerB.setToggleState (edited == 1, dontSendNotification);
        layerOn.setToggleState (processor.isLayerOn(), dontSendNotification);
        layerA.setColour (TextButton::buttonOnColourId, processor.getLayerColour (0));
        layerB.setColour (TextButton::buttonOnColourId, processor.getLayerColour (1));
        layerOn.setColour (TextButton::buttonOnColourId, processor.getLayerColour (1));
        layerB.setAlpha (processor.isLayerOn() || edited == 1 ? 1.0f : 0.6f);
        volumeA.setColour (Slider::rotarySliderFillColourId, processor.getLayerColour (0));
        volumeB.setColour (Slider::rotarySliderFillColourId, processor.getLayerColour (1));
        volumeB.setAlpha (processor.isLayerOn() ? 1.0f : 0.5f);
        for (int l = 0; l < numLayers; ++l)
        {
            auto& sl = l == 0 ? volumeA : volumeB;
            const auto tip = "Volume of sound " + String (l == 0 ? "A: " : "B: ") + sl.getTextFromValue (sl.getValue())
                             + (l == 1 && ! processor.isLayerOn() ? String (" (Layer B is off)") : String());
            if (sl.getTooltip() != tip)
                sl.setTooltip (tip);
        }

        tonalSolo.setToggleState (parts.tonalSolo, dontSendNotification);
        noiseSolo.setToggleState (parts.noiseSolo, dontSendNotification);
        // Onglets des sections : l'ouverte en couleur, un point quand la section change le son
        const bool used[] = { s.hpfOn() || s.lpfOn(), s.noiseLevel > 0.0f, parts.on };
        const char* names[] = { "FILTER", "NOISE", "TONAL / NOISE" };
        for (int i = 0; i < (int) sectionTabs.size(); ++i)
        {
            auto& b = sectionTabs[(size_t) i];
            b.setToggleState (processor.getShownSection() == i, dontSendNotification);
            const auto text = String (names[i]) + (used[i] ? String::fromUTF8 (" \u2022") : String());
            if (b.getButtonText() != text)
                b.setButtonText (text);
        }
        keysButton.setToggleState (processor.isKeyboardShown(), dontSendNotification);
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());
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
            g.fillRoundedRectangle (group.area.toFloat(), 6.0f);
            g.setColour (colours::textDim);
            g.setFont (FontOptions (10.5f, Font::bold));
            g.drawText (group.title, group.area.reduced (8, 3).removeFromTop (group.titleHeight), Justification::centredLeft);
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

    void SamplerEditor::layoutKnobs (Rectangle<int>& row, const String& groupTitle, std::initializer_list<const char*> knobIds,
                                     int extraWidth, int width)
    {
        auto group = row.removeFromLeft ((int) knobIds.size() * width + 8 + extraWidth);
        knobGroups.push_back ({ group, groupTitle });
        auto inner = group.reduced (4, 4);
        inner.removeFromTop (16);   // titre du groupe
        inner = inner.withSizeKeepingCentre (inner.getWidth(), jmin (inner.getHeight(), 14 + width + 18));
        for (auto* id : knobIds)
        {
            auto cell = inner.removeFromLeft (width);
            auto& k = knob (id);
            k.label.setBounds (cell.removeFromTop (14));
            k.slider.setBounds (cell);
        }
        row.removeFromLeft (8);
    }


    //==============================================================================
    Font SamplerLook::getTextButtonFont (TextButton&, int buttonHeight)
    {
        return Font (FontOptions (jmin (12.5f, (float) buttonHeight * 0.5f), Font::bold));
    }

    Font SamplerLook::getComboBoxFont (ComboBox&) { return Font (FontOptions (12.5f)); }

    Label* SamplerLook::createSliderTextBox (Slider& slider)
    {
        auto* label = DovakyLook::createSliderTextBox (slider);
        label->setFont (Font (FontOptions (11.0f)));
        return label;
    }

    //==============================================================================
    void SamplerEditor::undo()
    {
        processor.undo();
        refreshBrowser();
        refreshControls();
    }

    void SamplerEditor::redo()
    {
        processor.redo();
        refreshBrowser();
        refreshControls();
    }

    bool SamplerEditor::keyPressed (const KeyPress& key)
    {
        if (key == KeyPress ('z', ModifierKeys::commandModifier, 0))
        {
            undo();
            return true;
        }
        if (key == KeyPress ('z', ModifierKeys::commandModifier | ModifierKeys::shiftModifier, 0)
            || key == KeyPress ('y', ModifierKeys::commandModifier, 0))
        {
            redo();
            return true;
        }
        return false;
    }

    int SamplerEditor::idealHeight() const
    {
        using namespace layout;
        int h = margin + 3 + row1 + 6 + row2 + gap + curveHeight + gap + mainBlock + gap + sectionBar + margin;
        if (processor.getShownSection() >= 0)
            h += gap + panel;
        if (processor.isKeyboardShown())
            h += gap + keys;
        return h;
    }

    void SamplerEditor::showSection (int section)
    {
        processor.setShownSection (section);
        setSize (getWidth(), idealHeight());
        resized();
        refreshControls();
        repaint();
    }

    void SamplerEditor::showKeyboard (bool on)
    {
        processor.setKeyboardShown (on);
        setSize (getWidth(), idealHeight());
        resized();
        refreshControls();
    }

    void SamplerEditor::resized()
    {
        using namespace layout;
        knobGroups.clear();
        auto r = getLocalBounds().reduced (margin);
        r.removeFromTop (3);

        // Ligne 1 : nom du plugin, sons A / B avec leur volume, son (a glisser), position, annuler / retablir
        auto top = r.removeFromTop (row1);
        title.setBounds (top.removeFromLeft (140));
        layerA.setBounds (top.removeFromLeft (26).reduced (0, 3));
        volumeA.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        top.removeFromLeft (6);
        layerB.setBounds (top.removeFromLeft (26).reduced (0, 3));
        volumeB.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        top.removeFromLeft (6);
        layerOn.setBounds (top.removeFromLeft (60).reduced (0, 3));
        top.removeFromLeft (14);
        redoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        undoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (6);
        position.setBounds (top.removeFromRight (60));
        soundName.setBounds (top);
        r.removeFromTop (6);

        // Ligne 2 : choix du son, comme une piste de Dovaky Beat
        auto browse = r.removeFromTop (row2);
        category.setBounds (browse.removeFromLeft (108));
        browse.removeFromLeft (6);
        rootOnC.setBounds (browse.removeFromRight (52).reduced (0, 1));
        browse.removeFromRight (8);
        recent.setBounds (browse.removeFromRight (108));
        browse.removeFromRight (10);
        for (auto* b : { &favouritesButton, &star, &filterButton, &similar, &samePack })
            b->setBounds (browse.removeFromRight (27).withSizeKeepingCentre (26, 26));
        browse.removeFromRight (10);
        for (auto* b : { &play, &dice, &next, &prev })
            b->setBounds (browse.removeFromRight (27).withSizeKeepingCentre (26, 26));
        browse.removeFromRight (8);
        style.setBounds (browse);
        r.removeFromTop (gap);

        envelope.setBounds (r.removeFromTop (curveHeight));
        r.removeFromTop (gap);

        // Bloc de l'enveloppe : durees, mode, voix et potards de l'enveloppe affichee (Amp ou Pitch)
        const bool pitch = envelope.isPitchView();
        for (auto* id : { ids::start, ids::attack, ids::decay, ids::sustain, ids::lengthMs, ids::release })
        {
            knob (id).slider.setVisible (! pitch);
            knob (id).label.setVisible (! pitch);
        }
        for (auto* id : { ids::pitchEnv, ids::pitchTime })
        {
            knob (id).slider.setVisible (pitch);
            knob (id).label.setVisible (pitch);
        }
        auto main = r.removeFromTop (mainBlock);
        {
            auto group = main.removeFromLeft (452);
            main.removeFromLeft (8);
            knobGroups.push_back ({ group, pitch ? "PITCH ENVELOPE" : "AMP ENVELOPE", 26 });
            auto inner = group.reduced (8, 5);
            auto header = inner.removeFromTop (22);
            poly.setBounds (header.removeFromRight (46));
            mono.setBounds (header.removeFromRight (46));
            header.removeFromRight (8);
            gate.setBounds (header.removeFromRight (46));
            oneShot.setBounds (header.removeFromRight (66));
            inner.removeFromTop (5);
            auto lengthsRow = inner.removeFromTop (22);
            for (int c = 0; c < numLengthChoices; ++c)
            {
                if (! lengthShown (c))
                    continue;
                if (c == fullLengthChoice)
                    lengthsRow.removeFromLeft (8);
                lengthButtons[(size_t) c].setBounds (lengthsRow.removeFromLeft (c >= fullLengthChoice ? 48 : 44));
                lengthsRow.removeFromLeft (4);
            }
            inner.removeFromTop (4);
            const auto ampIds = { ids::start, ids::attack, ids::decay, ids::sustain, ids::lengthMs, ids::release };
            const auto pitchIds = { ids::pitchEnv, ids::pitchTime };
            for (auto* id : pitch ? pitchIds : ampIds)
            {
                auto cell = inner.removeFromLeft (72);
                auto& k = knob (id);
                k.label.setBounds (cell.removeFromTop (13));
                k.slider.setBounds (cell);
            }
        }
        const int cell = (main.getWidth() - 8 - 16) / 6;
        layoutKnobs (main, "TUNING", { ids::root, ids::transpose, ids::fine, ids::glide }, 0, cell);
        layoutKnobs (main, "LEVEL", { ids::volume, ids::velocity }, 0, cell);
        r.removeFromTop (gap);

        // Barre des sections (repliables), messages et clavier
        auto bar = r.removeFromTop (sectionBar);
        for (auto& b : sectionTabs)
        {
            b.setBounds (bar.removeFromLeft (b.getButtonText().length() > 8 ? 128 : 92).reduced (0, 1));
            bar.removeFromLeft (6);
        }
        keysButton.setBounds (bar.removeFromRight (60).reduced (0, 1));
        bar.removeFromRight (10);
        status.setBounds (bar);

        // La section ouverte : plus de place, potards plus espaces
        const int shown = processor.getShownSection();
        auto setVisible = [this] (std::initializer_list<const char*> knobIds, bool on)
        {
            for (auto* id : knobIds)
            {
                knob (id).slider.setVisible (on);
                knob (id).label.setVisible (on);
            }
        };
        const std::initializer_list<const char*> filterIds { ids::hpf, ids::hpfRes, ids::lpf, ids::lpfRes, ids::keyTrack },
            noiseIds { ids::noise, ids::noiseColour, ids::noiseBass },
            partsIds { ids::tonalLevel, ids::tonalLow, ids::tonalMid, ids::tonalHigh, ids::noiseLevel, ids::noiseLow, ids::noiseMid, ids::noiseHigh };
        setVisible (filterIds, shown == SamplerProcessor::filterSection);
        setVisible (noiseIds, shown == SamplerProcessor::noiseSection);
        setVisible (partsIds, shown == SamplerProcessor::partsSection);
        for (auto* b : { &preFilter, &postFilter })
            b->setVisible (shown == SamplerProcessor::noiseSection);
        for (auto* b : { &partsOn, &tonalSolo, &noiseSolo })
            b->setVisible (shown == SamplerProcessor::partsSection);

        auto headerOf = [this] { return knobGroups.back().area.reduced (6, 3).removeFromTop (16); };
        if (shown >= 0)
        {
            r.removeFromTop (gap);
            auto panelRow = r.removeFromTop (panel);
            constexpr int wide = 80, space = 12;
            if (shown == SamplerProcessor::filterSection)
            {
                layoutKnobs (panelRow, "LOW CUT", { ids::hpf, ids::hpfRes }, 0, wide);
                panelRow.removeFromLeft (space);
                layoutKnobs (panelRow, "HIGH CUT", { ids::lpf, ids::lpfRes }, 0, wide);
                panelRow.removeFromLeft (space);
                layoutKnobs (panelRow, "KEY TRACKING", { ids::keyTrack }, 30, wide);
            }
            else if (shown == SamplerProcessor::noiseSection)
            {
                layoutKnobs (panelRow, "NOISE", { ids::noise, ids::noiseColour, ids::noiseBass }, 40, wide);
                auto header = headerOf();
                postFilter.setBounds (header.removeFromRight (42));
                preFilter.setBounds (header.removeFromRight (38));
            }
            else
            {
                layoutKnobs (panelRow, "SPLIT", {}, 64, wide);
                partsOn.setBounds (knobGroups.back().area.withSizeKeepingCentre (52, 26));
                panelRow.removeFromLeft (space);
                layoutKnobs (panelRow, "TONAL", { ids::tonalLevel, ids::tonalLow, ids::tonalMid, ids::tonalHigh }, 0, wide);
                tonalSolo.setBounds (headerOf().removeFromRight (44));
                panelRow.removeFromLeft (space);
                layoutKnobs (panelRow, "NOISE", { ids::noiseLevel, ids::noiseLow, ids::noiseMid, ids::noiseHigh }, 0, wide);
                noiseSolo.setBounds (headerOf().removeFromRight (44));
            }
        }

        keyboard.setVisible (processor.isKeyboardShown());
        if (processor.isKeyboardShown())
        {
            r.removeFromTop (gap);
            keyboard.setBounds (r.removeFromTop (keys));
            keyboard.setKeyWidth (jmax (10.0f, (float) keyboard.getWidth() / 36.0f));   // 36 touches blanches : C1 a C6
        }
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
