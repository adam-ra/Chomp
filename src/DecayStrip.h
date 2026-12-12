#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

// One-line control for the decay: an on/off button, and a logarithmic time track with
// a range (shortest to longest, the flags below the track) and a dot (amount) moving
// inside it. The resulting decay time is shown on the right.
// Drag to change, double-click a flag or the dot to reset it. Dimmed while decay is
// off, but still editable. The owner repaints it to follow automation.
class DecayStrip final : public juce::Component
{
public:
    explicit DecayStrip (juce::AudioProcessorValueTreeState& s);
    ~DecayStrip() override;

    void paint (juce::Graphics& g) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;

private:
    enum class Handle { none, shortest, longest, amount };

    // Positions on screen, with crossed limits collapsed as the engine does.
    struct Positions { float shortest, longest, amount; };

    Positions positions() const;
    Handle hitTestHandle (juce::Point<float> pos) const;
    juce::RangedAudioParameter* parameterFor (Handle h) const;
    float plain (const char* id) const;
    float msToX (float ms) const;
    float xToMs (float x) const;
    void endDrag();

    juce::AudioProcessorValueTreeState& state;
    juce::ToggleButton onButton { "Decay" };
    juce::AudioProcessorValueTreeState::ButtonAttachment onAttachment;

    juce::Rectangle<float> track, readout;
    Handle dragging = Handle::none, hovered = Handle::none;
    float grabOffset = 0.0f; // keeps a handle from jumping to the mouse when grabbed

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DecayStrip)
};
