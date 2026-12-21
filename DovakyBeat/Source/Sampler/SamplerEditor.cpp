#include "SamplerEditor.h"
#include "../SampleClassifier.h"

namespace dovaky::sampler
{
    using namespace juce;

    namespace
    {
        constexpr int knobWidth = 60;
        /** Durees proposees par le sampler (1/8T, 1/8. et 1 bar restent possibles via Dovaky Beat, sans bouton ;
            la duree libre se regle en tirant la fin sur la courbe). */
        bool lengthShown (int choice) { return choice != 2 && choice != 4 && choice != 7 && choice != freeLengthChoice; }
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
        // Bloc de la courbe (forme d'onde + potards dessous), puis les onglets a gauche et le jeu (duree, mode, voix) a droite
        constexpr int width = 720, margin = 12, row1 = 30, row2 = 28, curveHeight = 190, controls = 68, bottom = 138,
                      playWidth = 262, gap = 8, cell = 56;
        constexpr int height = margin + 3 + row1 + 6 + row2 + gap + curveHeight + controls + 8 + gap + bottom + margin;
    }

        String curveText (float value)
        {
            const int v = roundToInt (value);
            return v == 0 ? String ("straight") : (v > 0 ? "+" : "") + String (v);
        }

        bool isCurve (EnvelopeView::Handle h)
        {
            return h.kind == EnvelopeView::Kind::segment || h.kind == EnvelopeView::Kind::releaseCurve;
        }

        String percentText (float v) { return String (roundToInt (v * 100.0f)) + " %"; }

        String semitoneText (float v)
        {
            const bool whole = std::abs (v - std::round (v)) < 0.005f;
            return (v > 0.0f ? "+" : "") + String (v, whole ? 0 : 2) + " st";
        }

