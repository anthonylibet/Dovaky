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
        constexpr float handleRadius = 4.0f, lineGrab = 6.0f, pointGrab = 13.0f;   // pointGrab : le halo au survol
        constexpr float curveGrab = 10.0f, gridMagnet = 4.0f;   // la courbe sous la souris ; la grille attire le petit point
        constexpr float headerHeight = 22.0f;
        constexpr float noteColumn = 34.0f;   // vue Pitch : les noms des notes, a gauche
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
        constexpr int largeWidth = 1100, largeHeight = 720;   // la courbe en grand
        constexpr int height = margin + 3 + row1 + 6 + row2 + gap + curveHeight + controls + 8 + gap + bottom + margin;
    }

        String percentText (float v) { return String (roundToInt (v * 100.0f)) + " %"; }

        /** Une forme d'onde, une colonne par pixel physique : le trait suit le son (un cycle monte puis descend) et un
            fond leger la remplit jusqu'au zero. Tres serree, elle devient un bloc plein, comme dans un sequenceur. */
        struct WaveTrace
        {
            WaveTrace (Rectangle<float> a, float columnWidth) : area (a), w (columnWidth) {}
            void add (int column, float low, float high)   // points au-dessus du zero
            {
                constexpr float half = 0.6f;
                const float x = area.getX() + (float) column * w, midY = area.getCentreY();
                line.addWithoutMerging ({ x, midY - high - half, w, high - low + 2.0f * half });
                const float top = jmax (0.0f, high), bottom = jmin (0.0f, low);
                if (top - bottom > half)
                    body.addWithoutMerging ({ x, midY - top, w, top - bottom });
            }
            void paint (Graphics& g, Colour fill, Colour stroke) const
            {
                g.setColour (fill);
                g.fillRectList (body);
                g.setColour (stroke);
                g.fillRectList (line);
            }
            Rectangle<float> area;
            float w;
            RectangleList<float> line, body;
        };

        /** En dessous, on trace la courbe echantillon par echantillon (paintWaveLine) ; au-dessus, WaveTrace. */
        constexpr double samplesPerColumnForBlocks = 1.5;

        /** Tres zoome : la courbe elle-meme, sur le meme fond leger jusqu'au zero. */
        void paintWaveLine (Graphics& g, const Path& line, float midY, Colour fill, Colour stroke, float thickness)
        {
            Path body (line);
            const float right = body.getCurrentPosition().x;
            Path::Iterator start (line);
            start.next();
            body.lineTo (right, midY);
            body.lineTo (start.x1, midY);
            body.closeSubPath();
            g.setColour (fill);
            g.fillPath (body);
            g.setColour (stroke);
            g.strokePath (line, PathStrokeType (thickness));
        }

        String semitoneText (float v)
        {
            const bool whole = std::abs (v - std::round (v)) < 0.005f;
            return (v > 0.0f && ! (whole && roundToInt (v) == 0) ? "+" : "") + (whole ? String (roundToInt (v)) : String (v, 2)) + " st";
        }

        /** Les parametres que les lignes et le release reglent (un geste chacun pour l'hote). */
        const std::array<const char*, 5> lineParams { ids::start, ids::length, ids::lengthMs, ids::release, ids::releaseCurve };
    }

    // ---------------------------------------------------------------- forme d'onde + enveloppes

    EnvelopeView::EnvelopeView (SamplerProcessor& p) : processor (p)
    {
        setTooltip (fr ("Click: add a point  ·  click a point: hard / smooth  ·  double-click a point: remove it  ·  right-click: step point, reset  ·  "
                        "drag the first point to the right: attack  ·  drag the attack or release line: its curve  ·  Shift: tempo grid  ·  "
                        "Cmd (Pitch): on a note  ·  pinch or wheel: zoom"));

        gridButton.setTooltip (fr ("Grid: points land on the tempo grid (finer when you zoom). Hold Shift for the opposite while you place one. "
                                   "In Pitch, hold Cmd to land on a note"));
        gridButton.setClickingTogglesState (true);
        gridButton.setColour (TextButton::textColourOnId, Colours::black);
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
        fitButton.setTooltip ("Show everything: the whole sound (and, in Pitch, the whole curve)");
        fitButton.onClick = [this] { zoomToFit(); };
        clearButton.setTooltip ("Removes every point of this curve (Amp or Pitch). Undo brings them back");
        clearButton.onClick = [this] { resetEnvelope(); };
        detectButton.setTooltip (fr ("Finds the pitch of the sample over time and draws it: grey, the sample; colour, what the root note plays "
                                     "(click again: hide it)"));
        detectButton.setColour (TextButton::textColourOnId, Colours::black);
        detectButton.onClick = [this]
        {
            if (detectButton.getToggleState())
                clearPitchTrack();
            else
                detectPitch();
        };
        ampButton.setTooltip (fr ("Volume envelope: click to add points, drag the first one to the right for the attack"));
        pitchButton.setTooltip (fr ("Pitch envelope (white: points like the volume). Scroll or pinch over the note names (or hold Cmd): zoom the notes. Drag the names, or Shift + scroll: move up and down"));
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
        for (auto* b : { &zeroSnap, &gridButton, &ampButton, &pitchButton, &fitButton, &detectButton, &clearButton })
        {
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (*b);
        }
        fitButton.setVisible (false);
        clearButton.setVisible (false);
        largeButton.setWantsKeyboardFocus (false);
        largeButton.onClick = [this] { if (onLargeClicked != nullptr) onLargeClicked(); };
        addAndMakeVisible (largeButton);
        setLarge (false);
        refreshButtons();
    }

    void EnvelopeView::setLarge (bool on)
    {
        largeButton.setIcon (on ? IconButton::Icon::shrink : IconButton::Icon::expand);
        largeButton.setTooltip (on ? "Back to the normal size" : "Large editor: Amp and Pitch in a bigger window");
    }

    void EnvelopeView::resized()
    {
        auto top = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        largeButton.setBounds (top.removeFromRight (24));
        top.removeFromRight (6);
        zeroSnap.setBounds (top.removeFromRight (44));
        top.removeFromRight (6);
        gridButton.setBounds (top.removeFromRight (40));
        top.removeFromRight (6);
        fitButton.setBounds (top.removeFromRight (34));
        ampButton.setBounds (top.removeFromLeft (44));
        pitchButton.setBounds (top.removeFromLeft (50));
        top.removeFromLeft (8);
        detectButton.setBounds (top.removeFromLeft (96));
        clearButton.setBounds (detectButton.getBounds().withWidth (46).withX (pitchView ? detectButton.getRight() + 6 : detectButton.getX()));
    }

    void EnvelopeView::setPitchView (bool on)
    {
        pitchView = on;
        ampButton.setToggleState (! on, dontSendNotification);
        pitchButton.setToggleState (on, dontSendNotification);
        hover = {};
        hoverSpot.reset();
        refreshDetectButton();
        resized();
        repaint();
        if (onViewChanged != nullptr)
            onViewChanged();
    }

    const std::vector<PitchPoint>& EnvelopeView::pitchTrack() const
    {
        static const std::vector<PitchPoint> none;
        const auto& t = tracks[(size_t) processor.getEditLayer()];
        return t.sample != nullptr && t.sample == processor.getSample() ? t.points : none;
    }

    bool EnvelopeView::detectPitch()
    {
        const auto sample = processor.getSample();
        if (sample == nullptr)
            return false;
        auto& t = tracks[(size_t) processor.getEditLayer()];
        t.sample = sample;
        t.points = trackPitch (*sample);
        notes.valid = false;   // les notes affichees : celles du son
        refreshDetectButton();
        repaint();
        return ! t.points.empty();
    }

    void EnvelopeView::clearPitchTrack()
    {
        tracks[(size_t) processor.getEditLayer()] = {};
        refreshDetectButton();
        repaint();
    }

    void EnvelopeView::refreshDetectButton()
    {
        // Le bouton dit ou on en est : a calculer, affichee (un clic la cache), ou aucune hauteur dans ce son
        const auto sample = processor.getSample();
        const auto& t = tracks[(size_t) processor.getEditLayer()];
        const bool done = t.sample != nullptr && t.sample == sample;
        detectButton.setVisible (pitchView && sample != nullptr);
        detectButton.setToggleState (done && ! t.points.empty(), dontSendNotification);
        detectButton.setEnabled (! done || ! t.points.empty());
        detectButton.setButtonText (done && t.points.empty() ? "No pitch found" : "Detect pitch");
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
        if (const auto serial = sample != nullptr ? sample->serial : 0; serial != shownSample)
        {
            shownSample = serial;
            zoomToFit();
        }
        zeroSnap.setToggleState (processor.isZeroSnap(), dontSendNotification);
        for (auto* b : { &zeroSnap, &gridButton, &ampButton, &pitchButton, &detectButton })
            b->setColour (TextButton::buttonOnColourId, processor.getColour());
        refreshDetectButton();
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
        auto s = processor.currentSettings();
        // Le temps entendu est compte a la frequence du sample : 1 echantillon entendu = 1 / rate seconde.
        const int note = drawnNote();
        Engine::configure (voice, note, 1.0f, sample, s, processor.getBpm(), sample->sampleRate);
        s.ampMix = s.pitchMix = 1.0f;
        s.link = {};   // la ligne des points, sans ce que le lien y ajoute
        Engine::configure (drawnVoice, note, 1.0f, sample, s, processor.getBpm(), sample->sampleRate);
    }

    double EnvelopeView::pointTimeScale() const
    {
        const auto s = processor.currentSettings();
        return jlimit (Settings::minTime, Settings::maxTime, pitchView ? s.pitchTime : s.ampTime) * s.followScale (drawnNote());
    }

    EnvelopeView::Geometry EnvelopeView::computeGeometry() const
    {
        Geometry g;
        g.area = getLocalBounds().toFloat().reduced (10.0f, 6.0f).withTrimmedTop (headerHeight);
        if (pitchView)
            g.area.removeFromLeft (noteColumn);
        configureVoice();
        const auto sample = voice.sample;
        if (sample == nullptr)
            return g;

        const auto s = processor.currentSettings();
        const double frames = sample->buffer.getNumSamples();
        g.rate = sample->sampleRate;
        g.timeScale = pointTimeScale();
        g.increment = voice.increment;
        g.start = voice.shape.start;
        if ((voice.pitchMoves || voice.link.followsPitch()) && ! pitchView)
        {
            // Vue Amp : la forme d'onde comme on l'entend (l'enveloppe de hauteur la lit plus vite / plus lentement).
            // La vue Pitch, elle, garde un axe de temps fixe : monter un point ne fait pas glisser les autres.
            // Temps "a vitesse normale" sous l'enveloppe de hauteur (somme des vitesses), jusqu'a la fin du sample
            const double needed = juce::jmax (1.0, (frames - g.start) / g.increment);
            const auto& env = voice.pitch;
            const double envEnd = env.hasLoop() ? 1.0e18 : juce::jmax (1.0, env.endMs() * voice.samplesPerMs,
                                                                          voice.link.followsPitch() ? voice.link.endMs() * voice.outputPerMs : 0.0);
            const double horizon = juce::jmin (envEnd, needed * 16.0 + 1.0);   // -48 st : 16 fois plus lent
            constexpr int maxSteps = 4096;
            const double step = juce::jmax (juce::jmax (1.0, g.rate * 0.0005), horizon / maxSteps);
            auto speed = [&] (double at, double posAt) { return std::exp2 ((double) voice.pitchSemitones (at, posAt) / 12.0); };
            g.warp.reserve ((size_t) maxSteps + 2);
            g.warp.push_back (0.0);
            double heard = 0.0, w = 0.0, a = speed (0.0, g.start);
            while (heard < horizon && w < needed && (int) g.warp.size() <= maxSteps)
            {
                const double b = speed (heard + step, g.start + (w + a * step) * g.increment);
                w += 0.5 * (a + b) * step;
                heard += step;
                a = b;
                g.warp.push_back (w);
            }
            g.warpLength = heard;
            g.tailSpeed = env.hasLoop() ? a : std::exp2 ((double) env.last().value / 12.0);
        }
        const double remaining = juce::jmax (1.0, g.heardForSource (frames));
        updateFrame (g, *sample);
        // Une duree plus longue que le son : on la voit a sa place tant qu'elle tient dans la vue d'ensemble
        // (en Gate, le note off ne bouge pas quand Transpose raccourcit le son), sinon au bout du son.
        g.hasLength = voice.shape.length >= 0 && (voice.shape.length < remaining || voice.shape.length <= frame.start + frame.length);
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

        // Vue d'ensemble : tout le son, a la hauteur ou il etait quand on l'a cadre ; seul l'utilisateur zoome (pad, molette)
        g.total = frame.length;
        g.viewStart = zoomLength > 0.0 ? zoomStart : frame.start;
        g.viewLength = zoomLength > 0.0 ? juce::jmax (16.0, zoomLength) : frame.length;

        g.rootNote = (float) s.rootNote;
        if (pitchView)
            updateNoteRange (g, s);
        return g;
    }

    void EnvelopeView::updateNoteRange (Geometry& g, const Settings& s) const
    {
        const auto& points = pitchTrack();
        std::vector<float> heardNotes;
        for (auto& p : points)
            if (p.note >= 0.0f)
                heardNotes.push_back (p.note);
        float base = processor.getDetectedPitch();
        if (base < 0.0f && ! heardNotes.empty())
        {
            const auto middle = heardNotes.begin() + (std::ptrdiff_t) (heardNotes.size() / 2);
            std::nth_element (heardNotes.begin(), middle, heardNotes.end());
            base = *middle;
        }
        const float up = s.transpose + (float) (drawnNote() - s.rootNote);   // de la hauteur du sample a celle qu'on entend
        g.basePitch = base >= 0.0f ? base + up : (float) drawnNote();

        // L'enveloppe (et la ligne de base), qui doit rester visible
        float lo = g.basePitch, hi = g.basePitch;
        for (int i = 0; i < s.pitch.count; ++i)
        {
            lo = jmin (lo, g.basePitch + s.pitch[i].value);
            hi = jmax (hi, g.basePitch + s.pitch[i].value);
        }
        if (! notes.valid)
        {
            // Un autre son, Fit, la hauteur du sample tout juste calculee : tout ce qu'il y a a voir
            float low = lo, high = hi;
            for (auto& p : points)
                if (p.note >= 0.0f)
                {
                    const float heard = p.note + up + (p.position >= g.start ? voice.pitchSemitones (g.heardForSource (p.position), p.position) : 0.0f);
                    low = jmin (low, p.note, heard);
                    high = jmax (high, p.note, heard);
                }
            if (voice.link.followsPitch())
                high = jmax (high, g.basePitch + voice.pitchSemitones (0.0, g.start));
            const float centre = (low + high) * 0.5f, half = jmax (10.0f, (high - low) * 0.5f + 2.0f);
            notes = { true, false, centre - half, centre + half, lo, hi };
        }
        // Ensuite la vue ne bouge que si la courbe vient d'atteindre un bord ; une fois zoomee ou defilee a la main,
        // elle ne suit plus que le point qu'on tire (mouseDrag)
        if (! notes.scrolled && hi > notes.contentHigh + 1.0e-4f && hi > notes.high)
        {
            notes.low += hi - notes.high;
            notes.high = hi;
        }
        if (! notes.scrolled && lo < notes.contentLow - 1.0e-4f && lo < notes.low)
        {
            notes.high -= notes.low - lo;
            notes.low = lo;
        }
        notes.contentLow = lo;
        notes.contentHigh = hi;
        g.pitchLow = notes.low;
        g.pitchHigh = notes.high;
    }

    void EnvelopeView::updateFrame (const Geometry& g, const SampleData& sample) const
    {
        const int layer = processor.getEditLayer();
        const auto s = processor.currentSettings();
        const double follow = s.followPitch ? s.followScale (drawnNote()) : 0.0;
        if (frame.sample != sample.serial || frame.layer != layer)
        {
            frame.sample = sample.serial;
            frame.layer = layer;
            frame.start = g.heardForSource (0.0);
            frame.length = juce::jmax (16.0, (g.heardForSource (sample.buffer.getNumSamples()) - frame.start) * 1.05);   // un peu de marge pour attraper la fin
            zoomStart = zoomLength = 0.0;
            notes.valid = false;
        }
        else
        {
            if (follow > 0.0 && frame.follow > 0.0)
                for (auto* v : { &frame.start, &frame.length, &zoomStart, &zoomLength })
                    *v *= follow / frame.follow;   // courbes et forme d'onde s'etirent ensemble : rien ne bouge a l'ecran
            // Start change : la forme d'onde reste en place, c'est la ligne de debut (le temps 0) qui se deplace dessus
            const double moved = (g.start - frame.soundStart) / g.increment;
            frame.start -= moved;
            zoomStart -= moved;
        }
        frame.soundStart = g.start;
        frame.follow = follow;
        if (const int note = drawnNote(); std::exchange (framedNote, note) != note)
            notes.valid = notes.valid && notes.scrolled;   // une autre note : ses hauteurs a l'ecran
        if (std::exchange (followedPitch, voice.link.followsPitch()) != voice.link.followsPitch() && ! notes.scrolled)
            notes.valid = false;   // la descente de l'autre s'ajoute (ou part) : toute la courbe a l'ecran
    }

    Range<double> EnvelopeView::scrollRange (const Geometry& g) const
    {
        const double frames = voice.sample != nullptr ? voice.sample->buffer.getNumSamples() : 0.0;
        return { juce::jmin (frame.start, g.heardForSource (0.0)), juce::jmax (frame.start + frame.length, g.heardForSource (frames)) };
    }

    void EnvelopeView::zoomToFit()
    {
        frame.sample = 0;
        hoverSpot.reset();
        updateFitButton();
        repaint();
    }

    void EnvelopeView::updateFitButton()
    {
        const auto g = computeGeometry();
        bool wanted = isZoomed();
        if (! wanted && voice.sample != nullptr)
        {
            const double left = g.heardForSource (0.0), right = g.heardForSource (voice.sample->buffer.getNumSamples());
            const double slack = 0.002 * g.viewLength;
            wanted = right > g.viewStart + g.viewLength + slack || left < g.viewStart - slack || right - left < 0.6 * g.viewLength;
        }
        if (! wanted && pitchView)
            wanted = notes.scrolled || notes.contentLow < notes.low - 0.01f || notes.contentHigh > notes.high + 0.01f;
        wanted = wanted && voice.sample != nullptr;
        // Clear : seulement quand il y a une courbe a effacer
        if (const bool drawn = voice.sample != nullptr && ! (shownEnvelope() == Envelope::flat (pitchView ? 0.0f : 1.0f)); clearButton.isVisible() != drawn)
        {
            clearButton.setVisible (drawn);
            repaint();
        }
        if (fitButton.isVisible() != wanted)
        {
            fitButton.setVisible (wanted);
            repaint();
        }
    }

    float EnvelopeView::envelopeAt (const Geometry& g, double heard, bool drawn) const
    {
        const auto& source = drawn ? drawnVoice : voice;
        if (heard < 0.0 || source.sample == nullptr)
            return 0.0f;
        const bool releasing = g.releaseStart >= 0.0 && heard >= g.releaseStart;
        float v = source.shapeGain ((int) (releasing ? g.releaseStart : heard));   // le release descend du niveau du note off
        if (v < 0.0f)
            return 0.0f;
        if (releasing)
        {
            const double length = juce::jmax (1.0, g.releaseEnd - g.releaseStart);
            const double done = heard - g.releaseStart;
            if (done >= length)
                return 0.0f;
            v *= fadeCurveGain (source.releaseCurve, (float) ((length - done) / length));
        }
        return drawn ? v : v * relayGain (g, heard);
    }

    float EnvelopeView::relayGain (const Geometry& g, double heard) const
    {
        const auto& host = linkHost();
        if (! host.isRelayOn() || host.linkParam (ids::linkLow) || (owner != nullptr ? ! host.linkParam (ids::linkTail) : processor.getEditLayer() != 0))
            return 1.0f;
        const float up = LinkDuck::rise (heard / g.rate * 1000.0 + processor.heardOffsetMs (processor.getEditLayer()), host.linkValue (ids::linkAt),
                                         host.linkValue (ids::linkFade));
        return owner != nullptr ? 1.0f - up : up;
    }

    LinkSound::Ptr EnvelopeView::linkedWave() const
    {
        if (owner != nullptr)
            return owner->getOwnSound (true);
        return processor.isLinked() && processor.getEditLayer() == 0 ? processor.getLinkSound() : nullptr;
    }

    int EnvelopeView::drawnNote() const
    {
        if (heldNote >= 0)
            return heldNote;
        if (! pitchView && owner == nullptr && shownWave() == SamplerProcessor::WaveSource::sidechain && processor.getSidechainMidi() >= 0)
            return processor.getSidechainMidi();   // la note jouee avec ce qu'on voit du sidechain
        const bool linkedView = owner != nullptr || (processor.isLinked() && processor.getEditLayer() == 0);
        return linkedView ? processor.shownNote() : processor.currentSettings().rootNote;
    }

    bool EnvelopeView::hasOtherWave() const
    {
        if (owner != nullptr || processor.isLinked())
            return linkedWave() != nullptr;
        return processor.getLayerPlayedSample (1 - processor.getEditLayer()) != nullptr;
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
        switch (h.kind)
        {
            case Kind::start:
            case Kind::end:          return true;
            case Kind::release:
            case Kind::releaseCurve: return ! pitchView && g.releaseStart >= 0.0;
            case Kind::attackCurve:  return ! pitchView && shownEnvelope().hasAttack();
            case Kind::point:        return h.index >= 0 && h.index < shownEnvelope().count;
            case Kind::handoff:      return ! pitchView && linkHost().isRelayOn() && linkedWave() != nullptr;
            case Kind::none:
            default:                 return false;
        }
    }

    Point<float> EnvelopeView::handlePosition (const Geometry& g, Handle h) const
    {
        auto onCurve = [&] (double heard) { return Point<float> (g.xForHeard (heard), g.yFor (envelopeAt (g, heard, true))); };
        switch (h.kind)
        {
            case Kind::start:        return { g.xForSource (g.start), g.area.getBottom() - 9.0f };
            case Kind::end:
                // Gate : le note off est un point sur la courbe, la ou le release commence ; One-shot : la ligne de fin
                if (isNoteOffPoint (g))
                    return g.hasLength ? Point<float> (g.xForHeard (g.end), g.yFor (juce::jmax (0.0f, drawnVoice.amp.valueAt (g.end, drawnVoice.samplesPerMs))))
                                       : onCurve (juce::jmax (0.0, g.end - 1.0));
                return Point<float> (g.xForHeard (g.end), g.area.getBottom() - 9.0f);
            case Kind::release:      return { g.xForHeard (g.releaseEnd), g.area.getBottom() };
            case Kind::point:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    return {};
                return { g.xForHeard (g.heardForMs (env[h.index].ms)), yForValue (g, env[h.index].value) };
            }
            case Kind::releaseCurve: return onCurve (0.5 * (g.releaseStart + g.releaseEnd));
            case Kind::attackCurve:  return onCurve (0.5 * g.heardForMs (shownEnvelope()[0].ms));
            case Kind::handoff:
                return { g.xForHeard ((linkHost().linkValue (ids::linkAt) - processor.heardOffsetMs (processor.getEditLayer())) * 0.001 * g.rate),
                         g.area.getY() + 9.0f };
            case Kind::none:
            default:                 return {};
        }
    }

    EnvelopeView::Handle EnvelopeView::handleAt (Point<float> p) const
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr || ! g.area.expanded (8.0f).contains (p))
            return {};
        // Le plus proche des points (enveloppe, release, note off), puis les lignes (debut, fin)
        const auto env = shownEnvelope();
        const bool gateMode = isNoteOffPoint (g);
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
            consider (Handle::point (i));
        consider (handle (Kind::release));
        if (gateMode)
            consider (handle (Kind::end));
        if (best.kind != Kind::none)
            return best;
        if (isAvailable (g, handle (Kind::handoff)) && std::abs (handlePosition (g, handle (Kind::handoff)).x - p.x) <= lineGrab
            && g.area.expanded (0.0f, 6.0f).contains (p))
            return handle (Kind::handoff);
        for (auto k : { Kind::start, Kind::end })
            if ((k != Kind::end || ! gateMode) && std::abs (handlePosition (g, handle (k)).x - p.x) <= lineGrab
                && g.area.expanded (0.0f, 6.0f).contains (p))
                return handle (k);
        // La ligne du release : on la courbe en la tirant
        if (isAvailable (g, handle (Kind::releaseCurve)) && envelopeAt (g, g.releaseStart, true) > 0.02f
            && closestOnLine (g, p, juce::jmax (g.area.getX(), g.xForHeard (g.releaseStart)), juce::jmin (g.area.getRight(), g.xForHeard (g.releaseEnd))).has_value())
            return handle (Kind::releaseCurve);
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
                if (param (ids::mode) > 0.5f && ! pitchView)
                    return {};   // le note off : rien ne s'affiche par-dessus la courbe
                return "Length " + (choice == freeLengthChoice ? msText (param (ids::lengthMs)) : String::fromUTF8 (lengthChoiceName (choice)))
                       + fr ("   (Shift: note values)");
            }
            case Kind::handoff:      return "Handoff " + msText (linkHost().linkValue (ids::linkAt));
            case Kind::release:      return "Release " + msText (param (ids::release));
            case Kind::point:
            {
                const auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    return {};
                const auto& pt = env[h.index];
                String text = h.index == 0 && env.hasAttack() ? String ("Attack") : "Point " + String (h.index + 1) + " " + Envelope::typeName (pt.type);
                text << fr ("  ·  ") << msText (pt.ms * pointTimeScale()) << fr ("  ·  ");
                if (! pitchView)
                    return text + percentText (pt.value) + fr ("   (Shift: grid)");
                return text + semitoneText (pt.value) + " (" + MidiMessage::getMidiNoteName (roundToInt (computeGeometry().basePitch + pt.value), true, true, 3)
                       + ")" + fr ("   (Cmd: whole semitones)");
            }
            case Kind::releaseCurve:
            case Kind::attackCurve:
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

    double EnvelopeView::gridStep (const Geometry& g) const
    {
        // La grille au tempo : de la noire a la quadruple croche, la plus fine qui reste lisible a ce zoom
        const double beat = 60.0 / jmax (1.0, processor.getBpm()) * g.rate;
        double step = beat;
        while (step > beat / 16.0 + 1.0e-9 && g.xForHeard (step * 0.5) - g.xForHeard (0.0) >= 12.0f)
            step *= 0.5;
        return step;
    }

    double EnvelopeView::snapHeardToGrid (const Geometry& g, double heard) const
    {
        const double step = gridStep (g);
        return jmax (0.0, std::round (heard / step) * step);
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

    void EnvelopeView::dragHandleTo (Handle h, Point<float> p, bool snap, bool onNote)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return;
        const double heard = g.heardAt (p.x);
        const auto settings = processor.currentSettings();
        const double follow = settings.followScale (drawnNote());   // les courbes suivent la hauteur : leurs temps aussi
        const double lengthScale = settings.lengthScale() * follow;
        auto toMs = [&] (double samples) { return (float) (samples / g.rate * 1000.0); };
        switch (h.kind)
        {
            case Kind::start:
                setParam (ids::start, toMs (juce::jmax (0.0, snapSource (juce::jmax (0.0, g.start + heard * g.increment)))));
                break;
            case Kind::end:
            {
                if (isNoteOffPoint (g))
                {
                    dragNoteOffTo (g, p, snap);
                    break;
                }
                if (snap)
                {
                    // La valeur de note la plus proche (au tempo)
                    const double beats = juce::jmax (5.0, heard / g.rate * 1000.0 / lengthScale) / 60000.0 * juce::jmax (1.0, processor.getBpm());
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
                    setParam (ids::lengthMs, (float) juce::jmax (5.0, g.heardForSource (source) / g.rate * 1000.0 / lengthScale));
                }
                break;
            }
            case Kind::handoff:
                if (auto* param = linkHost().apvts.getParameter (ids::linkAt))
                    param->setValueNotifyingHost (param->convertTo0to1 ((float) (heard / g.rate * 1000.0) + processor.heardOffsetMs (processor.getEditLayer())));
                break;
            case Kind::release:
                setParam (ids::release, juce::jmax (1.0f, toMs ((heard - g.releaseStart) / follow)));
                break;
            case Kind::releaseCurve:
            {
                // La courbe avec laquelle le release passe sous la souris
                const float level = envelopeAt (g, g.releaseStart, true);
                const float left = (float) jlimit (0.08, 0.92, (g.releaseEnd - heard) / jmax (1.0, g.releaseEnd - g.releaseStart));
                if (level > 0.0f)
                    setParam (ids::releaseCurve, 100.0f * curveThrough (g.gainAt (p.y) / level, [left] (float c) { return fadeCurveGain (c, left); }));
                break;
            }
            case Kind::attackCurve:
            {
                auto env = shownEnvelope();
                if (! env.hasAttack())
                    break;
                const float done = (float) jlimit (0.08, 0.92, heard / jmax (1.0, g.heardForMs (env[0].ms)));
                const float top = env[0].value;
                env.attackCurve = curveThrough (g.gainAt (p.y), [done, top] (float c) { return Envelope::segmentValue (0.0f, top, c, done); });
                setShown (env);
                break;
            }
            case Kind::point:
            {
                auto env = shownEnvelope();
                if (h.index < 0 || h.index >= env.count)
                    break;
                auto& pt = env[h.index];
                if (h.index > 0 || ! pitchView)
                {
                    // Le temps reste entre les points voisins. Le premier point part du debut de la note (volume : tire
                    // vers la droite, c'est l'attaque ; hauteur : il y reste)
                    const double at = snap ? snapHeardToGrid (g, juce::jmax (0.0, heard)) : juce::jmax (0.0, heard);
                    double previous = h.index > 0 ? env[h.index - 1].ms : 0.0, next = h.index + 1 < env.count ? env[h.index + 1].ms : 600000.0;
                    if (isNoteOffPoint (g) && g.hasLength)
                    {
                        // Le note off est un voisin comme un autre
                        const double off = g.msForHeard (g.end);
                        if (Envelope::isAfterNoteOff (pt.ms, off))
                            previous = juce::jmax (previous, off + 0.03);
                        else
                            next = juce::jmin (next, off);
                    }
                    pt.ms = juce::jlimit (previous, juce::jmax (previous, next), g.msForHeard (at));
                    if (h.index == 0 && p.x - g.xForHeard (0.0) < 4.0f)
                        pt.ms = 0.0;   // tire de haut en bas : toujours pas d'attaque
                }
                const float v = valueAtY (g, p.y);
                pt.value = onNote && pitchView ? onSemitone (v) : v;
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

    void EnvelopeView::dragNoteOffTo (const Geometry& g, Point<float> p, bool snap)
    {
        // Un point comme les autres : une hauteur, un temps entre ses voisins, la grille. Son temps est la duree du son.
        auto env = shownEnvelope();
        env.noteOffValue = g.gainAt (p.y);
        setShown (env);

        const int choice = roundToInt (param (ids::length));
        if (choice != freeLengthChoice && g.hasLength && std::abs (p.x - g.xForHeard (g.end)) < 4.0f)
            return;   // tire de haut en bas : la duree garde sa valeur de note
        const double current = g.hasLength ? g.msForHeard (g.end) : 600000.0;
        double previous = 5.0, next = 600000.0;
        for (int i = 0; i < env.count; ++i)
        {
            if (Envelope::isAfterNoteOff (env[i].ms, current))
                next = jmin (next, env[i].ms - 0.03);
            else
                previous = jmax (previous, env[i].ms);
        }
        const double heard = jmax (0.0, g.heardAt (p.x));
        const double at = jlimit (previous, jmax (previous, next), g.msForHeard (snap ? snapHeardToGrid (g, heard) : heard));
        if (snap)
        {
            // Pile sur une valeur de note : il suivra le tempo
            const double beats = at / 60000.0 * jmax (1.0, processor.getBpm());
            for (int c = 0; c < fullLengthChoice; ++c)
                if (lengthShown (c) && std::abs (lengthChoiceBeats (c) - beats) < 1.0e-3)
                {
                    setParam (ids::length, (float) c);
                    return;
                }
        }
        setParam (ids::length, (float) freeLengthChoice);
        setParam (ids::lengthMs, (float) at);
    }

    int EnvelopeView::addPoint (Point<float> p, bool snap, bool onNote)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return -1;
        const double heard = juce::jmax (0.0, g.heardAt (p.x));
        const double at = snap ? snapHeardToGrid (g, heard) : heard;
        const float v = valueAtY (g, p.y);
        return insertPoint (g, at, onNote && pitchView ? onSemitone (v) : v);
    }

    int EnvelopeView::insertPoint (const Geometry& g, double heard, float value)
    {
        auto env = shownEnvelope();
        if (! pitchView && g.releaseStart >= 0.0 && heard > g.releaseStart)
        {
            // Apres la fin, c'est le release : un point n'y serait jamais joue
            dragText = isNoteOffPoint (g) ? "After the note off: drag it further to add points here" : "After the end: drag it further to add points here";
            repaint();
            return -1;
        }
        const int index = env.count < Envelope::maxUserPoints ? env.insert (g.msForHeard (heard), value, Envelope::Type::smooth) : -1;
        if (index < 0)
        {
            dragText = "No more room: " + String (Envelope::maxUserPoints) + " points at most";
            repaint();
            return -1;
        }
        setShown (env);
        dragText = describe (Handle::point (index));
        return index;
    }

    float EnvelopeView::lineValueAt (const Geometry& g, double heard) const
    {
        return pitchView ? drawnVoice.pitchSemitones (juce::jmax (0.0, heard), 0.0) : envelopeAt (g, heard, true);
    }

    std::optional<EnvelopeView::CurveSpot> EnvelopeView::curveSpotAt (Point<float> p, bool grid) const
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr || ! g.area.expanded (0.0f, 6.0f).contains (p) || handleAt (p).kind != Kind::none)
            return {};
        // Du debut du son a la fin de la duree : ensuite c'est le release, qui n'a pas de points
        const float from = juce::jmax (g.area.getX(), g.xForHeard (0.0));
        const float to = g.releaseStart >= 0.0 && ! pitchView ? juce::jmin (g.area.getRight(), g.xForHeard (g.releaseStart) - 1.0f) : g.area.getRight();
        auto best = closestOnLine (g, p, from, to);
        if (best.has_value() && grid)
        {
            const double line = snapHeardToGrid (g, best->heard);
            const float x = g.xForHeard (line);
            if (std::abs (x - best->position.x) <= gridMagnet && x >= from && x <= to)
            {
                best->heard = line;
                best->value = lineValueAt (g, line);
                best->position = { x, yForValue (g, best->value) };
            }
        }
        return best;
    }

    bool EnvelopeView::isOnAttack (Point<float> p) const
    {
        const auto env = shownEnvelope();
        if (pitchView || ! env.hasAttack() || env[0].value < 0.02f || (env[0].type == Envelope::Type::smooth && env.count > 1))
            return false;
        const auto spot = curveSpotAt (p);
        return spot.has_value() && spot->heard < computeGeometry().heardForMs (env[0].ms);
    }

    float EnvelopeView::curveThrough (float wanted, const std::function<float (float curve)>& at)
    {
        // Une courbe plus haute donne toujours une valeur plus haute : dichotomie
        float lo = -1.0f, hi = 1.0f;
        for (int i = 0; i < 20; ++i)
        {
            const float mid = 0.5f * (lo + hi);
            (at (mid) < wanted ? lo : hi) = mid;
        }
        const float curve = 0.5f * (lo + hi);
        return std::abs (curve) < 0.04f ? 0.0f : curve;   // la ligne droite s'attrape facilement
    }

    float EnvelopeView::onSemitone (float value)
    {
        return jlimit (-SamplerProcessor::maxPitchEnv, SamplerProcessor::maxPitchEnv, std::round (value));
    }

    std::optional<EnvelopeView::CurveSpot> EnvelopeView::closestOnLine (const Geometry& g, Point<float> p, float from, float to) const
    {
        auto spotAtX = [&] (float x)
        {
            CurveSpot s;
            s.heard = juce::jmax (0.0, g.heardAt (x));
            s.value = lineValueAt (g, s.heard);
            s.position = { x, yForValue (g, s.value) };
            return s;
        };
        // Le plus proche de la souris, le long de la ligne (elle peut etre tres raide)
        const float lo = juce::jmax (from, p.x - curveGrab), hi = juce::jmin (to, p.x + curveGrab);
        if (hi <= lo)
            return {};
        std::optional<CurveSpot> best;
        float bestDistance = curveGrab;
        auto previous = spotAtX (lo);
        const int steps = juce::jmax (1, juce::roundToInt ((hi - lo) * 2.0f));
        for (int i = 1; i <= steps; ++i)
        {
            const auto next = spotAtX (lo + (hi - lo) * (float) i / (float) steps);
            const auto along = next.position - previous.position;
            const auto toMouse = p - previous.position;
            const float t = juce::jlimit (0.0f, 1.0f, toMouse.getDotProduct (along) / juce::jmax (1.0e-6f, along.getDotProduct (along)));
            const auto at = previous.position + along * t;
            if (const float d = at.getDistanceFrom (p); d < bestDistance)
            {
                bestDistance = d;
                best = CurveSpot { at, previous.heard + (next.heard - previous.heard) * (double) t, previous.value + (next.value - previous.value) * t };
            }
            previous = next;
        }
        return best;
    }

    void EnvelopeView::removePoint (int index)
    {
        auto env = shownEnvelope();
        if (index < 0 || index >= env.count)
            return;
        env.remove (index);
        setShown (env);
    }

    void EnvelopeView::setPointTypeOf (int index, Envelope::Type type)
    {
        auto env = shownEnvelope();
        if (index < 0 || index >= env.count)
            return;
        env[index].type = type;
        setShown (env);
    }

    void EnvelopeView::togglePointType (int index)
    {
        // Un clic sur un point : Hard <-> Smooth (un palier redevient Hard)
        const auto env = shownEnvelope();
        if (index < 0 || index >= env.count)
            return;
        setPointTypeOf (index, env[index].type == Envelope::Type::sharp ? Envelope::Type::smooth : Envelope::Type::sharp);
    }

    void EnvelopeView::resetEnvelope()
    {
        hover = {};
        hoverSpot.reset();
        dragText = {};
        setShown (Envelope::flat (pitchView ? 0.0f : 1.0f));
    }

    void EnvelopeView::showMenu (const MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        const auto env = shownEnvelope();
        const auto at = e.position;
        PopupMenu m;
        if (h.kind == Kind::point)
        {
            for (auto t : { Envelope::Type::sharp, Envelope::Type::smooth, Envelope::Type::step })
                m.addItem (10 + (int) t, String (Envelope::typeName (t)) + " point", true, env[h.index].type == t);
            m.addSeparator();
            m.addItem (1, "Delete point", h.index > 0 || env.hasAttack());
        }
        else
            m.addItem (4, "Add a point here");
        m.addSeparator();
        if (env.hasLoop())
            m.addItem (5, "Remove the loop");   // anciens projets
        m.addItem (6, "Clear the curve");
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
                case 4: self->addPoint (at); break;
                case 5: copy.loop = false; self->setShown (copy); break;
                case 6: self->resetEnvelope(); break;
                case 7: self->zoomToFit(); break;
                case 10: case 11: case 12: self->setPointTypeOf (h.index, (Envelope::Type) (result - 10)); break;
                default: break;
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
        const auto range = scrollRange (g);
        const double anchor = g.heardAt (x);
        const double length = juce::jlimit (16.0, range.getLength(), g.viewLength / factor);
        if (length >= g.total && factor < 1.0)
        {
            // Revenu a la vue d'ensemble ; on dezoome encore alors que le son en depasse : tout le son
            if (! isZoomed() && range.getLength() > g.total * 1.002)
            {
                zoomToFit();
                return;
            }
            zoomStart = zoomLength = 0.0;
            updateFitButton();
            repaint();
            return;
        }
        const double fraction = (anchor - g.viewStart) / g.viewLength;   // le point sous la souris ne bouge pas
        zoomLength = length;
        zoomStart = juce::jlimit (range.getStart(), juce::jmax (range.getStart(), range.getEnd() - length), anchor - fraction * length);
        updateFitButton();
        repaint();
    }

    void EnvelopeView::scrollBy (double fraction)
    {
        const auto g = computeGeometry();
        if (voice.sample == nullptr)
            return;
        const auto range = scrollRange (g);
        if (! isZoomed() && range.getLength() <= g.total * 1.002)
            return;   // tout est deja dans la vue
        zoomLength = g.viewLength;
        zoomStart = juce::jlimit (range.getStart(), juce::jmax (range.getStart(), range.getEnd() - g.viewLength), g.viewStart + fraction * g.viewLength);
        updateFitButton();
        repaint();
    }

    void EnvelopeView::scrollNotesBy (double fraction)
    {
        const auto g = computeGeometry();
        if (! pitchView || voice.sample == nullptr)
            return;
        const float span = notes.high - notes.low;
        setNotes (notes.low + (float) fraction * span, span);
    }

    void EnvelopeView::zoomNotesBy (double factor, float y)
    {
        const auto g = computeGeometry();
        if (! pitchView || voice.sample == nullptr || factor <= 0.0)
            return;
        // De 3 demi-tons (on lit les centiemes) a 8 octaves ; la note sous la souris ne bouge pas
        const float span = jlimit (3.0f, 96.0f, (float) ((g.pitchHigh - g.pitchLow) / factor));
        const float fraction = jlimit (0.0f, 1.0f, (g.area.getBottom() - y) / jmax (1.0f, g.area.getHeight()));
        setNotes (g.pitchLow + fraction * (g.pitchHigh - g.pitchLow - span), span);
    }

    void EnvelopeView::setNotes (float low, float span)
    {
        notes.low = jlimit (-12.0f, 140.0f - span, low);
        notes.high = notes.low + span;
        notes.scrolled = true;
        updateFitButton();
        repaint();
    }

    bool EnvelopeView::isOverNotes (Point<float> p) const
    {
        const auto g = computeGeometry();
        return pitchView && voice.sample != nullptr && p.x >= 0.0f && p.x < g.area.getX() && p.y >= g.area.getY() && p.y <= g.area.getBottom();
    }

    void EnvelopeView::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& wheel)
    {
        hoverSpot.reset();   // la courbe bouge sous la souris : il revient au prochain mouvement
        const bool horizontal = std::abs (wheel.deltaX) > std::abs (wheel.deltaY);
        if (e.mods.isShiftDown() && pitchView)
        {
            // Les notes (macOS donne parfois ce geste en horizontal)
            scrollNotesBy ((double) (horizontal ? wheel.deltaX : wheel.deltaY) * (wheel.isReversed ? -1.0 : 1.0) * 0.5);
            return;
        }
        if (pitchView && (e.mods.isCommandDown() || e.mods.isAltDown() || isOverNotes (e.position)))
        {
            // Zoom vertical : avec Cmd (ou Alt), ou la souris sur les noms des notes
            const double turned = (horizontal ? wheel.deltaX : wheel.deltaY) * (wheel.isReversed ? -1.0 : 1.0);
            zoomNotesBy (std::pow (2.0, turned * 2.0), e.position.y);
            return;
        }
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

    void EnvelopeView::mouseMagnify (const MouseEvent& e, float scaleFactor)
    {
        // Le geste habituel du pad : ecarter / pincer deux doigts, autour de la souris
        hoverSpot.reset();
        if (pitchView && (e.mods.isCommandDown() || e.mods.isAltDown() || isOverNotes (e.position)))
            zoomNotesBy ((double) scaleFactor, e.position.y);
        else if (scaleFactor > 0.0f)
            zoomBy ((double) scaleFactor, e.position.x);
    }

    void EnvelopeView::mouseMove (const MouseEvent& e)
    {
        const auto h = handleAt (e.position);
        const auto spot = curveSpotAt (e.position, snapsToGrid (e));
        const bool onCurveChanged = spot.has_value() != hoverSpot.has_value();
        if (spot.has_value() && hoverSpot.has_value() && spot->position != hoverSpot->position)
        {
            // Le petit point glisse le long de la courbe : on ne redessine qu'autour de lui
            for (auto& at : { spot->position, hoverSpot->position })
                repaint (Rectangle<float> (16.0f, 16.0f).withCentre (at).getSmallestIntegerContainer());
        }
        hoverSpot = spot;
        const bool onNotes = h.kind == Kind::none && isOverNotes (e.position);
        if (h != hover || onCurveChanged || onNotes != overNotes)
        {
            hover = h;
            overNotes = onNotes;
            setMouseCursor (onNotes ? MouseCursor::DraggingHandCursor
                            : h.kind == Kind::none ? (spot.has_value() ? MouseCursor::PointingHandCursor : MouseCursor::NormalCursor)
                            : h.kind == Kind::releaseCurve ? MouseCursor::UpDownResizeCursor
                            : h.kind == Kind::end && isNoteOffPoint (computeGeometry()) ? MouseCursor::DraggingHandCursor
                            : h.kind == Kind::point ? (h.index == 0 && pitchView ? MouseCursor::UpDownResizeCursor : MouseCursor::DraggingHandCursor)
                                                    : MouseCursor::LeftRightResizeCursor);
            repaint();
        }
    }

    void EnvelopeView::mouseExit (const MouseEvent&)
    {
        if (hover.kind != Kind::none || hoverSpot.has_value())
        {
            hover = {};
            hoverSpot.reset();
            repaint();
        }
    }

    void EnvelopeView::mouseDown (const MouseEvent& e)
    {
        hoverSpot.reset();
        pointJustAdded = false;
        pendingSpot.reset();
        if (e.getNumberOfClicks() <= 1)
            clickedPoint = -1;
        if (e.mods.isPopupMenu())
        {
            showMenu (e);
            return;
        }
        heldNote = -1;
        heldNote = drawnNote();   // une note jouee pendant qu'on tire ne deplace rien sous la souris
        dragging = handleAt (e.position);
        notesDragged.reset();
        if (dragging.kind == Kind::none && isOverNotes (e.position))
        {
            notesDragged = notes.low;
            return;
        }
        if (dragging.kind == Kind::point && e.mods.isAltDown())
        {
            // Alt + clic : les trois types tour a tour (Hard -> Smooth -> Step -> Hard)
            const auto t = shownEnvelope()[dragging.index].type;
            setPointTypeOf (dragging.index, t == Envelope::Type::sharp ? Envelope::Type::smooth
                                          : t == Envelope::Type::smooth ? Envelope::Type::step : Envelope::Type::sharp);
            dragText = describe (dragging);
            dragging = {};
            repaint();
            return;
        }
        if (dragging.kind == Kind::none && e.getNumberOfClicks() <= 1 && computeGeometry().area.expanded (0.0f, 6.0f).contains (e.position))
        {
            // Un seul clic ajoute un point : sur la courbe, la ou est le petit point ; ailleurs, sous la souris.
            // On peut le tirer tout de suite.
            const auto spot = curveSpotAt (e.position, snapsToGrid (e));
            if (spot.has_value() && isOnAttack (e.position))
            {
                // Sur l'attaque : tirer la courbe ; un simple clic ajoutera le point au lacher
                pendingSpot = spot;
                dragging = handle (Kind::attackCurve);
            }
            else if (const int index = spot.has_value() ? insertPoint (computeGeometry(), spot->heard, e.mods.isCommandDown() && pitchView
                                                                           ? onSemitone (spot->value) : spot->value)
                                                        : addPoint (e.position, snapsToGrid (e), e.mods.isCommandDown()); index >= 0)
            {
                dragging = hover = Handle::point (index);
                clickedPoint = index;
                pointJustAdded = true;
            }
        }
        if (dragging.kind == Kind::none)
        {
            repaint();
            return;
        }
        for (auto* id : lineParams)
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                p->beginChangeGesture();
        if (dragging.kind == Kind::handoff)
            linkHost().apvts.getParameter (ids::linkAt)->beginChangeGesture();
        dragText = describe (dragging);
        repaint();
    }

    void EnvelopeView::mouseDrag (const MouseEvent& e)
    {
        if (notesDragged.has_value())
        {
            const float span = notes.high - notes.low;
            if (e.mouseWasDraggedSinceMouseDown())
                setNotes (*notesDragged + (float) e.getDistanceFromDragStartY() / jmax (1.0f, computeGeometry().area.getHeight()) * span, span);
            return;
        }
        if (dragging.kind == Kind::none || (pointJustAdded && ! e.mouseWasDraggedSinceMouseDown()))
            return;   // (un clic qui tremble ne deplace pas le point qu'il vient d'ajouter)
        // Points : sur la grille si Grid est allume (Maj : librement) ; debut / fin : Maj = valeurs de note
        const bool isPoint = dragging.kind == Kind::point || (dragging.kind == Kind::end && isNoteOffPoint (computeGeometry()));
        const bool isCurve = dragging.kind == Kind::releaseCurve || dragging.kind == Kind::attackCurve;
        if (isCurve && ! e.mouseWasDraggedSinceMouseDown())
            return;
        // Une ligne se courbe la ou on l'a prise : la souris ne compte que de haut en bas
        const auto at = isCurve ? e.position.withX (e.mouseDownPosition.x) : e.position;
        dragHandleTo (dragging, at, isPoint ? snapsToGrid (e) : e.mods.isShiftDown(), e.mods.isCommandDown());

        // Notes zoomees : le point tire au-dela d'un bord emmene la vue
        if (const auto env = shownEnvelope(); pitchView && notes.scrolled && dragging.kind == Kind::point && dragging.index < env.count
                                              && e.mouseWasDraggedSinceMouseDown())
        {
            const auto g = computeGeometry();
            const float note = g.basePitch + env[dragging.index].value, span = g.pitchHigh - g.pitchLow;
            if (note > g.pitchHigh)
                setNotes (note - span, span);
            else if (note < g.pitchLow)
                setNotes (note, span);
        }
    }

    void EnvelopeView::mouseUp (const MouseEvent& e)
    {
        notesDragged.reset();
        if (dragging.kind == Kind::none)
        {
            heldNote = -1;
            dragText = {};
            repaint();
            return;
        }
        for (auto* id : lineParams)
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
                p->endChangeGesture();
        if (dragging.kind == Kind::handoff)
            linkHost().apvts.getParameter (ids::linkAt)->endChangeGesture();
        // Un simple clic sur un point (sans le tirer) : Hard <-> Smooth. Le double-clic, lui, l'enleve.
        if (dragging.kind == Kind::point && ! pointJustAdded && ! e.mouseWasDraggedSinceMouseDown() && e.getNumberOfClicks() == 1)
            togglePointType (dragging.index);
        if (pendingSpot.has_value() && ! e.mouseWasDraggedSinceMouseDown())
            clickedPoint = insertPoint (computeGeometry(), pendingSpot->heard, pendingSpot->value);
        pendingSpot.reset();
        dragging = {};
        heldNote = -1;
        pointJustAdded = false;
        dragText = {};
        repaint();
    }

    void EnvelopeView::mouseDoubleClick (const MouseEvent& e)
    {
        if (e.mods.isPopupMenu())
            return;
        const auto h = handleAt (e.position);
        if (h.kind == Kind::point)
        {
            if (h.index != clickedPoint)   // double-clic sur la courbe : le 1er clic a ajoute le point, on le garde
                removePoint (h.index);
        }
        else if (h.kind == Kind::releaseCurve)
        {
            setParam (ids::releaseCurve, 0.0f);   // de nouveau droite
        }
    }

    void EnvelopeView::updateDisplayGain (const SampleData& sample) const
    {
        if (peaks.gainOf == sample.serial)
            return;
        peaks.gainOf = sample.serial;
        const auto& b = sample.buffer;
        float peak = 0.0f;
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            peak = jmax (peak, b.getMagnitude (ch, 0, b.getNumSamples()));
        peaks.displayGain = peak > 1.0e-4f ? jlimit (1.0f, 8.0f, 0.95f / peak) : 1.0f;   // un son calme remplit la vue
    }

    void EnvelopeView::updatePeaks (const SampleData& sample, std::vector<double> edges) const
    {
        updateDisplayGain (sample);
        if (peaks.sample == sample.serial && peaks.edges == edges)
            return;
        peaks.sample = sample.serial;
        peaks.edges = std::move (edges);
        const int columns = (int) peaks.edges.size() - 1;
        peaks.mins.assign ((size_t) columns, 0.0f);
        peaks.maxs.assign ((size_t) columns, 0.0f);

        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        // Vrais minimum / maximum de chaque colonne de pixels (physiques), canaux melanges
        for (int c = 0; c < columns; ++c)
        {
            const double from = peaks.edges[(size_t) c], until = peaks.edges[(size_t) c + 1];
            if (from >= (double) frames)
                break;
            const int a = (int) std::floor (from);
            const int to = (int) jmin ((double) frames, jmax ((double) a + 1.0, std::floor (until)));
            if (a >= frames)
                break;
            if (to <= 0)
                continue;
            const int lo0 = jmax (0, a);
            // (avec le premier echantillon de la colonne suivante : le trait est continu)
            float lo = 0.0f, hi = 0.0f;
            for (int i = lo0; i <= jmin (to, frames - 1); ++i)
            {
                float v = 0.0f;
                for (int ch = 0; ch < channels; ++ch)
                    v += b.getSample (ch, i);
                v /= (float) channels;
                lo = i == lo0 ? v : jmin (lo, v);
                hi = i == lo0 ? v : jmax (hi, v);
            }
            peaks.mins[(size_t) c] = lo * peaks.displayGain;
            peaks.maxs[(size_t) c] = hi * peaks.displayGain;
        }
    }

    SamplerProcessor::WaveSource EnvelopeView::shownWave() const
    {
        const auto w = linkHost().getWaveSource();
        if (w == SamplerProcessor::WaveSource::otherLayer && ! hasOtherWave())
            return SamplerProcessor::WaveSource::own;
        return w;
    }

    const std::vector<float>& EnvelopeView::renderedLayer (int layer, const Geometry& g, double atLeast, bool unrotated, int note) const
    {
        if (note < 0)
            note = drawnNote();
        // A et B tels qu'on les entend ; 2 et 3 : avant la rotation de phase (pour Align)
        layer = jlimit (0, 1, layer);
        auto& cache = layerWaves[(size_t) (layer + (unrotated ? 2 : 0))];
        const auto sample = unrotated ? processor.getLayerUnrotatedSample (layer) : processor.getLayerPlayedSample (layer);
        if (sample == nullptr || g.rate <= 0.0)
        {
            cache = {};
            return cache.samples;
        }
        // Rejoue seulement si un reglage de ce son a change (ou s'il faut aller plus loin)
        const auto s = processor.settingsFor (layer);
        String key;
        key << sample->serial << " " << g.rate << " " << processor.getBpm() << " " << note
            << " " << s.amp.toString() << " " << s.pitch.toString() << (s.followPitch ? " follow" : "");
        for (auto* p : processor.getParameters())
            if (auto* withId = dynamic_cast<AudioProcessorParameterWithID*> (p))
                if (withId->paramID.startsWith ("b_") == (layer == 1) && withId->paramID != ids::layer
                    && ! withId->paramID.endsWith (ids::offset)
                    && withId->paramID != paramId (ids::mute, layer) && withId->paramID != paramId (ids::solo, layer) && ! (unrotated && withId->paramID.endsWith (ids::phase)))
                    key << " " << p->getValue();
        constexpr double maxSeconds = 30.0;
        const double needed = jlimit (1.0, maxSeconds * g.rate, jmax (atLeast, g.heardAt (g.area.getRight()) + 2.0));
        if (key == cache.key && (cache.complete || (double) cache.samples.size() >= needed))
            return cache.samples;

        cache = {};
        cache.key = key;
        Engine engine;
        engine.setSampleRate (g.rate);
        engine.noteOn (note, 1.0f, sample, s, processor.getBpm());
        constexpr int block = 1024;
        AudioBuffer<float> buffer (2, block);
        const double target = jmin (maxSeconds * g.rate, needed * 2.0);   // un peu d'avance pour le dezoom
        while ((double) cache.samples.size() < target)
        {
            buffer.clear();
            engine.render (buffer, 0, block);
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.5f * (buffer.getSample (0, i) + buffer.getSample (1, i));
                cache.samples.push_back (v);
                cache.peak = jmax (cache.peak, std::abs (v));
            }
            if (engine.activeVoices() == 0)
            {
                cache.complete = true;   // le son est fini : le reste est silencieux
                break;
            }
        }
        return cache.samples;
    }

    bool EnvelopeView::ownWindow (AlignInput& in, bool alone, int note) const
    {
        in.geometry = computeGeometry();
        if (in.geometry.rate <= 0.0)
            return false;
        in.rate = in.geometry.rate;
        in.maxLag = (int) std::round (SamplerProcessor::maxOffsetMs * 0.001 * in.rate);
        // Le debut du son : l'attaque, la ou la phase compte (seul : un peu plus, la ou sont les cretes)
        const int window = (int) std::round ((alone ? 0.5 : 0.15) * in.rate);
        processor.updateParts();   // a jour avec les reglages actuels
        // Avant la rotation : la Phase trouvee est absolue (cliquer encore donne le meme reglage)
        const auto& own = renderedLayer (processor.getEditLayer(), in.geometry, 2.0 * window, true, note);
        if (own.empty())
            return false;
        in.length = jmin (window, (int) own.size());
        in.own.assign (own.begin(), own.begin() + in.length);
        // H(son) : le meme son tourne de 90 degres (sur un peu plus que la fenetre : la fin ne deborde pas)
        SampleData piece;
        piece.sampleRate = in.rate;
        piece.buffer.setSize (1, jmin ((int) own.size(), 2 * window));
        for (int i = 0; i < piece.buffer.getNumSamples(); ++i)
            piece.buffer.setSample (0, i, own[(size_t) i]);
        const auto h = hilbert (piece);
        in.turned.resize ((size_t) in.length);
        for (int i = 0; i < in.length; ++i)
            in.turned[(size_t) i] = h->buffer.getSample (0, i);
        return true;
    }

    int EnvelopeView::currentLag (double rate) const
    {
        return (int) std::round (processor.offsetMs (processor.getEditLayer()) * 0.001 * rate);
    }

    void EnvelopeView::applyAlignment (std::optional<float> offsetMs, float degrees)
    {
        auto set = [this] (const char* id, float value)
        {
            if (auto* p = processor.apvts.getParameter (processor.pid (id)))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 (value));
                p->endChangeGesture();
            }
        };
        set (ids::alignBypass, 0.0f);   // le nouveau reglage s'entend
        if (offsetMs.has_value())
            set (ids::offset, *offsetMs);
        set (ids::phase, degrees);
        processor.updateParts();   // la forme d'onde tournee tout de suite
        processor.updateLatency();
        repaint();
    }

    static const std::vector<float> noWave;

    bool EnvelopeView::alignPhase()
    {
        if (listening)
        {
            cancelListening();
            return false;
        }
        const auto shown = shownWave();
        const bool alone = shown == SamplerProcessor::WaveSource::own;
        if (shown == SamplerProcessor::WaveSource::sidechain)
        {
            // Comme Neutron : ecouter quelques secondes, chaque note jouee avec le sidechain, puis caler
            if (! processor.isSidechainConnected())
            {
                alignMessage = "Route a track to the sidechain input first";
                return false;
            }
            listening = true;
            listenLayer = processor.getEditLayer();
            listenStart = Time::getMillisecondCounterHiRes();
            listenFirstNote = processor.sidechainNoteCount() + 1;
            listenTakes.clear();
            listenPending = {};
            alignMessage = "Listening: play some notes with the sidechain";
            return true;
        }

        AlignInput in;
        if (! ownWindow (in, alone))
            return false;
        if (alone)
        {
            // Rien a cote (le Learn de Neutron sans sidechain) : la forme d'onde la plus symetrique, cretes plus basses
            applyAlignment (std::nullopt, symmetricRotation (in.own, in.turned, in.rate));
            alignMessage = "Phase rotated for the most symmetric waveform";
            return true;
        }

        // L'autre son, joue a son Offset, en temps "compense" (0 : la note), de -maxLag a length + maxLag
        const int other = 1 - processor.getEditLayer();
        std::vector<float> reference ((size_t) (in.length + 2 * in.maxLag), 0.0f);
        if (const auto linkedSound = linkedWave())
        {
            // L'autre sampler : son son est deja en temps de sa note
            for (int t = -in.maxLag; t < in.length + in.maxLag; ++t)
                reference[(size_t) (t + in.maxLag)] = LinkSound::valueAt (linkedSound->wave, t * linkedSound->rate / in.rate + linkedSound->pre);
        }
        const auto& wave = linkedWave() != nullptr ? noWave : renderedLayer (other, in.geometry, in.length + 2.0 * in.maxLag);
        const int shift = (int) std::round (processor.heardOffsetMs (other) * 0.001 * in.rate);
        for (int t = -in.maxLag; t < in.length + in.maxLag; ++t)
            if (const int k = t - shift; k >= 0 && k < (int) wave.size())
                reference[(size_t) (t + in.maxLag)] = wave[(size_t) k];
        const auto found = findAlignment (in.own, in.turned, reference, in.maxLag, in.rate, currentLag (in.rate));
        if (! found.found)
        {
            alignMessage = "Nothing to align with";
            return false;   // rien de ressemblant (silence...)
        }
        const bool moved = found.lag != currentLag (in.rate);
        applyAlignment (moved ? std::optional<float> ((float) (found.lag / in.rate * 1000.0)) : std::nullopt, found.degrees);
        alignMessage = String ("Aligned with the other sound") + (moved ? " (offset and phase)" : " (phase only)");
        return true;
    }

    float EnvelopeView::listeningProgress() const
    {
        return listening ? (float) jlimit (0.0, 1.0, (Time::getMillisecondCounterHiRes() - listenStart) / (listenSeconds * 1000.0)) : 0.0f;
    }

    void EnvelopeView::cancelListening()
    {
        listening = false;
        listenTakes.clear();
        listenPending = {};
        alignMessage = "Listening cancelled";
    }

    void EnvelopeView::keepTake (const SamplerProcessor::SidechainTake& take)
    {
        // Assez de son apres la note pour compter, et pas plus de 32 notes
        if (take.note >= listenFirstNote && (double) take.samples.size() - take.preRoll >= 0.02 * take.rate
            && listenTakes.size() < 32)
            listenTakes.push_back (take);
    }

    void EnvelopeView::listenTick()
    {
        if (! listening)
            return;
        if (shownWave() != SamplerProcessor::WaveSource::sidechain || processor.getEditLayer() != listenLayer)
        {
            cancelListening();
            return;
        }
        // Chaque note du sidechain : garder sa prise la plus longue (une nouvelle note remplace l'enregistrement)
        SamplerProcessor::SidechainTake take;
        if (processor.readSidechainTake (take) && take.note >= listenFirstNote && take.played)
        {
            if (take.note != listenPending.note && listenPending.note >= 0)
                keepTake (listenPending);
            listenPending = std::move (take);
        }
        const double elapsed = (Time::getMillisecondCounterHiRes() - listenStart) / 1000.0;
        const int heard = (int) listenTakes.size() + (listenPending.note >= 0 ? 1 : 0);
        if (elapsed < listenSeconds || (heard == 0 && elapsed < maxListenSeconds))
            return;
        finishListening();
    }

    bool EnvelopeView::finishListening()
    {
        if (listenPending.note >= 0)
            keepTake (listenPending);
        listenPending = {};
        listening = false;
        const auto takes = std::move (listenTakes);
        listenTakes.clear();
        // Le son edite, a chaque note jouee avec le sidechain
        AlignInput in;
        std::vector<int> notesPlayed, soundOf;
        std::vector<AlignSound> sounds;
        bool heard = ! takes.empty();
        for (const auto& t : takes)
        {
            const auto known = std::find (notesPlayed.begin(), notesPlayed.end(), t.midi);
            soundOf.push_back ((int) (known - notesPlayed.begin()));
            if (known != notesPlayed.end())
                continue;
            notesPlayed.push_back (t.midi);
            heard = heard && ownWindow (in, false, t.midi);
            sounds.push_back ({ in.own, in.turned });
        }
        for (auto& s : sounds)
            in.length = jmax (in.length, (int) s.own.size());
        for (auto& s : sounds)   // une note aigue finit plus tot : du silence apres
        {
            s.own.resize ((size_t) in.length, 0.0f);
            s.turned.resize ((size_t) in.length, 0.0f);
        }
        if (! heard)
        {
            alignMessage = "No note heard on the sidechain: play notes with it, then Align again";
            return false;
        }
        // Chaque note : le sidechain en temps "compense" (avant la note compris), de -maxLag a length + maxLag
        std::vector<std::vector<float>> references;
        for (const auto& t : takes)
        {
            std::vector<float> reference ((size_t) (in.length + 2 * in.maxLag), 0.0f);
            for (int k = -in.maxLag; k < in.length + in.maxLag; ++k)
            {
                const double pos = t.preRoll + k * t.rate / in.rate;
                if (pos < 0.0)
                    continue;
                const auto i = (size_t) pos;
                if (i + 1 >= t.samples.size())
                    break;
                const float f = (float) (pos - (double) i);
                reference[(size_t) (k + in.maxLag)] = t.samples[i] + f * (t.samples[i + 1] - t.samples[i]);
            }
            references.push_back (std::move (reference));
        }
        const auto found = findAlignment (sounds, soundOf, references, in.maxLag, in.rate, currentLag (in.rate));
        if (! found.found)
        {
            alignMessage = "Nothing to align with on the sidechain";
            return false;
        }
        const bool moved = found.lag != currentLag (in.rate);
        applyAlignment (moved ? std::optional<float> ((float) (found.lag / in.rate * 1000.0)) : std::nullopt, found.degrees);
        alignMessage = "Aligned on " + String ((int) takes.size()) + (takes.size() > 1 ? " notes" : " note") + " of the sidechain"
                       + (moved ? " (offset and phase)" : " (phase only)");
        return true;
    }

    void EnvelopeView::paintOtherWave (Graphics& g, const Geometry& geo, float scale) const
    {
        const auto& area = geo.area;
        const bool sidechain = shownWave() == SamplerProcessor::WaveSource::sidechain;
        const float* wave = nullptr;
        size_t count = 0;
        LinkSound::Ptr held;   // le son de l'autre sampler, le temps du dessin
        double perHeard = 1.0;   // valeurs par echantillon entendu
        // Le son edite joue a son Offset apres la note : son temps h correspond au temps h + Offset de la reference
        double shift = processor.heardOffsetMs (processor.getEditLayer()) * 0.001 * geo.rate;
        float peak = 0.0f, fullScale = 0.0f;
        Colour colour;
        if (sidechain)
        {
            // Un nouvel enregistrement remplace le precedent au fur et a mesure : la suite de l'ancien reste affichee
            const int before = shownTake.note, preBefore = shownTake.preRoll;
            if (! processor.followSidechain (shownTake))
            {
                shownSidechain.clear();
                shownTakeSeen = 0;
                return;
            }
            if (shownTake.note != before || shownTakeSeen > shownTake.samples.size())
            {
                shownSidechain.resize (shownTake.preRoll == preBefore ? jmin (shownSidechain.size(), shownTakeSeen) : 0);
                shownTakeSeen = 0;
            }
            if (shownSidechain.size() < shownTake.samples.size())
                shownSidechain.resize (shownTake.samples.size());
            std::copy (shownTake.samples.begin() + (std::ptrdiff_t) shownTakeSeen, shownTake.samples.end(),
                       shownSidechain.begin() + (std::ptrdiff_t) shownTakeSeen);
            shownTakeSeen = shownTake.samples.size();
            const auto pre = (size_t) shownTake.preRoll;
            wave = shownSidechain.data() + pre;
            count = shownSidechain.size() - pre;
            const auto range = FloatVectorOperations::findMinAndMax (wave, (int) count);
            peak = count > 0 ? jmax (range.getEnd(), -range.getStart()) : 0.0f;
            fullScale = 1.0f;   // a son vrai niveau : un changement de volume se voit
            perHeard = shownTake.rate / jmax (1.0, geo.rate);
            colour = colours::text;
        }
        else if (const auto linkedSound = linkedWave())
        {
            held = linkedSound;
            const auto pre = (size_t) held->pre;
            if (held->wave.size() <= pre)
                return;
            wave = held->wave.data() + pre;
            count = held->wave.size() - pre;
            if (const auto& host = linkHost(); owner == nullptr && host.isRelayOn() && host.linkParam (ids::linkTail) && ! host.linkParam (ids::linkLow))
            {
                // Le relais : l'autre s'efface quand ce son-ci arrive
                cutWave.assign (wave, wave + count);
                const double ms = held->rate * 0.001, at = host.linkValue (ids::linkAt) * ms, fade = host.linkValue (ids::linkFade) * ms;
                for (size_t i = (size_t) jmax (0.0, at - fade); i < count; ++i)
                    cutWave[i] *= 1.0f - LinkDuck::rise ((double) i, at, fade);
                wave = cutWave.data();
            }
            const auto range = FloatVectorOperations::findMinAndMax (wave, (int) count);
            peak = jmax (range.getEnd(), -range.getStart());
            perHeard = held->rate / jmax (1.0, geo.rate);
            colour = processor.getColour().interpolatedWith (Colours::white, 0.35f);
        }
        else
        {
            const int other = 1 - processor.getEditLayer();
            const auto& rendered = renderedLayer (other, geo);
            wave = rendered.data();
            count = rendered.size();
            peak = layerWaves[(size_t) other].peak;
            shift -= processor.heardOffsetMs (other) * 0.001 * geo.rate;
            colour = processor.getColour().interpolatedWith (Colours::white, 0.35f);
        }
        if (count == 0 || peak < 1.0e-5f)
            return;

        // Dessinee comme la forme d'onde du son edite : on voit les cycles, donc la phase. Un peu transparente, pour
        // laisser voir le son edite derriere
        const float midY = area.getCentreY(), halfH = area.getHeight() * 0.5f * 0.92f / jmax (peak, fullScale);
        const int columns = jmax (1, roundToInt (area.getWidth() * scale));
        const float w = 1.0f / scale;
        const auto fill = colour.withAlpha (0.2f), stroke = colour.withAlpha (0.8f);
        auto indexAt = [&] (float x) { return (geo.heardAt (x) + shift) * perHeard; };
        if ((indexAt (area.getRight()) - indexAt (area.getX())) / columns >= samplesPerColumnForBlocks)
        {
            WaveTrace trace (area, w);
            double from = indexAt (area.getX());
            for (int c = 0; c < columns && from < (double) count; ++c)
            {
                const double to = indexAt (area.getX() + (float) (c + 1) * w);
                if (to > 0.0)
                {
                    // (avec le premier echantillon de la colonne suivante : le trait est continu)
                    const size_t a = (size_t) jmax (0.0, from), b = jmin (count, (size_t) to + 1);
                    const auto range = FloatVectorOperations::findMinAndMax (wave + a, (int) (b - a));
                    trace.add (c, range.getStart() * halfH, range.getEnd() * halfH);
                }
                from = to;
            }
            trace.paint (g, fill, stroke);
            return;
        }

        const int first = jmax (0, (int) std::floor (indexAt (area.getX())) - 1);
        const int last = jmin ((int) count - 1, (int) std::ceil (indexAt (area.getRight())) + 1);
        if (last < first)
            return;
        auto xOf = [&] (int i) { return geo.xForHeard (i / perHeard - shift); };
        const bool dots = xOf (1) - xOf (0) > 6.0f;
        Path line;
        g.setColour (colour);
        for (int i = first; i <= last; ++i)
        {
            const Point<float> p (xOf (i), midY - wave[i] * halfH);
            if (i == first) line.startNewSubPath (p); else line.lineTo (p);
            if (dots)
                g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (p));
        }
        paintWaveLine (g, line, midY, fill, stroke, 1.5f);
    }

    const std::vector<float>& EnvelopeView::filteredWave (const Geometry& geo) const
    {
        auto sample = processor.getShownSample();
        if (sample == nullptr)
            sample = processor.getSample();
        std::vector<double> key { geo.rate, geo.start, geo.increment, geo.warpLength, geo.tailSpeed };
        for (auto [on, f] : { std::pair<bool, const SlopeFilter*> { voice.hpfOn, &voice.hpf }, { voice.lpfOn, &voice.lpf } })
        {
            key.push_back (on ? f->count : 0);
            for (int i = 0; on && i < f->count; ++i)
                for (float c : { f->stages[(size_t) i].a1, f->stages[(size_t) i].a2, f->stages[(size_t) i].a3, f->stages[(size_t) i].k })
                    key.push_back (c);
        }
        key.insert (key.end(), geo.warp.begin(), geo.warp.end());
        if (filtered.sample != sample || filtered.key != key)
            filtered = { sample, std::move (key), voice.hpf, voice.lpf, {} };
        if (sample == nullptr)
            return filtered.samples;

        // Comme le moteur : le son lu a sa vitesse, puis le filtre (l'enveloppe de volume vient apres)
        const auto& b = sample->buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        double until = jmin (geo.heardForSource (frames), geo.heardAt (geo.area.getRight()) + 2.0);
        if (geo.releaseEnd >= 0.0)
            until = jmin (until, geo.releaseEnd + 2.0);
        while ((double) filtered.samples.size() < until)
        {
            const double at = geo.sourceForHeard ((double) filtered.samples.size());
            if (at >= (double) frames)
                break;
            const int i0 = jmax (0, (int) at), i1 = jmin (i0 + 1, frames - 1);
            const float part = (float) (at - (double) i0);
            float v = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                v += b.getSample (ch, i0) + part * (b.getSample (ch, i1) - b.getSample (ch, i0));
            v /= (float) channels;
            if (voice.hpfOn)
                v = filtered.hpf.process (v, 0);
            if (voice.lpfOn)
                v = filtered.lpf.process (v, 0);
            filtered.samples.push_back (v);
        }
        return filtered.samples;
    }

    void EnvelopeView::paintWave (Graphics& g, const Geometry& geo, const SampleData& sample, float scale) const
    {
        const auto accent = processor.getColour();
        const auto& area = geo.area;
        const float midY = area.getCentreY(), halfH = area.getHeight() * 0.5f;
        // Le fichier d'origine, en gris, reste en retrait ; ce qu'on entend, dans la couleur du son
        const auto rawColour = colours::cellOffAlt.brighter (0.3f);
        constexpr float rawFill = 0.32f, rawLine = 0.6f, heardFill = 0.6f;
        const int frames = sample.buffer.getNumSamples();
        auto heardGain = [&] (double pos) { return pos < geo.start ? 0.0f : envelopeAt (geo, geo.heardForSource (pos)); };

        // Filtre actif : ce qu'on entend est dessine apres le filtre (le gris reste le fichier d'origine)
        const std::vector<float>* after = voice.hpfOn || voice.lpfOn ? &filteredWave (geo) : nullptr;

        const int columns = jmax (1, roundToInt (area.getWidth() * scale));
        if ((geo.sourceAt (area.getRight()) - geo.sourceAt (area.getX())) / columns >= samplesPerColumnForBlocks)
        {
            // Chaque colonne : le bout du sample qu'on entend a ce moment (plus ou moins long selon la hauteur)
            const float w = 1.0f / scale;
            std::vector<double> edges ((size_t) columns + 1);
            for (int c = 0; c <= columns; ++c)
                edges[(size_t) c] = geo.sourceForHeard (geo.viewStart + geo.viewLength * c / columns);
            updatePeaks (sample, std::move (edges));
            WaveTrace raw (area, w), heard (area, w);
            auto addHeard = [&] (int c, float lo, float hi)
            {
                const float env = envelopeAt (geo, geo.viewStart + (c + 0.5) * geo.viewLength / columns);   // (0 avant le debut)
                if (env > 0.001f)
                    heard.add (c, lo * env * halfH, hi * env * halfH);
            };
            for (int c = 0; c < columns; ++c)
            {
                const float lo = jlimit (-1.0f, 1.0f, peaks.mins[(size_t) c]), hi = jlimit (-1.0f, 1.0f, peaks.maxs[(size_t) c]);
                if (hi < lo)
                    continue;
                raw.add (c, lo * halfH, hi * halfH);
                if (after == nullptr)
                    addHeard (c, lo, hi);
            }
            if (after != nullptr && ! after->empty())
            {
                const double last = (double) (after->size() - 1);
                auto valueAt = [&] (double h)
                {
                    const size_t i = (size_t) h, next = jmin (after->size() - 1, i + 1);
                    return (*after)[i] + (float) (h - (double) i) * ((*after)[next] - (*after)[i]);
                };
                for (int c = 0; c < columns; ++c)
                {
                    const double h0 = geo.viewStart + geo.viewLength * c / columns, h1 = h0 + geo.viewLength / columns;
                    if (h1 <= 0.0)
                        continue;
                    if (h0 > last)
                        break;
                    // La courbe entre les bords de la colonne : ses deux bouts, et les echantillons entre eux
                    const double from = jmax (0.0, h0), to = jmin (last, h1);
                    const float a = valueAt (from), b = valueAt (to);
                    float lo = jmin (a, b), hi = jmax (a, b);
                    const int first = (int) std::ceil (from), count = (int) std::floor (to) - first + 1;
                    if (count > 0)
                    {
                        const auto range = FloatVectorOperations::findMinAndMax (after->data() + first, count);
                        lo = jmin (lo, range.getStart());
                        hi = jmax (hi, range.getEnd());
                    }
                    addHeard (c, jlimit (-1.0f, 1.0f, lo * peaks.displayGain), jlimit (-1.0f, 1.0f, hi * peaks.displayGain));
                }
            }
            raw.paint (g, rawColour.withAlpha (rawFill), rawColour.withAlpha (rawLine));
            heard.paint (g, accent.withAlpha (heardFill), accent);
            return;
        }

        // Tres zoome : la vraie courbe, echantillon par echantillon (avec ses points quand on voit chacun)
        updateDisplayGain (sample);
        const auto& b = sample.buffer;
        const float gain = peaks.displayGain;
        g.setColour (Colours::white.withAlpha (0.12f));
        g.fillRect (area.getX(), midY, area.getWidth(), 1.0f);   // le zero
        Path raw, heard;
        const int first = jmax (0, (int) std::floor (geo.sourceAt (area.getX())) - 1);
        const int last = jmin (frames - 1, (int) std::ceil (geo.sourceAt (area.getRight())) + 1);
        const bool dots = geo.xForHeard (1.0 / geo.increment) - geo.xForHeard (0.0) > 6.0f;
        for (int i = first; i <= last; ++i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < b.getNumChannels(); ++ch)
                v += b.getSample (ch, i);
            v = jlimit (-1.0f, 1.0f, v / b.getNumChannels() * gain);
            const float x = geo.xForSource (i);
            const float yRaw = midY - v * halfH, yHeard = midY - v * heardGain (i) * halfH;
            if (i == first) raw.startNewSubPath (x, yRaw); else raw.lineTo (x, yRaw);
            if (after != nullptr)
                continue;
            if (i == first) heard.startNewSubPath (x, yHeard); else heard.lineTo (x, yHeard);
            if (dots)
            {
                g.setColour (accent);
                g.fillEllipse (x - 2.0f, yHeard - 2.0f, 4.0f, 4.0f);
            }
        }
        if (last < first)
            return;
        if (after != nullptr)
        {
            const int from = jmax (0, (int) std::floor (geo.viewStart) - 1);
            const int to = jmin ((int) after->size() - 1, (int) std::ceil (geo.viewStart + geo.viewLength) + 1);
            const bool eachDot = geo.xForHeard (1.0) - geo.xForHeard (0.0) > 6.0f;
            g.setColour (accent);
            for (int i = from; i <= to; ++i)
            {
                const float v = jlimit (-1.0f, 1.0f, (*after)[(size_t) i] * gain) * envelopeAt (geo, i);
                const Point<float> at (geo.xForHeard (i), midY - v * halfH);
                if (i == from) heard.startNewSubPath (at); else heard.lineTo (at);
                if (eachDot)
                    g.fillEllipse (Rectangle<float> (4.0f, 4.0f).withCentre (at));
            }
        }
        paintWaveLine (g, raw, midY, rawColour.withAlpha (rawFill), rawColour.withAlpha (rawLine), 1.2f);
        if (! heard.isEmpty())
            paintWaveLine (g, heard, midY, accent.withAlpha (heardFill), accent, 1.5f);
    }

    void EnvelopeView::paintPitch (Graphics& g, const Geometry& geo) const
    {
        const auto accent = processor.getColour();
        const auto& area = geo.area;
        const auto s = processor.currentSettings();
        const float perSemitone = area.getHeight() / jmax (0.01f, geo.pitchHigh - geo.pitchLow);
        const auto ends = endNote (geo, true);

        // Comme un piano roll : une bande par note (les touches noires plus sombres), un trait a sa hauteur exacte
        for (int n = (int) std::floor (geo.pitchLow); n <= (int) std::ceil (geo.pitchHigh); ++n)
        {
            const float y = geo.yForNote ((float) n);
            const Rectangle<float> row (area.getX(), y - perSemitone * 0.5f, area.getWidth(), perSemitone);
            if (MidiMessage::isMidiNoteBlack (jmax (0, n + 12)))
            {
                g.setColour (Colours::black.withAlpha (0.2f));
                g.fillRect (row);
            }
            if (ends.has_value() && n == roundToInt (ends->note))
            {
                g.setColour (accent.withAlpha (0.13f));   // la note ou le son se pose
                g.fillRect (row);
            }
            const bool isC = (n + 120) % 12 == 0;
            if (isC || perSemitone >= 5.0f)
            {
                g.setColour (Colours::white.withAlpha (isC ? 0.2f : 0.075f));
                g.fillRect (area.getX(), y - 0.5f, area.getWidth(), 1.0f);
            }
        }

        // Pendant qu'on tire un point avec Cmd : les demi-tons depuis la hauteur de base du son, la ou il se pose
        if (dragging.kind == Kind::point && ModifierKeys::currentModifiers.isCommandDown() && perSemitone >= 5.0f)
            for (int k = (int) std::ceil (geo.pitchLow - geo.basePitch); k <= (int) std::floor (geo.pitchHigh - geo.basePitch); ++k)
            {
                g.setColour (accent.withAlpha (k == 0 ? 0.6f : 0.3f));
                g.fillRect (area.getX(), geo.yForNote (geo.basePitch + (float) k) - 0.5f, area.getWidth(), 1.0f);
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
            g.drawDashedLine (Line<float> (area.getX(), y, area.getRight(), y), dashes, 2, 1.0f);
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
            if (p.position < geo.start || envelopeAt (geo, h, true) < 0.02f)
            {
                heardOpen = false;
                continue;
            }
            const float yHeard = geo.yForNote (p.note + s.transpose + (float) (drawnNote() - s.rootNote) + voice.pitchSemitones (h, p.position));
            if (heardOpen) heard.lineTo (x, yHeard); else heard.startNewSubPath (x, yHeard);
            heardOpen = true;
        }
        g.setColour (colours::textDim.withAlpha (0.8f));
        g.strokePath (file, PathStrokeType (1.3f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (accent);
        g.strokePath (heard, PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));

        // L'enveloppe de hauteur, autour de la hauteur entendue de base
        // (dessinee sans le Mix : elle passe par les points ; avec un Mix, ce qu'on entend en trait leger)
        const float startX = jmax (area.getX(), geo.xForHeard (0.0));
        auto envelopePath = [&] (const Voice& v)
        {
            Path path;
            path.startNewSubPath (startX, geo.yForNote (geo.basePitch + v.pitchSemitones (jmax (0.0, geo.heardAt (startX)), geo.sourceAt (startX))));
            for (float x = startX + 1.0f; x <= area.getRight(); x += 1.0f)
                path.lineTo (x, geo.yForNote (geo.basePitch + v.pitchSemitones (jmax (0.0, geo.heardAt (x)), geo.sourceAt (x))));
            return path;
        };
        if (std::abs (s.pitchMix - 1.0f) > 1.0e-4f || voice.link.followsPitch())
        {
            g.setColour (colours::text.withAlpha (0.4f));
            g.strokePath (envelopePath (voice), PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (colours::text.withAlpha (0.95f));
        g.strokePath (envelopePath (drawnVoice), PathStrokeType (2.2f, PathStrokeType::curved, PathStrokeType::rounded));

        // Au bout de la courbe : la note ou elle se termine (celle du fichier aussi, si elle est ailleurs)
        auto tag = [&] (const EndNote& end, bool main)
        {
            const auto text = noteText (end.note);
            const Font font (FontOptions (12.0f, Font::bold));
            const float width = GlyphArrangement::getStringWidth (font, text) + 12.0f, height = 17.0f, y = geo.yForNote (end.note);
            const float x = jlimit (area.getX() + 2.0f, area.getRight() - width - 2.0f, geo.xForSource (end.position) + 6.0f);
            // Au-dessus de la courbe si possible, la ou aucun point ne la cache
            const auto env = shownEnvelope();
            auto isFree = [&] (Rectangle<float> r)
            {
                if (r.getY() < area.getY() || r.getBottom() > area.getBottom())
                    return false;
                for (int i = 0; i < env.count; ++i)
                    if (r.expanded (8.0f).contains (handlePosition (geo, Handle::point (i))))
                        return false;
                return true;
            };
            Rectangle<float> box (x, jlimit (area.getY() + 1.0f, area.getBottom() - height - 1.0f, y - height - 8.0f), width, height);
            for (float top : { y - height - 8.0f, y - height - 18.0f, y - height - 28.0f, y + 8.0f, y + 18.0f, y + 28.0f })
                if (isFree (box.withY (top)))
                {
                    box.setY (top);
                    break;
                }
            g.setColour (main ? accent : colours::background.withAlpha (0.85f));
            g.fillRoundedRectangle (box, 4.0f);
            g.setColour (main ? Colours::black : colours::textDim.brighter (0.3f));
            g.setFont (font);
            g.drawText (text, box, Justification::centred);
        };
        if (const auto original = endNote (geo, false); original.has_value() && (! ends.has_value() || std::abs (original->note - ends->note) > 0.5f))
            tag (*original, false);
        if (ends.has_value())
            tag (*ends, true);
    }

    std::optional<EnvelopeView::EndNote> EnvelopeView::endNote (const Geometry& geo, bool heard) const
    {
        // La hauteur du sample sur ses 50 dernieres ms (mediane : un dernier point de travers ne compte pas), puis
        // Transpose et l'enveloppe la ou la courbe s'arrete
        const auto s = processor.currentSettings();
        std::vector<float> last;
        double position = -1.0;
        const auto& points = pitchTrack();
        for (auto p = points.rbegin(); p != points.rend(); ++p)
        {
            if (p->note < 0.0f)
                continue;
            if (last.size() >= 3 && position - p->position > 0.05 * geo.rate)
                break;
            if (heard && (p->position < geo.start || envelopeAt (geo, geo.heardForSource (p->position)) < 0.02f))
                continue;
            position = jmax (position, p->position);
            last.push_back (p->note);
        }
        if (last.empty())
            return std::nullopt;
        const auto middle = last.begin() + (std::ptrdiff_t) (last.size() / 2);
        std::nth_element (last.begin(), middle, last.end());
        return EndNote { *middle + (heard ? s.transpose + (float) (drawnNote() - s.rootNote) + voice.pitchSemitones (geo.heardForSource (position), position) : 0.0f), position };
    }

    String EnvelopeView::noteText (float note)
    {
        const int nearest = roundToInt (note), cents = roundToInt ((note - (float) nearest) * 100.0f);
        const auto name = MidiMessage::getMidiNoteName (nearest, true, true, 3);
        return std::abs (cents) < 5 ? name : name + (cents > 0 ? " +" : " ") + String (cents) + " ct";
    }

    void EnvelopeView::paintNoteNames (Graphics& g, const Geometry& geo) const
    {
        const Rectangle<float> column (geo.area.getX() - noteColumn, geo.area.getY(), noteColumn - 2.0f, geo.area.getHeight());
        const float perSemitone = column.getHeight() / jmax (0.01f, geo.pitchHigh - geo.pitchLow);
        Graphics::ScopedSaveState clip (g);
        g.reduceClipRegion (column.toNearestInt());
        g.setColour (Colours::white.withAlpha (overNotes || notesDragged.has_value() ? 0.09f : 0.05f));
        g.fillRect (column);

        const auto ends = endNote (geo, true);
        const int landed = ends.has_value() ? roundToInt (ends->note) : -1000;
        constexpr float textHeight = 11.0f;
        for (int n = (int) std::floor (geo.pitchLow); n <= (int) std::ceil (geo.pitchHigh); ++n)
        {
            const float y = geo.yForNote ((float) n);
            const int key = (n + 120) % 12;
            if (MidiMessage::isMidiNoteBlack (key))
            {
                g.setColour (Colours::black.withAlpha (0.3f));
                g.fillRect (column.withY (y - perSemitone * 0.5f).withHeight (perSemitone));
            }
            // Autant de noms que la place le permet : tous, puis C E G, puis les C ; celui ou le son se pose, toujours
            const bool shown = perSemitone >= textHeight || key == 0 || (perSemitone >= 4.5f && (key == 4 || key == 7));
            const auto text = column.withY (y - textHeight * 0.5f).withHeight (textHeight);
            if (n == landed || ! shown || text.getY() < column.getY() - 1.0f || text.getBottom() > column.getBottom() + 1.0f
                || std::abs ((float) (n - landed)) * perSemitone < textHeight + 2.0f)
                continue;
            g.setFont (FontOptions (10.5f, key == 0 ? Font::bold : Font::plain));
            g.setColour (key == 0 ? colours::text : colours::textDim);
            g.drawText (MidiMessage::getMidiNoteName (n, true, true, 3), text, Justification::centred);
        }
        if (ends.has_value() && ends->note > geo.pitchLow - 0.5f && ends->note < geo.pitchHigh + 0.5f)
        {
            const auto box = column.withY (geo.yForNote ((float) landed) - 7.5f).withHeight (15.0f);
            g.setColour (processor.getColour());
            g.fillRoundedRectangle (box, 3.0f);
            g.setColour (Colours::black);
            g.setFont (FontOptions (11.0f, Font::bold));
            g.drawText (MidiMessage::getMidiNoteName (landed, true, true, 3), box, Justification::centred);
        }
    }

    Colour EnvelopeView::envelopeColour() const
    {
        // La ligne de l'enveloppe : la couleur du son, eclaircie pour passer devant la forme d'onde
        return processor.getColour().interpolatedWith (Colours::white, 0.45f);
    }

    void EnvelopeView::paintHalo (Graphics& g, Point<float> p) const
    {
        // Comme ShaperBox : sous la souris, un halo de la couleur du son montre la zone ou le point s'attrape
        // (sur un fond sombre : il se voit aussi par-dessus la forme d'onde, de la meme couleur)
        const auto halo = Rectangle<float> (2.0f * pointGrab, 2.0f * pointGrab).withCentre (p);
        g.setColour (colours::background.withAlpha (0.4f));
        g.fillEllipse (halo);
        g.setColour (processor.getColour().withAlpha (0.28f));
        g.fillEllipse (halo);
    }

    void EnvelopeView::paintDot (Graphics& g, Point<float> p, Colour c, bool big) const
    {
        const float r = big ? handleRadius + 1.5f : handleRadius;
        if (big)
            paintHalo (g, p);
        g.setColour (colours::background);
        g.fillEllipse (Rectangle<float> (2 * r + 3.0f, 2 * r + 3.0f).withCentre (p));
        g.setColour (c);
        g.fillEllipse (Rectangle<float> (2 * r, 2 * r).withCentre (p));
    }

    void EnvelopeView::paintNoteOff (Graphics& g, const Geometry& geo, Point<float> p, bool big) const
    {
        // Le relachement de la note ne se confond pas avec les points : un rond de la couleur du son cercle de blanc,
        // sur un trait pointille
        const auto& area = geo.area;
        const float dashes[] = { 3.0f, 3.0f };
        g.setColour (Colours::white.withAlpha (big ? 0.8f : 0.45f));
        g.drawDashedLine (Line<float> (p.x, area.getY(), p.x, area.getBottom()), dashes, 2, 1.0f);
        if (big)
            paintHalo (g, p);
        auto disc = [&] (float r) { g.fillEllipse (Rectangle<float> (2.0f * r, 2.0f * r).withCentre (p)); };
        const float r = big ? 8.0f : 6.5f;
        g.setColour (colours::background);
        disc (r + 2.0f);
        g.setColour (Colours::white);
        disc (r);
        g.setColour (processor.getColour());
        disc (r - 2.5f);
    }

    void EnvelopeView::paintPoint (Graphics& g, Point<float> p, Envelope::Type type, bool big) const
    {
        // Comme ShaperBox : Hard, un rond blanc sur la courbe ; Smooth, un anneau blanc (souvent dans le vide :
        // la courbe s'etire vers lui) ; Step, un rond blanc barre d'un palier
        const float r = (type == Envelope::Type::smooth ? handleRadius - 0.5f : handleRadius + 1.0f) + (big ? 1.5f : 0.0f);
        if (big)
            paintHalo (g, p);
        const auto disc = Rectangle<float> (2 * r, 2 * r).withCentre (p);
        if (type == Envelope::Type::smooth)
        {
            g.setColour (colours::background.withAlpha (0.55f));
            g.fillEllipse (disc);
            g.setColour (Colours::white);
            g.drawEllipse (disc.reduced (0.8f), 1.6f);
            return;
        }
        g.setColour (colours::background);
        g.fillEllipse (disc.expanded (1.5f));
        g.setColour (Colours::white);
        g.fillEllipse (disc);
        if (type == Envelope::Type::step)
        {
            g.setColour (colours::background);
            g.fillRoundedRectangle (Rectangle<float> (r * 1.3f, 1.8f).withCentre (p), 0.9f);
        }
    }

    void EnvelopeView::paintEnvelopeHandles (Graphics& g, const Geometry& geo) const
    {
        const auto env = shownEnvelope();
        for (int i = 0; i < env.count; ++i)
        {
            const auto h = Handle::point (i);
            paintPoint (g, handlePosition (geo, h), env[i].type, hover == h || dragging == h);
        }
        if (! pitchView)
        {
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
        if (pitchView)
            paintNoteNames (g, geo);

        {
            // Tout ce qui suit la forme d'onde reste dans la zone (zoom)
            Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (area.expanded (8.0f, 6.0f).toNearestInt().getIntersection (getLocalBounds().withTrimmedTop ((int) headerHeight)));

            // Grille au tempo (plus fine quand on zoome), a partir du debut du son
            const double gridAt = gridStep (geo);
            const int perBeat = jmax (1, roundToInt (60.0 / jmax (1.0, processor.getBpm()) * geo.rate / gridAt));
            if (geo.xForHeard (gridAt) - geo.xForHeard (0.0) > 6.0f)
                for (int k = jmax (1, (int) std::floor (geo.heardAt (area.getX()) / gridAt));; ++k)
                {
                    const float x = geo.xForHeard (k * gridAt);
                    if (x > area.getRight())
                        break;
                    g.setColour (Colours::white.withAlpha (k % perBeat == 0 ? 0.09f : 0.035f));   // les temps plus marques
                    g.fillRect (x, area.getY(), 1.0f, area.getHeight());
                }

            const float startX = geo.xForSource (geo.start);
            {
                Graphics::ScopedSaveState waveClip (g);
                g.reduceClipRegion (area.toNearestInt());
                {
                    // Le son joue : avec les reglages des parties tonale / bruit ; par-dessus, en contour, l'autre son
                    // ou le sidechain si on l'a demande
                    const auto played = processor.getShownSample();
                    paintWave (g, geo, played != nullptr ? *played : *sample, scale);
                    if (shownWave() != SamplerProcessor::WaveSource::own)
                        paintOtherWave (g, geo, scale);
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
                    // L'enveloppe de volume (avec le release) : la ligne passe par les points (sans le Mix) ;
                    // avec un Mix, ce qu'on entend en trait leger (et en fond)
                    const float from = jmax (startX, area.getX());
                    auto curveFor = [&] (bool drawn)
                    {
                        Path curve;
                        curve.startNewSubPath (from, startX >= area.getX() ? area.getBottom() : geo.yFor (envelopeAt (geo, geo.heardAt (from), drawn)));
                        const float step = 1.0f / scale;
                        for (float x = from; x <= area.getRight(); x += step)
                            curve.lineTo (x, geo.yFor (envelopeAt (geo, geo.heardAt (x), drawn)));
                        return curve;
                    };
                    const bool mixed = std::abs (processor.currentSettings().ampMix - 1.0f) > 1.0e-4f || relayGain (geo, 0.0) < 1.0f || relayGain (geo, 1.0e9) < 1.0f;
                    const auto heardCurve = curveFor (false);
                    Path fill (heardCurve);
                    fill.lineTo (area.getRight(), area.getBottom());
                    fill.lineTo (from, area.getBottom());
                    fill.closeSubPath();
                    g.setColour (accent.withAlpha (0.08f));
                    g.fillPath (fill);
                    if (mixed)
                    {
                        g.setColour (Colours::white.withAlpha (0.4f));
                        g.strokePath (heardCurve, PathStrokeType (1.4f, PathStrokeType::curved, PathStrokeType::rounded));
                    }
                    g.setColour (envelopeColour());
                    g.strokePath (mixed ? curveFor (true) : heardCurve, PathStrokeType (2.4f, PathStrokeType::curved, PathStrokeType::rounded));
                }

                // La ligne qu'on courbe (release, attaque) : en blanc
                for (auto k : { Kind::releaseCurve, Kind::attackCurve })
                {
                    if (hover.kind != k && dragging.kind != k)
                        continue;
                    const double first = k == Kind::releaseCurve ? geo.releaseStart : 0.0;
                    const double until = k == Kind::releaseCurve ? geo.releaseEnd : geo.heardForMs (env[0].ms);
                    Path line;
                    const float x0 = jmax (area.getX(), geo.xForHeard (first)), x1 = jmin (area.getRight(), geo.xForHeard (until));
                    line.startNewSubPath (x0, geo.yFor (envelopeAt (geo, geo.heardAt (x0), true)));
                    for (float x = x0 + 0.5f; x <= x1; x += 0.5f)
                        line.lineTo (x, geo.yFor (envelopeAt (geo, geo.heardAt (x), true)));
                    g.setColour (Colours::white);
                    g.strokePath (line, PathStrokeType (3.0f, PathStrokeType::curved, PathStrokeType::rounded));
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
            if (isAvailable (geo, handle (Kind::handoff)))
                vline (Kind::handoff, colours::text, false);   // le relais entre les deux samplers
            if (! gateMode || pitchView)
                vline (Kind::end, geo.hasLength ? colours::text : colours::textDim, ! geo.hasLength);

            // Points
            paintEnvelopeHandles (g, geo);
            if (gateMode && ! pitchView)
            {
                // Gate : le note off (la fin de la duree), un rond de la couleur du son
                const auto h = handle (Kind::end);
                paintNoteOff (g, geo, handlePosition (geo, h), hover == h || dragging == h);
            }

            if (hoverSpot.has_value() && dragging.kind == Kind::none)
            {
                // Comme ShaperBox : un petit point de la couleur de la courbe suit la souris ; un clic l'y pose
                const auto dot = Rectangle<float> (9.0f, 9.0f).withCentre (hoverSpot->position);
                g.setColour (colours::background);
                g.fillEllipse (dot.expanded (1.5f));
                g.setColour (pitchView ? colours::text : envelopeColour());
                g.fillEllipse (dot);
            }

            // Voix qui jouent
            g.setColour (colours::text);
            for (auto pos : processor.playPositions())
                if (const float x = geo.xForSource (pos); x >= area.getX() && x < area.getRight())
                    g.fillRect (x - 0.5f, area.getY(), 1.5f, area.getHeight());
        }

        // Entre AMP / PITCH et Fit / Snap : les messages du sampler (et le zoom)
        auto header = getLocalBounds().reduced (10, 3).removeFromTop ((int) headerHeight - 2);
        header.setLeft ((clearButton.isVisible() ? clearButton.getRight() : detectButton.isVisible() ? detectButton.getRight() : pitchButton.getRight()) + 12);
        header.setRight ((fitButton.isVisible() ? fitButton.getX() : gridButton.getX()) - 10);
        g.setFont (FontOptions (11.5f));
        g.setColour (colours::textDim);
        String info = processor.getStatus();
        if (info.isEmpty() && ! pitchView && env.count <= 1 && hover.kind == Kind::none && dragging.kind == Kind::none)
            info = fr ("Click to add points  ·  click a point: hard / smooth");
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

    // ---------------------------------------------------------------- reglages

    SamplerSettingsPanel::SamplerSettingsPanel (SamplerProcessor& p) : processor (p)
    {
        selector.setColour (ColourSelector::backgroundColourId, Colours::transparentBlack);
        selector.setCurrentColour (processor.getColour(), dontSendNotification);
        selector.addChangeListener (this);
        addAndMakeVisible (selector);
        defaultColour.setTooltip ("Back to the original colour");
        defaultColour.onClick = [this]
        {
            processor.setPreferredColour (defaultSamplerColour());
            refresh();
        };
        addAndMakeVisible (defaultColour);

        keepTime.setTooltip ("The curves stay locked to time: Transpose does not change the groove");
        followPitch.setTooltip ("The curves stretch with the sample, like playing the shaped sound faster or slower");
        keepTime.onClick = [this] { processor.setFollowingPitch (false); refresh(); };
        followPitch.onClick = [this] { processor.setFollowingPitch (true); refresh(); };
        keepTime.setConnectedEdges (Button::ConnectedOnRight);
        followPitch.setConnectedEdges (Button::ConnectedOnLeft);
        for (auto* b : { &keepTime, &followPitch })
        {
            b->setColour (TextButton::textColourOnId, Colours::black);
            addAndMakeVisible (*b);
        }
        setSize (300, 400);
        refresh();
    }

    SamplerSettingsPanel::~SamplerSettingsPanel() { selector.removeChangeListener (this); }

    void SamplerSettingsPanel::changeListenerCallback (ChangeBroadcaster*)
    {
        if (const auto c = selector.getCurrentColour().withAlpha (1.0f); c != processor.getColour())
            processor.setPreferredColour (c);
        refresh();
    }

    void SamplerSettingsPanel::refresh()
    {
        const auto colour = processor.getColour();
        selector.setCurrentColour (colour, dontSendNotification);
        defaultColour.setEnabled (colour != defaultSamplerColour());
        keepTime.setToggleState (! processor.isFollowingPitch(), dontSendNotification);
        followPitch.setToggleState (processor.isFollowingPitch(), dontSendNotification);
        for (auto* b : { &keepTime, &followPitch })
            b->setColour (TextButton::buttonOnColourId, colour);
        repaint();
    }

    void SamplerSettingsPanel::resized()
    {
        auto r = getLocalBounds().reduced (14, 12);
        shapeTitle = r.removeFromTop (18);
        r.removeFromTop (6);
        auto row = r.removeFromTop (26);
        keepTime.setBounds (row.removeFromLeft (row.getWidth() / 2));
        followPitch.setBounds (row);
        r.removeFromTop (6);
        shapeNote = r.removeFromTop (30);
        r.removeFromTop (12);
        auto head = r.removeFromTop (22);
        defaultColour.setBounds (head.removeFromRight (70));
        colourTitle = head;
        r.removeFromTop (6);
        selector.setBounds (r);
    }

    void SamplerSettingsPanel::paint (Graphics& g)
    {
        g.setColour (colours::text);
        g.setFont (FontOptions (13.5f, Font::bold));
        g.drawText ("Curves when the pitch changes", shapeTitle, Justification::centredLeft);
        g.drawText ("Colour of every Dovaky Sampler", colourTitle, Justification::centredLeft);
        g.setColour (colours::textDim);
        g.setFont (FontOptions (11.5f));
        g.drawFittedText (processor.isFollowingPitch() ? "Transpose, Fine and the note played stretch the curves with the sample. Saved in the project."
                                                       : "Transpose, Fine and the note played leave the curves in time. Saved in the project.",
                          shapeNote, Justification::topLeft, 2, 1.0f);
    }

    // ---------------------------------------------------------------- editeur

    SamplerEditor::SamplerEditor (SamplerProcessor& p, SamplerProcessor* linkOwner)
        : AudioProcessorEditor (p), processor (p), owner (linkOwner), envelope (p),
          keyboard (p.keyboard, MidiKeyboardComponent::horizontalKeyboard)
    {
        setLookAndFeel (&look);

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
        fillCategoryMenu();
        category.setTooltip ("Sound type");
        category.setColour (ComboBox::backgroundColourId, colours::background);
        category.onOpen = [this] { fillCategoryMenu(); };
        category.onChange = [this] { chooseCategory (category.getSelectedId()); };
        addAndMakeVisible (category);

        style.onOpen = [this] { openStylePicker(); };
        addAndMakeVisible (style);

        prev.onClick = [this] { processor.stepSample (-1); };
        next.onClick = [this] { processor.stepSample (+1); };
        dice.onClick = [this] { processor.randomSample(); };
        play.onClick = [this]
        {
            // Relie : les deux ensemble, comme deux layers (sauf si A est en solo)
            if (auto* other = processor.linkedSampler(); other != nullptr && processor.apvts.getRawParameterValue (ids::solo)->load() < 0.5f)
            {
                other->previewNote (other->shownNote());
                processor.previewNote (processor.shownNote());
            }
            else
            {
                processor.previewNote (processor.currentSettings().rootNote, false);
            }
        };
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

        // Sous la courbe : la forme d'onde du son edite, plus (en contour) l'autre son ou le sidechain ; un clic sur
        // le bouton allume revient au son seul
        auto setupWave = [this] (TextButton& b, const String& tip, SamplerProcessor::WaveSource source)
        {
            b.setTooltip (tip);
            b.setColour (TextButton::buttonColourId, Colours::transparentBlack);
            b.setColour (TextButton::textColourOnId, Colours::black);
            b.onClick = [this, source]
            {
                linkHost().setWaveSource (envelope.shownWave() == source ? SamplerProcessor::WaveSource::own : source);
                refreshControls();
                envelope.repaint();
            };
            addAndMakeVisible (b);
        };
        setupWave (waveLayer, fr ("Shows the other sound (A or B) as you hear it, outlined over the waveform (click again: off)"),
                   SamplerProcessor::WaveSource::otherLayer);
        setupWave (waveSidechain, fr ("Shows the sidechain input, outlined over the waveform at its real level, from the start of the last note, "
                                      "then again every bar "
                                      "(to shape this sound around another track, a kick…; click again: off). "
                                      "Send a track to the sidechain input of Dovaky Sampler, then play a note"),
                   SamplerProcessor::WaveSource::sidechain);
        alignButton.setTooltip (fr ("Like a phase aligner: puts this sound in phase with the sound shown by moving it (Offset, "
                                    "-50 to +50 ms) and rotating its phase (Phase). B / A: at once. SC: listens for 4 seconds "
                                    "(play notes with the sidechain; click again: stop), then aligns on all the notes heard. "
                                    "Nothing shown: rotates the phase so the waveform is as symmetric as possible (lower peaks)"));
        alignButton.setColour (TextButton::buttonColourId, Colours::white.withAlpha (0.06f));
        alignButton.setClickingTogglesState (false);
        alignButton.onClick = [this]
        {
            envelope.alignPhase();
            refreshControls();
        };
        alignLed.setTooltip (fr ("Offset + Phase on / off: hear the sound with and without them (Align's setting is kept)"));
        alignLed.onClick = [this]
        {
            if (auto* param = processor.apvts.getParameter (processor.pid (ids::alignBypass)))
            {
                param->beginChangeGesture();
                param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
                param->endChangeGesture();
            }
            processor.updateParts();
            processor.updateLatency();
            refreshControls();
            envelope.repaint();
        };
        addAndMakeVisible (alignLed);
        addAndMakeVisible (alignButton);
        waveLabel.setText ("Wave", dontSendNotification);
        waveLabel.setJustificationType (Justification::centred);
        waveLabel.setFont (FontOptions (10.0f));
        waveLabel.setColour (Label::textColourId, colours::textDim);
        addAndMakeVisible (waveLabel);

        addKnob (ids::start, "Start", "Start of the sound in the sample (ms)");
        addKnob (ids::release, "Release", "Fade after the end of the length, or of the note in Gate (ms)");
        addKnob (ids::glide, "Glide", "Mono: a note played while the previous one is held slides to its pitch (ms; 0: off)");
        addKnob (ids::ampMix, "Mix", "How much of the volume envelope you hear (0 %: none, the sound stays at full volume)");
        addKnob (ids::ampTime, "Time", "Stretches the volume envelope: x2 = twice as slow, x0.5 = twice as fast");
        addKnob (ids::pitchMix, "Mix", "How much of the pitch envelope you hear (negative: upside down)");
        addKnob (ids::pitchTimeScale, "Time", "Stretches the pitch envelope: x2 = twice as slow, x0.5 = twice as fast");
        addKnob (ids::offset, "Offset", "Moves this sound later (+) or earlier (-) than the note, up to 50 ms (Align sets it). "
                                        "Earlier: the plugin reports a latency that the host compensates");
        addKnob (ids::phase, "Phase", "Phase rotation of this sound (Align sets it): the same frequencies, shifted in their cycle, "
                                      "so the waveform changes (180: upside down)");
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
        for (int i = 0; i < (int) slopeButtons.size(); ++i)
        {
            auto& b = slopeButtons[(size_t) i];
            b.setTooltip (String (i == 0 ? "Slope of the low cut" : "Slope of the high cut") + ": 12, 24, 36 or 48 dB per octave");
            b.onClick = [this, i] { showSlopeMenu (i); };
            addAndMakeVisible (b);
        }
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

        // Mute et Solo de A et B
        for (int l = 0; l < numLayers; ++l)
        {
            auto setup = [this, l] (TextButton& b, const char* id, const char* text, const String& tip, Colour on)
            {
                b.setButtonText (text);
                b.setTooltip (tip);
                b.setColour (TextButton::buttonOnColourId, on);
                b.setColour (TextButton::textColourOnId, Colours::black);
                b.onClick = [this, id, l] { toggleLayer (id, l); };
                addAndMakeVisible (b);
            };
            const String name = l == 0 ? "A" : "B";
            setup (muteButtons[(size_t) l], ids::mute, "M", "Mute sound " + name, Colour (0xffff6b5e));
            setup (soloButtons[(size_t) l], ids::solo, "S", "Solo: hear only sound " + name, Colour (0xffffc23d));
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
        settingsButton.onClick = [this] { openSettings(); };
        for (auto* b : { &undoButton, &redoButton, &settingsButton })
            addAndMakeVisible (*b);

        keyboard.setAvailableRange (36, 84);   // C1 a C5, sans defilement
        keyboard.setScrollButtonsVisible (false);
        addAndMakeVisible (keyboard);

        // Lien avec un autre sampler : un onglet de plus, sa diode allume ou coupe tout le lien
        linkTabButton.setTooltip ("Fits sound A to the linked Dovaky Sampler: phase, handoff, pitch");
        linkTabButton.setColour (TextButton::buttonColourId, Colours::transparentBlack);
        linkTabButton.setColour (TextButton::buttonOnColourId, Colours::transparentBlack);
        linkTabButton.setColour (TextButton::textColourOffId, colours::textDim);
        linkTabButton.setColour (TextButton::textColourOnId, colours::text);
        linkTabButton.setWantsKeyboardFocus (false);
        linkTabButton.onClick = [this]
        {
            linkHost().setLinkTabShown (true);
            resized();
            refreshControls();
            repaint();
        };
        addChildComponent (linkTabButton);
        linkLed.setTooltip ("Link on / off: hear sound A with and without it (the settings are kept)");
        linkLed.onClick = [this]
        {
            auto* param = linkHost().apvts.getParameter (ids::linkOn);
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getValue() > 0.5f ? 0.0f : 1.0f);
            param->endChangeGesture();
            linkHost().updateLink();
            refreshControls();
        };
        addChildComponent (linkLed);
        envelope.setOwner (owner);
        LinkHub::get().addListener (this);
        if (owner == nullptr)
            tooltips = std::make_unique<TooltipWindow> (this, 600);
        shownLayer = processor.getEditLayer();

        processor.addChangeListener (this);
        // Un sampler tout neuf : un son tire au hasard, comme une piste de Dovaky Beat
        if (owner == nullptr && processor.getSample() == nullptr && processor.getSampleFile() == File())
            processor.randomSample();
        envelope.onLargeClicked = [this]
        {
            // (montre dans un autre editeur : c'est lui qui s'agrandit)
            auto* top = owner != nullptr ? findParentComponentOfClass<SamplerEditor>() : this;
            if (top != nullptr)
                top->setLarge (! isLarge());
        };
        shownLarge = isLarge();
        envelope.setLarge (shownLarge);
        if (owner == nullptr)
        {
            const auto size = wantedSize();
            setSize (size.x, size.y);
        }
        applyColour();
        refreshBrowser();
        refreshControls();
        updateLinkedEditor();
        startTimerHz (30);
    }

    SamplerEditor::~SamplerEditor()
    {
        LinkHub::get().removeListener (this);
        linkedEditor = nullptr;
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
                                     : key == ids::offset ? " ms"
                                     : key == ids::velocity || key == ids::ampMix || key == ids::pitchMix ? " %"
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

    void SamplerEditor::showSlopeMenu (int filter)
    {
        const char* id = filter == 0 ? ids::hpfSlope : ids::lpfSlope;
        const int current = roundToInt (processor.apvts.getRawParameterValue (processor.pid (id))->load());
        PopupMenu menu;
        for (int i = 0; i < Settings::numSlopes; ++i)
            menu.addItem (i + 1, String (12 * (i + 1)) + " dB / oct", true, i == current);
        menu.setLookAndFeel (&getLookAndFeel());
        Component::SafePointer<SamplerEditor> safe (this);
        menu.showMenuAsync (PopupMenu::Options().withTargetComponent (slopeButtons[(size_t) filter]), [safe, id] (int chosen)
        {
            if (safe != nullptr && chosen > 0)
                safe->setChoice (id, chosen - 1);
        });
    }

    void SamplerEditor::fillCategoryMenu()
    {
        const int selected = category.getSelectedId();
        const auto text = category.getText();
        category.clear (dontSendNotification);
        menuSamplers.clear();
        if (owner == nullptr && processor.getEditLayer() == 1)
            if (const auto others = LinkHub::get().others (&processor); ! others.isEmpty())
            {
                category.addSectionHeading ("IN THIS SET");
                for (auto* other : others)
                {
                    category.addItem (other->nameInSet(), firstSamplerId + menuSamplers.size());
                    menuSamplers.add (other->getUid());
                }
                category.addSeparator();
            }
        for (int c = 0; c < numCategories; ++c)
            if (isLaneCategory (c) && ! isLoopOnlyCategory (c))
                category.addItem (String::fromUTF8 (categoryInfo (c).label), c + 1);
        if (showsLinked())
        {
            int id = 0;
            if (const auto* other = processor.linkedSampler())
                id = firstSamplerId + menuSamplers.indexOf (other->getUid());
            category.setSelectedId (id, dontSendNotification);
            category.setText (processor.getLinkName(), dontSendNotification);
        }
        else if (selected > 0 && selected < firstSamplerId)
        {
            category.setSelectedId (selected, dontSendNotification);
        }
        else
        {
            category.setText (text, dontSendNotification);
        }
    }

    void SamplerEditor::chooseCategory (int id)
    {
        if (id >= firstSamplerId)
        {
            if (auto* other = LinkHub::get().find (menuSamplers[id - firstSamplerId], &processor); other != nullptr && other != processor.linkedSampler())
                processor.linkTo (other);
        }
        else if (id > 0)
        {
            const bool wasLinked = processor.isLinked() && processor.getEditLayer() == 1;
            if (wasLinked)
                processor.unlink();
            processor.setCategory (id - 1);
            if (wasLinked && ! processor.hasLayerSound (1))
                processor.randomSample();
        }
        updateLinkedEditor();
        refreshBrowser();
        refreshControls();
    }

    void SamplerEditor::samplerGone (SamplerProcessor& gone)
    {
        if (linkedEditor != nullptr && &linkedEditor->processor == &gone)
        {
            linkedEditor = nullptr;
            repaint();
        }
    }

    void SamplerEditor::updateLinkedEditor()
    {
        auto* other = showsLinked() ? processor.linkedSampler() : nullptr;
        // L'autre montre lui-meme un sampler relie : ses reglages a lui sont derriere son bouton A
        if (other != nullptr && other->isLinked() && other->getEditLayer() == 1)
            other = nullptr;
        if ((linkedEditor != nullptr ? &linkedEditor->processor : nullptr) != other)
        {
            linkedEditor = nullptr;
            if (other != nullptr)
            {
                linkedEditor = std::make_unique<SamplerEditor> (*other, &processor);
                addAndMakeVisible (*linkedEditor);
            }
            resized();
            repaint();
        }
        if (shownLinked != linkHost().isLinked())
        {
            shownLinked = linkHost().isLinked();
            resized();
            refreshControls();
            repaint();
        }
    }

    void SamplerEditor::switchLayer (int layer)
    {
        processor.setEditLayer (layer);
        attachKnobs();
        updateLinkedEditor();
        resized();
    }

    void SamplerEditor::attachKnobs()
    {
        shownLayer = processor.getEditLayer();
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

    void SamplerEditor::toggleLayer (const char* id, int layer)
    {
        auto set = [this] (const String& name, bool on)
        {
            auto* param = processor.apvts.getParameter (name);
            if (param == nullptr || (param->getValue() > 0.5f) == on)
                return;
            param->beginChangeGesture();
            param->setValueNotifyingHost (on ? 1.0f : 0.0f);
            param->endChangeGesture();
        };
        const bool on = processor.apvts.getRawParameterValue (paramId (id, layer))->load() < 0.5f;
        set (paramId (id, layer), on);
        if (on && String (id) == ids::solo)
        {
            // Un seul Solo a la fois, et on l'entend
            set (paramId (ids::solo, 1 - layer), false);
            set (paramId (ids::mute, layer), false);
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
        StylePicker::open (std::move (picker), style);
    }

    void SamplerEditor::openFilter()
    {
        auto popup = std::make_unique<FilterPopup> (processor.getFilter(), processor.getColour());
        Component::SafePointer<SamplerEditor> safe (this);
        popup->onChange = [safe] (const String& text) { if (safe != nullptr) safe->processor.setFilter (text); };
        popup->onReturn = [safe] { if (safe != nullptr) safe->processor.randomSample(); };
        CallOutBox::launchAsynchronously (std::move (popup), filterButton.getScreenBounds(), nullptr);
    }

    void SamplerEditor::openSettings()
    {
        CallOutBox::launchAsynchronously (std::make_unique<SamplerSettingsPanel> (processor), settingsButton.getScreenBounds(), nullptr);
    }

    void SamplerEditor::applyColour()
    {
        const auto colour = processor.getColour();
        shownColour = colour;
        for (auto& [id, k] : knobs)
            k.slider.setColour (Slider::rotarySliderFillColourId, colour);
        for (auto* b : { &oneShot, &gate, &mono, &poly, &rootOnC, &preFilter, &postFilter, &tonalSolo, &noiseSolo, &layerA, &layerB, &layerOn })
            b->setColour (TextButton::buttonOnColourId, colour);
        for (auto* sl : { &volumeA, &volumeB })
            sl->setColour (Slider::rotarySliderFillColourId, colour);
        for (auto& b : lengthButtons)
            b.setColour (TextButton::buttonOnColourId, colour);
        waveLayer.setColour (TextButton::buttonOnColourId, colour);
        waveSidechain.setColour (TextButton::buttonOnColourId, colours::text);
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

        if (owner != nullptr)
        {
            envelope.refreshButtons();
            envelope.repaint();
            return;   // le choix du son est chez lui
        }
        if (showsLinked())
        {
            fillCategoryMenu();
            category.setTooltip ("The Dovaky Sampler linked to sound A: its settings are below, a change here changes it there");
            soundName.setText ({}, dontSendNotification);   // deja dans le selecteur
            soundName.setTooltip ({});
            return;
        }
        category.setTooltip ("Sound type");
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
        {
            // Le bouton du layer porte le nom de l'autre son : « B » en editant A, « A » en editant B
            const auto shown = envelope.shownWave();
            const int edited = processor.getEditLayer();
            waveLayer.setButtonText (owner == nullptr && edited == 0 ? "B" : "A");
            alignButton.setEnabled (processor.getLayerPlayedSample (edited) != nullptr);
            // Align : "Listen" pendant l'ecoute du sidechain ; son message en info-bulle
            const bool listening = envelope.isListening();
            alignButton.setButtonText (listening ? "Listen" : "Align");
            alignButton.setToggleState (listening, dontSendNotification);
            if (const auto message = envelope.getAlignMessage(); message.isNotEmpty())
                alignButton.setTooltip (message);
            const bool bypassed = processor.isAlignBypassed (edited);
            alignLed.setLed (! bypassed, ! bypassed && (std::abs (processor.offsetMs (edited)) > 0.005f
                                                       || std::abs (processor.phaseDegrees (edited)) > 0.05f), processor.getColour());
            for (auto* id : { ids::offset, ids::phase })
                knob (id).slider.setAlpha (bypassed ? 0.45f : 1.0f);
            waveLayer.setToggleState (shown == SamplerProcessor::WaveSource::otherLayer, dontSendNotification);
            waveSidechain.setToggleState (shown == SamplerProcessor::WaveSource::sidechain, dontSendNotification);
            waveLayer.setEnabled (envelope.hasOtherWave());
        }
        oneShot.setToggleState (! s.gate, dontSendNotification);
        gate.setToggleState (s.gate, dontSendNotification);
        mono.setToggleState (! s.poly, dontSendNotification);
        poly.setToggleState (s.poly, dontSendNotification);
        const int choice = roundToInt (processor.apvts.getRawParameterValue (processor.pid (ids::length))->load());
        for (int c = 0; c < numLengthChoices; ++c)
            lengthButtons[(size_t) c].setToggleState (c == choice, dontSendNotification);
        knob (ids::glide).slider.setEnabled (! s.poly);   // le glide est pour le Mono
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
        for (int i = 0; i < (int) slopeButtons.size(); ++i)
        {
            slopeButtons[(size_t) i].setButtonText (String (12 * (1 + roundToInt (raw (i == 0 ? ids::hpfSlope : ids::lpfSlope)))) + " dB");
            slopeButtons[(size_t) i].setAlpha (filterOn ? 1.0f : 0.45f);
        }
        knob (ids::noise).slider.setAlpha (noiseOn ? 1.0f : 0.45f);
        for (auto* id : { ids::noiseColour, ids::noiseBass })
            knob (id).slider.setAlpha (noiseOn && s.noiseLevel > 0.0f ? 1.0f : 0.45f);
        const int edited = processor.getEditLayer();
        layerA.setToggleState (edited == 0, dontSendNotification);
        layerB.setToggleState (edited == 1, dontSendNotification);
        layerOn.setToggleState (processor.isLayerOn(), dontSendNotification);
        layerB.setAlpha (processor.isLayerOn() || processor.isLinked() || edited == 1 ? 1.0f : 0.6f);
        for (int l = 0; l < numLayers; ++l)
        {
            const bool plays = l == 0 || processor.isLayerOn();
            (l == 0 ? volumeA : volumeB).setAlpha (plays && processor.isLayerHeard (l) ? 1.0f : 0.5f);
            for (auto [b, id] : { std::pair<TextButton*, const char*> { &muteButtons[(size_t) l], ids::mute }, { &soloButtons[(size_t) l], ids::solo } })
            {
                b->setToggleState (processor.apvts.getRawParameterValue (paramId (id, l))->load() > 0.5f, dontSendNotification);
                b->setEnabled (plays);
                b->setAlpha (plays ? 1.0f : 0.5f);
            }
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
            sectionTabs[(size_t) i].setToggleState (shown == i && ! showsLinkTab(), dontSendNotification);
        linkTabButton.setToggleState (showsLinkTab(), dontSendNotification);
        const bool linkIsOn = linkHost().linkParam (ids::linkOn);
        linkLed.setLed (linkIsOn, linkIsOn, processor.getColour());
        if (linkPanel != nullptr)
            linkPanel->refresh();
        const auto colour = processor.getColour();
        sectionLeds[0].setLed (filterOn, filterOn && (raw (ids::hpf) > Settings::minFilterHz * 1.001f || raw (ids::lpf) < Settings::maxFilterHz * 0.999f), colour);
        sectionLeds[1].setLed (noiseOn, noiseOn && raw (ids::noise) > 0.0f, colour);
        sectionLeds[2].setLed (parts.on, parts.on, colour);
        undoButton.setEnabled (processor.canUndo() || (linkedEditor != nullptr && linkedEditor->processor.canUndo()));
        redoButton.setEnabled (processor.canRedo() || (linkedEditor != nullptr && linkedEditor->processor.canRedo()));
    }

    void SamplerEditor::timerCallback()
    {
        if (owner == nullptr && processor.isLargeCurve() != shownLarge)
            setLarge (processor.isLargeCurve());
        if (processor.getEditLayer() != shownLayer)
        {
            attachKnobs();   // change ailleurs : dans l'editeur d'un sampler relie, ou par un projet charge
            resized();
        }
        updateLinkedEditor();
        if (showsLinked())
        {
            envelope.listenTick();   // (B montre un autre sampler : l'ecoute commencee pour A s'arrete)
            refreshControls();
            return;   // tout le reste est dans l'editeur de l'autre
        }
        const bool wasListening = envelope.isListening();
        envelope.listenTick();
        envelope.updateFitButton();
        refreshControls();
        if (wasListening)
            repaint (alignButton.getBounds().expanded (2));
        envelope.repaint();
    }

    void SamplerEditor::paint (Graphics& g)
    {
        g.fillAll (colours::background);
        const auto colour = processor.getColour();
        g.setColour (colour);
        if (owner == nullptr)
            g.fillRect (0, 0, getWidth(), 3);
        if (showsLinked())
        {
            if (linkedEditor == nullptr)
            {
                g.setColour (colours::textDim);
                g.setFont (FontOptions (14.0f));
                g.drawText (processor.linkedSampler() != nullptr ? "This sampler is showing its own linked sampler: click A in its window to edit it here"
                                                                 : "This sampler is no longer in the set: sound A still follows its last sound",
                            getLocalBounds(), Justification::centred);
            }
            return;
        }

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
        g.fillRoundedRectangle (waveTrack.toFloat(), 7.0f);

        if (isLarge() || showsLinkTab())
            return;   // ni onglets ni jeu, ou l'onglet LINK (qui se dessine)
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
        if (envelope.isListening())
        {
            // L'ecoute d'Align : une barre qui avance sous le bouton
            const auto b = alignButton.getBounds().toFloat().reduced (4.0f, 0.0f);
            g.setColour (Colours::white.withAlpha (0.9f));
            g.fillRoundedRectangle (b.getX(), b.getBottom() - 3.0f, b.getWidth() * envelope.listeningProgress(), 2.0f, 1.0f);
        }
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
    void SamplerEditor::undo()
    {
        // On regle les deux samplers ici (l'autre, et le lien) : le dernier geste d'abord
        if (linkedEditor != nullptr && linkedEditor->processor.undoTurn() > processor.undoTurn())
            return linkedEditor->undo();
        processor.undo();
        updateLinkedEditor();   // (le lien lui-meme peut etre annule)
        refreshBrowser();
        refreshControls();
    }

    void SamplerEditor::redo()
    {
        if (linkedEditor != nullptr && linkedEditor->processor.canRedo()
            && (! processor.canRedo() || linkedEditor->processor.redoTurn() < processor.redoTurn()))
            return linkedEditor->redo();
        processor.redo();
        updateLinkedEditor();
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
        linkHost().setLinkTabShown (false);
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

    Point<int> SamplerEditor::wantedSize() const
    {
        if (! processor.isLargeCurve())
            return { layout::width, layout::height };
        // Sur un petit ecran, la fenetre garde de la marge (barre du DAW comprise)
        Point<int> size { layout::largeWidth, layout::largeHeight };
        const auto& displays = Desktop::getInstance().getDisplays();
        if (const auto* d = isShowing() ? displays.getDisplayForRect (getScreenBounds()) : displays.getPrimaryDisplay())
            if (! d->userArea.isEmpty())
                size = { jmin (size.x, d->userArea.getWidth() * 95 / 100), jmin (size.y, d->userArea.getHeight() * 88 / 100) };
        return { jmax (size.x, layout::width), jmax (size.y, layout::height) };
    }

    void SamplerEditor::setLarge (bool on)
    {
        shownLarge = on;
        processor.setLargeCurve (on);
        envelope.setLarge (on);
        const auto size = wantedSize();
        setSize (size.x, size.y);
        resized();   // meme si l'hote garde la fenetre a sa taille
        repaint();
    }

    void SamplerEditor::resized()
    {
        using namespace layout;
        auto r = getLocalBounds();
        // La ligne du choix du son : rien a chercher quand B est un autre sampler ; et rien en haut dans son editeur
        const bool linkedB = showsLinked(), browsing = owner == nullptr && ! linkedB;
        for (auto* c : std::initializer_list<Component*> { &style, &prev, &next, &dice, &samePack, &similar, &filterButton, &star, &favouritesButton,
                                                           &recent, &rootOnC, &position })
            c->setVisible (browsing);
        for (auto* c : std::initializer_list<Component*> { &category, &play, &soundName, &layerA, &layerB, &volumeA, &muteButtons[0], &soloButtons[0],
                                                           &undoButton, &redoButton, &settingsButton })
            c->setVisible (owner == nullptr);
        for (auto* c : std::initializer_list<Component*> { &volumeB, &muteButtons[1], &soloButtons[1], &layerOn })
            c->setVisible (owner == nullptr && ! processor.isLinked());
        if (owner == nullptr)
        {
        r = r.reduced (margin);
        r.removeFromTop (3);

        // Ligne 1 : sons A / B avec leur volume, son (a glisser), position, annuler / retablir, reglages
        auto top = r.removeFromTop (row1);
        layerA.setBounds (top.removeFromLeft (26).reduced (0, 3));
        volumeA.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
        auto placeMuteSolo = [&] (int l)
        {
            top.removeFromLeft (3);
            muteButtons[(size_t) l].setBounds (top.removeFromLeft (18).withSizeKeepingCentre (18, 20));
            top.removeFromLeft (2);
            soloButtons[(size_t) l].setBounds (top.removeFromLeft (18).withSizeKeepingCentre (18, 20));
            top.removeFromLeft (4);
        };
        placeMuteSolo (0);
        top.removeFromLeft (6);
        layerB.setBounds (top.removeFromLeft (26).reduced (0, 3));
        if (! processor.isLinked())
        {
            volumeB.setBounds (top.removeFromLeft (30).withSizeKeepingCentre (28, 28));
            placeMuteSolo (1);
            top.removeFromLeft (6);
            layerOn.setBounds (top.removeFromLeft (58).reduced (0, 3));
        }
        top.removeFromLeft (12);
        settingsButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (4);
        redoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        undoButton.setBounds (top.removeFromRight (28).withSizeKeepingCentre (26, 26));
        top.removeFromRight (6);
        position.setBounds (top.removeFromRight (56));
        soundName.setBounds (top);
        r.removeFromTop (6);

        // Ligne 2 : choix du son, comme une piste de Dovaky Beat
        auto browse = r.removeFromTop (row2);
        category.setBounds (browse.removeFromLeft (linkedB ? 320 : 96));
        if (linkedB)
            play.setBounds (browse.withTrimmedLeft (8).removeFromLeft (27).withSizeKeepingCentre (26, 26));
        else
        {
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
        }
        r.removeFromTop (gap);
        }
        // B est un autre sampler : son editeur, a la place de tout le reste
        const std::initializer_list<Component*> below { &envelope, &waveLayer, &waveSidechain, &alignButton, &alignLed, &waveLabel };
        for (auto* c : below)
            c->setVisible (! linkedB);
        if (linkedEditor != nullptr)
            linkedEditor->setBounds (r);
        if (linkedB)
        {
            for (auto& [id, k] : knobs)
            {
                k.slider.setVisible (false);
                k.label.setVisible (false);
            }
            for (auto* c : std::initializer_list<Component*> { &oneShot, &gate, &mono, &poly, &preFilter, &postFilter, &tonalSolo, &noiseSolo,
                                                               &slopeButtons[0], &slopeButtons[1], &keyboard, &linkLed, &linkTabButton })
                c->setVisible (false);
            for (auto& b : lengthButtons)
                b.setVisible (false);
            for (auto& b : sectionTabs)
                b.setVisible (false);
            for (auto& b : sectionLeds)
                b.setVisible (false);
            linkPanel = nullptr;
            return;
        }

        // Bloc de la courbe : la forme d'onde, puis les potards de l'enveloppe affichee (Amp ou Pitch),
        // et a droite (alignes sur le bloc du jeu) Transpose, Fine, Velocity, Volume
        for (auto& [id, k] : knobs)
        {
            k.slider.setVisible (false);
            k.label.setVisible (false);
        }
        const bool large = isLarge();
        const int curveRoom = large ? jmax (curveHeight, r.getHeight() - controls - 8) : curveHeight;
        curveBlock = r.removeFromTop (curveRoom + controls + 8);
        auto block = curveBlock;
        envelope.setBounds (block.removeFromTop (curveRoom));
        curveLine = { block.getX() + 10, block.getY(), block.getWidth() - 20, 1 };
        auto row = block.reduced (10, 0).withTrimmedTop (5).withTrimmedBottom (3);
        const bool pitch = envelope.isPitchView();
        const auto ampIds = { ids::start, ids::release, ids::ampMix, ids::ampTime };
        const auto pitchIds = { ids::glide, ids::pitchMix, ids::pitchTimeScale };
        for (auto* id : pitch ? pitchIds : ampIds)
            placeKnob (id, row.removeFromLeft (cell));
        const int split = curveBlock.getRight() - playWidth;
        separator = { split, row.getY() + 6, 1, row.getHeight() - 12 };
        {
            // Colles a droite de ces reglages : Offset, Phase, puis la forme d'onde ajoutee (B / A ou SC) sur Align
            constexpr int knobW = 52, columnWidth = 72, trackHeight = 24, alignHeight = 20, gapA = 4, gapB = 6;
            constexpr int groupWidth = 2 * knobW + gapA + gapB + columnWidth;
            auto group = Rectangle<int> (split - 8 - groupWidth, row.getY(), groupWidth, row.getHeight());
            placeKnob (ids::offset, group.removeFromLeft (knobW));
            group.removeFromLeft (gapA);
            placeKnob (ids::phase, group.removeFromLeft (knobW));
            group.removeFromLeft (gapB);
            auto column = group.removeFromLeft (columnWidth);
            waveLabel.setBounds (column.removeFromTop (13));
            waveTrack = column.removeFromTop (trackHeight);
            auto inner = waveTrack.reduced (2);
            waveLayer.setBounds (inner.removeFromLeft (inner.getWidth() / 2));
            waveSidechain.setBounds (inner);
            column.removeFromTop (3);
            auto alignRow = column.removeFromTop (alignHeight);
            alignLed.setBounds (alignRow.removeFromRight (18).withSizeKeepingCentre (16, 16));   // Offset + Phase on / off
            alignRow.removeFromRight (2);
            alignButton.setBounds (alignRow);
        }
        auto right = Rectangle<int> (split + 1, row.getY(), curveBlock.getRight() - 10 - split - 1, row.getHeight());
        const int w = (right.getWidth() - 13) / 4;
        placeKnob (ids::transpose, right.removeFromLeft (w));
        placeKnob (ids::fine, right.removeFromLeft (w));
        innerSeparator = { right.getX() + 6, row.getY() + 6, 1, row.getHeight() - 12 };
        right.removeFromLeft (13);
        placeKnob (ids::velocity, right.removeFromLeft (w));
        placeKnob (ids::volume, right.removeFromLeft (w));
        r.removeFromTop (gap);

        // En bas : les onglets (filtre, bruit, parties, clavier) et le jeu (duree, mode, voix) ; en grand, la courbe
        // prend leur place
        for (auto* b : { &oneShot, &gate, &mono, &poly })
            b->setVisible (! large);
        for (int c = 0; c < numLengthChoices; ++c)
            lengthButtons[(size_t) c].setVisible (! large && lengthShown (c));
        for (auto& b : sectionTabs)
            b.setVisible (! large);
        for (auto& b : sectionLeds)
            b.setVisible (! large);
        const bool linkShown = linkHost().isLinked() && ! large;
        linkLed.setVisible (linkShown);
        linkTabButton.setVisible (linkShown);
        if (! linkShown || ! showsLinkTab())
            linkPanel = nullptr;
        if (large)
        {
            for (auto* b : { &preFilter, &postFilter, &tonalSolo, &noiseSolo, &slopeButtons[0], &slopeButtons[1] })
                b->setVisible (false);
            keyboard.setVisible (false);
            for (auto* area : { &tabsBlock, &playBlock, &tabLine, &selectedTab })
                *area = {};
            playTracks = {};
            return;
        }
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
            if (i == shown && ! showsLinkTab())
                selectedTab = { left, bar.getBottom() - 2, b.getRight() - left, 2 };
            bar.removeFromLeft (8);
        }
        if (linkShown)
        {
            const int left = bar.getX();
            linkLed.setBounds (bar.removeFromLeft (16).withSizeKeepingCentre (16, 16));
            linkTabButton.setBounds (bar.removeFromLeft (GlyphArrangement::getStringWidthInt (look.getTextButtonFont (linkTabButton, 24), "LINK") + 12).reduced (0, 3));
            if (showsLinkTab())
                selectedTab = { left, bar.getBottom() - 2, linkTabButton.getRight() - left, 2 };
        }

        auto content = tabs.reduced (14, 6);
        for (auto* b : { &preFilter, &postFilter, &tonalSolo, &noiseSolo })
            b->setVisible (false);
        for (auto& b : slopeButtons)
            b.setVisible (shown == SamplerProcessor::filterSection && ! showsLinkTab());
        keyboard.setVisible (shown == SamplerProcessor::keysSection && ! showsLinkTab());
        if (showsLinkTab())
        {
            if (linkPanel == nullptr)
            {
                linkPanel = std::make_unique<LinkPanel> (linkHost());
                addAndMakeVisible (*linkPanel);
                linkPanel->sendLookAndFeelChange();   // (les valeurs des potards, comme les autres)
            }
            linkPanel->setBounds (content);
            return;
        }
        if (shown == SamplerProcessor::filterSection)
        {
            // [icone] Freq Res   [icone] Freq Res   [icone] Key track, repartis sur la largeur
            // (sous l'icone des deux filtres : leur pente)
            constexpr int icon = 26, slope = 34, iconGap = 2;
            const int widths[] = { slope + iconGap + 2 * cell, slope + iconGap + 2 * cell, icon + iconGap + cell };
            const int space = jmax (8, (content.getWidth() - widths[0] - widths[1] - widths[2]) / 2);
            const std::initializer_list<const char*> groups[] = { { ids::hpf, ids::hpfRes }, { ids::lpf, ids::lpfRes }, { ids::keyTrack } };
            for (int i = 0; i < 3; ++i)
            {
                auto group = content.removeFromLeft (widths[i]);
                content.removeFromLeft (space);
                auto column = group.removeFromLeft (i < 2 ? slope : icon);
                filterIcons[(size_t) i] = column.withSizeKeepingCentre (icon, 20).translated (0, i < 2 ? -8 : 6);
                if (i < 2)
                    slopeButtons[(size_t) i].setBounds (column.withSizeKeepingCentre (slope, 18).translated (0, 17));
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
