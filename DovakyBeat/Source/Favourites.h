#pragma once

#include <juce_data_structures/juce_data_structures.h>
#include "Common.h"

namespace dovaky
{
    /** Sons favoris : l'etoile d'une piste met le son de cote, pour continuer a chercher puis y revenir.
        Gardes pour tous les projets (reglages de la bibliotheque, cle "favourites"), avec le type et le mode
        (one-shot ou boucle) de la piste ou ils ont ete choisis. Thread message uniquement. */
    namespace favourites
    {
        void load (juce::PropertiesFile& settings);
        bool contains (const juce::File& file);
        /** Ajoute (true) ou retire le son ; renvoie true s'il est maintenant favori. */
        bool toggle (juce::PropertiesFile& settings, const juce::File& file, int category, bool loop);
        void remove (juce::PropertiesFile& settings, const juce::File& file);
        /** Favoris d'une piste de ce type et de ce mode, du plus recent au plus ancien (fichiers presents). */
        juce::Array<juce::File> forLane (int category, bool loop);
        int count();
        void clear (juce::PropertiesFile& settings);
    }
}
