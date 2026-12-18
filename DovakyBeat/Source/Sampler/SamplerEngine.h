#pragma once

#include "../SampleData.h"
#include "SamplerResynth.h"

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

        // Filtre : passe-haut puis passe-bas (12 dB / octave, resonance), les frequences suivent la note jouee
        // (keyTrack 1 : une octave plus haut = frequence doublee, depuis la note racine). Aux bouts : pas de filtre.
        float hpfHz = minFilterHz, lpfHz = maxFilterHz;
        float hpfResonance = 0.0f, lpfResonance = 0.0f;   // 0..1
        float keyTrack = 1.0f;                            // 0..1
        // Bruit blanc qui suit l'amplitude du son (enveloppe d'origine), avant ou apres le filtre
        float noiseLevel = 0.0f;          // 0..1 (1 : les cretes du bruit suivent celles du son)
        float noiseColour = 0.0f;         // -1 sombre .. +1 brillant
        float noiseBass = 0.5f;           // 0 : l'amplitude suivie ignore les basses (au-dessus de ~250 Hz), 1 : tout le son
        bool noisePostFilter = false;
        // Resynthese (harmoniques + bruit) : le son rejoue par des oscillateurs, reglable piece par piece
        ResynthSettings resynth;

        static constexpr float minFilterHz = 20.0f, maxFilterHz = 20000.0f;
        static constexpr float minVolumeDb = -60.0f;   // tout en bas : -inf (silence)
        bool hpfOn() const { return hpfHz > minFilterHz * 1.001f; }
        bool lpfOn() const { return lpfHz < maxFilterHz * 0.999f; }
    };

    /** Filtre a variable d'etat (TPT, Zavalishin) : passe-haut ou passe-bas, stereo. */
    struct StateVariableFilter
    {
        float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.414f;
        float ic1[2] {}, ic2[2] {};
        bool highPass = false;

        void setup (double cutoffHz, float resonance, double sampleRate, bool isHighPass);
        void reset() { ic1[0] = ic1[1] = ic2[0] = ic2[1] = 0.0f; }
        float process (float x, int channel)
        {
            float& s1 = ic1[channel];
            float& s2 = ic2[channel];
            const float v3 = x - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return highPass ? x - k * v1 - v2 : v2;
        }
    };

    /** Bruit d'une voix : bruit blanc colore, multiplie par l'amplitude suivie du son lu. */
    struct NoiseLayer
    {
        float level = 0.0f, bass = 0.5f;
        bool postFilter = false;
        float colourCoef = 0.0f, colourGain = 1.0f;   // filtre a un pole (coef < 0 : passe-haut)
        bool colourHighPass = false;
        float bassCoef = 0.0f;                         // passe-haut ~250 Hz du suiveur
        float attackCoef = 0.0f, releaseCoef = 0.0f;
        float follow = 0.0f, bassState = 0.0f, bassPrev = 0.0f, colourState = 0.0f;
        juce::uint32 seed = 0x9e3779b9u;

        void setup (const Settings&, double sampleRate);
        void reset() { follow = bassState = bassPrev = colourState = 0.0f; }
        /** Un echantillon de bruit pour ce point du son (signal lu, avant gain et enveloppe). */
        float next (float signal);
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
        bool hpfOn = false, lpfOn = false;
        StateVariableFilter hpf, lpf;
        NoiseLayer noise;
        // Resynthese : le debut (transitoire) est lu dans le sample, puis la resynthese prend le relais (fondu)
        ResynthModel::Ptr resynthModel;
        ResynthSettings resynthSettings;
        const ResynthNoiseBank* resynthBank = nullptr;
        ResynthVoice resynth;
        int resynthAt = 0, resynthFade = 0;    // echantillons de sortie
        double outputRate = 44100.0;

        bool isActive() const { return sample != nullptr; }
        bool isReleasing() const { return releaseLeft >= 0 || chokeLeft >= 0; }
        bool isResynth() const { return resynthModel != nullptr; }
        /** Position de lecture (echantillons du sample) : dans le sample, ou dans le modele une fois la resynthese partie. */
        double playPosition() const { return resynth.isActive() ? resynth.position : position; }
        void stop() { sample = nullptr; releaseLeft = chokeLeft = -1; resynthModel = nullptr; resynth.stop(); }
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

        Engine() { bank.setup (sampleRate); }
        void setSampleRate (double rate) { sampleRate = rate; bank.setup (rate); }
        /** model : la resynthese du son (nullptr : le son est lu tel quel). */
        void noteOn (int note, float velocity, const SampleData::Ptr& sample, const Settings& s, double bpm,
                     const ResynthModel::Ptr& model = nullptr);
        void noteOff (int note, const Settings& s);
        void allNotesOff();
        /** Reglages qui suivent les potards pendant que les notes jouent (filtre, bruit). */
        void update (const Settings& s);
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
        int activeVoices() const;
        /** Position de lecture (echantillons du sample) des voix qui jouent, pour l'affichage. */
        void playPositions (std::vector<double>& out) const;

        /** Vitesse de lecture d'une note : demi-tons depuis la racine + Transpose, et rapport des frequences d'echantillonnage. */
        static double incrementFor (int note, const Settings& s, double sourceRate, double outputRate);
        static float gainFor (float velocity, const Settings& s);
        /** Prepare une voix pour cette note (aussi pour dessiner l'enveloppe). */
        static void configure (Voice& v, int note, float velocity, const SampleData::Ptr& sample, const Settings& s,
                               double bpm, double outputRate, const ResynthModel::Ptr& model = nullptr);
        /** Echantillons du sample lus par echantillon de sortie une fois la resynthese partie (Time, sans la hauteur). */
        static double resynthStep (const Settings& s, double sourceRate, double outputRate);
        /** Filtre et bruit d'une voix (frequences suivant sa note). */
        static void setupTone (Voice& v, const Settings& s, double outputRate);
        /** Frequence de coupure pour cette note (suivi de note depuis la racine), limitee sous Nyquist. */
        static double trackedCutoff (float baseHz, int note, const Settings& s, double outputRate);

    private:
        std::array<Voice, numVoices> voices;
        int current = 0;
        double sampleRate = 44100.0;
        ResynthNoiseBank bank;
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
