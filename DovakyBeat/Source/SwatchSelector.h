#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

namespace dovaky
{
    /** Nuancier : espace de couleurs + 16 couleurs toutes pretes (Track colours, reglages du sampler). */
    struct SwatchSelector : public juce::ColourSelector
    {
        SwatchSelector() : juce::ColourSelector (juce::ColourSelector::showColourspace | juce::ColourSelector::showColourAtTop) {}
        int getNumSwatches() const override { return 16; }
        juce::Colour getSwatchColour (int index) const override
        {
            static const juce::uint32 swatches[16] = { 0xffff3b30, 0xffff5a36, 0xffff9a4d, 0xffffc23d, 0xffd8e86a, 0xff7be38a,
                                                       0xff38e0b0, 0xff3dd6ff, 0xff5b8cff, 0xff9b87ff, 0xffc77dff, 0xfff59bff,
                                                       0xffff7eb6, 0xffff3d6e, 0xffb0b4c4, 0xfff2f2f2 };
            return juce::Colour (swatches[juce::jlimit (0, 15, index)]);
        }
        void setSwatchColour (int, const juce::Colour&) override {}
    };
}
