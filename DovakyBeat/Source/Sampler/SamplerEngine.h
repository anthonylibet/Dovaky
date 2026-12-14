#pragma once

#include "../SampleData.h"

namespace dovaky::sampler
{
    /** Reglages d'un son du Dovaky Sampler : debut, attaque, duree (comme une piste de Dovaky Beat), plus ce qu'un
        vrai instrument ajoute (courbe d'attaque, decay / sustain, release, notes tenues). Pas de fondu : la fin de
        la duree (ou de la note en Gate) lance le release. */
    struct Settings
    {
        ShapeSettings shape;              // debut, attaque, duree (tempo ou ms) ; son fondu n'est pas utilise
        float attackCurve = curveLinear;  // -1 (demarre doucement) .. +1 (monte tout de suite)
        double decayMs = 0.0;             // apres l'attaque : descente vers le sustain
        float decayCurve = curveLinear;
        float sustain = 1.0f;             // 0..1
        double releaseMs = 8.0;           // apres la fin de la duree, ou le relachement de la note en Gate
        float releaseCurve = curveLinear;
        double glideMs = 0.0;             // Mono : une note jouee avant la fin de la precedente glisse vers sa hauteur (0 : non)
        float pitchEnvSemitones = 0.0f;   // enveloppe de hauteur : ecart au debut de la note (demi-tons), revient a 0
        double pitchEnvMs = 40.0;         // ... en tant de ms
        float pitchEnvCurve = curveLinear;
        bool gate = false;                // la fin de la note coupe le son (sinon One-shot : le son joue sa forme)
        bool poly = false;                // plusieurs notes a la fois (sinon chaque note coupe la precedente)
        int rootNote = 60;                // note qui joue le sample a sa hauteur d'origine (avant Transpose)
        float transpose = 0.0f;           // demi-tons (fractionnaires)
        float volumeDb = 0.0f;
        float velocity = 1.0f;            // part du volume qui suit la velocite (1 = toute, comme Dovaky Beat)
    };

    /** Gain d'une rampe montante : p = progression (0 -> 1). Courbe : 0 lineaire, +1 monte vite, -1 demarre doucement. */
    inline float riseGain (float curve, float p) { return fadeCurveGain (curve, p); }

    /** Une voix : lit le sample a une vitesse donnee, enveloppe complete. */
    struct Voice
    {
        SampleData::Ptr sample;
        double position = 0.0, increment = 1.0;
        float gain = 1.0f;
        int note = -1;
        int elapsed = 0;
        VoiceShape shape;                 // debut, duree (sa fin lance le release), attaque (fadeIn)
        float attackCurve = 0.0f;
        int decayLength = 0;
        float decayCurve = 0.0f, sustain = 1.0f;
        int releaseLength = 0, releaseLeft = -1;
        float releaseCurve = 0.0f;
        int chokeLength = 0, chokeLeft = -1;   // coupure rapide (note suivante en mono, meme note rejouee)
        bool held = false;                     // la touche est encore enfoncee
        float pitchAmount = 0.0f, pitchCurve = 0.0f;   // enveloppe de hauteur (demi-tons au debut, courbe)
        int pitchLength = 0;
        double glideTarget = 1.0, glideFactor = 1.0;   // glide : increment vise, multiplie a chaque echantillon
        int glideLeft = 0;

        bool isActive() const { return sample != nullptr; }
        bool isReleasing() const { return releaseLeft >= 0 || chokeLeft >= 0; }
        void stop() { sample = nullptr; releaseLeft = chokeLeft = -1; }
        void release();
        void choke (int numSamples);
        /** Gain de l'enveloppe a ce point de la voix (sans le gain de la note) ; avance d'un echantillon. */
        float nextEnvelope();
        /** Enveloppe sans relachement : attaque, decay / sustain. < 0 : le son est fini. */
        float shapeGain (int at) const;
        /** Ecart de hauteur de l'enveloppe (demi-tons) a ce point de la voix (echantillons de sortie). */
        float pitchSemitones (double at) const;
        /** Glisser de la hauteur actuelle vers newIncrement en numSamples (legato : la voix continue). */
        void glideTo (double newIncrement, int numSamples);
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
    };

    /** Le moteur : 16 voix, notes MIDI -> voix. */
    class Engine
    {
    public:
        static constexpr int numVoices = 16;

        void setSampleRate (double rate) { sampleRate = rate; }
        void noteOn (int note, float velocity, const SampleData::Ptr& sample, const Settings& s, double bpm);
        void noteOff (int note, const Settings& s);
        void allNotesOff();
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
        int activeVoices() const;
        /** Position de lecture (echantillons du sample) des voix qui jouent, pour l'affichage. */
        void playPositions (std::vector<double>& out) const;

        /** Vitesse de lecture d'une note : demi-tons depuis la racine + Transpose, et rapport des frequences d'echantillonnage. */
        static double incrementFor (int note, const Settings& s, double sourceRate, double outputRate);
        static float gainFor (float velocity, const Settings& s);
        /** Prepare une voix pour cette note (aussi pour dessiner l'enveloppe). */
        static void configure (Voice& v, int note, float velocity, const SampleData::Ptr& sample, const Settings& s,
                               double bpm, double outputRate);

    private:
        std::array<Voice, numVoices> voices;
        int current = 0;
        double sampleRate = 44100.0;
    };

    /** Passage a zero le plus proche de position (echantillons du sample), a moins de maxDistance ; sinon position. */
    double nearestZeroCrossing (const SampleData& sample, double position, double maxDistance);

    /** Hauteur du sample au fil du temps : position (echantillons du sample), note MIDI fractionnaire
        (< 0 : pas de hauteur nette, silence ou bruit). */
    struct PitchPoint
    {
        double position = 0.0;
        float note = -1.0f;
    };
    /** Suivi de hauteur (YIN sur le son reduit a ~8 kHz, de 25 Hz a 1,6 kHz), au plus maxPoints points. */
    std::vector<PitchPoint> trackPitch (const SampleData& sample, int maxPoints = 800);

    /** Choke d'une voix coupee par une autre : 3 ms, sans clic. */
    inline int chokeSamples (double sampleRate) { return juce::jmax (1, (int) (sampleRate * 0.003)); }
}
