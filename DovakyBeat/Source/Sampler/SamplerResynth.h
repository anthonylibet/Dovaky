#pragma once

#include "../SampleData.h"
#include <array>
#include <memory>

namespace dovaky::sampler
{
    /** Resynthese d'un son monophonique : le son decrit tranche par tranche (toutes les ~4 ms) par sa hauteur,
        le volume et la phase de chacune de ses harmoniques, et le bruit restant (souffle, grain) sur des bandes de
        frequences. Rejoue avec des oscillateurs (une harmonique = une sinusoide) et un bruit filtre, ce modele
        redonne le son ; chaque element se regle alors a part (duree, formants, timbre, hauteur). */
    struct ResynthModel : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<ResynthModel>;

        static constexpr int maxHarmonics = 511;   // fondamentale comprise
        static constexpr int numBands = 24;        // bandes du bruit (log, de 40 Hz a 18 kHz)

        double sampleRate = 44100.0;
        int length = 0;                // echantillons du sample
        int hop = 176;                 // echantillons entre deux tranches (tranche i : centree sur i * hop)
        int numFrames = 0;
        int stride = 1;                // harmoniques gardees par tranche (au plus maxHarmonics)
        bool pitched = false;          // une hauteur a ete trouvee (sinon : seulement du bruit)
        float referenceHz = 0.0f;      // hauteur de reference (Stabilize) : la plus presente dans le son

        std::vector<float> f0;         // Hz, par tranche (les trous sans hauteur sont combles)
        std::vector<double> theta;     // phase de la fondamentale au centre de chaque tranche (radians)
        std::vector<int> harmonics;    // harmoniques sous Nyquist (et presentes) par tranche
        std::vector<float> amp;        // numFrames * stride : volume de l'harmonique k + 1
        std::vector<float> phase;      // numFrames * stride : x(t) ~ somme amp * sin ((k + 1) theta (t) + phase)
        std::vector<float> noise;      // numFrames * numBands : ecart type du bruit dans chaque bande
        std::array<float, numBands + 1> bandEdges {};   // Hz

