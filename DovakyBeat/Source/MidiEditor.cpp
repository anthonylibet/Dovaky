#include "MidiEditor.h"

namespace dovaky
{
    namespace
    {
        bool isBlackKey (int pitch)
        {
            const int n = ((pitch % 12) + 12) % 12;
            return n == 1 || n == 3 || n == 6 || n == 8 || n == 10;
        }

        bool sameNotes (const std::vector<MidiNote>& a, const std::vector<MidiNote>& b)
        {
            if (a.size() != b.size())
                return false;
            for (size_t i = 0; i < a.size(); ++i)
                if (a[i].note != b[i].note || a[i].velocity != b[i].velocity
                    || std::abs (a[i].start - b[i].start) > 1e-9 || std::abs (a[i].length - b[i].length) > 1e-9)
                    return false;
            return true;
        }

        juce::String barsText (int bars) { return juce::String (bars) + (bars > 1 ? " bars" : " bar"); }
    }

    //==============================================================================
    PianoRoll::PianoRoll (juce::Colour c) : colour (c)
    {
        setWantsKeyboardFocus (true);
        for (auto* bar : { &hbar, &vbar })
        {
            bar->setAutoHide (false);
            bar->setColour (juce::ScrollBar::thumbColourId, colours::textDim.withAlpha (0.5f));
            bar->addListener (this);
            addAndMakeVisible (*bar);
        }
        vbar.setRangeLimits (0.0, 128.0);
    }

    void PianoRoll::setNotes (std::vector<MidiNote> newNotes, double beats, bool resetView)
    {
        drag = Drag::none;
        dragNote = -1;
        notes = before = std::move (newNotes);
        lengthBeats = beats;
        selection.clear();
        undoStack.clear();
        if (resetView)
            fitView();
        updateScrollBars();
        repaint();
    }

    void PianoRoll::fitView()
    {
        needsFit = getHeight() <= 0;
        {
            startBeat = 0.0;
            beatsVisible = juce::jmin (lengthBeats, 32.0);
            int lo = 127, hi = 0;
            for (const auto& n : notes)
            {
                lo = juce::jmin (lo, n.note);
                hi = juce::jmax (hi, n.note);
            }
            const int centre = notes.empty() ? 60 : (lo + hi) / 2;
            const int rows = juce::jmax (1, (int) (noteArea().getHeight() / keyHeight));
            topPitch = juce::jlimit (rows - 1, 127, centre + rows / 2);
            if (! notes.empty())
                topPitch = juce::jlimit (rows - 1, 127, juce::jmax (topPitch, hi + 2));
        }
    }

    void PianoRoll::setLength (double beats)
    {
        lengthBeats = beats;
        if (startBeat + beatsVisible > totalBeats())
            startBeat = juce::jmax (0.0, totalBeats() - beatsVisible);
        beatsVisible = juce::jmin (beatsVisible, totalBeats());
        updateScrollBars();
        repaint();
    }

    void PianoRoll::clear()
    {
        dropDrag();
        if (notes.empty())
            return;
        undoStack.push_back (notes);
        notes.clear();
        before.clear();
        selection.clear();
        repaint();
        if (onEdited)
            onEdited();
    }

    bool PianoRoll::undo()
    {
        dropDrag();
        if (undoStack.empty())
            return false;
        notes = before = undoStack.back();
        undoStack.pop_back();
        selection.clear();
        repaint();
        if (onEdited)
            onEdited();
        return true;
    }

    double PianoRoll::totalBeats() const
    {
        double end = lengthBeats;
        for (const auto& n : notes)
            end = juce::jmax (end, n.start + n.length);
        return juce::jmax (lengthBeats, MidiClip::roundUpToBars (end));
    }

    juce::Rectangle<int> PianoRoll::keysArea() const
    {
        return { 0, rulerHeight, keysWidth, noteArea().getHeight() };
    }

    juce::Rectangle<int> PianoRoll::noteArea() const
    {
        return { keysWidth, rulerHeight, juce::jmax (10, getWidth() - keysWidth - barSize),
                 juce::jmax (10, getHeight() - rulerHeight - barSize - 6 - velocityHeight) };
    }

