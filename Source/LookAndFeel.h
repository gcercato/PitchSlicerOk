#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
    const juce::Colour bg       { 0xff141416 };
    const juce::Colour panel    { 0xff1c1c20 };
    const juce::Colour control  { 0xff24242a };
    const juce::Colour track    { 0xff2c2c32 };
    const juce::Colour border   { 0xff34343a };
    const juce::Colour marker   { 0xff55555c };
    const juce::Colour text     { 0xffd8d8dc };
    const juce::Colour dim      { 0xff8a8a92 };
    const juce::Colour accent   { 0xffff3d8b };
    const juce::Colour white    { 0xfff5f5f7 };

    // one color per slice, repeating every 12 so neighbours always differ
    inline juce::Colour sliceColour (int i)
    {
        static const juce::uint32 c[] = { 0xffff3d8b, 0xff22d3ee, 0xffa3e635, 0xfffbbf24, 0xffa78bfa, 0xfffb923c,
                                          0xff34d399, 0xfff472b6, 0xff60a5fa, 0xfffacc15, 0xffe879f9, 0xff4ade80 };
        return juce::Colour (c[((i % 12) + 12) % 12]);
    }
}

class PitchSlicerLookAndFeel : public juce::LookAndFeel_V4
{
public:
    PitchSlicerLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getTextButtonFont (juce::TextButton&, int h) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getLabelFont (juce::Label&) override;
    juce::Font getPopupMenuFont() override;
};
