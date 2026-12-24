#pragma once

#include "Common.h"

namespace dovaky
{
    /** Categorie (Category) d'un one-shot d'apres son nom puis ses dossiers ; -1 si inconnu ou boucle. */
    int classifySamplePath (const juce::String& path);
    int classifySample (const juce::File& file);

    /** Categorie d'apres les tags Splice ("drums, kicks, techno") ; -1 si aucun tag de batterie. */
    int categoryFromTags (const juce::StringArray& tags);
    /** Une cymbale dont le nom ou les tags disent crash ou ride : ce type-la. */
    int refineCymbal (int category, const juce::String& path, const juce::StringArray& tags);

    /** Vrai si le nom ou les dossiers designent une boucle (loop, bpm, groove, fill...). */
    bool looksLikeLoop (const juce::String& path);

    /** Categorie d'une boucle d'apres son nom puis ses dossiers ("Top_Loop" -> Drums, "Hat Loop" -> Hat,
        "Bassline" -> Bass). -1 pour les boucles melodiques (synthe, piano...), non gerees. */
    int classifyLoopPath (const juce::String& path);
    /** Categorie d'une boucle Splice : nom d'abord, puis tags. */
    int classifyLoop (const juce::String& path, const juce::StringArray& spliceTags);

    /** Types d'un FX (masque, voir FxType) d'apres son nom, ses tags puis ses dossiers ; 0 si rien ne le dit.
        "Vocal_Riser_01" : riser et voice fx. */
    int fxTypesFor (const juce::String& path, const juce::StringArray& tags);
    /** Un son range ailleurs (voix, 808, basse) mais donne comme FX par son nom, ses tags ou son dossier
        ("Vocal FX/Vox_03.wav") : Dovaky FX le propose aussi. */
    bool isFxInContext (int category, const juce::String& path, const juce::StringArray& tags);

    /** Tempo ecrit dans le nom ("124bpm", "_124_", "128 BPM"), 0 si absent. */
    double tempoFromFileName (const juce::String& fileName);
    /** Tempo d'une boucle : celui donne (Splice / nom) s'il est plausible, sinon deduit de la duree
        (nombre entier de mesures, entre 80 et 170 BPM). */
    double estimateLoopBpm (double seconds, double hint);
    /** Nombre de temps d'une boucle (au moins 1). */
    int loopBeatsFor (double seconds, double bpm);

    /** Styles musicaux reconnus dans un texte (nom de banque, genre Splice...), forme canonique : "techno", "tech house"... */
    juce::StringArray detectStyles (const juce::String& text);

    /** Forme canonique d'un style ("DnB" -> "drum and bass"), vide si ce n'est pas un style connu. */
    juce::String canonicalStyle (const juce::String& text);

    /** Liste des styles connus (pour l'API Claude et les menus). */
    const juce::StringArray& knownStyles();

    /** Familles de styles de Splice, dans l'ordre des menus ("Hip Hop / R&B", "House / Techno"...) puis "Other". */
    const juce::StringArray& styleFamilies();

    /** Famille d'un style, comme dans Splice ("deep house" -> "House / Techno"), "Other" si inconnu. */
    juce::String styleFamily (const juce::String& style);

    /** Nom d'un style tel que Splice l'ecrit ("tech house" -> "Tech House"). */
    juce::String styleDisplayName (const juce::String& style);

    /** Filtre de style d'un ancien projet -> filtre actuel (anciennes familles, anciens noms), "" s'il n'existe plus. */
    juce::String migrateStyleFilter (const juce::String& filter);

    /** Filtre de style d'une piste : "" = tous, "family:House / Techno" = toute une famille, sinon un style precis.
        Plusieurs elements separes par "|" : un son passe s'il correspond a l'un d'eux (OU). */
    inline juce::String familyFilter (const juce::String& family) { return "family:" + family; }
    bool styleFilterMatches (const juce::String& filter, const juce::StringArray& styles);
    /** Texte du selecteur : "All styles", "Tech House, Techno", "Tech House, Techno +2"... */
    juce::String styleFilterLabel (const juce::String& filter);
    juce::StringArray styleFilterParts (const juce::String& filter);
    juce::String joinStyleFilter (const juce::StringArray& parts);
    /** Ajoute "part" au filtre, ou l'enleve s'il y est deja. */
    juce::String toggleStyleFilter (const juce::String& filter, const juce::String& part);

    /** Mots descriptifs du nom de fichier ("punchy", "distorted", "909"...). */
    juce::StringArray descriptorTags (const juce::String& fileName);

    /** Nom de la banque : dossier qui suit "packs" (structure Splice), sinon premier dossier sous le dossier scanne. */
    juce::String packNameForFile (const juce::File& file, const juce::File& scanRoot);

    const char* audioFileWildcard();
    bool isAudioFile (const juce::File& file);
}
