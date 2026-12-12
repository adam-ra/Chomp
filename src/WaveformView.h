#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class ChompProcessor;

// Waveform with draggable start/end markers and fade handles.
// Dragging a handle writes the matching parameter with proper begin/end
// gestures, so the host records it as automation. The decay is drawn here but edited
// in DecayStrip. Zoom: scroll wheel or pinch,
// pan: horizontal scroll, reset: double-click.
class WaveformView final : public juce::Component
{
public:
    explicit WaveformView (ChompProcessor& p);

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;

private:
    enum class Handle { none, start, end, fadeIn, fadeOut };

    Handle hitTestHandle (juce::Point<float> pos) const;
    juce::RangedAudioParameter* parameterFor (Handle h) const;
    void setPlain (juce::RangedAudioParameter* p, float value);
    float plain (const char* id) const;

    double xToNorm (float x) const noexcept;
    float normToX (double n) const noexcept;
    void zoomAround (double anchorNorm, double factor);

    void drawWaveform (juce::Graphics& g, juce::Rectangle<float> area) const;
    void drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const;

    // Playback region and fade lengths, all normalised to the sample, fitted as the engine does.
    struct Region { double start, end, fadeIn, fadeOut; };
    Region region() const;

    ChompProcessor& processor;
    double viewStart = 0.0, viewEnd = 1.0; // visible range, normalised to the sample
    Handle dragging = Handle::none, hovered = Handle::none;

    static constexpr float handleZone = 16.0f; // height of the fade-handle strip at the top
};
