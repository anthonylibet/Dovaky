#include "SamplerEngine.h"

namespace dovaky::sampler
{
    // ---------------------------------------------------------------- enveloppe libre

    Envelope Envelope::flat (float value)
    {
        Envelope e;
        e.points[0] = { 0.0, value, 0.0f };
        e.count = 1;
        return e;
    }

    Envelope Envelope::fromAdsr (double attackMs, float attackCurve, double decayMs, float decayCurve, float sustain)
    {
        Envelope e;
        e.count = 0;
        sustain = juce::jlimit (0.0f, 1.0f, sustain);
        attackMs = juce::jmax (0.0, attackMs);
        if (attackMs > 0.0)
            e.attackCurve = juce::jlimit (-1.0f, 1.0f, attackCurve);   // le premier point, plus tard que la note
        e.points[(size_t) e.count++] = { attackMs, 1.0f, juce::jlimit (-1.0f, 1.0f, decayCurve) };
        if (sustain < 1.0f)
            e.points[(size_t) e.count++] = { attackMs + juce::jmax (0.0, decayMs), sustain, 0.0f };
        e.points[(size_t) e.count - 1].curve = 0.0f;
        return e;
    }

    Envelope Envelope::fromPitchDrop (float semitones, double ms, float curve)
    {
        if (std::abs (semitones) < 1.0e-6f || ms <= 0.0)
            return flat (0.0f);
        // Une montee (ecart negatif) a la courbe inverse : la meme forme que l'ancienne enveloppe
        Envelope e;
        e.points[0] = { 0.0, semitones, juce::jlimit (-1.0f, 1.0f, semitones > 0.0f ? curve : -curve) };
        e.points[1] = { ms, 0.0f, 0.0f };
        e.count = 2;
        return e;
    }

    bool Envelope::isFlat() const
    {
        if (hasAttack())
            return false;
        for (int i = 1; i < count; ++i)
            if (std::abs (points[(size_t) i].value - points[0].value) > 1.0e-6f)
                return false;
        return true;
    }

    float Envelope::segmentValue (float from, float to, float curve, float progress)
    {
        // Courbe positive : le segment se bombe vers le haut, qu'il monte ou qu'il descende
        if (to >= from)
            return from + (to - from) * fadeCurveGain (curve, progress);
        return to + (from - to) * fadeCurveGain (curve, 1.0f - progress);
    }

    float Envelope::valueAt (double at, double samplesPerMs) const
    {
        if (count <= 1)
            return points[0].value;
        auto time = [&] (int i) { return std::round (points[(size_t) i].ms * samplesPerMs); };
        double x = at;
        const double end = time (count - 1);
        if (hasLoop())
        {
            const double from = time (loopStart);
            if (end > from && x >= end)
                x = from + std::fmod (x - from, end - from);
        }
        if (x >= end)
            return last().value;
        for (int i = 0; i + 1 < count; ++i)
        {
            const double t0 = time (i), t1 = time (i + 1);
            if (x >= t1)
                continue;
            const double length = t1 - t0;
            if (length <= 0.0)
                continue;
            const auto& a = points[(size_t) i];
            const auto& b = points[(size_t) i + 1];
            if (a.type == Type::step)
                return a.value;   // palier : la valeur reste jusqu'au point suivant
            const bool smoothA = isSmoothAt (i), smoothB = isSmoothAt (i + 1);
            if (smoothA || smoothB)
            {
                // Entre deux points Hard : la courbe tiree par tous les points Smooth qui les separent
                int first = i, last = i + 1;
                while (isSmoothAt (first)) --first;
                while (isSmoothAt (last)) ++last;
                return smoothValue (first, last, x, samplesPerMs);
            }
            const float p = (float) juce::jlimit (0.0, 1.0, (x - t0 + 1.0) / (length + 1.0));
            return segmentValue (a.value, b.value, a.curve, p);
        }
        return last().value;
    }

