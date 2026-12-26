#pragma once

#include "../SampleData.h"

namespace dovaky::sampler
{
    /** Enveloppe libre, facon ShaperBox : des points (temps en ms entendues depuis le debut de la note, valeur),
        chaque segment avec sa courbe. Apres le dernier point la valeur reste ; en boucle, la partie qui va du point
        loopStart au dernier point se repete tant que la note joue. Taille fixe : se copie sans allocation (audio). */
    struct Envelope
    {
        static constexpr int maxUserPoints = 32;             // ceux qu'on pose
        static constexpr int maxPoints = maxUserPoints + 2;  // et, pour jouer, le debut de l'attaque et le note off
        /** Type d'un point : Hard (sharp : segments droits ou courbes, un angle au point), Smooth (comme ShaperBox :
            la courbe est attiree par le point sans passer par lui, en douceur, sans depasser) et Step (la valeur
            reste jusqu'au point suivant, puis saute). */
        enum class Type : std::uint8_t { sharp = 0, smooth = 1, step = 2 };
        static constexpr int numTypes = 3;
        static const char* typeName (Type t) { return t == Type::smooth ? "Smooth" : t == Type::step ? "Step" : "Hard"; }
        struct Point
        {
            double ms = 0.0;
            float value = 0.0f;
            float curve = 0.0f;   // le segment vers le point suivant : -1 .. +1 (positif : bombe vers le haut)
            Type type = Type::sharp;
            bool operator== (const Point& o) const
            {
                return std::abs (ms - o.ms) < 1.0e-9 && std::abs (value - o.value) < 1.0e-7f && std::abs (curve - o.curve) < 1.0e-7f
                    && type == o.type;
            }
        };
        std::array<Point, maxPoints> points {};
        int count = 1;
        bool loop = false;
        int loopStart = 0;
        /** Volume, en Gate : hauteur du point de note off (son temps est la duree) ; < 0 : pas encore tire, il suit la courbe. */
        float noteOffValue = -1.0f;
        /** Volume : le premier point peut etre plus tard que le debut de la note. Le son monte alors de 0 jusqu'a lui
            (l'attaque), avec cette courbe (-1 .. +1). */
        float attackCurve = 0.0f;
        bool hasAttack() const { return points[0].ms > 0.0; }

        static Envelope flat (float value);
        /** L'ancienne enveloppe : attaque (de 0 a 1), decay vers le sustain (courbes -1..1). */
        static Envelope fromAdsr (double attackMs, float attackCurve, double decayMs, float decayCurve, float sustain);
        /** L'ancienne enveloppe de hauteur : un ecart au debut qui revient a 0 en tant de ms. */
        static Envelope fromPitchDrop (float semitones, double ms, float curve);

        const Point& operator[] (int i) const { return points[(size_t) i]; }
        Point& operator[] (int i) { return points[(size_t) i]; }
        const Point& last() const { return points[(size_t) (count - 1)]; }
        double endMs() const { return last().ms; }
        bool hasLoop() const { return loop && count >= 2 && loopStart < count - 1 && endMs() - points[(size_t) loopStart].ms > 1.0e-6; }
        /** Toujours la meme valeur (aucun point ne change rien). */
        bool isFlat() const;
        bool isFlatAt (float value) const { return isFlat() && std::abs (points[0].value - value) < 1.0e-6f; }

        /** Valeur a ce point de la note ; at et les temps des points en "unites" (samplesPerMs unites par ms) :
            en echantillons, la montee d'un segment de n echantillons fait (k + 1) / (n + 1) comme l'attaque de Dovaky Beat. */
        float valueAt (double at, double samplesPerMs) const;
        float valueAtMs (double ms) const { return valueAt (ms * 1000.0, 1000.0); }
        /** Fini : sans boucle, apres le dernier point, a une valeur <= 0 (volume : la voix s'arrete). */
        bool isOverAt (double at, double samplesPerMs) const;
        /** Valeur d'un segment (0 .. 1 de progression) entre deux valeurs. */
        static float segmentValue (float from, float to, float curve, float progress);

