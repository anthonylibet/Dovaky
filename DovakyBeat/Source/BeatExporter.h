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
        ShapeSettings shape;                    // debut, duree, fondu (editeur de forme)
        float tuneSemitones = 0.0f;             // accordage sur la tonalite (fractionnaire, applique au sample exporte)

        bool hasHits (int bars = numBars) const;
        /** Le son est-il raccourci ou a-t-il un fondu ? (alors on exporte une version modifiee du sample) */
        bool isShaped (double bpm) const;
    };

    struct ExportRequest
    {
        std::array<LaneExport, numLanes> lanes;
        double bpm = 120.0;
        double sampleRate = 44100.0;
        float swing = 0.0f;                     // 0..1
        int bars = numBars;                     // longueur du motif : 1, 2 ou 4 mesures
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

    /** Notes MIDI d'une piste ("bars" mesures), swing compris. Hauteur : C3 (60) + transposition. */
    std::vector<NoteEvent> buildNotes (const std::array<uint8_t, numSteps>& steps, int pitchSemitones, float swing, int bars = numBars);

    bool writeMidiFile (const juce::File& file, const std::vector<NoteEvent>& notes, double bpm, const juce::String& trackName,
                        double lengthBeats = patternBeats);

    /** Forme du son d'une piste, en echantillons a "sampleRate". */
    VoiceShape laneShape (const LaneExport& lane, double bpm, double sampleRate);

    /** Le sample de la piste avec sa duree et son fondu appliques (a sa frequence d'origine). */
    juce::AudioBuffer<float> renderShapedSample (const LaneExport& lane, double bpm);
    /** Copie de la piste avec un sample re-echantillonne a la bonne hauteur (accordage), forme ajustee. */
    LaneExport applyTuning (const LaneExport& lane);

    /** Rendu audio de "bars" mesures exactement ; la queue des sons qui depasse est rebouclee au debut. */
    juce::AudioBuffer<float> renderLoop (const LaneExport& lane, float swing, double bpm, double sampleRate, int bars = numBars);

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate);

    /** Ecrit samples + MIDI + boucles audio dans un nouveau dossier et depose un job pour Ableton. */
    ExportResult exportBeat (const ExportRequest& request);

    juce::File defaultExportRoot();
    juce::File jobsDirectory();

    /** Le script Ableton tourne-t-il ? (il met a jour "bridge.alive" dans le dossier des demandes) */
    bool isAbletonBridgeAlive (const juce::File& jobsDir = jobsDirectory());
}
