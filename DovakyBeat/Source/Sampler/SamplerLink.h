#pragma once

#include "SamplerEngine.h"

namespace dovaky::sampler
{
    class SamplerProcessor;

    /** Le son d'un autre Dovaky Sampler, tel qu'on l'entend sur sa derniere note (mono) : pre echantillons avant la note,
        puis la suite. Ne change plus une fois publie (lu par le fil audio). */
    struct LinkSound : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<LinkSound>;
        const juce::int64 serial = SampleData::nextSerial();   // jamais redonne (voir SampleData)
        double rate = 44100.0;
        int pre = 0;
        int note = 60;
        std::vector<float> wave;
        std::vector<float> low;       // ses graves, sans decalage de phase (filtre dans les deux sens)
        NoteTable::Ptr notes;         // sa hauteur depuis la note (nullptr : pas de hauteur nette)

        static constexpr double seconds = 1.0, preMs = 50.0;
        /** Remplit low et notes a partir de wave. */
        void analyse();
        /** Valeur a t echantillons (a rate) apres la note ; 0 en dehors. */
        static float valueAt (const std::vector<float>& data, double index)
        {
            if (index < 0.0 || index + 1.0 >= (double) data.size())
                return 0.0f;
            const auto i = (size_t) index;
            return data[i] + (float) (index - (double) i) * (data[i + 1] - data[i]);
        }
        float lowAt (double t) const { return valueAt (low, t + pre); }
    };

    /** Ce qu'un Dovaky Sampler montre aux autres pendant qu'il joue : ses notes, et le relais qu'il demande a celui
        auquel il est relie. Ecrit par un fil audio, lu par les autres, sans verrou. */
    struct LinkPort : public juce::ReferenceCountedObject
    {
        using Ptr = juce::ReferenceCountedObjectPtr<LinkPort>;
        static constexpr int numEvents = 64;
        static constexpr juce::int64 noSong = std::numeric_limits<juce::int64>::min();

        /** Une note : sa place dans le morceau (echantillons ; noSong si l'hote est arrete) et l'heure (ms). */
        void push (juce::int64 song, double wallMs);
        int count() const { return written.load (std::memory_order_acquire); }
        /** false : trop ancienne, deja remplacee. */
        bool read (int index, juce::int64& song, double& wallMs) const;

        std::atomic<bool> busy { false };        // son A joue (ou une de ses notes attend)
        std::atomic<double> alive { 0.0 };       // dernier bloc joue (heure, ms) : un plugin arrete ne coupe plus rien
        /** Il joue, et demande de couper la queue. */
        bool wantsTailCut (double wallNow) const { return cutTail.load() && busy.load() && wallNow - alive.load() < 2000.0; }
        std::atomic<bool> cutTail { false }, lowOnly { false };
        std::atomic<float> atMs { 90.0f }, fadeMs { 30.0f };

    private:
        struct Event
        {
            std::atomic<juce::int64> song { noSong };
            std::atomic<double> wall { 0.0 };
        };
        std::array<Event, numEvents> events;
        std::atomic<int> written { 0 };
    };

    /** Le relais : le son se tait quand l'autre frappe, puis revient (fondu de fade autour de at). Temps en echantillons. */
    struct LinkDuck
    {
        double at = 0.0, fade = 1.0, pre = 1.0;   // pre : la descente juste avant le coup
        static constexpr int maxHits = 32;
        static constexpr juce::int64 never = std::numeric_limits<juce::int64>::min() / 2;
        std::array<juce::int64, maxHits> next {};   // les coups a venir, dans l'ordre
        int numNext = 0;
        juce::int64 last = never;                   // le coup en cours
        juce::int64 silentFrom = noStart;           // une note part un peu avant le coup a venir : silence des son depart
        static constexpr juce::int64 noStart = std::numeric_limits<juce::int64>::max();

        void reset() { numNext = 0; last = never; silentFrom = noStart; }
        /** Une note qui commence la fait partie du coup a venir : son attaque ne doit pas s'entendre avant lui. */
        void startBefore (juce::int64 time) { silentFrom = juce::jmin (silentFrom, time); }
        void add (juce::int64 time);
        /** Le premier coup a venir devient le coup en cours. */
        void take();
        /** Gain du son relaye a ce moment. */
        float gainAt (juce::int64 time) const;
        /** La montee, t echantillons apres le coup : 0, puis 1. */
        static float rise (double t, double at, double fade);
    };

    /** Rotation (radians) qui met cette voix en phase avec l'autre son entre from et to (temps depuis la note de l'autre,
        echantillons a rate) ; age : ce temps maintenant. La voix est lue d'avance, avec sa hauteur, son filtre et son volume. */
    float linkRotation (const Voice&, const LinkSound&, double age, double from, double to, double rate);

    /** Graves gagnes ou perdus quand les deux jouent ensemble (dB) : l'energie de la somme contre la somme des energies. */
    float lowsTogether (const std::vector<float>& a, const std::vector<float>& b, double rate);

    /** Tous les Dovaky Sampler ouverts dans ce logiciel (fil message). */
    class LinkHub
    {
    public:
        static LinkHub& get();
        struct Listener
        {
            virtual ~Listener() = default;
            virtual void samplerGone (SamplerProcessor&) = 0;
        };
        void add (SamplerProcessor*);
        void remove (SamplerProcessor*);
        void addListener (Listener* l) { listeners.add (l); }
        void removeListener (Listener* l) { listeners.remove (l); }
        SamplerProcessor* find (const juce::String& uid, const SamplerProcessor* except = nullptr) const;
        /** Un autre sampler est relie a celui-ci. */
        bool isTarget (const SamplerProcessor*) const;
        juce::Array<SamplerProcessor*> others (const SamplerProcessor*) const;

    private:
        juce::CriticalSection lock;
        juce::Array<SamplerProcessor*> samplers;
        juce::ListenerList<Listener> listeners;
    };
}