    juce::Rectangle<int> PianoRoll::velocityArea() const
    {
        return { keysWidth, getHeight() - velocityHeight, noteArea().getWidth(), velocityHeight };
    }

    float PianoRoll::beatToX (double beat) const
    {
        const auto a = noteArea();
        return (float) (a.getX() + (beat - startBeat) * a.getWidth() / beatsVisible);
    }

    double PianoRoll::xToBeat (float x) const
    {
        const auto a = noteArea();
        return startBeat + (x - (float) a.getX()) * beatsVisible / a.getWidth();
    }

    float PianoRoll::pitchToY (int pitch) const
    {
        return (float) noteArea().getY() + (float) (topPitch - pitch) * keyHeight;
    }

    int PianoRoll::yToPitch (float y) const
    {
        return juce::jlimit (0, 127, topPitch - (int) std::floor ((y - (float) noteArea().getY()) / keyHeight));
    }

    juce::Rectangle<float> PianoRoll::noteRect (const MidiNote& n) const
    {
        const float x = beatToX (n.start);
        return { x, pitchToY (n.note) + 1.0f, juce::jmax (3.0f, beatToX (n.start + n.length) - x), keyHeight - 2.0f };
    }

    int PianoRoll::noteAt (juce::Point<float> p) const
    {
        for (int i = (int) notes.size(); --i >= 0;)
            if (noteRect (notes[(size_t) i]).expanded (0.0f, 1.0f).contains (p))
                return i;
        return -1;
    }

    double PianoRoll::snapDown (double beat) const
    {
        return snap > 0.0 ? std::floor (beat / snap + 1e-9) * snap : beat;
    }

    double PianoRoll::snapRound (double beats) const
    {
        return snap > 0.0 ? std::round (beats / snap) * snap : beats;
    }

    void PianoRoll::resized()
    {
        if (needsFit)
            fitView();
        const auto a = noteArea();
        hbar.setBounds (a.getX(), a.getBottom() + 2, a.getWidth(), barSize);
        vbar.setBounds (a.getRight(), a.getY(), barSize, a.getHeight());
        updateScrollBars();
    }

    void PianoRoll::updateScrollBars()
    {
        const int rows = juce::jmax (1, (int) (noteArea().getHeight() / keyHeight));
        topPitch = juce::jlimit (juce::jmin (127, rows - 1), 127, topPitch);
        vbar.setCurrentRange (127 - topPitch, rows, juce::dontSendNotification);
        hbar.setRangeLimits (0.0, totalBeats(), juce::dontSendNotification);
        hbar.setCurrentRange (startBeat, beatsVisible, juce::dontSendNotification);
    }

    void PianoRoll::scrollBarMoved (juce::ScrollBar* bar, double start)
    {
        if (bar == &vbar)
            topPitch = 127 - (int) std::round (start);
        else
            startBeat = start;
        repaint();
    }

