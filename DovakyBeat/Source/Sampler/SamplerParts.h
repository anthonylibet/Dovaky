#pragma once

#include "../SampleData.h"

namespace dovaky::sampler
{
    /** Partie tonale (les notes, les resonances) et partie bruit (souffle, timbres, transitoires) d'un son.
        La somme des deux redonne exactement le son. */
    struct SeparatedParts
    {
        SampleData::Ptr tonal, noise;
    };

    /** Separe un son : transformee de Fourier a court terme ; un pic qui depasse nettement le spectre autour de lui
        (et qui dure plus d'une trame) est tonal, le reste est du bruit. Bruit = son - tonal. */
    SeparatedParts separateParts (const SampleData& sample);

    /** Volume et egaliseur (graves 200 Hz, mediums 1,5 kHz, aigus 6 kHz) de chaque partie. */
    struct PartsSettings
    {
        bool on = false;
        float tonalDb = 0.0f, noiseDb = 0.0f;       // -60 : coupe
        float tonalEq[3] { 0.0f, 0.0f, 0.0f };       // dB : graves, mediums, aigus
        float noiseEq[3] { 0.0f, 0.0f, 0.0f };
        bool tonalSolo = false, noiseSolo = false;   // n'entendre qu'une partie (les deux : comme sans solo)

        static constexpr float muteDb = -60.0f;
        /** Tout a 0 dB (a l'arrondi pres) : le son d'origine, sans rien calculer. */
        bool isNeutral() const;
        bool operator== (const PartsSettings& o) const;
        bool operator!= (const PartsSettings& o) const { return ! (*this == o); }
    };

    /** Le son rejoue avec le volume et l'egaliseur de chaque partie. Tout a 0 dB : le son d'origine. */
    SampleData::Ptr mixParts (const SeparatedParts& parts, const PartsSettings& settings);

    /** Transformee de Hilbert de chaque canal : le son dephase de 90 degres a toutes les frequences
        (par transformee de Fourier, avec du silence apres le son pour que la fin ne revienne pas sur le debut). */
    SampleData::Ptr hilbert (const SampleData& sample);

    /** Rotation de phase : x cos(a) - H(x) sin(a), le meme spectre d'amplitude avec une autre forme d'onde
        (+90 : un sinus devient un cosinus ; 180 : l'inversion de polarite). Le debut passe en douceur
        (rotationFadeMs) du son d'origine au son tourne : pas de clic a l'attaque. */
    SampleData::Ptr rotatePhase (const SampleData& sample, const SampleData& hilbertOfSample, float degrees);
    inline constexpr double rotationFadeMs = 1.5;
    /** La part du son tourne a l'echantillon i (0 au debut, 1 apres rotationFadeMs). */
    float rotationWeight (int i, double sampleRate);

    /** Ou caler un son sur une reference : jouer `lag` echantillons apres et le tourner de `degrees` (absolu). */
    struct Alignment
    {
        bool found = false;
        int lag = 0;
        float degrees = 0.0f;
        double match = 0.0;       // ressemblance obtenue (correlation, 1 : identiques)
        double keptMatch = 0.0;   // celle sans changer le decalage (la meilleure rotation a keepLag)
    };
    /** Comme le module Phase de Neutron (Delay + Rotation, Learn sur le sidechain).
        own : le debut du son NON tourne (length echantillons, a sampleRate) et ownTurned = H(own) ;
        reference : de -maxLag a length + maxLag (length + 2 maxLag valeurs). Le son tourne est modelise comme
        rotatePhase le joue (fondu du debut compris) ; pour chaque decalage et chaque rotation, la correlation
        normalisee (1 : identiques), un tout petit peu moins pour un grand decalage ou une grande rotation
        (un son tenu se cale de plusieurs facons : la plus simple).
        keepLag : le decalage actuel. On le garde (rotation seule) sauf si un autre est nettement meilleur. */
    Alignment findAlignment (const std::vector<float>& own, const std::vector<float>& ownTurned,
                             const std::vector<float>& reference, int maxLag, double sampleRate, int keepLag = 0);
    /** Le recalage est evident : `best` ressemble vraiment a la reference, et `kept` nettement moins. */
    bool needsNewLag (double best, double kept);
    /** Pareil sur plusieurs references (les notes entendues sur le sidechain) : la ressemblance a toutes a la fois. */
    Alignment findAlignment (const std::vector<float>& own, const std::vector<float>& ownTurned,
                             const std::vector<std::vector<float>>& references, int maxLag, double sampleRate, int keepLag = 0);
    /** Pareil, quand le son edite n'est pas joue a la meme note partout : reference r va avec sounds[soundOf[r]]. */
    struct AlignSound { std::vector<float> own, turned; };
    Alignment findAlignment (const std::vector<AlignSound>& sounds, const std::vector<int>& soundOf,
                             const std::vector<std::vector<float>>& references, int maxLag, double sampleRate, int keepLag = 0);
    /** Sans reference (le Learn de Neutron sans sidechain) : la rotation (absolue) qui rend la forme d'onde la plus
        symetrique, des cretes plus basses pour la meme energie ; 0 si rien ne baisse vraiment. */
    float symmetricRotation (const std::vector<float>& own, const std::vector<float>& ownTurned, double sampleRate);
    /** Un angle ramene entre -180 et 180 degres. */
    float wrapDegrees (float degrees);
}