    float Envelope::smoothValue (int first, int last, double x, double samplesPerMs) const
    {
        // Comme ShaperBox (mesure sur ses captures) : une B-spline cubique uniforme dont les points sont les points
        // de controle, une fois chacun pour les Smooth, trois fois pour les Hard des deux bouts (la courbe les touche,
        // et en part tout droit vers le premier Smooth). Elle avance toujours dans le temps et reste entre ses points.
        auto pointAt = [&] (int i) -> const Point& { return points[(size_t) juce::jlimit (first, last, i)]; };
        auto time = [&] (int i) { return std::round (pointAt (i).ms * samplesPerMs); };
        auto value = [&] (int i) { return (double) pointAt (i).value; };
        for (int m = first - 2; m <= last - 1; ++m)
        {
            const double x0 = time (m), x1 = time (m + 1), x2 = time (m + 2), x3 = time (m + 3);
            const double to = (x1 + 4.0 * x2 + x3) / 6.0;
            if (x >= to && m < last - 1)
                continue;
            const double y0 = value (m), y1 = value (m + 1), y2 = value (m + 2), y3 = value (m + 3);
            const double from = (x0 + 4.0 * x1 + x2) / 6.0;
            const double yFrom = (y0 + 4.0 * y1 + y2) / 6.0, yTo = (y1 + 4.0 * y2 + y3) / 6.0;
            if (to - from <= 1.0e-9)
                return (float) yTo;
            const double progress = juce::jlimit (0.0, 1.0, (x - from) / (to - from));
            if (m == first - 2 || m == last - 1)
                return (float) (yFrom + (yTo - yFrom) * progress);   // aux deux bouts, la courbe est droite
            // x(t) croit de 0 a 1 : Newton, garde entre deux bornes (dichotomie s'il en sort), puis y(t)
            const double c1 = (x2 - x0) * 0.5, c2 = (x0 - 2.0 * x1 + x2) * 0.5, c3 = (x3 - x0 + 3.0 * (x1 - x2)) / 6.0;
            const double tolerance = (to - from) * 1.0e-9;
            double lo = 0.0, hi = 1.0, t = progress;
            for (int k = 0; k < 40; ++k)
            {
                const double error = from + t * (c1 + t * (c2 + t * c3)) - x;
                if (std::abs (error) <= tolerance)
                    break;
                (error > 0.0 ? hi : lo) = t;
                const double slope = c1 + t * (2.0 * c2 + 3.0 * t * c3);
                const double next = slope > 1.0e-12 ? t - error / slope : -1.0;
                t = next > lo && next < hi ? next : 0.5 * (lo + hi);
            }
            return (float) (yFrom + t * ((y2 - y0) * 0.5 + t * ((y0 - 2.0 * y1 + y2) * 0.5 + t * (y3 - y0 + 3.0 * (y1 - y2)) / 6.0)));
        }
        return pointAt (last).value;
    }

    bool Envelope::isSmoothAt (int i) const
    {
        // Seuls les points du milieu attirent la courbe ; apres un palier (Step), le saut arrive sur le point
        return i > 0 && i < count - 1 && points[(size_t) i].type == Type::smooth && points[(size_t) i - 1].type != Type::step;
    }

    bool Envelope::isOverAt (double at, double samplesPerMs) const
    {
        return ! hasLoop() && last().value <= 0.0f && at >= std::round (endMs() * samplesPerMs);
    }

    void Envelope::sanitize (float lo, float hi, bool attackAllowed)
    {
        count = juce::jlimit (1, maxUserPoints, count);
        double previous = 0.0;
        for (int i = 0; i < count; ++i)
        {
            auto& p = points[(size_t) i];
            if (! std::isfinite (p.ms)) p.ms = previous;
            if (! std::isfinite (p.value)) p.value = lo;
            if (! std::isfinite (p.curve)) p.curve = 0.0f;
            if ((int) p.type >= numTypes) p.type = Type::sharp;
            p.ms = i == 0 && ! attackAllowed ? 0.0 : juce::jlimit (previous, 600000.0, p.ms);
            p.value = juce::jlimit (lo, hi, p.value);
            p.curve = juce::jlimit (-1.0f, 1.0f, p.curve);
            previous = p.ms;
        }
        noteOffValue = std::isfinite (noteOffValue) && noteOffValue >= 0.0f ? juce::jlimit (juce::jmax (0.0f, lo), juce::jmax (0.0f, hi), noteOffValue) : -1.0f;
        attackCurve = attackAllowed && std::isfinite (attackCurve) ? juce::jlimit (-1.0f, 1.0f, attackCurve) : 0.0f;
        points[(size_t) count - 1].curve = 0.0f;
        for (int i = count; i < maxPoints; ++i)
            points[(size_t) i] = {};
        loopStart = juce::jlimit (0, juce::jmax (0, count - 2), loopStart);
        if (count < 2)
            loop = false;
    }