        const float* ampAt (int frame) const { return amp.data() + (size_t) frame * (size_t) stride; }
        const float* phaseAt (int frame) const { return phase.data() + (size_t) frame * (size_t) stride; }
        const float* noiseAt (int frame) const { return noise.data() + (size_t) frame * (size_t) numBands; }
        double lengthSeconds() const { return sampleRate > 0.0 ? length / sampleRate : 0.0; }
        static float bandCentre (const std::array<float, numBands + 1>& edges, int b) { return std::sqrt (edges[(size_t) b] * edges[(size_t) b + 1]); }
    };

    /** Analyse un son (quelques centaines de ms de calcul : a faire hors du thread audio et de l'interface).
        cancel : arrete l'analyse (resultat nullptr). */
    ResynthModel::Ptr analyseResynth (const SampleData& sample, const std::atomic<bool>* cancel = nullptr);

    /** Le modele en binaire compresse, pour l'enregistrer dans le projet (volumes et phases sur 16 bits,
        en ecart d'une tranche a l'autre, puis gzip) ; vide si le modele est trop gros (plus de maxBytes). */
    juce::MemoryBlock encodeResynthModel (const ResynthModel&, size_t maxBytes = 24u << 20);
    /** Relit un modele enregistre (nullptr si les donnees ne sont pas valides). */
    ResynthModel::Ptr decodeResynthModel (const juce::MemoryBlock&);

    /** Reglages de la resynthese d'un son. */
    struct ResynthSettings
    {
        bool on = false;
        float time = 1.0f;             // duree : 2 = deux fois plus long, a la meme hauteur
        float formant = 0.0f;          // demi-tons : 0 = le timbre reste a sa place quelle que soit la note jouee
        float brightness = 0.0f;       // -1 .. +1 : -6 .. +6 dB par octave autour de 1 kHz
        float oddEven = 0.0f;          // -1 : seulement les harmoniques paires .. +1 : seulement les impaires
        float stabilize = 0.0f;        // 0 .. 1 : la hauteur ramenee vers la hauteur de reference
        double transientMs = 20.0;     // debut joue par le sample d'origine (l'attaque exacte), puis la resynthese
        bool freeze = false;           // la tranche de freezeMs tenue tant que la note dure
        double freezeMs = 150.0;       // position dans le sample (ms depuis le debut du fichier)
        float harmonicsDb = 0.0f;      // volume des harmoniques (-60 : coupees)
        float noiseDb = 0.0f;          // volume du bruit (-60 : coupe)

        static constexpr double crossfadeMs = 4.0;   // sample d'origine -> resynthese
    };

    /** Bandes du bruit pour une frequence de sortie : filtres passe-bande et leur gain de puissance. */
    struct ResynthNoiseBank
    {
        double rate = 0.0;
        std::array<float, ResynthModel::numBands + 1> edges {};
        struct Band { float b0 = 0, b2 = 0, a1 = 0, a2 = 0, norm = 0; bool on = false; };
        std::array<Band, ResynthModel::numBands> bands {};
        void setup (double outputRate);
    };

    /** Ce qu'une voix lit dans le modele a un instant : une tranche interpolee, avec les reglages appliques. */
    struct ResynthVoice
    {
        static constexpr int maxHarmonics = 512;   // multiple de 8
        static constexpr int blockSize = 32;       // reglages recalcules tous les 32 echantillons

        ResynthModel::Ptr model;
        const ResynthNoiseBank* bank = nullptr;
        ResynthSettings settings;
        double position = 0.0;         // echantillons du sample
        double step = 1.0;             // echantillons du sample par echantillon de sortie (Time compris)
        double outputRate = 44100.0;
        int active = 0;                // harmoniques calculees
        int left = 0;                  // echantillons avant le prochain bloc
        bool frozen = false;
        bool fresh = true;             // premier bloc : les volumes partent tout de suite a leur valeur
        juce::uint32 seed = 0x2545f491u;

        // Les tampons des oscillateurs (~12 Ko) sur le tas : 16 voix x 2 sons dans chaque sampler, ils ne tiennent
        // pas sur la pile d'un thread Windows (1 Mo) quand un sampler y est cree (tests, hotes).
        struct Buffers
        {
            alignas (32) std::array<float, maxHarmonics> zr {}, zi {}, wr {}, wi {}, amp {}, delta {};
            std::array<float, ResynthModel::numBands> bandGain {}, bandDelta {};
            std::array<std::array<float, 2>, ResynthModel::numBands> bandState {};
        };
        std::unique_ptr<Buffers> buffers = std::make_unique<Buffers>();
        std::array<float, maxHarmonics>& zr = buffers->zr;
        std::array<float, maxHarmonics>& zi = buffers->zi;
        std::array<float, maxHarmonics>& wr = buffers->wr;
        std::array<float, maxHarmonics>& wi = buffers->wi;
        std::array<float, maxHarmonics>& amp = buffers->amp;
        std::array<float, maxHarmonics>& delta = buffers->delta;
        std::array<float, ResynthModel::numBands>& bandGain = buffers->bandGain;
        std::array<float, ResynthModel::numBands>& bandDelta = buffers->bandDelta;
        std::array<std::array<float, 2>, ResynthModel::numBands>& bandState = buffers->bandState;

        ResynthVoice() = default;
        ResynthVoice (const ResynthVoice&) = delete;
        ResynthVoice& operator= (const ResynthVoice&) = delete;

        bool isActive() const { return model != nullptr; }
        /** Demarre a cette position du sample (les phases de ses harmoniques : le son continue sans saut). */
        void start (const ResynthModel::Ptr& m, const ResynthNoiseBank& noiseBank, const ResynthSettings& s,
                    double sourcePosition, double sourceRate, double outputSampleRate, juce::uint32 noiseSeed);
        void stop() { model = nullptr; }
        void setSettings (const ResynthSettings& s, double sourceRate);
        /** Un echantillon ; speedRatio = hauteur jouee / hauteur d'origine (note, Transpose, enveloppe, glide).
            false : la fin du sample est passee (le son est fini). */
        bool next (float& out, double speedRatio);
        /** Position du sample ou la resynthese tient la note (Freeze), en echantillons ; < 0 : pas de freeze. */
        double freezePosition() const;

    private:
        void computeBlock (double speedRatio);
        void interpolate (double frameIndex, int& i0, int& i1, float& t) const;
    };

    /** Volume de l'harmonique n (1 = fondamentale) une fois les reglages de timbre appliques, pour une hauteur
        jouee playedHz et une tranche d'origine de hauteur sourceHz (formants, brillance, paires / impaires). */
    float resynthHarmonicGain (const ResynthModel& m, const float* amps, int count, int n, double playedHz,
                               double sourceHz, const ResynthSettings& s);
    /** Hauteur d'une tranche (Hz) apres Stabilize. */
    double resynthStabilized (const ResynthModel& m, double hz, float stabilize);
}
