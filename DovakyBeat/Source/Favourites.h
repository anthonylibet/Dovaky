#pragma once

#include <juce_core/juce_core.h>
#include "Common.h"

namespace dovaky
{
    /** Sons favoris d'une instance de Dovaky Beat : l'etoile d'une piste met le son de cote, pour continuer a
        chercher puis y revenir. Propres a l'instance (enregistres avec le projet Live, pas partages entre
        instances), avec le type et le mode (one-shot ou boucle) de la piste ou ils ont ete choisis.
        Thread message uniquement. */
    class FavouriteList
    {
    public:
        bool contains (const juce::File& file) const;
        /** Ajoute ou retire le son ; renvoie true s'il est maintenant favori. */
        bool toggle (const juce::File& file, int category, bool loop);
        void remove (const juce::File& file);
        void clear() { entries.clear(); }
        /** Favoris d'une piste de ce type et de ce mode, du plus recent au plus ancien (fichiers presents). */
        juce::Array<juce::File> forLane (int category, bool loop) const;
        int count() const { return (int) entries.size(); }

        /** Etat du projet : une ligne par favori, "type|shot ou loop|chemin". */
        juce::String toString() const;
        void fromString (const juce::String& text);

    private:
        struct Entry { juce::File file; int category; bool loop; };
        std::vector<Entry> entries;   // le plus recent en tete
    };
}
