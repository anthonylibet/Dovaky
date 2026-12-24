#include "StylePicker.h"
#include "SampleClassifier.h"

namespace dovaky
{
    namespace
    {
        constexpr int columns = 3, gap = 12, cardPadding = 12, headerHeight = 30, rowHeight = 26, styleColumns = 2;
    }

    /** Les cartes des familles (dessinees a la main, zones cliquables). */
    class StylePicker::Cards : public juce::Component
    {
    public:
        Cards (const std::vector<SampleDatabase::StyleFamilyCount>& f, const juce::String& current, juce::Colour c)
            : families (f), selected (styleFilterParts (current)), colour (c)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void setSelection (const juce::String& filter)
        {
            selected = styleFilterParts (filter);
            repaint();
        }

        std::function<void (const juce::String&)> onPick;

        /** Place les cartes en colonnes (chaque carte va dans la colonne la moins haute) ; renvoie la hauteur totale. */
        int layout (int width)
        {
            cardsArea.clear();
            items.clear();
            const int columnWidth = (width - gap * (columns - 1)) / columns;
            std::array<int, columns> heights {};

            for (auto& f : families)
            {
                const int rows = ((int) f.styles.size() + styleColumns - 1) / styleColumns;
                const int h = cardPadding + headerHeight + 6 + rows * rowHeight + cardPadding;
                const auto column = (int) (std::min_element (heights.begin(), heights.end()) - heights.begin());
                const juce::Rectangle<int> card (column * (columnWidth + gap), heights[(size_t) column], columnWidth, h);
                heights[(size_t) column] += h + gap;
                cardsArea.push_back ({ card, familyFilter (f.family) });

                auto inner = card.reduced (cardPadding);
                items.push_back ({ inner.removeFromTop (headerHeight), familyFilter (f.family), f.family.toUpperCase(), f.count, true });
                inner.removeFromTop (6);
                const int cellWidth = inner.getWidth() / styleColumns;
                for (size_t i = 0; i < f.styles.size(); ++i)
                {
                    const juce::Rectangle<int> cell (inner.getX() + (int) (i % styleColumns) * cellWidth,
                                                     inner.getY() + (int) (i / styleColumns) * rowHeight, cellWidth - 4, rowHeight - 2);
                    items.push_back ({ cell, f.styles[i].first, styleDisplayName (f.styles[i].first), f.styles[i].second, false });
                }
            }
            return juce::jmax (1, *std::max_element (heights.begin(), heights.end()) - gap);
        }

        void paint (juce::Graphics& g) override
        {
            for (auto& [area, id] : cardsArea)
            {
                const bool selectedFamily = selected.contains (id);
                g.setColour (colours::panelLight);
                g.fillRoundedRectangle (area.toFloat(), 8.0f);
                g.setColour (selectedFamily ? colour : colours::cellOffAlt);
                g.drawRoundedRectangle (area.toFloat().reduced (0.5f), 8.0f, selectedFamily ? 2.0f : 1.0f);
            }

            for (size_t i = 0; i < items.size(); ++i)
            {
                const auto& it = items[i];
                const bool isSelected = selected.contains (it.id);
                const bool hover = (int) i == hovered;
                auto r = it.area.toFloat();

                if (isSelected || hover)
                {
                    g.setColour (isSelected ? colour.withAlpha (0.28f) : juce::Colours::white.withAlpha (0.07f));
                    g.fillRoundedRectangle (r, 5.0f);
                }

                const auto countText = juce::String (it.count);
                if (it.header)
                {
                    g.setColour (isSelected ? colour : colours::text);
                    g.setFont (juce::Font (juce::FontOptions (15.0f, juce::Font::bold)));
                    g.drawText (it.label, r.reduced (8.0f, 0.0f), juce::Justification::centredLeft, true);
                    g.setColour (colours::textDim);
                    g.setFont (juce::Font (juce::FontOptions (12.0f)));
                    g.drawText (countText, r.reduced (8.0f, 0.0f), juce::Justification::centredRight, false);
                    g.setColour (colours::cellOffAlt);
                    g.drawHorizontalLine ((int) r.getBottom() + 2, r.getX(), r.getRight());
                }
                else
                {
                    g.setColour (isSelected ? colour : colours::text.withAlpha (0.92f));
                    g.setFont (juce::Font (juce::FontOptions (13.5f)));
                    const auto countWidth = 30.0f;
                    g.drawFittedText (it.label, r.reduced (8.0f, 0.0f).withTrimmedRight (countWidth).toNearestInt(),
                                      juce::Justification::centredLeft, 1, 0.8f);
                    g.setColour (colours::textDim);
                    g.setFont (juce::Font (juce::FontOptions (11.5f)));
                    g.drawText (countText, r.reduced (6.0f, 0.0f), juce::Justification::centredRight, false);
                }
            }
        }

