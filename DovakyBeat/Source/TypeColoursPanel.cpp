#include "TypeColoursPanel.h"

namespace dovaky
{
    juce::Colour TypeColoursPanel::Selector::getSwatchColour (int index) const
    {
        static const juce::uint32 swatches[16] = { 0xffff3b30, 0xffff5a36, 0xffff9a4d, 0xffffc23d, 0xffd8e86a, 0xff7be38a,
                                                   0xff38e0b0, 0xff3dd6ff, 0xff5b8cff, 0xff9b87ff, 0xffc77dff, 0xfff59bff,
                                                   0xffff7eb6, 0xffff3d6e, 0xffb0b4c4, 0xfff2f2f2 };
        return juce::Colour (swatches[juce::jlimit (0, 15, index)]);
    }

    std::vector<int> TypeColoursPanel::categories()
    {
        std::vector<int> result;
        for (int c = 0; c < numCategories; ++c)
            if (isLaneCategory (c))
                result.push_back (c);
        return result;
    }

    TypeColoursPanel::TypeColoursPanel (juce::PropertiesFile& s, int selectedCategory) : settings (s), types (categories())
    {
        title.setText ("Track colours", juce::dontSendNotification);
        title.setFont (juce::Font (juce::FontOptions (16.0f, juce::Font::bold)));
        title.setColour (juce::Label::textColourId, colours::text);
        addAndMakeVisible (title);

        selector.setColour (juce::ColourSelector::backgroundColourId, juce::Colours::transparentBlack);
        selector.addChangeListener (this);
        addAndMakeVisible (selector);

        resetButton.setTooltip ("Back to the default colour of every type");
        resetButton.onClick = [this]
        {
            resetCategoryColours (settings);
            select (selected);
            repaint();
            if (onChange)
                onChange();
        };
        addAndMakeVisible (resetButton);

        setSize (540, 46 + (int) types.size() * 24 + 14);
        select (isLaneCategory (selectedCategory) ? selectedCategory : catKick);
    }

    TypeColoursPanel::~TypeColoursPanel()
    {
        selector.removeChangeListener (this);
    }

    juce::Rectangle<int> TypeColoursPanel::rowBounds (int index) const
    {
        return { 12, 46 + index * 24, 190, 22 };
    }

    void TypeColoursPanel::select (int category)
    {
        selected = category;
        const juce::ScopedValueSetter<bool> guard (updating, true);
        selector.setCurrentColour (categoryColour (category), juce::dontSendNotification);
        repaint();
    }

    void TypeColoursPanel::changeListenerCallback (juce::ChangeBroadcaster*)
    {
        if (updating)
            return;
        setCategoryColour (settings, selected, selector.getCurrentColour().withAlpha (1.0f));
        repaint();
        if (onChange)
            onChange();
    }

    void TypeColoursPanel::mouseDown (const juce::MouseEvent& e)
    {
        for (size_t i = 0; i < types.size(); ++i)
            if (rowBounds ((int) i).contains (e.getPosition()))
                select (types[i]);
    }

    void TypeColoursPanel::paint (juce::Graphics& g)
    {
        for (size_t i = 0; i < types.size(); ++i)
        {
            const int c = types[i];
            const auto r = rowBounds ((int) i);
            if (c == selected)
            {
                g.setColour (colours::panelLight.brighter (0.1f));
                g.fillRoundedRectangle (r.toFloat(), 5.0f);
            }
            g.setColour (categoryColour (c));
            g.fillRoundedRectangle (r.toFloat().withWidth (28.0f).reduced (3.0f, 4.0f), 3.0f);
            g.setFont (juce::Font (juce::FontOptions (13.0f, c == selected ? juce::Font::bold : juce::Font::plain)));
            g.setColour (c == selected ? categoryColour (c) : colours::text);
            g.drawText (juce::String::fromUTF8 (categoryInfo (c).label), r.withTrimmedLeft (36), juce::Justification::centredLeft);
            if (hasCustomCategoryColour (c))
            {
                g.setColour (colours::textDim);
                g.setFont (juce::Font (juce::FontOptions (10.0f)));
                g.drawText ("custom", r.withTrimmedRight (6), juce::Justification::centredRight);
            }
        }
    }

    void TypeColoursPanel::resized()
    {
        auto r = getLocalBounds().reduced (12, 10);
        auto top = r.removeFromTop (28);
        resetButton.setBounds (top.removeFromRight (100).reduced (0, 2));
        title.setBounds (top);
        r.removeFromTop (8);
        r.removeFromLeft (200);
        selector.setBounds (r.reduced (4, 0));
    }
}