    int Envelope::insert (double ms, float value, Type type)
    {
        if (count >= maxPoints)
            return -1;
        ms = juce::jmax (0.0, ms);
        int index = ms < points[0].ms ? 0 : 1;   // pendant l'attaque : il devient le premier point
        while (index < count && points[(size_t) index].ms <= ms)
            ++index;
        for (int i = count; i > index; --i)
            points[(size_t) i] = points[(size_t) i - 1];
        points[(size_t) index] = { ms, value, index > 0 && index < count ? points[(size_t) index - 1].curve : 0.0f, type };
        ++count;
        if (loopStart >= index)
            ++loopStart;
        return index;
    }

    void Envelope::remove (int index)
    {
        if (index < 0 || index >= count || (index == 0 && ! hasAttack()))
            return;   // le premier point reste (le debut de la note)
        if (count == 1)
        {
            points[0] = { 0.0, points[0].value };   // seul : c'est l'attaque qu'on enleve
            attackCurve = 0.0f;
            return;
        }
        for (int i = index; i + 1 < count; ++i)
            points[(size_t) i] = points[(size_t) i + 1];
        --count;
        points[(size_t) count] = {};
        points[(size_t) count - 1].curve = index < count ? points[(size_t) count - 1].curve : 0.0f;
        if (loopStart >= index && loopStart > 0)
            --loopStart;
        loopStart = juce::jlimit (0, juce::jmax (0, count - 2), loopStart);
        if (count < 2)
            loop = false;
    }

    Envelope Envelope::scaled (double timeScale, float valueScale, float valueOffset) const
    {
        Envelope e = *this;
        for (int i = 0; i < count; ++i)
        {
            e[i].ms = points[(size_t) i].ms * timeScale;
            e[i].value = valueOffset + valueScale * points[(size_t) i].value;
        }
        return e;
    }

    Envelope Envelope::withAttack() const
    {
        Envelope e = *this;
        if (! hasAttack() || count >= maxPoints)
            return e;
        for (int i = count; i > 0; --i)
            e.points[(size_t) i] = points[(size_t) i - 1];
        e.points[0] = { 0.0, 0.0f, attackCurve };
        ++e.count;
        ++e.loopStart;
        e.attackCurve = 0.0f;
        return e;
    }

    Envelope Envelope::withNoteOff (double ms) const
    {
        Envelope e = *this;
        // Pas encore tire : il est sur la courbe et n'y change rien (sauf un dernier point Smooth, qui a besoin d'un suivant)
        const bool placed = noteOffValue >= 0.0f;
        if (ms <= 0.0 || (! placed && (hasLoop() || last().type != Type::smooth || last().ms >= ms)))
            return e;
        while (e.count > 1 && isAfterNoteOff (e.last().ms, ms))
            e.points[(size_t) --e.count] = {};
        for (int i = 1; i < e.count; ++i)
            e[i].ms = juce::jmin (e[i].ms, ms);
        const float value = placed ? noteOffValue : last().value;
        e.count = juce::jmin (e.count, maxPoints - 1);
        e.points[(size_t) e.count++] = { ms, value };
        e.loop = false;
        e.loopStart = 0;
        return e;
    }

    double Settings::lengthMs (double bpm) const
    {
        if (shape.lengthBeats > 0.0)
            return shape.lengthBeats * 60000.0 / juce::jmax (1.0, bpm);
        return shape.lengthMs > 0.0 ? shape.lengthMs : -1.0;
    }

    Envelope Settings::heardAmp (double noteOffMs) const
    {
        const float mix = juce::jlimit (0.0f, 1.0f, ampMix);
        return amp.withAttack().withNoteOff (noteOffMs).scaled (juce::jlimit (minTime, maxTime, ampTime), mix, 1.0f - mix);
    }

    double Settings::followScale (int note) const
    {
        return followPitch ? std::exp2 (-((double) (note - rootNote) + (double) transpose) / 12.0) : 1.0;
    }

    Envelope Settings::heardPitch() const
    {
        return pitch.scaled (juce::jlimit (minTime, maxTime, pitchTime), juce::jlimit (-1.0f, 1.0f, pitchMix), 0.0f);
    }

    juce::String Envelope::toString() const
    {
        // "boucle debut [note off [courbe d'attaque]];ms valeur courbe type;..." (note off -1 : pas encore tire)
        juce::StringArray parts;
        const bool withCurve = std::abs (attackCurve) > 1.0e-7f;
        parts.add (juce::String (loop ? 1 : 0) + " " + juce::String (loopStart)
                   + (noteOffValue >= 0.0f ? " " + juce::String ((double) noteOffValue, 7) : withCurve ? juce::String (" -1") : juce::String())
                   + (withCurve ? " " + juce::String ((double) attackCurve, 7) : juce::String()));
        for (int i = 0; i < count; ++i)
        {
            const auto& p = points[(size_t) i];
            parts.add (juce::String (p.ms, 6) + " " + juce::String ((double) p.value, 7) + " " + juce::String ((double) p.curve, 7)
                       + " " + juce::String ((int) p.type));
        }
        return parts.joinIntoString (";");
    }

