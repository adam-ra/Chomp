#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "ValueText.h"

// A caption and a number, changed by dragging up and down. Double-click resets it,
// right-click lets you type. A Slider underneath, so parameter attachments, the scroll
// wheel, fine adjustment (Cmd-drag) and accessibility work as they do for the knobs.
class ValueField final : public juce::Slider
{
public:
    enum class Look
    {
        plainLeft,  // text only, aligned to the left or right edge
        plainRight,
        boxed       // filled box, caption on the left and value on the right
    };

    ValueField (const juce::String& caption, Look look);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    juce::String caption;
    Look look;
    juce::Label typing; // only visible while typing a value

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ValueField)
};
