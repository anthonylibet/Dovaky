#include "SoundBrowser.h"
#include "SampleClassifier.h"
#include "Look.h"

namespace dovaky
{
    juce::String packOf (const SampleDatabase& db, const juce::File& file)
    {
        SampleEntry entry;
        return file != juce::File() && db.getEntry (file, entry) ? entry.pack : juce::String();
    }

    juce::Array<juce::File> soundCandidates (const SampleDatabase& db, const FavouriteList& favourites, const SoundQuery& q,
                                             const juce::File& current, bool& restrictedToPack)
    {
        restrictedToPack = false;
        if (q.favouritesOnly)
            return favourites.forLane (q.category, q.loops);   // les favoris du type, sans autre filtre

        // Sons recents d'abord ; si aucun son recent ne correspond, tous les sons.
        auto query = [&] (const juce::String& pack)
        {
            if (q.recentCutoff > 0)
                if (auto recent = db.getFiles (q.category, q.style, q.filter, pack, q.loops, q.recentCutoff); ! recent.isEmpty())
                    return recent;
            return db.getFiles (q.category, q.style, q.filter, pack, q.loops);
        };

        juce::Array<juce::File> list;
        if (q.samePack)
            if (const auto pack = packOf (db, current); pack.isNotEmpty())
            {
                list = query (pack);
                restrictedToPack = ! list.isEmpty();
            }
        if (! restrictedToPack)
            list = query ({});

        // Mode similaire : la reference puis les sons les plus proches, du plus au moins ressemblant
        if (q.similarRef != juce::File())
        {
            auto similar = db.getSimilar (q.similarRef, list, similarListSize);
            if (! similar.isEmpty())
            {
                similar.insert (0, q.similarRef);
                return similar;
            }
        }
        return list;
    }

    std::vector<double> randomWeights (const SampleDatabase& db, const juce::Array<juce::File>& list, const SoundQuery& q)
    {
        std::vector<double> weights ((size_t) list.size(), 1.0);
        if (q.similarRef != juce::File() && ! list.isEmpty() && list[0] == q.similarRef)
        {
            for (int i = 0; i < list.size(); ++i)
                weights[(size_t) i] = i >= 1 && i <= similarRandomPool ? 1.0 : 0.0;
            return weights;
        }
        const auto now = juce::Time::currentTimeMillis();
        const auto dates = db.getAddedDates (list);
        for (size_t i = 0; i < dates.size() && i < weights.size(); ++i)
            weights[i] = recencyWeight (now, dates[i]);
        return weights;
    }

    juce::String styleToKeep (const SampleDatabase& db, const juce::String& style, int category, bool loops)
    {
        if (style.isEmpty())
            return {};
        if (style.contains ("|"))   // plusieurs styles : on garde chacun (ou sa famille) s'il a des sons
        {
            juce::StringArray kept;
            for (auto& p : styleFilterParts (style))
                kept.add (styleToKeep (db, p, category, loops));
            return joinStyleFilter (kept);
        }
        if (! db.getFiles (category, style, {}, {}, loops).isEmpty())
            return style;
        if (! style.startsWith ("family:"))
        {
            const auto family = familyFilter (styleFamily (style));
            if (! db.getFiles (category, family, {}, {}, loops).isEmpty())
                return family;
        }
        return {};
    }

    juce::int64 recentCutoffFor (int recentChoice)
    {
        const int days = recentChoiceDays (recentChoice);
        return days > 0 ? juce::Time::currentTimeMillis() - (juce::int64) days * 24 * 3600 * 1000 : 0;
    }

    juce::String noSoundMessage (const SoundQuery& q)
    {
        const auto name = juce::String (categoryInfo (q.category).name);
        return q.favouritesOnly
            ? fr ("No favourite ") + name + (q.loops ? " loop" : " sound") + fr (" yet: click ☆ to keep a sound.")
            : juce::String ("No ") + name + (q.loops ? " loop" : " sound")
              + " found with this style / filter. Add your Splice folder in Settings > Sample library, or widen the search.";
    }

    //==============================================================================
    FilterPopup::FilterPopup (const juce::String& text, juce::Colour colour)
    {
        title.setText (fr ("Word filter"), juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (14.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colour);
        addAndMakeVisible (title);

        help.setText (fr ("Only keeps sounds whose tags or path contain all of these words "
                          "(e.g. punchy 909). Enter: pick a random sound."), juce::dontSendNotification);
        help.setFont (juce::Font (juce::FontOptions (12.0f)));
        help.setColour (juce::Label::textColourId, colours::textDim);
        help.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (help);

        editor.setText (text, juce::dontSendNotification);
        editor.setTextToShowWhenEmpty (fr ("punchy, 909, analog…"), colours::textDim);
        editor.setFont (juce::Font (juce::FontOptions (14.0f)));
        editor.onTextChange = [this] { if (onChange) onChange (editor.getText()); };
        editor.onReturnKey = [this] { if (onReturn) onReturn(); dismiss(); };
        editor.onEscapeKey = [this] { dismiss(); };
        addAndMakeVisible (editor);

        clear.setButtonText (juce::String ("Clear"));
        clear.onClick = [this] { editor.setText ({}, juce::sendNotification); editor.grabKeyboardFocus(); };
        addAndMakeVisible (clear);
        setSize (330, 128);
    }

    void FilterPopup::visibilityChanged()
    {
        if (isShowing())
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<juce::TextEditor> (&editor)]
                                             { if (safe != nullptr) safe->grabKeyboardFocus(); });
    }

    void FilterPopup::resized()
    {
        auto r = getLocalBounds().reduced (4);
        title.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        auto row = r.removeFromTop (30);
        clear.setBounds (row.removeFromRight (74));
        row.removeFromRight (6);
        editor.setBounds (row);
        r.removeFromTop (6);
        help.setBounds (r);
    }

    void FilterPopup::dismiss()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }
}