    bool Envelope::fromString (const juce::String& text, Envelope& env)
    {
        const auto parts = juce::StringArray::fromTokens (text, ";", "");
        if (parts.size() < 2)
            return false;
        Envelope e;
        const auto head = juce::StringArray::fromTokens (parts[0], " ", "");
        e.loop = head[0].getIntValue() != 0;
        e.loopStart = head[1].getIntValue();
        e.noteOffValue = head.size() > 2 ? head[2].getFloatValue() : -1.0f;
        e.attackCurve = head.size() > 3 ? head[3].getFloatValue() : 0.0f;
        e.count = 0;
        for (int i = 1; i < parts.size() && e.count < maxUserPoints; ++i)
        {
            const auto v = juce::StringArray::fromTokens (parts[i], " ", "");
            if (v.size() < 3)
                return false;
            const int type = v.size() > 3 ? v[3].getIntValue() : 0;   // sans type : Sharp
            e.points[(size_t) e.count++] = { v[0].getDoubleValue(), v[1].getFloatValue(), v[2].getFloatValue(),
                                             type >= 0 && type < numTypes ? (Type) type : Type::sharp };
        }
        if (e.count == 0)
            return false;
        env = e;
        return true;
    }

    bool Envelope::operator== (const Envelope& o) const
    {
        if (count != o.count || loop != o.loop || loopStart != o.loopStart
            || std::abs (juce::jmax (-1.0f, noteOffValue) - juce::jmax (-1.0f, o.noteOffValue)) > 1.0e-6f
            || std::abs (attackCurve - o.attackCurve) > 1.0e-6f)
            return false;
        for (int i = 0; i < count; ++i)
        {
            const auto& a = points[(size_t) i];
            const auto& b = o.points[(size_t) i];
            if (std::abs (a.ms - b.ms) > 1.0e-5 || std::abs (a.value - b.value) > 1.0e-6f || std::abs (a.curve - b.curve) > 1.0e-6f
                || a.type != b.type)
                return false;
        }
        return true;
    }

    // ---------------------------------------------------------------- voix
    void SlopeFilter::setup (double cutoffHz, float resonance, int slope, double sampleRate, bool isHighPass)
    {
        const int wanted = juce::jlimit (0, Settings::numSlopes - 1, slope) + 1;
        for (int i = count; i < wanted; ++i)
            stages[(size_t) i].reset();
        count = wanted;
        // La resonance se partage entre les etages : la meme bosse a la coupure (jusqu'a +26 dB), quelle que soit la pente
        const double boost = std::pow (20.0 / 0.70710678, (double) juce::jlimit (0.0f, 1.0f, resonance) / count);
        for (int i = 0; i < count; ++i)
        {
            const double butterworth = 0.5 / std::cos (juce::MathConstants<double>::pi * (2 * i + 1) / (4.0 * count));
            stages[(size_t) i].setup (cutoffHz, butterworth * boost, sampleRate, isHighPass);
        }
    }

    void StateVariableFilter::setup (double cutoffHz, double q, double sampleRate, bool isHighPass)
    {
        const double fc = juce::jlimit (10.0, sampleRate * 0.45, cutoffHz);
        const double g = std::tan (juce::MathConstants<double>::pi * fc / sampleRate);
        const double kk = 1.0 / q;
        const double b1 = 1.0 / (1.0 + g * (g + kk));
        a1 = (float) b1;
        a2 = (float) (g * b1);
        a3 = (float) (g * g * b1);
        k = (float) kk;
        highPass = isHighPass;
    }