    void PianoRoll::paint (juce::Graphics& g)
    {
        const auto area = noteArea();
        const auto fa = area.toFloat();
        const int lowPitch = juce::jmax (0, yToPitch ((float) area.getBottom() - 1.0f));

        // Rangees : touches noires plus sombres, ligne a chaque Do
        g.setColour (colours::background);
        g.fillRect (area);
        for (int p = lowPitch; p <= topPitch; ++p)
        {
            const float y = pitchToY (p);
            if (isBlackKey (p))
            {
                g.setColour (juce::Colours::black.withAlpha (0.28f));
                g.fillRect (fa.getX(), y, fa.getWidth(), keyHeight);
            }
            if (p % 12 == 0)
            {
                g.setColour (colours::panelLight);
                g.fillRect (fa.getX(), y + keyHeight - 1.0f, fa.getWidth(), 1.0f);
            }
        }

        // Grille : pas de la grille magnetique (ou du beat si trop serre), beats, mesures
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (area);
            const double pxPerBeat = area.getWidth() / beatsVisible;
            double step = snap > 0.0 ? snap : 0.25;
            while (step * pxPerBeat < 7.0)
                step *= 2.0;
            const double end = startBeat + beatsVisible;
            for (double b = std::floor (startBeat / step) * step; b <= end + 1e-9; b += step)
            {
                const float x = beatToX (b);
                const bool bar = std::fmod (b + 1e-9, 4.0) < 1e-6, beat = std::fmod (b + 1e-9, 1.0) < 1e-6;
                g.setColour (bar ? colours::textDim.withAlpha (0.55f) : beat ? colours::cellOffAlt : colours::cellOff.withAlpha (0.7f));
                g.fillRect (x, fa.getY(), bar ? 1.5f : 1.0f, fa.getHeight());
            }

            // Au-dela de la longueur du clip : grise (les notes y restent, mais ne jouent pas)
            const float endX = beatToX (lengthBeats);
            if (endX < fa.getRight())
            {
                g.setColour (juce::Colours::black.withAlpha (0.5f));
                g.fillRect (juce::Rectangle<float> (endX, fa.getY(), fa.getRight() - endX, fa.getHeight()));
                g.setColour (colour.withAlpha (0.8f));
                g.fillRect (endX - 1.0f, fa.getY(), 2.0f, fa.getHeight());
            }

            // Notes
            for (int i = 0; i < (int) notes.size(); ++i)
            {
                const auto& n = notes[(size_t) i];
                if (n.note < lowPitch - 1 || n.note > topPitch)
                    continue;
                const auto r = noteRect (n);
                const bool hidden = n.start >= lengthBeats;
                const bool selected = selection.contains (i);
                const float shade = 0.45f + 0.55f * (float) n.velocity / 127.0f;
                g.setColour ((selected ? colour.brighter (0.45f) : colour).withMultipliedBrightness (shade).withAlpha (hidden ? 0.35f : 1.0f));
                g.fillRoundedRectangle (r, 2.0f);
                g.setColour (selected ? juce::Colours::white : juce::Colours::black.withAlpha (0.5f));
                g.drawRoundedRectangle (r, 2.0f, selected ? 1.4f : 1.0f);
                if (r.getWidth() > 30.0f && keyHeight >= 11.0f)
                {
                    g.setColour (juce::Colours::black.withAlpha (0.75f));
                    g.setFont (juce::Font (juce::FontOptions (9.5f)));
                    g.drawText (juce::MidiMessage::getMidiNoteName (n.note, true, true, 3), r.reduced (3.0f, 0.0f), juce::Justification::centredLeft, false);
                }
            }

            // Tete de lecture
            const double play = getPlayBeat ? getPlayBeat() : -1.0;
            if (play >= 0.0)
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                g.fillRect (beatToX (play), fa.getY(), 1.5f, fa.getHeight());
            }
        }

        // Regle : numeros de mesure
        {
            const juce::Rectangle<float> ruler (fa.getX(), 0.0f, fa.getWidth(), (float) rulerHeight);
            g.setColour (colours::panelLight);
            g.fillRect (ruler);
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (ruler.toNearestInt());
            g.setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            const int every = beatsVisible > 64.0 ? 4 : beatsVisible > 32.0 ? 2 : 1;
            for (int bar = (int) std::floor (startBeat / 4.0); bar * 4.0 <= startBeat + beatsVisible; ++bar)
            {
                if (bar % every != 0)
                    continue;
                const float x = beatToX (bar * 4.0);
                g.setColour (bar * 4.0 < lengthBeats ? colours::text : colours::textDim);
                g.drawText (juce::String (bar + 1), juce::Rectangle<float> (x + 4.0f, 0.0f, 40.0f, ruler.getHeight()), juce::Justification::centredLeft);
                g.fillRect (x, ruler.getBottom() - 6.0f, 1.0f, 6.0f);
            }
        }

        // Clavier
        {
            const auto keys = keysArea().toFloat();
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (keysArea());
            for (int p = lowPitch; p <= topPitch; ++p)
            {
                const auto r = juce::Rectangle<float> (keys.getX(), pitchToY (p), keys.getWidth(), keyHeight);
                const bool held = drag == Drag::keys && p == lastPreviewed;
                g.setColour (held ? colour : isBlackKey (p) ? juce::Colour (0xff22242c) : juce::Colour (0xffd9dbe3));
                g.fillRect (isBlackKey (p) ? r.withTrimmedRight (14.0f) : r);
                if (isBlackKey (p))
                {
                    g.setColour (juce::Colour (0xffd9dbe3));
                    g.fillRect (r.withTrimmedLeft (keys.getWidth() - 14.0f));
                }
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRect (r.getX(), r.getBottom() - 0.5f, r.getWidth(), 0.5f);
                if (p % 12 == 0)
                {
                    g.setColour (juce::Colours::black.withAlpha (0.75f));
                    g.setFont (juce::Font (juce::FontOptions (juce::jmin (10.5f, keyHeight - 1.0f))));
                    g.drawText (juce::MidiMessage::getMidiNoteName (p, true, true, 3), r.reduced (3.0f, 0.0f), juce::Justification::centredLeft, false);
                }
            }
        }

        // Velocites
        {
            const auto v = velocityArea().toFloat();
            g.setColour (colours::background);
            g.fillRect (v);
            g.setColour (colours::cellOff);
            g.fillRect (v.getX(), v.getY(), v.getWidth(), 1.0f);
            g.setColour (colours::textDim);
            g.setFont (juce::Font (juce::FontOptions (10.0f, juce::Font::bold)));
            g.drawText ("VEL", juce::Rectangle<float> (0.0f, v.getY(), (float) keysWidth - 6.0f, v.getHeight()), juce::Justification::centredRight);
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (velocityArea());
            for (int i = 0; i < (int) notes.size(); ++i)
            {
                const auto& n = notes[(size_t) i];
                const float x = beatToX (n.start);
                const float h = (v.getHeight() - 6.0f) * (float) n.velocity / 127.0f;
                g.setColour ((selection.contains (i) ? colour.brighter (0.45f) : colour).withAlpha (n.start >= lengthBeats ? 0.35f : 1.0f));
                g.fillRect (x, v.getBottom() - h, 2.0f, h);
                g.fillEllipse (x - 2.0f, v.getBottom() - h - 2.0f, 6.0f, 5.0f);
            }
        }
    }

    void PianoRoll::preview (int note)
    {
        if (note != lastPreviewed && onPreviewNote)
            onPreviewNote (note);
        lastPreviewed = note;
    }

    void PianoRoll::mouseDown (const juce::MouseEvent& e)
    {
        grabKeyboardFocus();
        before = notes;
        drag = Drag::none;
        lastPreviewed = -1;
        const auto p = e.position;

        if (keysArea().toFloat().contains (p))
        {
            drag = Drag::keys;
            preview (yToPitch (p.y));
            repaint();
            return;
        }
        if (velocityArea().toFloat().contains (p))
        {
            drag = Drag::velocity;
            setVelocityAt (p);
            return;
        }
        if (! noteArea().toFloat().contains (p))
            return;

        const int hit = noteAt (p);
        if (hit >= 0)
        {
            if (e.mods.isPopupMenu())
            {
                deleteNote (hit);
                finishGesture();
                return;
            }
            if (e.mods.isShiftDown())
            {
                if (selection.contains (hit))
                    selection.removeValue (hit);
                else
                    selection.add (hit);
            }
            else if (! selection.contains (hit))
            {
                selection.clear();
                selection.add (hit);
            }
            dragNote = hit;
            const auto r = noteRect (notes[(size_t) hit]);
            drag = p.x > r.getRight() - juce::jmin (6.0f, r.getWidth() * 0.4f) ? Drag::resize : Drag::move;
            downBeat = xToBeat (p.x);
            downPitch = yToPitch (p.y);
            preview (notes[(size_t) hit].note);
            repaint();
            return;
        }

        if (e.mods.isPopupMenu())
            return;
        const double start = snapDown (xToBeat (p.x));
        if (start < 0.0 || start >= lengthBeats)
            return;
        MidiNote n;
        n.start = start;
        n.length = juce::jmin (lastLength, lengthBeats - start);
        n.note = yToPitch (p.y);
        n.velocity = 100;
        notes.push_back (n);
        dragNote = (int) notes.size() - 1;
        selection.clear();
        selection.add (dragNote);
        drag = Drag::create;
        downBeat = start;
        preview (n.note);
        repaint();
    }

    void PianoRoll::mouseDrag (const juce::MouseEvent& e)
    {
        const auto p = e.position;
        switch (drag)
        {
            case Drag::keys:
                preview (yToPitch (p.y));
                repaint();
                break;

            case Drag::velocity:
                setVelocityAt (p);
                break;

            case Drag::move:
            {
                double dBeats = snapRound (xToBeat (p.x) - downBeat);
                int dPitch = yToPitch (p.y) - downPitch;
                // Le groupe reste entier dans les limites (debut >= 0, notes 0..127, debut avant la fin du clip)
                for (const int i : selection)
                {
                    const auto& o = before[(size_t) i];
                    dBeats = juce::jlimit (-o.start, lengthBeats - minLength() - o.start, dBeats);
                    dPitch = juce::jlimit (-o.note, 127 - o.note, dPitch);
                }
                for (const int i : selection)
                {
                    notes[(size_t) i].start = before[(size_t) i].start + dBeats;
                    notes[(size_t) i].note = before[(size_t) i].note + dPitch;
                }
                preview (notes[(size_t) dragNote].note);
                repaint();
                break;
            }

            case Drag::resize:
            case Drag::create:
            {
                auto& n = notes[(size_t) dragNote];
                const double end = juce::jmax (n.start + minLength(), snap > 0.0 ? std::ceil ((xToBeat (p.x) - 1e-9) / snap) * snap
                                                                                    : xToBeat (p.x));
                const double newLength = end - n.start;
                if (drag == Drag::resize)
                {
                    const double delta = newLength - before[(size_t) dragNote].length;
                    for (const int i : selection)
                        notes[(size_t) i].length = juce::jmax (minLength(), before[(size_t) i].length + delta);
                }
                else
                {
                    n.length = newLength;
                }
                lastLength = n.length;
                repaint();
                break;
            }

            case Drag::none:
            default:
                break;
        }
    }

    void PianoRoll::mouseUp (const juce::MouseEvent&)
    {
        if (drag == Drag::move && dragNote >= 0 && dragNote < (int) notes.size())
            lastLength = notes[(size_t) dragNote].length;
        drag = Drag::none;
        lastPreviewed = -1;
        finishGesture();
        repaint();
    }

    void PianoRoll::dropDrag()
    {
        if (drag == Drag::none)
            return;
        drag = Drag::none;
        dragNote = -1;
        finishGesture();
    }

    void PianoRoll::finishGesture()
    {
        if (sameNotes (before, notes))
            return;
        undoStack.push_back (before);
        if (undoStack.size() > 100)
            undoStack.erase (undoStack.begin());
        before = notes;
        updateScrollBars();
        if (onEdited)
            onEdited();
    }

    void PianoRoll::mouseMove (const juce::MouseEvent& e)
    {
        const int hit = noteArea().toFloat().contains (e.position) ? noteAt (e.position) : -1;
        if (hit >= 0)
        {
            const auto r = noteRect (notes[(size_t) hit]);
            setMouseCursor (e.position.x > r.getRight() - juce::jmin (6.0f, r.getWidth() * 0.4f) ? juce::MouseCursor::LeftRightResizeCursor
                                                                                                : juce::MouseCursor::DraggingHandCursor);
        }
        else
        {
            setMouseCursor (velocityArea().toFloat().contains (e.position) ? juce::MouseCursor::UpDownResizeCursor
                                                                           : juce::MouseCursor::NormalCursor);
        }
    }

    void PianoRoll::mouseDoubleClick (const juce::MouseEvent& e)
    {
        if (! noteArea().toFloat().contains (e.position))
            return;
        const int hit = noteAt (e.position);
        if (hit < 0)
            return;
        before = notes;
        deleteNote (hit);
        drag = Drag::none;
        finishGesture();
    }

    void PianoRoll::deleteNote (int index)
    {
        notes.erase (notes.begin() + index);
        selection.clear();
        dragNote = -1;
        repaint();
    }

    void PianoRoll::setVelocityAt (juce::Point<float> p)
    {
        const auto v = velocityArea().toFloat();
        const int velocity = juce::jlimit (1, 127, juce::roundToInt ((v.getBottom() - 3.0f - p.y) / (v.getHeight() - 6.0f) * 127.0f));
        // Les notes selectionnees sous la souris d'abord ; sinon toutes celles qui commencent a cet endroit
        bool any = false;
        for (int pass = 0; pass < 2 && ! any; ++pass)
            for (int i = 0; i < (int) notes.size(); ++i)
                if (std::abs (beatToX (notes[(size_t) i].start) - p.x) <= 4.0f && (pass == 1 || selection.contains (i)))
                {
                    notes[(size_t) i].velocity = velocity;
                    any = true;
                }
        if (any)
            repaint();
    }

    void PianoRoll::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        if (e.mods.isCommandDown() || e.mods.isCtrlDown())
        {
            // Zoom horizontal autour de la souris
            const double anchor = xToBeat (e.position.x);
            const double factor = w.deltaY > 0 ? 0.8 : 1.25;
            beatsVisible = juce::jlimit (2.0, totalBeats(), beatsVisible * factor);
            startBeat = juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - beatsVisible),
                                      anchor - (anchor - startBeat) * factor);
        }
        else if (e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY))
        {
            const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? -w.deltaX : -w.deltaY;
            startBeat = juce::jlimit (0.0, juce::jmax (0.0, totalBeats() - beatsVisible), startBeat + d * beatsVisible * 0.5);
        }
        else
        {
            const int rows = juce::jmax (1, (int) (noteArea().getHeight() / keyHeight));
            const int step = juce::jmax (1, juce::roundToInt (std::abs (w.deltaY) * 24.0f));
            topPitch = juce::jlimit (juce::jmin (127, rows - 1), 127, topPitch + (w.deltaY > 0 ? step : -step));
        }
        updateScrollBars();
        repaint();
    }

    bool PianoRoll::keyPressed (const juce::KeyPress& key)
    {
        if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'Z')
            return undo();
        if (key.getModifiers().isCommandDown() && key.getKeyCode() == 'A')
        {
            selection.clear();
            for (int i = 0; i < (int) notes.size(); ++i)
                selection.add (i);
            repaint();
            return true;
        }
        if (selection.isEmpty())
            return false;

        dropDrag();
        before = notes;
        if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
        {
            for (int i = selection.size(); --i >= 0;)
                notes.erase (notes.begin() + selection[i]);
            selection.clear();
        }
        else if (key == juce::KeyPress::upKey || key == juce::KeyPress::downKey)
        {
            const int d = (key == juce::KeyPress::upKey ? 1 : -1) * (key.getModifiers().isShiftDown() ? 12 : 1);
            for (const int i : selection)
                if (notes[(size_t) i].note + d < 0 || notes[(size_t) i].note + d > 127)
                    return true;
            for (const int i : selection)
                notes[(size_t) i].note += d;
            preview (notes[(size_t) selection[0]].note);
            lastPreviewed = -1;
        }
        else
        {
            return false;
        }
        repaint();
        finishGesture();
        return true;
    }

    //==============================================================================
    const std::array<int, 6> MidiEditorPanel::lengthBars { 1, 2, 4, 8, 16, 32 };

    MidiEditorPanel::MidiEditorPanel (DovakyBeatProcessor& p, int laneIndex)
        : processor (p), lane (laneIndex), colour (p.getLaneColour (laneIndex)), roll (colour)
    {
        title.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);
        for (auto* l : { &info, &help, &status })
        {
            l->setFont (juce::Font (juce::FontOptions (12.5f)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (*l);
        }
        status.setColour (juce::Label::textColourId, colours::text);
        status.setJustificationType (juce::Justification::centredRight);
        help.setText (fr ("Click to add a note, drag to move it, drag its right edge to resize  ·  double-click or right-click: delete  ·  "
                          "wheel: notes, Shift+wheel: time, Ctrl/Cmd+wheel: zoom  ·  Ctrl/Cmd+Z: undo"),
                      juce::dontSendNotification);

        for (auto* l : { &lengthLabel, &snapLabel })
        {
            l->setFont (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)));
            l->setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (*l);
        }
        lengthLabel.setText ("LENGTH", juce::dontSendNotification);
        snapLabel.setText ("GRID", juce::dontSendNotification);

        for (size_t i = 0; i < lengthButtons.size(); ++i)
        {
            auto& b = lengthButtons[i];
            const int bars = lengthBars[i];
            b.setButtonText (barsText (bars));
            b.setClickingTogglesState (false);
            b.setColour (juce::TextButton::buttonOnColourId, colour.darker (0.2f));
            b.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            b.setTooltip ("The clip lasts " + barsText (bars) + fr (" (notes after the end are kept, greyed out, and come back if you lengthen it)"));
            b.onClick = [this, bars]
            {
                roll.setLength (bars * 4.0);
                commit();
            };
            addAndMakeVisible (b);
        }

        const std::pair<const char*, double> snaps[] = { { "1/32", 0.125 }, { "1/16", 0.25 }, { "1/8", 0.5 }, { "1/4", 1.0 },
                                                         { "1/2", 2.0 }, { "1 bar", 4.0 }, { "Off", 0.0 } };
        for (int i = 0; i < (int) std::size (snaps); ++i)
            snapBox.addItem (snaps[i].first, i + 1);
        snapBox.setSelectedId (2, juce::dontSendNotification);
        snapBox.setTooltip ("Grid: where notes land and how long they are drawn");
        snapBox.onChange = [this, snaps]
        {
            const int i = snapBox.getSelectedId() - 1;
            if (i >= 0 && i < (int) std::size (snaps))
                roll.setSnap (snaps[i].second);
            roll.repaint();
        };
        addAndMakeVisible (snapBox);

        loadButton.setButtonText (fr ("Load .mid…"));
        loadButton.setTooltip ("Replace the notes with a MIDI file (you can also drop a .mid on the lane)");
        loadButton.onClick = [this]
        {
            chooser = std::make_unique<juce::FileChooser> ("MIDI file", juce::File(), "*.mid;*.midi");
            juce::Component::SafePointer<MidiEditorPanel> safe (this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                  [safe] (const juce::FileChooser& fc)
                                  {
                                      if (safe != nullptr && fc.getResult().existsAsFile())
                                          safe->processor.loadMidi (safe->lane, fc.getResult());
                                  });
        };
        importButton.setButtonText ("Import from Ableton");
        importButton.setTooltip (fr ("Copy the notes of the MIDI clip selected in Live (click the clip in Live first). "
                                     "Live does not let a plugin receive a clip dragged from the timeline."));
        importButton.onClick = [this] { processor.importAbletonClip (lane); };
        clearButton.setButtonText ("Clear");
        clearButton.setTooltip ("Remove all the notes (Ctrl/Cmd+Z to undo)");
        clearButton.onClick = [this] { roll.clear(); };
        for (auto* b : { &loadButton, &importButton, &clearButton })
            addAndMakeVisible (*b);

        close.onClick = [this] { if (onClose) onClose(); };
        addAndMakeVisible (close);

        roll.onEdited = [this] { commit(); };
        roll.onPreviewNote = [this] (int note) { processor.previewNote (lane, note); };
        roll.getPlayBeat = [this]
        {
            const auto clip = processor.getMidiClip (lane);
            if (processor.getPlayStep() < 0 || clip == nullptr || clip->lengthBeats <= 0.0)
                return -1.0;
            const double pos = std::fmod (processor.getPlayPosition(), clip->lengthBeats);
            return pos < 0.0 ? pos + clip->lengthBeats : pos;
        };
        addAndMakeVisible (roll);

        reloadFromProcessor (true);
        startTimerHz (30);
    }

    MidiEditorPanel::~MidiEditorPanel()
    {
        stopTimer();
    }

    void MidiEditorPanel::reloadFromProcessor (bool resetView)
    {
        const auto clip = processor.getMidiClip (lane);
        shownClip = clip;
        clipName = clip != nullptr && clip->name.isNotEmpty() ? clip->name : processor.getLaneName (lane);
        roll.setNotes (clip != nullptr ? clip->notes : std::vector<MidiNote>(), clip != nullptr ? clip->lengthBeats : patternBeats, resetView);
        updateTexts();
    }

    void MidiEditorPanel::commit()
    {
        auto clip = MidiClip::fromNotes (roll.getNotes(), clipName, roll.getLength());
        shownClip = clip;
        if (processor.isMidiMode (lane))
            processor.setMidiClip (lane, clip, processor.getMidiFile (lane));
        else
            processor.applyMidiClip (lane, clip, processor.getMidiFile (lane));
        updateTexts();
    }

    void MidiEditorPanel::updateTexts()
    {
        const auto dot = fr ("  ·  ");
        const auto t = "MIDI" + dot + processor.getLaneName (lane) + dot + clipName;
        if (title.getText() != t)
            title.setText (t, juce::dontSendNotification);

        const auto clip = processor.getMidiClip (lane);
        const int bars = juce::roundToInt (roll.getLength() / 4.0);
        juce::String text;
        text << (clip != nullptr ? (int) clip->notes.size() : 0) << " notes" << dot << barsText (bars);
        const int hidden = (int) roll.getNotes().size() - (clip != nullptr ? (int) clip->notes.size() : 0);
        if (hidden > 0)
            text << dot << hidden << " after the end (not played)";
        const auto file = processor.getSampleFile (lane);
        if (file != juce::File())
            text << dot << "sound: " << file.getFileNameWithoutExtension()
                 << (processor.isMidiRootDetected (lane) ? juce::String (" (tuned on C)") : juce::String());
        if (info.getText() != text)
            info.setText (text, juce::dontSendNotification);

        for (size_t i = 0; i < lengthButtons.size(); ++i)
            lengthButtons[i].setToggleState (lengthBars[i] == bars, juce::dontSendNotification);

        const auto s = processor.getExportStatus();
        if (status.getText() != s)
            status.setText (s, juce::dontSendNotification);
    }

    void MidiEditorPanel::timerCallback()
    {
        // Le clip a change ailleurs (fichier charge, clip importe d'Ableton, projet recharge) : on le reprend
        if (processor.getMidiClip (lane) != shownClip)
            reloadFromProcessor (true);
        updateTexts();
        if (processor.getPlayStep() >= 0 || processor.isHostPlaying())
            roll.repaint();
    }

    juce::Rectangle<int> MidiEditorPanel::cardBounds() const
    {
        return getLocalBounds().withSizeKeepingCentre (juce::jmin (1180, getWidth() - 60), juce::jmin (660, getHeight() - 60));
    }

    void MidiEditorPanel::paint (juce::Graphics& g)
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

    void MidiEditorPanel::resized()
    {
        auto r = cardBounds().reduced (24, 18);
        auto top = r.removeFromTop (36);
        close.setBounds (top.removeFromRight (36));
        title.setBounds (top);

        r.removeFromTop (2);
        info.setBounds (r.removeFromTop (22));
        r.removeFromTop (8);

        auto controls = r.removeFromTop (32);
        lengthLabel.setBounds (controls.removeFromLeft (64));
        for (auto& b : lengthButtons)
        {
            b.setBounds (controls.removeFromLeft (70).reduced (0, 2));
            controls.removeFromLeft (5);
        }
        controls.removeFromLeft (24);
        snapLabel.setBounds (controls.removeFromLeft (40));
        snapBox.setBounds (controls.removeFromLeft (90).reduced (0, 3));
        clearButton.setBounds (controls.removeFromRight (80).reduced (0, 2));
        controls.removeFromRight (6);
        importButton.setBounds (controls.removeFromRight (160).reduced (0, 2));
        controls.removeFromRight (6);
        loadButton.setBounds (controls.removeFromRight (110).reduced (0, 2));
        r.removeFromTop (10);

        auto bottom = r.removeFromBottom (24);
        status.setBounds (bottom.removeFromRight (juce::jmin (420, bottom.getWidth() / 2)));
        help.setBounds (bottom);
        r.removeFromBottom (6);
        roll.setBounds (r);
    }

    void MidiEditorPanel::mouseDown (const juce::MouseEvent& e)
    {
        if (! cardBounds().contains (e.getPosition()) && onClose)
            onClose();
    }
}
