#pragma once

#include <juce_core/juce_core.h>

namespace dovaky
{
    /** Devine la piste (0 = kick, 1 = clap, 2 = hat) d'un fichier d'apres son nom et ses dossiers.
        Renvoie -1 si le fichier n'est pas un one-shot de l'une des trois categories (boucles exclues). */
    int classifySample (const juce::File& file);

    /** Meme chose a partir d'un chemin texte (pratique pour les tests). */
    int classifySamplePath (const juce::String& path);

    /** Extensions audio reconnues, au format "*.wav;*.aif;..." */
    const char* audioFileWildcard();

    bool isAudioFile (const juce::File& file);
}
