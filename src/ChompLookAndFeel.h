#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Flat drawing for knobs, buttons and tooltips: no bevels, gradients or rounded corners.
class ChompLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    ChompLookAndFeel();

    static juce::Font font (float height, bool bold = false);

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool highlighted, bool down) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return font (12.0f); }
};
