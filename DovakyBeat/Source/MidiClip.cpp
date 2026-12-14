#include "MidiClip.h"

namespace dovaky
{
    int MidiClip::lowestNote() const
    {
        int low = 127;
        for (auto& n : notes)
            low = juce::jmin (low, n.note);
        return notes.empty() ? 60 : low;
    }

    int MidiClip::highestNote() const
    {
        int high = 0;
        for (auto& n : notes)
            high = juce::jmax (high, n.note);
        return notes.empty() ? 60 : high;
    }

    double MidiClip::roundUpToBars (double endBeats)
    {
        const int bars = (int) std::ceil (endBeats / 4.0 - 1.0e-6);
        return juce::jlimit (1, maxLaneBars, bars) * 4.0;
    }

    juce::String MidiClip::notesToString() const
    {
        juce::StringArray parts;
        for (auto& n : notes)
            parts.add (juce::String (n.start, 6) + ":" + juce::String (n.length, 6) + ":" + juce::String (n.note) + ":" + juce::String (n.velocity));
        return parts.joinIntoString (";");
    }

    MidiClip::Ptr MidiClip::fromNotes (std::vector<MidiNote> notes, const juce::String& name, double lengthBeats)
    {
        Ptr clip (new MidiClip());
        clip->name = name;
        clip->lengthBeats = juce::jlimit (4.0, maxLaneBars * 4.0, lengthBeats);
        for (auto n : notes)
        {
            if (n.start < 0.0 || n.start >= clip->lengthBeats - 1.0e-9)
                continue;
            n.length = juce::jlimit (1.0e-3, clip->lengthBeats - n.start, n.length);
            n.note = juce::jlimit (0, 127, n.note);
            n.velocity = juce::jlimit (1, 127, n.velocity);
            clip->notes.push_back (n);
        }
        std::stable_sort (clip->notes.begin(), clip->notes.end(), [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
        return clip;
    }

    MidiClip::Ptr MidiClip::fromString (const juce::String& text, const juce::String& name, double lengthBeats)
    {
        Ptr clip (new MidiClip());
        clip->name = name;
        clip->lengthBeats = juce::jlimit (4.0, maxLaneBars * 4.0, lengthBeats);
        for (auto& part : juce::StringArray::fromTokens (text, ";", ""))
        {
            const auto f = juce::StringArray::fromTokens (part, ":", "");
            if (f.size() < 4)
                continue;
            MidiNote n;
            n.start = f[0].getDoubleValue();
            n.length = juce::jmax (1.0e-3, f[1].getDoubleValue());
            n.note = juce::jlimit (0, 127, f[2].getIntValue());
            n.velocity = juce::jlimit (1, 127, f[3].getIntValue());
            if (n.start >= 0.0 && n.start < clip->lengthBeats)
                clip->notes.push_back (n);
        }
        std::sort (clip->notes.begin(), clip->notes.end(), [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
        return clip;
    }

    MidiClip::Ptr MidiClip::fromMidiFile (const juce::MidiFile& midiIn, const juce::String& name, juce::String& error)
    {
        juce::MidiFile midi (midiIn);
        const short format = midi.getTimeFormat();
        // Ticks par noire (cas courant) ; un fichier en temps SMPTE est lu en secondes, a 120 BPM.
        const bool smpte = format <= 0;
        if (smpte)
            midi.convertTimestampTicksToSeconds();
        const double ticksPerBeat = smpte ? 0.5 : (double) format;   // 120 BPM : 0,5 s par temps

        Ptr clip (new MidiClip());
        clip->name = name;
        double end = 0.0, lastEvent = 0.0;
        for (int t = 0; t < midi.getNumTracks(); ++t)
        {
            juce::MidiMessageSequence seq (*midi.getTrack (t));
            seq.updateMatchedPairs();
            for (int i = 0; i < seq.getNumEvents(); ++i)
            {
                const auto* ev = seq.getEventPointer (i);
                lastEvent = juce::jmax (lastEvent, ev->message.getTimeStamp() / ticksPerBeat);
                if (! ev->message.isNoteOn())
                    continue;
                MidiNote n;
                n.start = ev->message.getTimeStamp() / ticksPerBeat;
                const double off = ev->noteOffObject != nullptr ? ev->noteOffObject->message.getTimeStamp() / ticksPerBeat
                                                                : n.start + 0.25;
                n.length = juce::jmax (1.0 / 64.0, off - n.start);
                n.note = ev->message.getNoteNumber();
                n.velocity = juce::jlimit (1, 127, (int) ev->message.getVelocity());
                clip->notes.push_back (n);
                end = juce::jmax (end, n.start + n.length);
            }
        }
        if (clip->notes.empty())
        {
            error = "No notes in this MIDI file.";
            return nullptr;
        }

        // Longueur : mesures entieres qui contiennent les notes ; la fin de piste du fichier (souvent la fin
        // du clip dans le logiciel d'origine) peut l'allonger, si elle reste raisonnable.
        double length = roundUpToBars (end);
        const double declared = roundUpToBars (lastEvent);
        if (declared > length && declared <= length + 16.0)
            length = declared;
        clip->lengthBeats = length;

        std::sort (clip->notes.begin(), clip->notes.end(), [] (const MidiNote& a, const MidiNote& b) { return a.start < b.start; });
        std::vector<MidiNote> kept;
        for (auto n : clip->notes)
            if (n.start < length - 1.0e-9)
            {
                n.length = juce::jmin (n.length, length - n.start);
                kept.push_back (n);
            }
        if (kept.size() < clip->notes.size())
            error = "Only the first " + juce::String (maxLaneBars) + " bars are kept.";
        clip->notes = std::move (kept);
        return clip;
    }

    MidiClip::Ptr MidiClip::load (const juce::File& file, juce::String& error)
    {
        juce::FileInputStream in (file);
        juce::MidiFile midi;
        if (! in.openedOk() || ! midi.readFrom (in))
        {
            error = "Cannot read " + file.getFileName();
            return nullptr;
        }
        return fromMidiFile (midi, file.getFileNameWithoutExtension(), error);
    }
}