        /** Remet en ordre : au moins un point, temps croissants, valeurs dans [lo, hi] ; le premier a 0 ms sauf si
            attackAllowed (volume). */
        void sanitize (float lo, float hi, bool attackAllowed = false);
        /** Ajoute un point (garde l'ordre) ; son index, -1 s'il n'y a plus de place. */
        int insert (double ms, float value, Type type = Type::sharp);
        /** Le point i attire la courbe sans qu'elle passe par lui (Smooth, au milieu, pas apres un palier). */
        bool isSmoothAt (int i) const;
        /** La courbe entre deux points Hard (first, last) tiree par les Smooth qui les separent. */
        float smoothValue (int first, int last, double at, double samplesPerMs) const;
        void remove (int index);
        /** La meme enveloppe, temps multiplies par timeScale, valeurs v -> offset + scale * v
            (exact : chaque segment, Smooth ou palier, suit ses valeurs de facon affine). */
        Envelope scaled (double timeScale, float valueScale, float valueOffset) const;

        /** L'enveloppe jouee : l'attaque en est le premier segment (un point a 0 au debut de la note). */
        Envelope withAttack() const;
        /** L'enveloppe jouee en Gate : le note off en est le dernier point (a ms) ; les points d'apres ne comptent pas. */
        Envelope withNoteOff (double ms) const;
        /** Un point pose apres le note off (jamais atteint) ; tolerance : la duree est un parametre arrondi. */
        static bool isAfterNoteOff (double pointMs, double noteOffMs) { return pointMs > noteOffMs + 0.02; }

        juce::String toString() const;
        /** Texte de toString ; false s'il ne se lit pas (env reste tel quel). */
        static bool fromString (const juce::String& text, Envelope& env);
        bool operator== (const Envelope& o) const;
        bool operator!= (const Envelope& o) const { return ! operator== (o); }
    };