    void NoiseLayer::setup (const Settings& s, double sampleRate)
    {
        const double rate = juce::jmax (1000.0, sampleRate);
        const double twoPi = juce::MathConstants<double>::twoPi;
        level = juce::jlimit (0.0f, 4.0f, s.noiseLevel);
        bass = juce::jlimit (0.0f, 1.0f, s.noiseBass);
        postFilter = s.noisePostFilter;
        bassCoef = (float) std::exp (-twoPi * 250.0 / rate);
        attackCoef = (float) (1.0 - std::exp (-1.0 / (0.001 * rate)));
        releaseCoef = (float) (1.0 - std::exp (-1.0 / (0.05 * rate)));
        const float c = juce::jlimit (-1.0f, 1.0f, s.noiseColour);
        const double nyquist = rate * 0.5;
        if (std::abs (c) < 0.005f)
        {
            colourCoef = 0.0f;
            colourGain = 1.0f;
        }
        else if (c < 0.0f)
        {
            // Sombre : passe-bas de 20 kHz a 300 Hz ; on rend une partie du volume perdu
            const double fc = juce::jmin (nyquist * 0.9, 20000.0 * std::pow (300.0 / 20000.0, (double) -c));
            colourCoef = (float) (1.0 - std::exp (-twoPi * fc / rate));
            colourHighPass = false;
            colourGain = (float) std::pow (nyquist / fc, 0.25);
        }
        else
        {
            // Brillant : passe-haut de 30 Hz a 6 kHz
            const double fc = juce::jmin (nyquist * 0.5, 30.0 * std::pow (6000.0 / 30.0, (double) c));
            colourCoef = (float) (1.0 - std::exp (-twoPi * fc / rate));
            colourHighPass = true;
            colourGain = (float) std::sqrt (nyquist / (nyquist - fc));
        }
    }

    float NoiseLayer::next (float signal)
    {
        // Amplitude suivie : le son lu, sans ses basses si "bass" < 1 (un snare suit son timbre, pas son fut)
        float x = signal;
        if (bass < 1.0f)
        {
            bassState = bassCoef * (bassState + x - bassPrev);
            bassPrev = x;
            x = bass * x + (1.0f - bass) * bassState;
        }
        const float a = std::abs (x);
        follow += (a > follow ? attackCoef : releaseCoef) * (a - follow);

        seed = seed * 1664525u + 1013904223u;
        float w = (float) (seed >> 8) * (2.0f / 16777216.0f) - 1.0f;
        if (colourCoef > 0.0f)
        {
            colourState += colourCoef * (w - colourState);
            w = colourHighPass ? w - colourState : colourState;
        }
        return w * colourGain * follow * level;
    }

    void Voice::release()
    {
        if (sample == nullptr || releaseLeft >= 0)
            return;
        releaseLeft = releaseLength;
        if (releaseLength <= 0)
            stop();
    }

    void Voice::choke (int numSamples)
    {
        if (sample == nullptr || chokeLeft >= 0)
            return;
        chokeLength = juce::jmax (1, numSamples);
        chokeLeft = chokeLength;
    }

    float Voice::shapeGain (int at) const
    {
        // La fin de la duree ne coupe pas ici : elle lance le release (nextEnvelope).
        if (amp.isOverAt (at, samplesPerMs))
            return -1.0f;   // plus rien a entendre
        return amp.valueAt (at, samplesPerMs);
    }

    float Voice::pitchSemitones (double at, double pos) const
    {
        const float env = pitchMoves ? pitch.valueAt (juce::jmax (0.0, at), samplesPerMs) : 0.0f;
        if (! link.followsPitch())
            return env;
        // Lien : a la hauteur de l'autre son tant qu'elle est au-dessus, puis il rejoint sa note
        const double t = juce::jmax (0.0, at / outputPerMs + link.shiftMs) * 0.001 * link.otherRate;
        const double after = (t - link.other->settle) / (0.001 * link.otherRate) / LinkTone::joinMs;
        if (after >= 1.0)
            return env;
        const float gap = juce::jmin (48.0f, link.other->at (t) - (link.own->at (pos) + linkNote + env));
        return gap <= 0.0f ? env : env + gap * link.amount * (float) (1.0 - juce::jmax (0.0, after));
    }

    void Voice::turnTo (float angle, int numSamples)
    {
        turnToC = std::cos (angle);
        turnToS = std::sin (angle);
        turnLeft = juce::jmax (1, numSamples);
    }

    void Voice::glideTo (double newIncrement, int numSamples)
    {
        newIncrement = juce::jmax (0.01, newIncrement);
        if (numSamples <= 1)
        {
            increment = newIncrement;
            glideLeft = 0;
            return;
        }
        glideTarget = newIncrement;
        glideFactor = std::pow (newIncrement / increment, 1.0 / numSamples);   // glisse en demi-tons (lineaire en hauteur)
        glideLeft = numSamples;
    }

