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
        float gainDb = 0.0f;                    // normalisation du volume percu : fader dans Ableton (le sample reste d'origine)
        bool muted = false;
        ShapeSettings shape;                    // debut, duree, fondu (editeur de forme)
        float tuneSemitones = 0.0f;             // accordage sur la tonalite (fractionnaire, Transpose + Detune du Simpler)
        int category = -1;                      // type de son (sert au build-up : roulement, coupure avant le drop)
        juce::String linkTrack, linkSample;     // piste Ableton liee (creee par un export precedent) et son sample
        juce::String linkSampler;               // l'identifiant de son Dovaky Sampler
        juce::var linkState;                    // samplerState() au dernier export
        bool loop = false;                      // mode loop : "loopSteps" = tranches jouees (on) ou mutees (off)
        std::vector<uint8_t> loopSteps;         // mode loop : grille de mutes, longueur de la piste (boucle ou motif)
        bool midi = false;                      // mode MIDI : les notes du clip glisse sur la piste
        std::vector<NoteEvent> midiNotes;       // hauteur = note du clip (sans PITCH)
        double midiBeats = 0.0;                 // longueur du clip
        float midiRoot = (float) simplerRootNote;   // hauteur du sample (racine), le Simpler est cale sur C
        bool gateNotes = false;                 // notes MIDI de la duree du son, Simpler en Classic
        bool rootOnC = false;                   // Simpler transpose pour mettre le son sur C, notes a la hauteur reelle
        float detectedPitch = -1.0f;            // hauteur du sample (note MIDI fractionnaire, < 0 : inconnue)
        bool useSampler = false;                // Ableton : un Dovaky Sampler a la place du Simpler (pas en mode loop)
        // Choix du son de la piste, repris par le Dovaky Sampler pour continuer a chercher comme dans Dovaky Beat
        juce::File libraryFile;                 // le sample de la bibliotheque (pas la copie du projet)
        juce::String style, filter, favourites; // favourites : FavouriteList::toString()
        bool samePack = false, favouritesOnly = false;
        juce::File similarRef;
        int recentChoice = 0;

        bool hasHits (int bars = numBars) const;
    };

    /** Longueur exportee d'une piste, en temps : le motif ; une boucle plus longue ; le clip MIDI. */
    double laneLengthBeats (const LaneExport& lane, int bars);
    /** Mode MIDI : notes du clip a la hauteur entendue (note + PITCH). */
    std::vector<NoteEvent> buildMidiLaneNotes (const LaneExport& lane);
    /** Mode MIDI : relache de chaque note (plugin et Release du Simpler). */
    constexpr double midiReleaseMs = 8.0;

    /** Mode loop exporte en audio : le fichier d'origine dans un clip audio (warp au tempo du projet).
        Les 1/16 mutes deviennent des marches a -inf sur le Gain d'un Utility (automation du clip).
        ok = false : les mutes changent d'une repetition de la boucle a l'autre (le clip ne peut pas les porter). */
    struct AudioLoopExport
    {
        bool ok = false;
        double clipBeats = 0.0;                           // longueur du clip : celle de la boucle
        std::vector<std::pair<double, double>> mutes;     // (debut, duree) en temps, dans le clip
    };
    AudioLoopExport audioLoopFor (const LaneExport& lane, float swing, int bars);

    /** Reglages du Simpler qui rejouent dans Ableton le son de la piste a partir du sample d'origine. */
    struct SimplerSettings
    {
        bool slicing = false;                   // mode loop : Simpler en Slicing, une tranche par 1/16
        bool classic = false;                   // notes de la duree du son : mode Classic (la note tient le son)
        double releaseMs = 0.0;                 // mode Classic : le fondu du plugin devient le Release
        int startFrame = 0;                     // marqueurs, en echantillons du fichier d'origine
        int endFrame = -1;                      // -1 : jusqu'a la fin du sample
        double attackMs = 0.0, fadeOutMs = 0.0; // Fade In / Fade Out du mode One-Shot
        float curve = 0.0f;                     // courbe du fondu dans le plugin (le Simpler n'a qu'une courbe)
        float transpose = 0.0f;                 // demi-tons (fractionnaires) : Transpose + Detune du Simpler
        std::vector<int> slices;                // mode loop : debut de chaque tranche
    };
    SimplerSettings simplerSettings (const LaneExport& lane, double bpm);

    /** Reglage d'un Dovaky Sampler qui rejoue le son de la piste (notes de l'export : celles du Simpler, racine C3) :
        {"name", "sample", "colour", "params": {id: valeur}} (ids du plugin, voir Sampler/SamplerProcessor.h). */
    juce::var samplerPatch (const LaneExport& lane, double bpm, const juce::File& sampleFile);
    /** Ce qu'un Update reporte dans un Dovaky Sampler deja sur sa piste, s'il a change : {"source", "tune" (demi-tons),
        "volume" (dB)}. Tout le reste y est garde comme on l'a regle dans Ableton. */
    juce::var samplerState (const LaneExport& lane, double bpm);

    /** Duree entendue d'une piste one-shot, en temps : la longueur du shape, sinon le sample depuis son debut. */
    double gateLengthBeats (const LaneExport& lane, double bpm);
    /** Notes de cette duree, sans chevaucher la note suivante ni deborder de "clipBeats". */
    void applyGateLengths (std::vector<NoteEvent>& notes, double lengthBeats, double clipBeats);

    /** Racine sur C : la note MIDI jouee (hauteur reelle du son) et la transposition du Simpler (racine C3)
        qui la fait sonner juste. ok = false si la hauteur du sample est inconnue. */
    struct RootOnC
    {
        bool ok = false;
        int note = simplerRootNote;   // note des coups de la piste
        float transpose = 0.0f;       // demi-tons du Simpler (Transpose + Detune)
    };
    RootOnC rootOnCFor (const LaneExport& lane);

    /** Premiere note des tranches d'un Simpler en mode Slicing (C1). */
    constexpr int firstSliceNote = 36;
    /** Mode loop : une note par 1/16 qui joue (la tranche correspondante), rien sur les 1/16 mutes. */
    std::vector<NoteEvent> buildSliceNotes (const LaneExport& lane, float swing, int bars = numBars);

    struct ExportRequest
    {
        std::array<LaneExport, numLanes> lanes;
        double bpm = 120.0;
        double sampleRate = 44100.0;
        float swing = 0.0f;                     // 0..1
        int bars = numBars;                     // longueur du motif : 1, 2 ou 4 mesures
        juce::String target = "session";        // "session" ou "arrangement"
        int buildupBars = 0;                    // > 0 : build-up de 4 / 8 / 16 mesures au lieu du beat
        bool updateLinked = false;              // mettre a jour les pistes Ableton liees au lieu d'en creer
        juce::File exportRoot;                  // dossier parent des exports
        juce::File jobsDir;                     // dossier surveille par le script Ableton (vide = pas de job)
        /** Non vide : une piste glissee vers Ableton. Le fichier glisse porte ce jeton dans son nom ; le job
            ("mode": "drop") attend en .drop que le script trouve le clip depose, puis regle sa piste comme a l'export. */
        juce::String dropToken;
    };

    struct ExportResult
    {
        bool ok = false;
        juce::String error;
        juce::File folder;
        juce::Array<juce::File> sampleFiles, midiFiles, loopFiles;
        juce::String jobId;
        juce::File jobFile;
        juce::File dragFile;                    // glisser d'une piste : le .mid, ou la boucle d'origine (clip audio)
        int numTracks = 0;
    };

    /** Notes MIDI d'une piste ("bars" mesures), swing compris. Hauteur : C3 (60) + transposition. */
    std::vector<NoteEvent> buildNotes (const std::array<uint8_t, numSteps>& steps, int pitchSemitones, float swing, int bars = numBars);

    /** Build-up : chaque piste garde son motif ("keep"), se coupe avant le drop ("cut", kick / 808 / basse)
        ou devient un roulement qui accelere ("roll", la snare ou a defaut le clap). */
    enum class BuildUpRole { keep, cut, roll };
    int pickRollLane (const ExportRequest& request);          // -1 si ni snare ni clap
    BuildUpRole buildUpRole (const ExportRequest& request, int lane);
    /** Duree d'un fondu lineaire de meme energie qu'un fondu de courbe "curve", en part de sa duree (0,5 .. 1,5). */
    double linearFadeEquivalent (float curve);
    std::vector<NoteEvent> buildUpNotes (const LaneExport& lane, BuildUpRole role, float swing, int loopBars, int buildupBars);
    constexpr int numBuildUpChoices = 3;
    inline int buildUpBarsForChoice (int choice) { return choice <= 0 ? 4 : (choice == 1 ? 8 : 16); }

    bool writeMidiFile (const juce::File& file, const std::vector<NoteEvent>& notes, double bpm, const juce::String& trackName,
                        double lengthBeats = patternBeats);

    /** Forme du son d'une piste, en echantillons a "sampleRate". */
    VoiceShape laneShape (const LaneExport& lane, double bpm, double sampleRate);


    /** Rendu audio de "bars" mesures exactement ; la queue des sons qui depasse est rebouclee au debut. */
    juce::AudioBuffer<float> renderLoop (const LaneExport& lane, float swing, double bpm, double sampleRate, int bars = numBars,
                                         bool withVolume = true);

    bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& buffer, double sampleRate);

    /** Ecrit les samples d'origine + MIDI + boucles audio dans un nouveau dossier et depose un job pour Ableton. */
    ExportResult exportBeat (const ExportRequest& request);

    juce::File defaultExportRoot();
    juce::File jobsDirectory();

    /** Le script Ableton tourne-t-il ? (il met a jour "bridge.alive" dans le dossier des demandes) */
    bool isAbletonBridgeAlive (const juce::File& jobsDir = jobsDirectory());
}
