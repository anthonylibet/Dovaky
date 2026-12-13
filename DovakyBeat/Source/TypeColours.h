#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_data_structures/juce_data_structures.h>
#include "Common.h"

namespace dovaky
{
    /** Couleur d'un type de son (kick, snare...) : celle choisie dans Settings > Track colours, sinon celle par defaut.
        Partagee par toutes les instances du plugin et gardee dans les reglages de la bibliotheque. */
    juce::Colour defaultCategoryColour (int category);
    juce::Colour categoryColour (int category);
    bool hasCustomCategoryColour (int category);

    /** Lit / ecrit les couleurs choisies (cle "typeColours" : "kick=ffff0000,snare=..."). */
    void loadCategoryColours (juce::PropertiesFile& settings);
    void setCategoryColour (juce::PropertiesFile& settings, int category, juce::Colour colour);
    void resetCategoryColours (juce::PropertiesFile& settings);
}