    float Voice::nextEnvelope()
    {
        // Le release descend du niveau atteint (fin de la duree, ou note relachee avant) sans suivre les points d'apres :
        // une note courte s'arrete en autant de temps que la courbe dessinee apres le note off.
        float g = releaseFrom;
        if (releaseLeft < 0)
        {
            const bool lengthOver = shape.length >= 0 && elapsed >= shape.length;
            g = shapeGain (lengthOver ? shape.length : elapsed);
            if (g < 0.0f)
                return -1.0f;
            releaseFrom = g;
            if (lengthOver)
                releaseLeft = releaseLength;   // One-shot comme Gate
        }
        if (releaseLeft >= 0)
        {
            if (releaseLeft == 0)
                return -1.0f;
            g *= fadeCurveGain (releaseCurve, (float) releaseLeft / (float) juce::jmax (1, releaseLength));
            --releaseLeft;
        }
        if (chokeLeft >= 0)
        {
            if (chokeLeft == 0)
                return -1.0f;
            g *= (float) chokeLeft / (float) chokeLength;
            --chokeLeft;
        }
        ++elapsed;
        return g;
    }

    void Voice::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (sample == nullptr || out.getNumChannels() == 0)
            return;

        const auto& b = sample->buffer;
        const int length = b.getNumSamples();
        const float* left = b.getReadPointer (0);
        const float* right = b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0);
        float* outL = out.getWritePointer (0);
        float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;
        const bool withNoise = noise.level > 0.0f;
        const bool turned = link.hilbert != nullptr && (turnLeft > 0 || std::abs (turnS) > 1.0e-6f || turnC < 0.0f);
        const float* turnL = turned ? link.hilbert->buffer.getReadPointer (0) : nullptr;
        const float* turnR = turned ? link.hilbert->buffer.getReadPointer (b.getNumChannels() > 1 ? 1 : 0) : nullptr;
        const bool withTail = tailStart >= 0.0;

        for (int i = startSample; i < startSample + numSamples; ++i)
        {
            const int i0 = (int) position;
            if (i0 >= length)
            {
                stop();
                return;
            }
            const float semis = pitchSemitones (elapsed, position);
            const double speed = std::abs (semis) > 0.0f ? increment * std::exp2 ((double) semis / 12.0) : increment;
            const float env = nextEnvelope();
            if (env < 0.0f)
            {
                stop();
                return;
            }
            const int i1 = juce::jmin (i0 + 1, length - 1);
            const float frac = (float) (position - (double) i0);
            float l = left[i0] + frac * (left[i1] - left[i0]);
            float r = right[i0] + frac * (right[i1] - right[i0]);
            if (turned)
            {
                if (turnLeft > 0)
                {
                    turnC += (turnToC - turnC) / (float) turnLeft;
                    turnS += (turnToS - turnS) / (float) turnLeft;
                    --turnLeft;
                }
                l = l * turnC - turnS * (turnL[i0] + frac * (turnL[i1] - turnL[i0]));
                r = r * turnC - turnS * (turnR[i0] + frac * (turnR[i1] - turnR[i0]));
            }
            if (withNoise || hpfOn || lpfOn)
            {
                const float n = withNoise ? noise.next (0.5f * (l + r)) : 0.0f;
                if (withNoise && ! noise.postFilter)
                {
                    l += n;
                    r += n;
                }
                if (hpfOn)
                {
                    l = hpf.process (l, 0);
                    r = hpf.process (r, 1);
                }
                if (lpfOn)
                {
                    l = lpf.process (l, 0);
                    r = lpf.process (r, 1);
                }
                if (withNoise && noise.postFilter)
                {
                    l += n;
                    r += n;
                }
            }
            if (withTail)
            {
                if ((tailCutting || tailGone > 0.0f) && elapsed >= tailStart)
                    tailGone = juce::jmin (1.0f, tailGone + (float) (1.0 / tailFade));
                const float hl = tailLowOnly ? tailHpf.process (l, 0) : 0.0f, hr = tailLowOnly ? tailHpf.process (r, 1) : 0.0f;
                if (tailGone > 0.0f)
                {
                    const float keep = 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * tailGone);
                    l = hl + keep * (l - hl);
                    r = hr + keep * (r - hr);
                }
            }
            const float g = gain * env;
            if (outR != nullptr)
            {
                outL[i] += l * g;
                outR[i] += r * g;
            }
            else
            {
                outL[i] += 0.5f * (l + r) * g;
            }
            position += speed;
            if (glideLeft > 0 && --glideLeft == 0)
                increment = glideTarget;
            else if (glideLeft > 0)
                increment *= glideFactor;
        }
    }

    double Engine::incrementFor (int note, const Settings& s, double sourceRate, double outputRate)
    {
        const double semitones = (double) (note - s.rootNote) + (double) s.transpose;
        return std::pow (2.0, semitones / 12.0) * sourceRate / juce::jmax (1.0, outputRate);
    }

    float Engine::gainFor (float velocity, const Settings& s)
    {
        if (s.volumeDb <= Settings::minVolumeDb + 0.005f)
            return 0.0f;   // -inf
        const float v = juce::jlimit (0.0f, 1.0f, velocity), sensitivity = juce::jlimit (0.0f, 1.0f, s.velocity);
        return juce::Decibels::decibelsToGain (s.volumeDb, -100.0f) * ((1.0f - sensitivity) + sensitivity * v);
    }

    void Engine::noteOn (int note, float velocity, const SampleData::Ptr& sample, const Settings& s, double bpm)
    {
        if (sample == nullptr || sample->buffer.getNumSamples() == 0)
            return;
        if (! s.poly && s.glideMs > 0.0)
        {
            // Glide (Mono) : une note jouee pendant que la precedente est tenue ne relance pas le son,
            // sa hauteur glisse vers la nouvelle note (legato).
            for (auto& v : voices)
                if (v.isActive() && v.held && ! v.isReleasing() && v.sample == sample)
                {
                    v.glideTo (incrementFor (note, s, sample->sampleRate, sampleRate),
                               juce::jmax (1, (int) std::round (s.glideMs * 0.001 * sampleRate)));
                    v.note = note;
                    return;
                }
        }

        const int choke = chokeSamples (sampleRate);
        for (auto& v : voices)
            if (v.isActive() && (! s.poly || v.note == note))
                v.choke (choke);   // mono : chaque note coupe la precedente ; poly : la meme note rejouee

        int slot = -1;
        for (int i = 1; i <= numVoices && slot < 0; ++i)
        {
            const int candidate = (current + i) % numVoices;
            if (! voices[(size_t) candidate].isActive())
                slot = candidate;
        }
        if (slot < 0)
            slot = (current + 1) % numVoices;   // plus de voix libre : la plus ancienne laisse sa place
        current = slot;

        configure (voices[(size_t) slot], note, velocity, sample, s, bpm, sampleRate);
    }

    void Engine::configure (Voice& v, int note, float velocity, const SampleData::Ptr& sample, const Settings& s,
                            double bpm, double outputRate)
    {
        v.stop();
        const double increment = incrementFor (note, s, sample->sampleRate, outputRate);
        auto shape = s.shape;
        const double follow = s.followScale (note);
        shape.lengthBeats *= s.lengthScale() * follow;
        shape.lengthMs *= s.lengthScale() * follow;
        v.shape = makeVoiceShape (shape, bpm, outputRate, sample->sampleRate, sample->buffer.getNumSamples(), increment);
        v.sample = sample;
        v.position = (double) v.shape.start;
        v.increment = juce::jmax (0.01, increment);
        v.gain = gainFor (velocity, s);
        v.note = note;
        v.elapsed = 0;
        v.samplesPerMs = outputRate * 0.001 * follow;   // la courbe suit la hauteur : tous ses temps avec elle
        v.noteOffMs = s.gate ? s.lengthMs (bpm) : -1.0;
        if (v.noteOffMs > 0.0)   // meme au-dela de la fin du son : l'enveloppe de hauteur peut le ralentir
            v.shape.length = juce::jmax (1, (int) std::round (v.noteOffMs * s.lengthScale() * v.samplesPerMs));
        v.amp = s.heardAmp (v.noteOffMs);
        v.releaseFrom = juce::jmax (0.0f, v.shapeGain (0));
        v.pitch = s.heardPitch();
        v.pitchMoves = ! v.pitch.isFlatAt (0.0f);
        v.releaseLength = juce::jmax (1, (int) std::round (s.releaseMs * v.samplesPerMs));
        v.releaseCurve = s.releaseCurve;
        v.releaseLeft = v.chokeLeft = -1;
        v.held = true;
        v.glideLeft = 0;
        v.glideTarget = v.increment;
        v.glideFactor = 1.0;
        v.hpf.reset();
        v.lpf.reset();
        v.noise.reset();
        v.link = s.link;
        if (v.link.hilbertOf != sample.get())
            v.link.hilbert = nullptr;
        v.linkNote = (float) (note - s.rootNote) + s.transpose;
        v.outputPerMs = outputRate * 0.001;
        v.turnC = v.turnToC = 1.0f;
        v.turnS = v.turnToS = 0.0f;
        v.turnLeft = 0;
        v.tailStart = -1.0;
        v.tailGone = 0.0f;
        v.tailCutting = false;
        v.noise.seed = 0x9e3779b9u ^ ((juce::uint32) note * 2654435761u);
        setupTone (v, s, outputRate);
    }

    double Engine::trackedCutoff (float baseHz, int note, const Settings& s, double outputRate)
    {
        const double semitones = (double) (note - s.rootNote) * (double) juce::jlimit (0.0f, 1.0f, s.keyTrack);
        return juce::jlimit (10.0, outputRate * 0.45, (double) baseHz * std::exp2 (semitones / 12.0));
    }

    void Engine::setupTone (Voice& v, const Settings& s, double outputRate)
    {
        v.hpfOn = s.hpfOn();
        v.lpfOn = s.lpfOn();
        if (v.hpfOn)
            v.hpf.setup (trackedCutoff (s.hpfHz, v.note, s, outputRate), s.hpfResonance, s.hpfSlope, outputRate, true);
        if (v.lpfOn)
            v.lpf.setup (trackedCutoff (s.lpfHz, v.note, s, outputRate), s.lpfResonance, s.lpfSlope, outputRate, false);
        v.noise.setup (s, outputRate);
    }

    void Engine::update (const Settings& s)
    {
        const auto pitch = s.heardPitch();
        const bool pitchMoves = ! pitch.isFlatAt (0.0f);
        for (auto& v : voices)
            if (v.isActive())
            {
                setupTone (v, s, sampleRate);
                v.amp = s.heardAmp (v.noteOffMs);   // les enveloppes se reglent pendant que la note joue
                if (v.noteOffMs > 0.0)
                    v.shape.length = juce::jmax (1, (int) std::round (v.noteOffMs * s.lengthScale() * v.samplesPerMs));
                v.pitch = pitch;
                v.pitchMoves = pitchMoves;
                v.link.other = s.link.other;   // (son H reste celui du sample que la voix joue)
                v.link.own = s.link.own;
                v.link.otherRate = s.link.otherRate;
                v.link.shiftMs = s.link.shiftMs;
                v.link.amount = s.link.amount;
            }
    }

    void Engine::noteOff (int note, const Settings& s)
    {
        for (auto& v : voices)
            if (v.isActive() && v.note == note && v.held)
            {
                v.held = false;
                if (s.gate && ! v.isReleasing())
                    v.release();   // One-shot : le son joue sa forme jusqu'au bout
            }
    }

    void Engine::allNotesOff()
    {
        const int choke = chokeSamples (sampleRate);
        for (auto& v : voices)
            v.choke (choke);
    }

    void Engine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples)
    {
        if (numSamples <= 0)
            return;
        for (auto& v : voices)
            v.render (out, startSample, numSamples);
    }

    int Engine::activeVoices() const
    {
        int n = 0;
        for (auto& v : voices)
            n += v.isActive() ? 1 : 0;
        return n;
    }

    void Engine::playPositions (std::vector<double>& out) const
    {
        out.clear();
        for (auto& v : voices)
            if (v.isActive())
                out.push_back (v.position);
    }

    double nearestZeroCrossing (const SampleData& sample, double position, double maxDistance)
    {
        const auto& b = sample.buffer;
        const int frames = b.getNumSamples(), channels = b.getNumChannels();
        if (frames < 2 || channels == 0)
            return position;
        auto value = [&] (int i)
        {
            float v = 0.0f;
            for (int ch = 0; ch < channels; ++ch)
                v += b.getSample (ch, i);
            return v;
        };
        const int centre = juce::jlimit (0, frames - 1, (int) std::round (position));
        const int reach = juce::jmax (1, (int) maxDistance);
        // Le passage le plus proche : entre i - 1 et i le signe change (ou la valeur est nulle) ;
        // on garde celui des deux echantillons le plus pres de zero.
        for (int d = 0; d <= reach; ++d)
            for (int i : { centre - d, centre + d })
            {
                if (i < 1 || i >= frames)
                    continue;
                const float a = value (i - 1), c = value (i);
                if (std::abs (c) < 1.0e-9f)
                    return (double) i;
                if ((a < 0.0f) != (c < 0.0f))
                    return (double) (std::abs (a) < std::abs (c) ? i - 1 : i);
            }
        return position;
    }
}
