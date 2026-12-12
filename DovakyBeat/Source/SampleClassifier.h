#pragma once

#include "Common.h"

namespace dovaky
{
    /** Categorie (Category) d'un one-shot d'apres son nom puis ses dossiers ; -1 si inconnu ou boucle. */
    int classifySamplePath (const juce::String& path);
    int classifySample (const juce::File& file);

    /** Categorie d'apres les tags Splice ("drums, kicks, techno") ; -1 si aucun tag de batterie. */
    int categoryFromTags (const juce::StringArray& tags);

    /** Vrai si le nom ou les dossiers designent une boucle (loop, bpm, groove, fill...). */
    bool looksLikeLoop (const juce::String& path);

    /** Styles musicaux reconnus dans un texte (nom de banque, genre Splice...), forme canonique : "techno", "tech house"... */
    juce::StringArray detectStyles (const juce::String& text);

    /** Forme canonique d'un style ("DnB" -> "drum and bass"), vide si ce n'est pas un style connu. */
    juce::String canonicalStyle (const juce::String& text);

    /** Liste des styles connus (pour l'API Claude et les menus). */
    const juce::StringArray& knownStyles();

    /** Mots descriptifs du nom de fichier ("punchy", "distorted", "909"...). */
    juce::StringArray descriptorTags (const juce::String& fileName);

    /** Nom de la banque : dossier qui suit "packs" (structure Splice), sinon premier dossier sous le dossier scanne. */
    juce::String packNameForFile (const juce::File& file, const juce::File& scanRoot);

    const char* audioFileWildcard();
    bool isAudioFile (const juce::File& file);
}
