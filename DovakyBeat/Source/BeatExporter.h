#pragma once

#include "Common.h"
#include "SampleData.h"
#include <vector>

namespace dovaky
{
    struct NoteEvent
    {
        int pitch = simplerRootNote;
        double startBeats = 0.0;
        double durationBeats = beatsPerStep;
        int velocity = normalVelocity;
    };

    struct LaneExport
    {
        juce::String name;
        juce::uint32 colour = 0xffffffff;
        SampleData::Ptr sample;                 // peut etre nul (piste MIDI seule)
        std::array<uint8_t, numSteps> steps {};
        int pitchSemitones = 0;
        float volumeDb = 0.0f;
        bool muted = false;

        bool hasHits() const;
    };

    struct ExportRequest
    {
        std::array<LaneExport, numLanes> lanes;
        double bpm = 120.0;
        double sampleRate = 44100.0;
        float swing = 0.0f;                     // 0..1
        juce::String target = "session";        // "session" ou "arrangement"
        juce::File exportRoot;                  // dossier parent des exports
        juce::File jobsDir;                     // dossier surveille par le script Ableton (vide = pas de job)
    };

    struct ExportResult
    {
        bool ok = false;
        juce::String error;
        juce::File folder;
        juce::Array<juce::File> sampleFiles, midiFiles, loopFiles;
        juce::String jobId;
        juce::File jobFile;
        int numTracks = 0;
    };

    /** Notes MIDI d'une piste (4 mesures), swing compris. Hauteur : C3 (60) + transposition. */
    std::vector<NoteEvent> buildNotes (const std::array<uint8_t, numSteps>& steps, int pitchSemitones, float swing);

    bool writeMidiFile (const juce::File& file, const std::vector<NoteEvent>& notes, double bpm, const juce::String& trackName);

    /** Rendu audio de 4 mesures exactement ; la queue des sons qui depasse est rebouclee au debut. */
    juce::AudioBuffer<float> renderLoop (const LaneExport& lane, float swing, double bpm, double sampleRate);

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate);

    /** Ecrit samples + MIDI + boucles audio dans un nouveau dossier et depose un job pour Ableton. */
    ExportResult exportBeat (const ExportRequest& request);

    juce::File defaultExportRoot();
    juce::File jobsDirectory();
}