        /** Les parametres que les lignes et le release reglent (un geste chacun pour l'hote). */
        const std::array<const char*, 5> lineParams { ids::start, ids::length, ids::lengthMs, ids::release, ids::releaseCurve };
    }

    // ---------------------------------------------------------------- forme d'onde + enveloppes

    EnvelopeView::EnvelopeView (SamplerProcessor& p) : processor (p)
    {
        setTooltip (fr ("Double-click: add a point (on a point: remove it)  ·  drag a diamond: curve  ·  right-click: loop, shapes  ·  "
                        "Shift: tempo grid  ·  wheel: zoom"));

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
        fitButton.setTooltip ("Zoom out: the whole sound");
        fitButton.onClick = [this] { zoomToFit(); };
        ampButton.setTooltip (fr ("Volume envelope: draw it with points (double-click), curve its segments, loop it"));
        pitchButton.setTooltip (fr ("Pitch: the pitch of the sample over time (grey), what the root note plays (colour) "
                                    "and the pitch envelope (white: points like the volume)"));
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
        for (auto* b : { &zeroSnap, &ampButton, &pitchButton, &fitButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        fitButton.setVisible (false);
        refreshButtons();
    }

    void EnvelopeView::resized()
    {
        auto top = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        zeroSnap.setBounds (top.removeFromRight (44));
        top.removeFromRight (6);
        fitButton.setBounds (top.removeFromRight (34));
        ampButton.setBounds (top.removeFromLeft (44));
        pitchButton.setBounds (top.removeFromLeft (50));
    }

    void EnvelopeView::setPitchView (bool on)
    {
        pitchView = on;
        selectedPoint = -1;
        ampButton.setToggleState (! on, dontSendNotification);
        pitchButton.setToggleState (on, dontSendNotification);
        hover = {};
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
            return warp.back() + (heard - warpLength) * tailSpeed;
        const double f = heard / warpLength * (double) (warp.size() - 1);
        const auto i = juce::jmin (warp.size() - 2, (size_t) f);
        return warp[i] + (warp[i + 1] - warp[i]) * (f - (double) i);
    }

    double EnvelopeView::Geometry::unwarped (double w) const
    {
        if (warp.size() < 2 || w <= 0.0)
            return w;
        if (w >= warp.back())
            return warpLength + (w - warp.back()) / juce::jmax (1.0e-6, tailSpeed);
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
            fitButton.setVisible (false);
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

    Envelope EnvelopeView::shownEnvelope() const { return processor.getEnvelope (shownKind()); }

    void EnvelopeView::setShown (const Envelope& e)
    {
        processor.setEnvelope (shownKind(), e);
        repaint();
        if (onEnvelopeChanged != nullptr)
            onEnvelopeChanged();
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
        if (voice.pitchMoves)
        {
            // Temps "a vitesse normale" sous l'enveloppe de hauteur (somme des vitesses), jusqu'a la fin du sample
            const double needed = juce::jmax (1.0, (frames - g.start) / g.increment);
            const auto& env = voice.pitch;
            const double envEnd = env.hasLoop() ? 1.0e18 : juce::jmax (1.0, env.endMs() * voice.samplesPerMs);
            const double horizon = juce::jmin (envEnd, needed * 16.0 + 1.0);   // -48 st : 16 fois plus lent
            constexpr int maxSteps = 4096;
            const double step = juce::jmax (juce::jmax (1.0, g.rate * 0.0005), horizon / maxSteps);
            auto speed = [&] (double at) { return std::exp2 ((double) voice.pitchSemitones (at) / 12.0); };
            g.warp.reserve ((size_t) maxSteps + 2);
            g.warp.push_back (0.0);
            double heard = 0.0, w = 0.0, a = speed (0.0);
            while (heard < horizon && w < needed && (int) g.warp.size() <= maxSteps)
            {
                const double b = speed (heard + step);
                w += 0.5 * (a + b) * step;
                heard += step;
                a = b;
                g.warp.push_back (w);
            }
            g.warpLength = heard;
            g.tailSpeed = env.hasLoop() ? a : std::exp2 ((double) env.last().value / 12.0);
        }
        const double remaining = juce::jmax (1.0, g.heardForSource (frames));
        g.hasLength = voice.shape.length >= 0;
        g.end = g.hasLength ? (double) voice.shape.length : remaining;

        // Le release part de la fin de la duree ; Gate : la duree est la note (comme une note MIDI de Dovaky Beat)
        if (g.hasLength)
            g.releaseStart = g.end;
        if (s.gate)
        {
            g.noteOff = g.end;
            g.releaseStart = g.end;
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
            lo = juce::jmin (lo, g.basePitch);
            hi = juce::jmax (hi, g.basePitch);
            for (int i = 0; i < s.pitch.count; ++i)
            {
                lo = juce::jmin (lo, g.basePitch + s.pitch[i].value);
                hi = juce::jmax (hi, g.basePitch + s.pitch[i].value);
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

    float EnvelopeView::yForValue (const Geometry& g, float value) const
    {
        return pitchView ? g.yForNote (g.basePitch + value) : g.yFor (value);
    }

    float EnvelopeView::valueAtY (const Geometry& g, float y) const
    {
        if (pitchView)
            return juce::jlimit (-SamplerProcessor::maxPitchEnv, SamplerProcessor::maxPitchEnv, g.noteAt (y) - g.basePitch);
        return g.gainAt (y);
    }

    bool EnvelopeView::isAvailable (const Geometry& g, Handle h) const
    {
        if (voice.sample == nullptr)
            return false;
        auto wide = [&] (double from, double to) { return g.xForHeard (to) - g.xForHeard (from) > 18.0f; };
        switch (h.kind)
        {
            case Kind::start:
            case Kind::end:          return true;
            case Kind::release:      return ! pitchView && g.releaseStart >= 0.0;
            case Kind::releaseCurve: return ! pitchView && g.releaseStart >= 0.0 && wide (g.releaseStart, g.releaseEnd);
            case Kind::point:        return h.index >= 0 && h.index < shownEnvelope().count;
            case Kind::segment:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index + 1 >= env.count)
                    return false;
                const auto& a = env[h.index];
                const auto& b = env[h.index + 1];
                return a.type != Envelope::Type::step && std::abs (a.value - b.value) > (pitchView ? 0.05f : 0.01f)
                    && wide (g.heardForMs (a.ms), g.heardForMs (b.ms));
            }
            case Kind::none:
            default:                 return false;
        }
    }

    Point<float> EnvelopeView::handlePosition (const Geometry& g, Handle h) const
    {
        auto onCurve = [&] (double heard) { return Point<float> (g.xForHeard (heard), g.yFor (envelopeAt (g, heard))); };
        switch (h.kind)
        {
            case Kind::start:        return { g.xForSource (g.start), g.area.getBottom() - 9.0f };
            case Kind::end:
                // Gate : le note off est un point sur la courbe, la ou le release commence ; One-shot : la ligne de fin
                return g.noteOff >= 0.0 && ! pitchView ? onCurve (juce::jmax (0.0, g.end - 1.0))
                                                      : Point<float> (g.xForHeard (g.end), g.area.getBottom() - 9.0f);
            case Kind::release:      return { g.xForHeard (g.releaseEnd), g.area.getBottom() };
            case Kind::releaseCurve: return onCurve ((g.releaseStart + g.releaseEnd) * 0.5);
            case Kind::point:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    return {};
                return { g.xForHeard (g.heardForMs (env[h.index].ms)), yForValue (g, env[h.index].value) };
            }
            case Kind::segment:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index + 1 >= env.count)
                    return {};
                const double mid = g.heardForMs ((env[h.index].ms + env[h.index + 1].ms) * 0.5);
                return { g.xForHeard (mid), yForValue (g, env.valueAt (mid, g.rate * 0.001)) };
            }
            case Kind::none:
            default:                 return {};
        }
    }

    EnvelopeView::Handle EnvelopeView::handleAt (Point<float> p) const
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr || ! g.area.expanded (8.0f).contains (p))
            return {};
        // Le plus proche des points et losanges (enveloppe, release, note off), puis les lignes (debut, fin)
        const auto env = shownEnvelope();
        const bool gateMode = g.noteOff >= 0.0 && ! pitchView;
        Handle best;
        float bestDistance = pointGrab;
        auto consider = [&] (Handle h)
        {
            if (! isAvailable (g, h))
                return;
            const float d = handlePosition (g, h).getDistanceFrom (p);
            if (d <= bestDistance)
            {
                best = h;
                bestDistance = d;
            }
        };
        for (int i = 0; i < env.count; ++i)
        {
            consider (Handle::point (i));
            consider (Handle::segment (i));
        }
        consider (handle (Kind::release));
        consider (handle (Kind::releaseCurve));
        if (gateMode)
            consider (handle (Kind::end));
        if (best.kind != Kind::none)
            return best;
        for (auto k : { Kind::start, Kind::end })
            if ((k != Kind::end || ! gateMode) && std::abs (handlePosition (g, handle (k)).x - p.x) <= lineGrab
                && g.area.expanded (0.0f, 6.0f).contains (p))
                return handle (k);
        return {};
    }

    String EnvelopeView::describe (Handle h) const
    {
        switch (h.kind)
        {
            case Kind::start:   return "Start " + msText (param (ids::start)) + (processor.isZeroSnap() ? fr ("  (snap)") : String());
            case Kind::end:
            {
                const int choice = roundToInt (param (ids::length));
                return (param (ids::mode) > 0.5f ? "Note off " : "Length ") + (choice == freeLengthChoice ? msText (param (ids::lengthMs)) : String::fromUTF8 (lengthChoiceName (choice)))
                       + fr ("   (Shift: note values)");
            }
            case Kind::release:      return "Release " + msText (param (ids::release));
            case Kind::releaseCurve: return "Release curve " + curveText (param (ids::releaseCurve));
            case Kind::point:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    return {};
                const auto& pt = env[h.index];
                return "Point " + String (h.index + 1) + " " + Envelope::typeName (pt.type) + fr ("  ·  ") + msText (pt.ms) + fr ("  ·  ")
                       + (pitchView ? semitoneText (pt.value) : percentText (pt.value)) + fr ("   (Shift: grid)");
            }
            case Kind::segment:
            {
                const auto env = shownEnvelope();
                return h.index >= 0 && h.index < env.count ? "Curve " + curveText (env[h.index].curve * 100.0f) : String();
            }
            case Kind::none:
            default:            return {};
        }
    }

    double EnvelopeView::snapSource (double sourcePos) const
    {
        const auto sample = processor.getSample();
        if (! processor.isZeroSnap() || sample == nullptr)
            return sourcePos;
        return nearestZeroCrossing (*sample, sourcePos, zeroSnapReachMs * 0.001 * sample->sampleRate);
    }

    double EnvelopeView::snapHeardToGrid (const Geometry& g, double heard) const
    {
        // La grille dessinee : les doubles croches au tempo
        const double sixteenth = 60.0 / jmax (1.0, processor.getBpm()) / 4.0 * g.rate;
        return jmax (0.0, std::round (heard / sixteenth) * sixteenth);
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
        switch (h.kind)
        {
            case Kind::start:
                setParam (ids::start, toMs (juce::jmax (0.0, snapSource (juce::jmax (0.0, g.sourceAt (p.x))))));
                break;
            case Kind::end:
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
            case Kind::release:
                setParam (ids::release, juce::jmax (1.0f, toMs (heard - g.releaseStart)));
                break;
            case Kind::releaseCurve:
            {
                // Vers le haut : la courbe se bombe (reste haut plus longtemps)
                const float centre = handlePosition (g, h).y;
                setParam (ids::releaseCurve, juce::jlimit (-100.0f, 100.0f, param (ids::releaseCurve) + (centre - p.y) * 0.9f));
                break;
            }
            case Kind::point:
            {
                auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    break;
                auto& pt = env[h.index];
                if (h.index > 0)
                {
                    // Le temps reste entre les points voisins ; le premier point reste au debut de la note
                    const double at = snap ? snapHeardToGrid (g, juce::jmax (0.0, heard)) : juce::jmax (0.0, heard);
                    const double next = h.index + 1 < env.count ? env[h.index + 1].ms : 600000.0;
                    pt.ms = juce::jlimit (env[h.index - 1].ms, next, g.msForHeard (at));
                }
                float v = valueAtY (g, p.y);
                if (snap && pitchView)
                    v = std::round (v);
                pt.value = v;
                setShown (env);
                break;
            }
            case Kind::segment:
            {
                auto env = shownEnvelope();
                if (h.index < 0 || h.index + 1 >= env.count)
                    break;
                const float centre = handlePosition (g, h).y;
                env[h.index].curve = juce::jlimit (-1.0f, 1.0f, env[h.index].curve + (centre - p.y) * 0.009f);
                setShown (env);
                break;
            }
            case Kind::none:
            default:
                break;
        }
        dragText = describe (h);
        repaint();
    }

    int EnvelopeView::addPoint (Point<float> p, bool snap)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return -1;
        auto env = shownEnvelope();
        const double heard = juce::jmax (0.0, g.heardAt (p.x));
        const double at = snap ? snapHeardToGrid (g, heard) : heard;
        float v = valueAtY (g, p.y);
        if (snap && pitchView)
            v = std::round (v);
        const int index = env.insert (g.msForHeard (at), v, newPointType);
        if (index < 0)
        {
            dragText = "No more room: " + String (Envelope::maxPoints) + " points at most";
            repaint();
            return -1;
        }
        selectedPoint = index;
        setShown (env);
        dragText = describe (Handle::point (index));
        return index;
    }

    void EnvelopeView::removePoint (int index)
    {
        auto env = shownEnvelope();
        if (index <= 0 || index >= env.count)
            return;
        env.remove (index);
        selectedPoint = -1;
        setShown (env);
    }

    int EnvelopeView::getSelectedPoint() const
    {
        return selectedPoint >= 0 && selectedPoint < shownEnvelope().count ? selectedPoint : -1;
    }

    Envelope::Type EnvelopeView::shownPointType() const
    {
        const auto env = shownEnvelope();
        return selectedPoint >= 0 && selectedPoint < env.count ? env[selectedPoint].type : newPointType;
    }

    void EnvelopeView::setPointTypeOf (int index, Envelope::Type type)
    {
        auto env = shownEnvelope();
        if (index < 0 || index >= env.count)
            return;
        env[index].type = type;
        setShown (env);
    }

    void EnvelopeView::setPointType (Envelope::Type type)
    {
        newPointType = type;
        if (const int i = getSelectedPoint(); i >= 0)
            setPointTypeOf (i, type);
        else if (onEnvelopeChanged != nullptr)
            onEnvelopeChanged();
        repaint();
    }

    void EnvelopeView::setLoop (int fromPoint)
    {
        auto env = shownEnvelope();
        if (fromPoint < 0 || env.count < 2)
            env.loop = false;
        else
        {
            env.loop = true;
            env.loopStart = juce::jlimit (0, env.count - 2, fromPoint);
        }
        setShown (env);
    }

    void EnvelopeView::toggleLoop()
    {
        const auto env = shownEnvelope();
        setLoop (env.loop ? -1 : env.loopStart);
    }

    bool EnvelopeView::isLooping() const { return shownEnvelope().hasLoop(); }

    juce::StringArray EnvelopeView::shapeNames() const
    {
        if (pitchView)
            return { "Flat", "808 drop", "Kick punch", "Rise +12", "Vibrato", "Wobble 1/8" };
        return { "Flat", "Pluck", "Swell", "Decay 1/4", "Gate 1/16", "Sidechain 1/4", "Trance gate 1/16" };
    }

    void EnvelopeView::applyShape (int index)
    {
        const double quarter = 60000.0 / jmax (1.0, processor.getBpm()), sixteenth = quarter / 4.0;
        Envelope e;
        e.count = 0;
        auto add = [&e] (double ms, float value, float curve = 0.0f, Envelope::Type type = Envelope::Type::sharp)
        {
            if (e.count > 0 && std::abs (e[e.count - 1].ms - ms) < 1.0e-9 && std::abs (e[e.count - 1].value - value) < 1.0e-6f)
                return;   // le meme point
            if (e.count < Envelope::maxPoints)
                e[e.count++] = { ms, value, curve, type };
        };
        constexpr auto smooth = Envelope::Type::smooth;
        auto loopFrom = [&e] (int i) { e.loop = true; e.loopStart = i; };
        if (pitchView)
        {
            switch (index)
            {
                case 1:  add (0.0, 12.0f, -0.5f); add (150.0, 0.0f); break;                       // 808 drop
                case 2:  add (0.0, 24.0f, -0.7f); add (35.0, 0.0f); break;                        // kick punch
                case 3:  add (0.0, 0.0f, -0.3f); add (1000.0, 12.0f); break;                      // rise
                case 4:                                                                             // vibrato (apres 250 ms)
                {
                    const double period = 170.0;
                    add (0.0, 0.0f); add (250.0, 0.0f, 0.0f, smooth); add (250.0 + period * 0.25, 0.35f, 0.0f, smooth);
                    add (250.0 + period * 0.75, -0.35f, 0.0f, smooth); add (250.0 + period, 0.0f, 0.0f, smooth);
                    loopFrom (1);
                    break;
                }
                case 5:                                                                             // wobble
                    add (0.0, 0.0f, 0.0f, smooth); add (quarter * 0.25, -5.0f, 0.0f, smooth); add (quarter * 0.5, 0.0f, 0.0f, smooth);
                    loopFrom (0);
                    break;
                default: add (0.0, 0.0f); break;
            }
        }
        else
        {
            switch (index)
            {
                case 1:  add (0.0, 0.0f); add (2.0, 1.0f, -0.7f); add (350.0, 0.0f); break;         // pluck
                case 2:  add (0.0, 0.0f, 0.0f, smooth); add (700.0, 1.0f, 0.0f, smooth); break;   // swell
                case 3:  add (0.0, 1.0f, -0.3f); add (quarter, 0.0f); break;                       // decay sur une noire
                case 4:                                                                             // gate : une double sur deux
                    add (0.0, 0.0f); add (1.5, 1.0f); add (sixteenth - 1.5, 1.0f); add (sixteenth, 0.0f); add (2.0 * sixteenth, 0.0f);
                    loopFrom (0);
                    break;
                case 5:                                                                             // sidechain a la noire
                    add (0.0, 1.0f); add (3.0, 0.0f, 0.6f); add (quarter * 0.55, 1.0f); add (quarter, 1.0f);
                    loopFrom (0);
                    break;
                case 6:                                                                             // trance gate sur une blanche
                {
                    const bool pattern[] = { true, true, false, true, true, false, true, false };
                    for (int k = 0; k < 8; ++k)
                        if (pattern[k])
                        {
                            const double t = k * sixteenth;
                            add (t, 0.0f); add (t + 1.5, 1.0f); add (t + sixteenth - 1.5, 1.0f); add (t + sixteenth, 0.0f);
                        }
                    add (8.0 * sixteenth, 0.0f);
                    loopFrom (0);
                    break;
                }
                default: add (0.0, 1.0f); break;
            }
        }
        selectedPoint = -1;
        setShown (e);
    }

    void EnvelopeView::showShapesMenu (Component* target)
    {
        PopupMenu m;
        const auto names = shapeNames();
        for (int i = 0; i < names.size(); ++i)
            m.addItem (i + 1, names[i]);
        SafePointer<EnvelopeView> self (this);
        m.showMenuAsync (PopupMenu::Options().withTargetComponent (target), [self] (int result)
        {
            if (self != nullptr && result > 0)
                self->applyShape (result - 1);
        });
    }

    void EnvelopeView::showMenu (const MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        const auto env = shownEnvelope();
        const auto at = e.position;
        PopupMenu m, shapes;
        if (h.kind == Kind::point)
        {
            for (int t = 0; t < Envelope::numTypes; ++t)
                m.addItem (10 + t, String (Envelope::typeName ((Envelope::Type) t)) + " point", true, env[h.index].type == (Envelope::Type) t);
            m.addSeparator();
            m.addItem (1, "Delete point", h.index > 0);
            m.addItem (2, "Loop from this point", h.index < env.count - 1, env.hasLoop() && env.loopStart == h.index);
        }
        else if (h.kind == Kind::segment)
            m.addItem (3, "Straight curve");
        else
            m.addItem (4, "Add a point here");
        m.addSeparator();
        m.addItem (5, "Loop", env.count >= 2, env.hasLoop());
        const auto names = shapeNames();
        for (int i = 0; i < names.size(); ++i)
            shapes.addItem (100 + i, names[i]);
        m.addSubMenu ("Shapes", shapes);
        m.addItem (6, "Reset (flat)");
        if (isZoomed())
            m.addItem (7, "Zoom: whole sound");
        SafePointer<EnvelopeView> self (this);
        m.showMenuAsync (PopupMenu::Options().withMousePosition(), [self, h, at] (int result)
        {
            if (self == nullptr || result <= 0)
                return;
            auto copy = self->shownEnvelope();
            switch (result)
            {
                case 1: self->removePoint (h.index); break;
                case 2: self->setLoop (h.index); break;
                case 3: if (h.index >= 0 && h.index < copy.count) { copy[h.index].curve = 0.0f; self->setShown (copy); } break;
                case 4: self->addPoint (at); break;
                case 5: self->toggleLoop(); break;
                case 6: self->applyShape (0); break;
                case 7: self->zoomToFit(); break;
                case 10: case 11: case 12:
                    self->selectedPoint = h.index;
                    self->newPointType = (Envelope::Type) (result - 10);
                    self->setPointTypeOf (h.index, (Envelope::Type) (result - 10));
                    break;
                default: if (result >= 100) self->applyShape (result - 100); break;
            }
            self->dragText = {};
            self->repaint();
        });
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
        fitButton.setVisible (true);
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
            setMouseCursor (h.kind == Kind::none ? MouseCursor::IBeamCursor
                            : isCurve (h)        ? MouseCursor::UpDownResizeCursor
                            : h.kind == Kind::point ? (h.index == 0 ? MouseCursor::UpDownResizeCursor : MouseCursor::DraggingHandCursor)
                                                    : MouseCursor::LeftRightResizeCursor);
            repaint();
        }
    }

    void EnvelopeView::mouseExit (const MouseEvent&)
    {
        if (hover.kind != Kind::none)
        {
            hover = {};
            repaint();
        }
    }

    void EnvelopeView::mouseDown (const MouseEvent& e)
    {
        if (e.mods.isPopupMenu())
        {
            showMenu (e);
            return;
        }
        dragging = handleAt (e.position);
        if (dragging.kind == Kind::point)
        {
            selectedPoint = dragging.index;
            if (e.mods.isAltDown())
            {
                // Alt + clic : le type suivant (Step -> Sharp -> Smooth -> Step)
                const auto env = shownEnvelope();
                const auto t = env[dragging.index].type;
                const auto next = t == Envelope::Type::step ? Envelope::Type::sharp
                                : t == Envelope::Type::sharp ? Envelope::Type::smooth : Envelope::Type::step;
                newPointType = next;
                setPointTypeOf (dragging.index, next);
                dragText = describe (dragging);
                dragging = {};
                repaint();
                return;
            }
            if (onEnvelopeChanged != nullptr)
                onEnvelopeChanged();   // le type du point choisi s'affiche sous la courbe
        }
        if (dragging.kind == Kind::none)
        {
            // Dans le vide : on selectionne une zone (debut -> fin / note off) ; un simple clic ne joue rien
            const auto g = computeGeometry();
            if (voice.sample != nullptr && g.area.contains (e.position))
            {
                selecting = true;
                selectFrom = selectTo = e.position.x;
            }
            return;
        }
        {
            const auto g = computeGeometry();   // la vue ne bouge pas pendant le reglage
            frozenPitchLow = g.pitchLow;
            frozenPitchHigh = g.pitchHigh;
        }
        if (dragging.kind == Kind::segment)
        {
            const auto env = shownEnvelope();
            curveAtDown = dragging.index < env.count ? env[dragging.index].curve : 0.0f;
        }
        else if (dragging.kind == Kind::releaseCurve)
            curveAtDown = param (ids::releaseCurve) / 100.0f;
        for (auto* id : lineParams)
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                p->beginChangeGesture();
        dragText = describe (dragging);
        repaint();
    }

    void EnvelopeView::applySelection (bool noteValues)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return;
        const float lo = jlimit (g.area.getX(), g.area.getRight(), jmin (selectFrom, selectTo));
        const float hi = jlimit (g.area.getX(), g.area.getRight(), jmax (selectFrom, selectTo));
        setParam (ids::start, (float) (jmax (0.0, snapSource (jmax (0.0, g.sourceAt (lo)))) / g.rate * 1000.0));
        dragHandleTo (handle (Kind::end), { hi, g.area.getCentreY() }, noteValues);   // relu avec le nouveau debut
        const auto start = describe (handle (Kind::start));
        dragText = start + "   " + dragText;
    }

    void EnvelopeView::mouseDrag (const MouseEvent& e)
    {
        if (selecting)
        {
            if (std::abs (e.position.x - selectFrom) < 4.0f)
                return;
            if (std::abs (selectTo - selectFrom) < 4.0f)
                for (auto* id : { ids::start, ids::length, ids::lengthMs })
                    if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                        p->beginChangeGesture();
            selectTo = e.position.x;
            applySelection (e.mods.isShiftDown());
            repaint();
            return;
        }
        if (dragging.kind == Kind::none)
            return;
        const float curve = jlimit (-1.0f, 1.0f, curveAtDown - (float) e.getDistanceFromDragStartY() * 0.009f);
        if (dragging.kind == Kind::segment)
        {
            auto env = shownEnvelope();
            if (dragging.index >= 0 && dragging.index < env.count)
            {
                env[dragging.index].curve = curve;
                setShown (env);
            }
            dragText = describe (dragging);
            repaint();
            return;
        }
        if (dragging.kind == Kind::releaseCurve)
        {
            setParam (ids::releaseCurve, curve * 100.0f);
            dragText = describe (dragging);
            repaint();
            return;
        }
        dragHandleTo (dragging, e.position, e.mods.isShiftDown());
    }

    void EnvelopeView::mouseUp (const MouseEvent&)
    {
        if (selecting)
        {
            if (std::abs (selectTo - selectFrom) >= 4.0f)
                for (auto* id : { ids::start, ids::length, ids::lengthMs })
                    if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                        p->endChangeGesture();
            selecting = false;
            dragText = {};
            repaint();
            return;
        }
        if (dragging.kind == Kind::none)
            return;
        for (auto* id : lineParams)
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                p->endChangeGesture();
        dragging = {};
        frozenPitchLow = frozenPitchHigh = 0.0f;
        dragText = {};
        repaint();
    }

    void EnvelopeView::mouseDoubleClick (const MouseEvent& e)
    {
        if (e.mods.isPopupMenu())
            return;
        const auto h = handleAt (e.position);
        if (h.kind == Kind::segment)
        {
            auto env = shownEnvelope();
            if (h.index < env.count)
            {
                env[h.index].curve = 0.0f;   // droit
                setShown (env);
            }
        }
        else if (h.kind == Kind::releaseCurve)
        {
            setParam (ids::releaseCurve, 0.0f);
            repaint();
        }
        else if (h.kind == Kind::point)
        {
            removePoint (h.index);
        }
        else if (h.kind == Kind::none && computeGeometry().area.contains (e.position))
        {
            addPoint (e.position, e.mods.isShiftDown());
            dragText = {};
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
        if (points.empty() || std::none_of (points.begin(), points.end(), [] (const PitchPoint& p) { return p.note >= 0.0f; }))
        {
            g.setColour (colours::textDim);
            g.setFont (FontOptions (13.0f));
            g.drawText (fr ("No clear pitch in this sound (noise, hit…)"), area.reduced (20.0f).withHeight (24.0f), Justification::centred);
        }
    }

    void EnvelopeView::paintDot (Graphics& g, Point<float> p, Colour c, bool big) const
    {
        const float r = big ? handleRadius + 1.5f : handleRadius;
        g.setColour (colours::background);
        g.fillEllipse (Rectangle<float> (2 * r + 3.0f, 2 * r + 3.0f).withCentre (p));
        g.setColour (c);
        g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (p));
    }

    void EnvelopeView::paintPoint (Graphics& g, Point<float> p, Envelope::Type type, Colour c, bool big, bool selected) const
    {
        // Smooth : un rond ; Sharp : un carre ; Step : une barre plate (comme un palier)
        const float r = big ? handleRadius + 1.5f : handleRadius;
        auto shape = [&] (float grow)
        {
            Path path;
            if (type == Envelope::Type::smooth)
                path.addEllipse (Rectangle<float> (2 * (r + grow), 2 * (r + grow)).withCentre (p));
            else if (type == Envelope::Type::step)
                path.addRoundedRectangle (Rectangle<float> (2 * (r + grow) + 3.0f, r + 2.0f + 2 * grow).withCentre (p), 1.5f);
            else
                path.addRoundedRectangle (Rectangle<float> (2 * (r + grow) - 1.0f, 2 * (r + grow) - 1.0f).withCentre (p), 1.5f);
            return path;
        };
        g.setColour (colours::background);
        g.fillPath (shape (1.5f));
        g.setColour (c);
        g.fillPath (shape (0.0f));
        if (selected)
        {
            g.setColour (colours::text);
            g.strokePath (shape (3.0f), PathStrokeType (1.5f));
        }
    }

    void EnvelopeView::paintEnvelopeHandles (Graphics& g, const Geometry& geo) const
    {
        const auto accent = processor.getColour();
        const auto env = shownEnvelope();
        auto diamond = [&] (Handle h)
        {
            if (! isAvailable (geo, h))
                return;
            const auto p = handlePosition (geo, h);
            const float r = hover == h || dragging == h ? curveRadius + 1.5f : curveRadius;
            Path d;
            d.addQuadrilateral (p.x, p.y - r, p.x + r, p.y, p.x, p.y + r, p.x - r, p.y);
            g.setColour (colours::background);
            g.fillPath (d);
            g.setColour (colours::text);
            g.strokePath (d, PathStrokeType (1.4f));
        };
        for (int i = 0; i + 1 < env.count; ++i)
            diamond (Handle::segment (i));
        const int selected = getSelectedPoint();
        for (int i = 0; i < env.count; ++i)
        {
            const auto h = Handle::point (i);
            paintPoint (g, handlePosition (geo, h), env[i].type, accent, hover == h || dragging == h, i == selected);
        }
        if (! pitchView)
        {
            diamond (handle (Kind::releaseCurve));
            const auto release = handle (Kind::release);
            if (isAvailable (geo, release))
                paintDot (g, handlePosition (geo, release), colours::text, hover == release || dragging == release);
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
        const auto env = shownEnvelope();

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

            const float startX = geo.xForSource (geo.start);
            {
                Graphics::ScopedSaveState waveClip (g);
                g.reduceClipRegion (area.toNearestInt());
                {
                    // Le son joue : avec les reglages des parties tonale / bruit
                    const auto played = processor.getPlayedSample();
                    paintWave (g, geo, played != nullptr ? *played : *sample, scale);
                }

                // Avant le debut : en retrait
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
                    // L'enveloppe de volume (avec le release)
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

                    // Note relachee avant le dernier point : le reste de l'enveloppe (jamais atteint) en pointilles,
                    // pour que ses points ne restent pas seuls dans le vide
                    const double lastHeard = geo.heardForMs (env.endMs());
                    if (geo.releaseStart >= 0.0 && geo.releaseStart < lastHeard)
                    {
                        Path rest;
                        const float x0 = jmax (area.getX(), geo.xForHeard (geo.releaseStart));
                        const float x1 = jmin (area.getRight(), geo.xForHeard (lastHeard));
                        auto y = [&] (float x) { return geo.yFor (jmax (0.0f, voice.amp.valueAt (geo.heardAt (x), voice.samplesPerMs))); };
                        rest.startNewSubPath (x0, y (x0));
                        for (float x = x0 + step; x < x1; x += step)
                            rest.lineTo (x, y (x));
                        rest.lineTo (x1, geo.yFor (env.last().value));
                        Path dashedRest;
                        const float dashes[] = { 3.0f, 3.0f };
                        PathStrokeType (1.2f).createDashedStroke (dashedRest, rest, dashes, 2);
                        g.setColour (colours::text.withAlpha (0.35f));
                        g.fillPath (dashedRest);
                    }
                }
                // La boucle de l'enveloppe : la partie qui se repete
                if (env.hasLoop())
                {
                    const float x0 = geo.xForHeard (geo.heardForMs (env[env.loopStart].ms));
                    const float x1 = geo.xForHeard (geo.heardForMs (env.endMs()));
                    g.setColour (Colours::white.withAlpha (0.05f));
                    g.fillRect (Rectangle<float>::leftTopRightBottom (x0, area.getY(), x1, area.getBottom()));
                    const float dashes[] = { 3.0f, 3.0f };
                    g.setColour (colours::text.withAlpha (0.45f));
                    for (float x : { x0, x1 })
                        g.drawDashedLine (Line<float> (x, area.getY(), x, area.getBottom()), dashes, 2, 1.0f);
                    g.setFont (FontOptions (10.5f));
                    g.drawText (fr ("loop ↻"), Rectangle<float> (x0 + 8.0f, area.getY() + 2.0f, 60.0f, 12.0f), Justification::centredLeft);
                }
            }

            // Lignes : debut, fin (One-shot)
            auto vline = [&] (Kind k, Colour c, bool dashed)
            {
                const auto h = handle (k);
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
            vline (Kind::start, accent, false);
            if (! gateMode || pitchView)
                vline (Kind::end, geo.hasLength ? colours::text : colours::textDim, ! geo.hasLength);

            if (selecting && std::abs (selectTo - selectFrom) >= 4.0f)
            {
                const auto zone = Rectangle<float>::leftTopRightBottom (jmin (selectFrom, selectTo), area.getY(),
                                                                         jmax (selectFrom, selectTo), area.getBottom());
                g.setColour (accent.withAlpha (0.14f));
                g.fillRect (zone);
            }

            // Points et losanges
            paintEnvelopeHandles (g, geo);
            if (gateMode && ! pitchView)
            {
                // Gate : le note off (la fin de la duree), un point blanc sur la courbe
                const auto h = handle (Kind::end);
                const auto p = handlePosition (geo, h);
                const float r = hover == h || dragging == h ? handleRadius + 1.5f : handleRadius;
                paintDot (g, p, colours::text, hover == h || dragging == h);
                const auto label = Rectangle<float> (p.x + r + 3.0f, p.y - r - 15.0f, 48.0f, 15.0f);
                g.setColour (colours::background.withAlpha (0.85f));
                g.fillRoundedRectangle (label, 4.0f);
                g.setColour (colours::text);
                g.setFont (FontOptions (11.0f));
                g.drawText ("note off", label, Justification::centred);
            }

            // Voix qui jouent
            g.setColour (colours::text);
            for (auto pos : processor.playPositions())
                if (pos >= geo.viewStart && pos < geo.viewStart + geo.viewLength)
                    g.fillRect (geo.xForSource (pos) - 0.5f, area.getY(), 1.5f, area.getHeight());
        }

        // Entre AMP / PITCH et Fit / Snap : les messages du sampler (et le zoom)
        auto header = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        header.setLeft (pitchButton.getRight() + 12);
        header.setRight ((fitButton.isVisible() ? fitButton.getX() : zeroSnap.getX()) - 10);
        g.setFont (FontOptions (11.5f));
        g.setColour (colours::textDim);
        String info = processor.getStatus();
        if (info.isEmpty() && hover.kind == Kind::none && dragging.kind == Kind::none)
            info = env.count <= 1 ? fr ("Double-click the curve to add points  ·  right-click: shapes")
                                  : String (env.count) + " points" + (env.hasLoop() ? fr ("  ·  loop") : String());
        if (isZoomed())
            info << (info.isEmpty() ? "" : fr ("  ·  ")) << fr ("×") << String (geo.total / geo.viewLength, geo.total / geo.viewLength < 10.0 ? 1 : 0);
        g.drawText (info, header, Justification::centredLeft, true);

        if (dragText.isNotEmpty())
        {
            g.setFont (FontOptions (13.0f, Font::bold));
            auto box = Rectangle<float> (jmin (area.getWidth() - 20.0f, 420.0f), 22.0f).withCentre ({ area.getCentreX(), area.getY() + 16.0f });
            g.setColour (colours::background.withAlpha (0.9f));
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (colours::text);
            g.drawText (dragText, box, Justification::centred);
        }
    }
    void PointTypeButton::paintButton (Graphics& g, bool highlighted, bool down)
    {
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        const bool on = getToggleState();
        g.setColour (on ? accent : colours::cellOffAlt.withAlpha (highlighted || down ? 1.0f : 0.7f));
        g.fillRoundedRectangle (b, 5.0f);
        // La petite courbe du type
        auto r = b.reduced (b.getWidth() * 0.2f, b.getHeight() * 0.28f);
        const float x0 = r.getX(), x1 = r.getRight(), xm = r.getCentreX(), lo = r.getBottom(), hi = r.getY(), w = r.getWidth();
        Path path;
        path.startNewSubPath (x0, lo);
        if (type == Envelope::Type::step)
        {
            path.lineTo (x0 + w * 0.3f, lo);
            path.lineTo (x0 + w * 0.3f, hi);
            path.lineTo (x0 + w * 0.7f, hi);
            path.lineTo (x0 + w * 0.7f, lo);
            path.lineTo (x1, lo);
        }
        else if (type == Envelope::Type::sharp)
        {
            path.lineTo (xm, hi);
            path.lineTo (x1, lo);
        }
        else
        {
            path.cubicTo (x0 + w * 0.22f, lo, xm - w * 0.22f, hi, xm, hi);
            path.cubicTo (xm + w * 0.22f, hi, x1 - w * 0.22f, lo, x1, lo);
        }
        g.setColour (on ? Colours::black : colours::text.withAlpha (0.85f));
        g.strokePath (path, PathStrokeType (1.7f, PathStrokeType::mitered, PathStrokeType::rounded));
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
            b.setTooltip (c == fullLengthChoice ? String ("Play the whole sample (drag the end of the curve for a free length)")
                                                : "Cut the sound after a " + String::fromUTF8 (lengthChoiceName (c)) + " note (follows the tempo)");
            b.onClick = [this, c] { setChoice (ids::length, c); };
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
        // Selecteurs facon iOS : un fond clair commun, le choix en couleur
        for (auto& b : lengthButtons)
            b.setColour (TextButton::buttonColourId, Colours::transparentBlack);
        for (auto* b : { &oneShot, &gate, &mono, &poly })
            b->setColour (TextButton::buttonColourId, Colours::transparentBlack);

        addKnob (ids::start, "Start", "Start of the sound in the sample (ms)");
        addKnob (ids::release, "Release", "Fade after the end of the length, or of the note in Gate (ms)");
        addKnob (ids::glide, "Glide", "Mono: a note played while the previous one is held slides to its pitch (ms; 0: off)");
        addKnob (ids::transpose, "Transpose", "Semitones");
        addKnob (ids::fine, "Fine", "Cents");
        addKnob (ids::volume, "Volume", "Volume (dB)");
        addKnob (ids::velocity, "Velocity", "How much of the volume follows the velocity");
        addKnob (ids::hpf, "Freq", "Low cut: high-pass filter: removes the lows under this frequency (follows the notes; left end: off)");
        addKnob (ids::hpfRes, "Res", "Resonance of the low cut");
        addKnob (ids::lpf, "Freq", "High cut: low-pass filter: removes the highs above this frequency (follows the notes; right end: off)");
        addKnob (ids::lpfRes, "Res", "Resonance of the high cut");
        addKnob (ids::keyTrack, "Key track", "How much the filter frequencies follow the notes (100 %: one octave up = twice the frequency, from the root note)");
        addKnob (ids::noise, "Amount", "White noise that follows the volume of the sound (e.g. more snap on a snare)");
        addKnob (ids::noiseColour, "Colour", "Colour of the noise: dark (left) or bright (right)");
        addKnob (ids::noiseBass, "Bass follow", "How much the lows of the sound count for the volume the noise follows "
                                         "(0 %: only above ~250 Hz, the noise follows the crack and not the body)");
        addKnob (ids::tonalLevel, "Level", "Volume of the tonal part (notes, resonances, the ring of a drum)");
        addKnob (ids::tonalLow, "Low", "Tonal part: lows (200 Hz)");
        addKnob (ids::tonalMid, "Mid", "Tonal part: mids (1.5 kHz)");
        addKnob (ids::tonalHigh, "High", "Tonal part: highs (6 kHz)");
        addKnob (ids::noiseLevel, "Level", "Volume of the noise part (breath, wires of a snare, clicks)");
        addKnob (ids::noiseLow, "Low", "Noise part: lows (200 Hz)");
        addKnob (ids::noiseMid, "Mid", "Noise part: mids (1.5 kHz)");
        addKnob (ids::noiseHigh, "High", "Noise part: highs (6 kHz)");
        setupToggle (preFilter, ids::noiseRoute, 0, "The noise goes through the filter");
        setupToggle (postFilter, ids::noiseRoute, 1, "The noise is added after the filter");
        // Les EQ des parties : petits faders verticaux depuis 0 dB
        for (auto* id : { ids::tonalLow, ids::tonalMid, ids::tonalHigh, ids::noiseLow, ids::noiseMid, ids::noiseHigh })
        {
            auto& sl = knob (id).slider;
            sl.setSliderStyle (Slider::LinearVertical);
            sl.setName ("eq");
            sl.setTextBoxStyle (Slider::TextBoxBelow, false, 44, 14);
            sl.setDoubleClickReturnValue (true, 0.0);
        }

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

        knob (ids::start).slider.onDragEnd = [this] { envelope.snapStartToZero(); };
        envelope.onViewChanged = [this] { refreshControls(); resized(); repaint(); };   // reglages de l'enveloppe affichee (Amp ou Pitch)
        envelope.onEnvelopeChanged = [this] { refreshControls(); };

        // Sous la courbe : la boucle de l'enveloppe affichee et ses formes toutes faites
        loopButton.setTooltip (fr ("Loop the envelope while the note plays: from the loop point (right-click a point: "
                                   "\"Loop from this point\") to the last point"));
        loopButton.setClickingTogglesState (false);
        loopButton.setColour (TextButton::textColourOnId, Colours::black);
        loopButton.onClick = [this] { envelope.toggleLoop(); };
        shapesButton.setTooltip ("Ready-made envelopes (pluck, gate, sidechain, 808 drop, vibrato...), at the tempo");
        shapesButton.setButtonText (fr ("Shapes ▾"));
        shapesButton.onClick = [this] { envelope.showShapesMenu (&shapesButton); };
        for (auto* b : { &loopButton, &shapesButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        // Les trois types de point : du plus droit au plus rond
        const char* typeTips[] = { "Sharp point: straight segments, a corner at the point",
                                   "Smooth point: the curve goes softly through the point (no corner, no overshoot)",
                                   "Step point: the value holds until the next point, then jumps" };
        for (auto& b : pointTypes)
        {
            b.setTooltip (fr (typeTips[(int) b.type]) + fr ("  ·  for the chosen point and the new ones (Alt + click a point: next type)"));
            b.setClickingTogglesState (false);
            const auto type = b.type;
            b.onClick = [this, type] { envelope.setPointType (type); };
            addAndMakeVisible (b);
        }

        tonalSolo.setTooltip ("Hear only the tonal part");
        noiseSolo.setTooltip ("Hear only the noise part");
        for (auto* b : { &tonalSolo, &noiseSolo })
        {
            b->setColour (TextButton::textColourOnId, Colours::black);
            addAndMakeVisible (*b);
        }
        tonalSolo.onClick = [this] { setChoice (ids::tonalSolo, tonalSolo.getToggleState() ? 0 : 1); };
        noiseSolo.onClick = [this] { setChoice (ids::noiseSolo, noiseSolo.getToggleState() ? 0 : 1); };

        // Onglets sous la courbe : un toujours affiche ; une diode allume / coupe le filtre, le bruit et les parties
        const char* tabNames[] = { "FILTER", "NOISE", "TONAL / NOISE", "KEYS" };
        const char* tabTips[] = { "Low cut / high cut filter that follows the notes",
                                  "White noise that follows the volume of the sound",
                                  "Split the sound into its tonal part and its noise part, each with its volume and EQ",
                                  "Keyboard (a click on the curve also plays the root note)" };
        const char* ledTips[] = { "Filter on / off (the settings are kept)",
                                  "Noise on / off (the settings are kept)",
                                  "Split on / off (computed when you switch it on)" };
        for (int i = 0; i < (int) sectionTabs.size(); ++i)
        {
            auto& b = sectionTabs[(size_t) i];
            b.setButtonText (tabNames[i]);
            b.setTooltip (tabTips[i]);
            b.setColour (TextButton::buttonColourId, Colours::transparentBlack);
            b.setColour (TextButton::buttonOnColourId, Colours::transparentBlack);
            b.setColour (TextButton::textColourOffId, colours::textDim);
            b.setColour (TextButton::textColourOnId, colours::text);
            b.setWantsKeyboardFocus (false);
            b.onClick = [this, i] { showSection (i); };
            addAndMakeVisible (b);
        }
        for (int i = 0; i < (int) sectionLeds.size(); ++i)
        {
            auto& led = sectionLeds[(size_t) i];
            led.setTooltip (ledTips[i]);
            led.onClick = [this, i] { toggleSection (i); };
            addAndMakeVisible (led);
        }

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

        keyboard.setAvailableRange (36, 84);   // C1 a C5, sans defilement
        keyboard.setScrollButtonsVisible (false);
        addAndMakeVisible (keyboard);

        processor.addChangeListener (this);
        // Un sampler tout neuf : un son tire au hasard, comme une piste de Dovaky Beat
        if (processor.getSample() == nullptr && processor.getSampleFile() == File())
            processor.randomSample();
        setSize (layout::width, layout::height);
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
        k.slider.setTextValueSuffix (key == ids::start || key == ids::lengthMs || key == ids::release || key == ids::glide ? " ms"
                                     : key == ids::velocity ? " %"
                                     : key == ids::hpfRes || key == ids::lpfRes || key == ids::keyTrack || key == ids::noise || key == ids::noiseBass ? " %"
                                     : key == ids::volume || key == ids::tonalLevel || key == ids::tonalLow || key == ids::tonalMid
                                       || key == ids::tonalHigh || key == ids::noiseLevel || key == ids::noiseLow || key == ids::noiseMid
                                       || key == ids::noiseHigh ? " dB"
                                     : key == ids::transpose ? " st" : key == ids::fine ? " ct" : "");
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
        for (auto* b : { &oneShot, &gate, &mono, &poly, &rootOnC, &preFilter, &postFilter, &tonalSolo, &noiseSolo })
            b->setColour (TextButton::buttonOnColourId, colour);
        for (auto& b : lengthButtons)
            b.setColour (TextButton::buttonOnColourId, colour);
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
        knob (ids::glide).slider.setEnabled (! s.poly);   // le glide est pour le Mono
        {
            const auto env = envelope.shownEnvelope();
            loopButton.setToggleState (env.hasLoop(), dontSendNotification);
            loopButton.setEnabled (env.count >= 2);
            loopButton.setColour (TextButton::buttonOnColourId, processor.getColour());
            const auto type = envelope.shownPointType();
            for (auto& b : pointTypes)
            {
                b.accent = processor.getColour();
                b.setToggleState (b.type == type, dontSendNotification);
                b.repaint();
            }
        }
        preFilter.setToggleState (! s.noisePostFilter, dontSendNotification);
        postFilter.setToggleState (s.noisePostFilter, dontSendNotification);
        const auto parts = processor.partsFor (processor.getEditLayer());
        auto raw = [this] (const char* id) { return processor.apvts.getRawParameterValue (processor.pid (id))->load(); };
        const bool filterOn = raw (ids::filterOn) > 0.5f, noiseOn = raw (ids::noiseOn) > 0.5f;
        // Une section coupee : ses reglages en retrait (ils restent modifiables)
        for (auto* id : { ids::tonalLevel, ids::tonalLow, ids::tonalMid, ids::tonalHigh, ids::noiseLevel, ids::noiseLow, ids::noiseMid, ids::noiseHigh })
            knob (id).slider.setAlpha (parts.on ? 1.0f : 0.45f);
        for (auto* id : { ids::hpf, ids::hpfRes, ids::lpf, ids::lpfRes, ids::keyTrack })
            knob (id).slider.setAlpha (filterOn ? 1.0f : 0.45f);
        knob (ids::noise).slider.setAlpha (noiseOn ? 1.0f : 0.45f);
        for (auto* id : { ids::noiseColour, ids::noiseBass })
            knob (id).slider.setAlpha (noiseOn && s.noiseLevel > 0.0f ? 1.0f : 0.45f);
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
        // Onglets : l'affiche en clair ; diodes : coupee, allumee au neutre (anneau), allumee et utilisee (pleine)
        const int shown = processor.getShownSection();
        for (int i = 0; i < (int) sectionTabs.size(); ++i)
            sectionTabs[(size_t) i].setToggleState (shown == i, dontSendNotification);
        const auto colour = processor.getColour();
        sectionLeds[0].setLed (filterOn, filterOn && (raw (ids::hpf) > Settings::minFilterHz * 1.001f || raw (ids::lpf) < Settings::maxFilterHz * 0.999f), colour);
        sectionLeds[1].setLed (noiseOn, noiseOn && raw (ids::noise) > 0.0f, colour);
        sectionLeds[2].setLed (parts.on, parts.on, colour);
        undoButton.setEnabled (processor.canUndo());
        redoButton.setEnabled (processor.canRedo());
    }

    void SamplerEditor::timerCallback()
    {
        refreshControls();
        envelope.repaint();
    }

    void SamplerEditor::paint (Graphics& g)
    {
        g.fillAll (colours::background);
        const auto colour = processor.getColour();
        g.setColour (colour);
        g.fillRect (0, 0, getWidth(), 3);

        g.setColour (colours::panel);
        for (auto& block : { curveBlock, tabsBlock, playBlock })
            g.fillRoundedRectangle (block.toFloat(), 8.0f);
        g.setColour (colours::cellOff);
        for (auto& line : { curveLine, separator, innerSeparator, tabLine })
            g.fillRect (line);

        // Onglet affiche : souligne de la couleur du son
        g.setColour (colour);
        g.fillRect (selectedTab);

        // Duree, mode, voix : un fond un peu plus clair sous chaque selecteur (comme sur iOS)
        g.setColour (Colours::white.withAlpha (0.06f));
        for (auto& track : playTracks)
            g.fillRoundedRectangle (track.toFloat(), 7.0f);

        const int shown = processor.getShownSection();
        if (shown == SamplerProcessor::filterSection)
        {
            // Une icone par reglage du filtre : low cut (passe-haut), high cut (passe-bas), suivi du clavier
            const bool on = processor.apvts.getRawParameterValue (processor.pid (ids::filterOn))->load() > 0.5f;
            g.setColour (on ? colour : colours::textDim);
            for (int i = 0; i < (int) filterIcons.size(); ++i)
            {
                const auto box = filterIcons[(size_t) i].toFloat();
                const auto toBox = AffineTransform::scale (box.getWidth() / 26.0f, box.getHeight() / 20.0f).translated (box.getPosition());
                Path p;
                if (i == 0)
                {
                    p.startNewSubPath (2.0f, 17.0f);
                    p.cubicTo (6.0f, 17.0f, 7.0f, 5.0f, 12.0f, 5.0f);
                    p.lineTo (24.0f, 5.0f);
                }
                else if (i == 1)
                {
                    p.startNewSubPath (2.0f, 5.0f);
                    p.lineTo (14.0f, 5.0f);
                    p.cubicTo (19.0f, 5.0f, 20.0f, 17.0f, 24.0f, 17.0f);
                }
                else
                {
                    p.addRoundedRectangle (3.0f, 3.0f, 20.0f, 14.0f, 2.0f);
                    for (float x : { 9.5f, 16.5f })
                    {
                        p.startNewSubPath (x, 3.0f);
                        p.lineTo (x, 17.0f);
                    }
                    for (float x : { 7.0f, 13.0f, 19.0f })
                    {
                        p.startNewSubPath (x, 3.0f);
                        p.lineTo (x, 10.0f);
                    }
                }
                p.applyTransform (toBox);
                g.strokePath (p, PathStrokeType (i == 2 ? 1.5f : 2.0f, PathStrokeType::curved, PathStrokeType::rounded));
            }
        }
        else if (shown == SamplerProcessor::partsSection)
        {
            g.setColour (colours::textDim);
            g.setFont (FontOptions (10.5f, Font::bold));
            g.drawText ("TONAL", partTitles[0], Justification::centredLeft);
            g.drawText ("NOISE", partTitles[1], Justification::centredLeft);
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

    void SamplerEditor::placeKnob (const char* id, Rectangle<int> cell)
    {
        auto& k = knob (id);
        k.label.setBounds (cell.removeFromTop (13));
        k.slider.setBounds (cell);
        k.label.setVisible (true);
        k.slider.setVisible (true);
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

    int SamplerLook::getSliderThumbRadius (Slider& slider)
    {
        // Faders d'EQ : la poignee est une barre fine, la course prend toute la hauteur
        return slider.getName() == "eq" ? 3 : DovakyLook::getSliderThumbRadius (slider);
    }

    void SamplerLook::drawLinearSlider (Graphics& g, int x, int y, int width, int height, float sliderPos, float minSliderPos,
                                        float maxSliderPos, Slider::SliderStyle style, Slider& slider)
    {
        if (slider.getName() != "eq")
        {
            DovakyLook::drawLinearSlider (g, x, y, width, height, sliderPos, minSliderPos, maxSliderPos, style, slider);
            return;
        }
        // Petit fader d'EQ : la barre part de 0 dB (le milieu) vers le haut ou le bas
        const auto track = Rectangle<float> ((float) x + (float) width * 0.5f - 3.5f, (float) y - 3.0f, 7.0f, (float) height + 6.0f);
        g.setColour (colours::cellOff);
        g.fillRoundedRectangle (track, 4.0f);
        const float zero = (float) slider.getPositionOfValue (0.0);
        auto fill = Rectangle<float>::leftTopRightBottom (track.getX(), jmin (zero, sliderPos), track.getRight(), jmax (zero, sliderPos));
        g.setColour (slider.findColour (Slider::rotarySliderFillColourId).withMultipliedAlpha (slider.isEnabled() ? 1.0f : 0.5f));
        g.fillRoundedRectangle (fill.withHeight (jmax (2.0f, fill.getHeight())), 3.0f);
        g.setColour (colours::textDim.withAlpha (0.7f));
        g.fillRect (track.getX() - 3.0f, zero - 0.5f, track.getWidth() + 6.0f, 1.0f);
        g.setColour (colours::text);
        g.fillRoundedRectangle (track.getX() - 5.0f, sliderPos - 2.5f, track.getWidth() + 10.0f, 5.0f, 2.5f);
    }

    void LedButton::paintButton (Graphics& g, bool highlighted, bool down)
    {
        const auto dot = getLocalBounds().toFloat().withSizeKeepingCentre (9.0f, 9.0f);
        if (highlighted || down)
        {
            g.setColour (Colours::white.withAlpha (down ? 0.2f : 0.1f));
            g.fillEllipse (dot.expanded (3.0f));
        }
        // Toujours un rond plein : couleur de la piste si la section est allumee, gris sinon
        g.setColour (on ? colour : colours::cellOffAlt);
        g.fillEllipse (dot.expanded (1.0f));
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

    void SamplerEditor::showSection (int section)
    {
        processor.setShownSection (section);
        resized();
        refreshControls();
        repaint();
    }

    void SamplerEditor::toggleSection (int section)
    {
        auto isOn = [this] (const char* id) { return processor.apvts.getRawParameterValue (processor.pid (id))->load() > 0.5f; };
        const char* id = section == SamplerProcessor::filterSection ? ids::filterOn
                       : section == SamplerProcessor::noiseSection ? ids::noiseOn : ids::parts;
        setChoice (id, isOn (id) ? 0 : 1);
        showSection (section);
    }

    void SamplerEditor::resized()
    {
        using namespace layout;
        auto r = getLocalBounds().reduced (margin);
        r.removeFromTop (3);

        // Ligne 1 : nom du plugin, sons A / B avec leur volume, son (a glisser), position, annuler / retablir
        auto top = r.removeFromTop (row1);
        title.setBounds (top.removeFromLeft (122));
        layerA.setBounds (top.removeFromLeft (26).reduced (0, 3));
        volumeA.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        top.removeFromLeft (6);
        layerB.setBounds (top.removeFromLeft (26).reduced (0, 3));
        volumeB.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        top.removeFromLeft (6);
        layerOn.setBounds (top.removeFromLeft (58).reduced (0, 3));
        top.removeFromLeft (12);
        redoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        undoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (6);
        position.setBounds (top.removeFromRight (56));
        soundName.setBounds (top);
        r.removeFromTop (6);

        // Ligne 2 : choix du son, comme une piste de Dovaky Beat
        auto browse = r.removeFromTop (row2);
        category.setBounds (browse.removeFromLeft (96));
        browse.removeFromLeft (6);
        rootOnC.setBounds (browse.removeFromRight (48).reduced (0, 1));
        browse.removeFromRight (6);
        recent.setBounds (browse.removeFromRight (92));
        browse.removeFromRight (8);
        for (auto* b : { &favouritesButton, &star, &filterButton, &similar, &samePack })
            b->setBounds (browse.removeFromRight (27).withSizeKeepingCentre (26, 26));
        browse.removeFromRight (8);
        for (auto* b : { &play, &dice, &next, &prev })
            b->setBounds (browse.removeFromRight (27).withSizeKeepingCentre (26, 26));
        browse.removeFromRight (8);
        style.setBounds (browse);
        r.removeFromTop (gap);

        // Bloc de la courbe : la forme d'onde, puis les potards de l'enveloppe affichee (Amp ou Pitch),
        // et a droite (alignes sur le bloc du jeu) Transpose, Fine, Velocity, Volume
        for (auto& [id, k] : knobs)
        {
            k.slider.setVisible (false);
            k.label.setVisible (false);
        }
        curveBlock = r.removeFromTop (curveHeight + controls + 8);
        auto block = curveBlock;
        envelope.setBounds (block.removeFromTop (curveHeight));
        curveLine = { block.getX() + 10, block.getY(), block.getWidth() - 20, 1 };
        auto row = block.reduced (10, 0).withTrimmedTop (5).withTrimmedBottom (3);
        const bool pitch = envelope.isPitchView();
        const auto ampIds = { ids::start, ids::release };
        const auto pitchIds = { ids::glide };
        for (auto* id : pitch ? pitchIds : ampIds)
            placeKnob (id, row.removeFromLeft (cell));
        {
            // Boucle et formes de l'enveloppe, a cote de ses potards
            auto buttons = row.withTrimmedLeft (8).withHeight (24).withY (row.getCentreY() - 12);
            loopButton.setBounds (buttons.removeFromLeft (58));
            buttons.removeFromLeft (6);
            shapesButton.setBounds (buttons.removeFromLeft (86));
            buttons.removeFromLeft (10);
            for (auto& b : pointTypes)
            {
                b.setBounds (buttons.removeFromLeft (30));
                buttons.removeFromLeft (2);
            }
        }
        const int split = curveBlock.getRight() - playWidth;
        separator = { split, row.getY() + 6, 1, row.getHeight() - 12 };
        auto right = Rectangle<int> (split + 1, row.getY(), curveBlock.getRight() - 10 - split - 1, row.getHeight());
        const int w = (right.getWidth() - 13) / 4;
        placeKnob (ids::transpose, right.removeFromLeft (w));
        placeKnob (ids::fine, right.removeFromLeft (w));
        innerSeparator = { right.getX() + 6, row.getY() + 6, 1, row.getHeight() - 12 };
        right.removeFromLeft (13);
        placeKnob (ids::velocity, right.removeFromLeft (w));
        placeKnob (ids::volume, right.removeFromLeft (w));
        r.removeFromTop (gap);

        // En bas : les onglets (filtre, bruit, parties, clavier) et le jeu (duree, mode, voix)
        auto bottomRow = r.removeFromTop (bottom);
        playBlock = bottomRow.removeFromRight (playWidth);
        bottomRow.removeFromRight (gap);
        tabsBlock = bottomRow;
        {
            constexpr int h = 28, space = 8;
            auto inner = playBlock.reduced (12, 0);
            inner = inner.withSizeKeepingCentre (inner.getWidth(), 3 * h + 2 * space);
            for (auto& track : playTracks)
            {
                track = inner.removeFromTop (h);
                inner.removeFromTop (space);
            }
            auto lengths = playTracks[0].reduced (2);
            int count = 0;
            for (int c = 0; c < numLengthChoices; ++c)
                count += lengthShown (c) ? 1 : 0;
            const float each = (float) lengths.getWidth() / (float) jmax (1, count);
            int k = 0;
            for (int c = 0; c < numLengthChoices; ++c)
            {
                if (! lengthShown (c))
                    continue;
                const int x0 = lengths.getX() + roundToInt (each * (float) k), x1 = lengths.getX() + roundToInt (each * (float) (k + 1));
                lengthButtons[(size_t) c].setBounds (x0, lengths.getY(), x1 - x0, lengths.getHeight());
                ++k;
            }
            auto modes = playTracks[1].reduced (2);
            oneShot.setBounds (modes.removeFromLeft (modes.getWidth() / 2));
            gate.setBounds (modes);
            auto voices = playTracks[2].reduced (2);
            mono.setBounds (voices.removeFromLeft (voices.getWidth() / 2));
            poly.setBounds (voices);
        }

        auto tabs = tabsBlock;
        auto bar = tabs.removeFromTop (30).reduced (8, 0);
        tabLine = { tabsBlock.getX(), bar.getBottom() - 1, tabsBlock.getWidth(), 1 };
        const int shown = processor.getShownSection();
        for (int i = 0; i < (int) sectionTabs.size(); ++i)
        {
            const int left = bar.getX();
            if (i < (int) sectionLeds.size())
                sectionLeds[(size_t) i].setBounds (bar.removeFromLeft (16).withSizeKeepingCentre (16, 16));
            auto& b = sectionTabs[(size_t) i];
            const int textWidth = GlyphArrangement::getStringWidthInt (look.getTextButtonFont (b, 24), b.getButtonText());
            b.setBounds (bar.removeFromLeft (textWidth + 12).reduced (0, 3));
            if (i == shown)
                selectedTab = { left, bar.getBottom() - 2, b.getRight() - left, 2 };
            bar.removeFromLeft (8);
        }

        auto content = tabs.reduced (14, 6);
        for (auto* b : { &preFilter, &postFilter, &tonalSolo, &noiseSolo })
            b->setVisible (false);
        keyboard.setVisible (shown == SamplerProcessor::keysSection);
        if (shown == SamplerProcessor::filterSection)
        {
            // [icone] Freq Res   [icone] Freq Res   [icone] Key track, repartis sur la largeur
            constexpr int icon = 26, iconGap = 4;
            const int widths[] = { icon + iconGap + 2 * cell, icon + iconGap + 2 * cell, icon + iconGap + cell };
            const int space = jmax (8, (content.getWidth() - widths[0] - widths[1] - widths[2]) / 2);
            const std::initializer_list<const char*> groups[] = { { ids::hpf, ids::hpfRes }, { ids::lpf, ids::lpfRes }, { ids::keyTrack } };
            for (int i = 0; i < 3; ++i)
            {
                auto group = content.removeFromLeft (widths[i]);
                content.removeFromLeft (space);
                filterIcons[(size_t) i] = group.removeFromLeft (icon).withSizeKeepingCentre (icon, 20).translated (0, 6);
                group.removeFromLeft (iconGap);
                for (auto* id : groups[i])
                    placeKnob (id, group.removeFromLeft (cell));
            }
        }
        else if (shown == SamplerProcessor::noiseSection)
        {
            for (auto* id : { ids::noise, ids::noiseColour, ids::noiseBass })
                placeKnob (id, content.removeFromLeft (cell + 18));
            content.removeFromLeft (16);
            auto route = content.removeFromLeft (52).withSizeKeepingCentre (52, 2 * 24 + 4);
            preFilter.setBounds (route.removeFromTop (24));
            route.removeFromTop (4);
            postFilter.setBounds (route);
            for (auto* b : { &preFilter, &postFilter })
                b->setVisible (true);
        }
        else if (shown == SamplerProcessor::partsSection)
        {
            // Chaque partie : son volume (potard) et ses trois bandes d'EQ (faders), avec Solo
            const int half = (content.getWidth() - 20) / 2;
            const char* part[2][4] = { { ids::tonalLevel, ids::tonalLow, ids::tonalMid, ids::tonalHigh },
                                       { ids::noiseLevel, ids::noiseLow, ids::noiseMid, ids::noiseHigh } };
            TextButton* solos[] = { &tonalSolo, &noiseSolo };
            for (int i = 0; i < 2; ++i)
            {
                auto area = content.removeFromLeft (half);
                content.removeFromLeft (20);
                auto head = area.removeFromTop (18);
                solos[i]->setBounds (head.removeFromRight (44));
                solos[i]->setVisible (true);
                partTitles[(size_t) i] = head;
                area.removeFromTop (2);
                placeKnob (part[i][0], area.removeFromLeft (52));
                area.removeFromLeft (6);
                const int band = area.getWidth() / 3;
                for (int j = 1; j < 4; ++j)
                    placeKnob (part[i][j], area.removeFromLeft (band));
            }
        }
        else
        {
            keyboard.setBounds (content);
            keyboard.setKeyWidth ((float) content.getWidth() / 29.0f);   // 29 touches blanches : C1 a C5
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