        void mouseMove (const juce::MouseEvent& e) override { setHovered (itemAt (e.getPosition())); }
        void mouseExit (const juce::MouseEvent&) override { setHovered (-1); }

        void mouseUp (const juce::MouseEvent& e) override
        {
            const int i = itemAt (e.getPosition());
            if (i >= 0 && e.mouseWasClicked() && onPick)
                onPick (items[(size_t) i].id);
        }

    private:
        struct Item { juce::Rectangle<int> area; juce::String id, label; int count; bool header; };

        int itemAt (juce::Point<int> p) const
        {
            for (size_t i = 0; i < items.size(); ++i)
                if (items[i].area.contains (p))
                    return (int) i;
            return -1;
        }

        void setHovered (int i)
        {
            if (i != hovered)
            {
                hovered = i;
                repaint();
            }
        }

        std::vector<SampleDatabase::StyleFamilyCount> families;
        juce::StringArray selected;
        juce::Colour colour;
        std::vector<std::pair<juce::Rectangle<int>, juce::String>> cardsArea;
        std::vector<Item> items;
        int hovered = -1;
    };

    StylePicker::StylePicker (const std::vector<SampleDatabase::StyleFamilyCount>& families, int totalSounds,
                              const juce::String& currentFilter, juce::Colour laneColour, const juce::String& title)
        : colour (laneColour), titleText (title), filter (currentFilter), initialFilter (currentFilter)
    {
        allButton.setButtonText ("All styles  (" + juce::String (totalSounds) + ")");
        allButton.setColour (juce::TextButton::buttonOnColourId, colour.withAlpha (0.35f));
        allButton.setTooltip ("Clear the selection: every style");
        allButton.onClick = [this] { setFilter ({}); };
        addAndMakeVisible (allButton);

        doneButton.setButtonText ("Done");
        doneButton.onClick = [this] { close(); };
        addAndMakeVisible (doneButton);

        cards = std::make_unique<Cards> (families, currentFilter, colour);
        cards->onPick = [this] (const juce::String& id) { toggle (id); };
        viewport.setViewedComponent (cards.get(), false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        anyFamily = ! families.empty();
        fit (panelWidth, maxPanelHeight);
        setFilter (currentFilter);
    }

    void StylePicker::fit (int width, int maxHeight)
    {
        const int contentWidth = width - 32 - viewport.getScrollBarThickness();
        const int contentHeight = anyFamily ? cards->layout (contentWidth) : 40;
        cards->setSize (contentWidth, contentHeight);
        setSize (width, juce::jmin (maxHeight, 16 + 40 + 10 + contentHeight + 16));
    }

    void StylePicker::open (std::unique_ptr<StylePicker> picker, const juce::Component& anchor)
    {
        const auto target = anchor.getScreenBounds();
        constexpr int border = 60;   // bord et fleche du CallOutBox
        if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (target))
            if (const auto room = display->userArea.reduced (border / 2); ! room.isEmpty())
                picker->fit (juce::jmin (panelWidth, room.getWidth()), juce::jmin (maxPanelHeight, room.getHeight()));
        juce::CallOutBox::launchAsynchronously (std::move (picker), target, nullptr);
    }

    StylePicker::~StylePicker()
    {
        viewport.setViewedComponent (nullptr, false);
        if (onClose)
            onClose (filter, filter != initialFilter);
    }

    void StylePicker::toggle (const juce::String& part)
    {
        setFilter (toggleStyleFilter (filter, part));
    }

    void StylePicker::setFilter (const juce::String& newFilter)
    {
        const bool changed = newFilter != filter;
        filter = newFilter;
        allButton.setToggleState (filter.isEmpty(), juce::dontSendNotification);
        if (cards != nullptr)
            cards->setSelection (filter);
        repaint();
        if (changed && onChange)
            onChange (filter);
    }

    void StylePicker::close()
    {
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>())
            box->dismiss();
    }

    void StylePicker::paint (juce::Graphics& g)
    {
        g.fillAll (colours::panel);
        auto r = getLocalBounds().reduced (16);
        auto header = r.removeFromTop (40);
        g.setColour (colour);
        g.setFont (juce::Font (juce::FontOptions (18.0f, juce::Font::bold)));
        g.drawText (titleText, header, juce::Justification::centredLeft, true);

        if (cards != nullptr && cards->getHeight() <= 40)
        {
            g.setFont (juce::Font (juce::FontOptions (13.0f)));
            g.drawText ("No style found for this sound type yet (scan your library in Settings).",
                        r.withTrimmedTop (10), juce::Justification::topLeft, true);
        }
    }

    void StylePicker::resized()
    {
        auto r = getLocalBounds().reduced (16);
        auto header = r.removeFromTop (40);
        doneButton.setBounds (header.removeFromRight (90).reduced (0, 4));
        header.removeFromRight (8);
        allButton.setBounds (header.removeFromRight (180).reduced (0, 4));
        r.removeFromTop (10);
        viewport.setBounds (r);
    }
}
