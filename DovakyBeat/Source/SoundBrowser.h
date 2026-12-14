#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "SampleDatabase.h"
#include "Favourites.h"

namespace dovaky
{
    /** Ce qui choisit le son d'une piste de Dovaky Beat (ou d'un Dovaky Sampler) dans la bibliotheque :
        type, style(s), mots, meme pack, sons similaires, favoris, sons recents. */
    struct SoundQuery
    {
        int category = catKick;
        juce::String style, filter;
        bool loops = false;
        bool samePack = false;
        bool favouritesOnly = false;
        juce::File similarRef;            // mode similaire : son de reference (vide = coupe)
        juce::int64 recentCutoff = 0;     // date de telechargement minimale (ms), 0 = tous
    };

    /** Pack d'un son de la bibliotheque (vide s'il n'y est pas). */
    juce::String packOf (const SampleDatabase& db, const juce::File& file);

    /** Sons proposes par ◀ ▶ et le de, les plus recents d'abord (mode similaire : la reference puis les plus proches).
        restrictedToPack : la liste est limitee au pack du son en cours. */
    juce::Array<juce::File> soundCandidates (const SampleDatabase& db, const FavouriteList& favourites, const SoundQuery& query,
                                             const juce::File& current, bool& restrictedToPack);

    /** Poids du tirage au hasard : un son recent sort plus souvent ; mode similaire : un des plus proches. */
    std::vector<double> randomWeights (const SampleDatabase& db, const juce::Array<juce::File>& list, const SoundQuery& query);

    /** Style garde en changeant de type : le meme s'il a des sons de ce type, sinon sa famille, sinon tous. */
    juce::String styleToKeep (const SampleDatabase& db, const juce::String& style, int category, bool loops);

    /** Date limite du filtre "recent" (choix de recentChoiceNames()), 0 = tous les sons. */
    juce::int64 recentCutoffFor (int recentChoice);

    /** Message quand aucun son ne correspond. */
    juce::String noSoundMessage (const SoundQuery& query);

    /** Petite fenetre du filtre par mots (ouverte par le bouton entonnoir). */
    class FilterPopup : public juce::Component
    {
    public:
        FilterPopup (const juce::String& text, juce::Colour colour);

        std::function<void (const juce::String&)> onChange;
        std::function<void()> onReturn;

        void visibilityChanged() override;
        void resized() override;

    private:
        void dismiss();

        juce::Label title, help;
        juce::TextEditor editor;
        juce::TextButton clear;
    };
}