    /** La hauteur d'un son au fil du temps, qui ne fait que descendre puis se pose (un kick, un 808). */
    struct NoteTable : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<NoteTable>;
        std::vector<float> notes;   // MIDI, tous les step echantillons
        double step = 44.1;
        double settle = 0.0;        // la descente est finie (echantillons)
        float settled = -1.0f;      // la note ou le son se pose
        float at (double position) const;
        /** Depuis from, sur tant de secondes ; nullptr : pas de hauteur nette. */
        static Ptr make (const SampleData&, double from, double seconds);
    };

    /** Lien avec un autre Dovaky Sampler (SamplerLink.h) : ce dont une voix a besoin pour se mettre en phase avec son son
        (rotation) et suivre la descente de sa hauteur. */
    struct LinkTone
    {
        SampleData::Ptr hilbert;            // H du son joue
        const SampleData* hilbertOf = nullptr;
        NoteTable::Ptr own, other;          // hauteur du sample (positions depuis son debut) et de l'autre (depuis sa note)
        double otherRate = 44100.0;
        double shiftMs = 0.0;               // la voix commence tant de ms apres la note de l'autre (Offset)
        float amount = 0.0f;                // 0..1 : part de la descente suivie
        static constexpr double joinMs = 60.0;   // apres la descente, le son rejoint sa note
        bool followsPitch() const { return amount > 0.0f && own != nullptr && other != nullptr; }
        double endMs() const { return other != nullptr ? other->settle / otherRate * 1000.0 + joinMs - shiftMs : 0.0; }
    };

    /** Reglages d'un son du Dovaky Sampler : debut, duree (comme une piste de Dovaky Beat), enveloppes libres de
        volume et de hauteur, release, notes tenues. Pas de fondu : la fin de la duree (ou de la note en Gate) lance
        le release. */
    struct Settings
    {
        ShapeSettings shape;              // debut, duree (tempo ou ms) ; son attaque et son fondu ne sont pas utilises
        Envelope amp = Envelope::flat (1.0f);     // volume 0..1 (l'attaque, le decay... sont ses points)
        Envelope pitch = Envelope::flat (0.0f);   // ecart de hauteur (demi-tons)
        double releaseMs = 8.0;           // apres la fin de la duree, ou le relachement de la note en Gate
        float releaseCurve = curveLinear;
        double glideMs = 0.0;             // Mono : une note jouee avant la fin de la precedente glisse vers sa hauteur (0 : non)
        // Mix : part de l'enveloppe (volume : 0 = toujours 1 ; hauteur : -1..1, negatif = inversee).
        // Time : les temps des points multiplies (2 = deux fois plus lente).
        float ampMix = 1.0f, pitchMix = 1.0f;
        double ampTime = 1.0, pitchTime = 1.0;
        static constexpr double minTime = 0.25, maxTime = 4.0;
        /** Duree reglee, en ms, avant Time (< 0 : jusqu'au bout du sample). */
        double lengthMs (double bpm) const;
        /** En Gate, la duree est le point de note off : Time la deplace avec les autres points. */
        double lengthScale() const { return gate ? juce::jlimit (minTime, maxTime, ampTime) : 1.0; }
        /** Les enveloppes telles qu'on les entend (Mix et Time appliques) ; noteOffMs : le note off (avant Time). */
        Envelope heardAmp (double noteOffMs = -1.0) const;
        Envelope heardPitch() const;
        /** false : les courbes sont calees sur le temps (Transpose ne change pas le groove) ; true : elles suivent la
            hauteur, comme si on jouait le son deja dessine plus vite ou plus lentement (Transpose, Fine, note jouee). */
        bool followPitch = false;
        double followScale (int note) const;
        bool gate = false;                // la fin de la note coupe le son (sinon One-shot : le son joue sa forme)
        bool poly = false;                // plusieurs notes a la fois (sinon chaque note coupe la precedente)
        int rootNote = 60;                // note qui joue le sample a sa hauteur d'origine (avant Transpose)
        float transpose = 0.0f;           // demi-tons (fractionnaires)
        float volumeDb = 0.0f;
        float velocity = 1.0f;            // part du volume qui suit la velocite (1 = toute, comme Dovaky Beat)

        // Filtre : passe-haut puis passe-bas (12 a 48 dB / octave, resonance), les frequences suivent la note jouee
        // (keyTrack 1 : une octave plus haut = frequence doublee, depuis la note racine). Aux bouts : pas de filtre.
        float hpfHz = minFilterHz, lpfHz = maxFilterHz;
        float hpfResonance = 0.0f, lpfResonance = 0.0f;   // 0..1
        static constexpr int numSlopes = 4;               // 12, 24, 36, 48 dB / octave
        int hpfSlope = 0, lpfSlope = 0;                   // 0..numSlopes - 1
        float keyTrack = 1.0f;                            // 0..1
        // Bruit blanc qui suit l'amplitude du son (enveloppe d'origine), avant ou apres le filtre
        float noiseLevel = 0.0f;          // 0..1 (1 : les cretes du bruit suivent celles du son)
        float noiseColour = 0.0f;         // -1 sombre .. +1 brillant
        float noiseBass = 0.5f;           // 0 : l'amplitude suivie ignore les basses (au-dessus de ~250 Hz), 1 : tout le son
        bool noisePostFilter = false;

        static constexpr float minFilterHz = 20.0f, maxFilterHz = 20000.0f;
        static constexpr float minVolumeDb = -60.0f;   // tout en bas : -inf (silence)
        static constexpr float defaultVolumeDb = -6.0f;  // volume d'un nouveau Dovaky Sampler (potard Volume)
        LinkTone link;                    // son A relie a un autre Dovaky Sampler
        bool hpfOn() const { return hpfHz > minFilterHz * 1.001f; }
        bool lpfOn() const { return lpfHz < maxFilterHz * 0.999f; }
    };

    /** Filtre a variable d'etat (TPT, Zavalishin) : passe-haut ou passe-bas, stereo. */
    struct StateVariableFilter
    {
        float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.414f;
        float ic1[2] {}, ic2[2] {};
        bool highPass = false;

        void setup (double cutoffHz, double q, double sampleRate, bool isHighPass);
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

    /** Un filtre du sampler : 1 a 4 filtres de 12 dB / octave a la suite (Butterworth sans resonance, donc plat avant
        la coupure et -3 dB dessus quelle que soit la pente). */
    struct SlopeFilter
    {
        std::array<StateVariableFilter, Settings::numSlopes> stages;
        int count = 1;

        void setup (double cutoffHz, float resonance, int slope, double sampleRate, bool isHighPass);
        void reset() { for (auto& s : stages) s.reset(); }
        float process (float x, int channel)
        {
            for (int i = 0; i < count; ++i)
                x = stages[(size_t) i].process (x, channel);
            return x;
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

    /** Une voix : lit le sample a une vitesse donnee, enveloppe complete. */
    struct Voice
    {
        SampleData::Ptr sample;
        double position = 0.0, increment = 1.0;
        float gain = 1.0f;
        int note = -1;
        int elapsed = 0;
        VoiceShape shape;                 // debut, duree (sa fin lance le release)
        Envelope amp, pitch;              // suivent les reglages pendant que la note joue
        double samplesPerMs = 44.1;       // echantillons de sortie par ms des enveloppes
        bool pitchMoves = false;          // l'enveloppe de hauteur change quelque chose
        int releaseLength = 0, releaseLeft = -1;
        float releaseFrom = 1.0f;         // niveau au moment ou le release commence : il descend de la, sans suivre les points
        double noteOffMs = -1.0;          // Gate : temps du point de note off (avant Time) ; < 0 : pas de duree
        float releaseCurve = 0.0f;
        int chokeLength = 0, chokeLeft = -1;   // coupure rapide (note suivante en mono, meme note rejouee)
        bool held = false;                     // la touche est encore enfoncee
        double glideTarget = 1.0, glideFactor = 1.0;   // glide : increment vise, multiplie a chaque echantillon
        int glideLeft = 0;
        bool hpfOn = false, lpfOn = false;
        SlopeFilter hpf, lpf;
        NoiseLayer noise;
        LinkTone link;
        float linkNote = 0.0f;            // demi-tons entre le sample et la note jouee
        double outputPerMs = 44.1;
        float turnC = 1.0f, turnS = 0.0f, turnToC = 1.0f, turnToS = 0.0f;   // rotation de phase du lien (cos, sin)
        int turnLeft = 0;
        /** Tourne la phase vers cet angle (radians), en numSamples. */
        void turnTo (float angle, int numSamples);
        // La queue coupee quand le son relie prend le relais (SamplerProcessor)
        double tailStart = -1.0, tailFade = 1.0;   // echantillons depuis le debut de la voix ; < 0 : jamais
        bool tailLowOnly = false, tailCutting = false;
        float tailGone = 0.0f;            // 0 : entiere, 1 : coupee
        SlopeFilter tailHpf;

        bool isActive() const { return sample != nullptr; }
        bool isReleasing() const { return releaseLeft >= 0 || chokeLeft >= 0; }
        void stop() { sample = nullptr; releaseLeft = chokeLeft = -1; }
        void release();
        void choke (int numSamples);
        /** Gain de l'enveloppe a ce point de la voix (sans le gain de la note) ; avance d'un echantillon. */
        float nextEnvelope();
        /** Enveloppe de volume sans relachement. < 0 : le son est fini. */
        float shapeGain (int at) const;
        /** Ecart de hauteur de l'enveloppe (demi-tons) a ce point de la voix (echantillons de sortie). */
        float pitchSemitones (double at, double position) const;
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
        /** Reglages qui suivent les potards pendant que les notes jouent (filtre, bruit, enveloppes). */
        void update (const Settings& s);
        void render (juce::AudioBuffer<float>& out, int startSample, int numSamples);
        int activeVoices() const;
        std::vector<Voice>& allVoices() { return voices; }
        /** La voix de la derniere note (nullptr : aucune). */
        Voice* newest() { return voices[(size_t) current].isActive() ? &voices[(size_t) current] : nullptr; }
        /** Position de lecture (echantillons du sample) des voix qui jouent, pour l'affichage. */
        void playPositions (std::vector<double>& out) const;

        /** Vitesse de lecture d'une note : demi-tons depuis la racine + Transpose, et rapport des frequences d'echantillonnage. */
        static double incrementFor (int note, const Settings& s, double sourceRate, double outputRate);
        static float gainFor (float velocity, const Settings& s);
        /** Prepare une voix pour cette note (aussi pour dessiner l'enveloppe). */
        static void configure (Voice& v, int note, float velocity, const SampleData::Ptr& sample, const Settings& s,
                               double bpm, double outputRate);
        /** Filtre, bruit et enveloppes d'une voix (frequences suivant sa note). */
        static void setupTone (Voice& v, const Settings& s, double outputRate);
        /** Frequence de coupure pour cette note (suivi de note depuis la racine), limitee sous Nyquist. */
        static double trackedCutoff (float baseHz, int note, const Settings& s, double outputRate);

    private:
        // Sur le tas (une fois, a la creation) : chaque voix porte deux enveloppes de 32 points, et un moteur
        // sur la pile (tests, plugin cree par l'hote) depasserait vite la pile de 1 Mo de Windows.
        std::vector<Voice> voices = std::vector<Voice> ((size_t) numVoices);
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
    /** Suivi de hauteur, de 25 Hz a 1,6 kHz, au plus maxPoints points (SamplerPitch.cpp) : autocorrelation sur une
        fenetre qui suit la periode, puis le chemin le plus continu. Vide : aucune hauteur nette. */
    std::vector<PitchPoint> trackPitch (const SampleData& sample, int maxPoints = 800);

    /** Choke d'une voix coupee par une autre : 3 ms, sans clic. */
    inline int chokeSamples (double sampleRate) { return juce::jmax (1, (int) (sampleRate * 0.003)); }
}
