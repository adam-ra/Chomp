#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <optional>

class ChompProcessor;

// Waveform with draggable start/end markers, fade handles (the squares) and fade curve
// handles (the circles half way through each fade; double-click makes the fade linear).
// Only what can be heard is in colour.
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
    enum class Handle { none, start, end, fadeIn, fadeOut, inCurve, outCurve };

    Handle hitTestHandle (juce::Point<float> pos) const;
    juce::RangedAudioParameter* parameterFor (Handle h) const;
    void setPlain (juce::RangedAudioParameter* p, float value);
    float plain (const char* id) const;

    double xToNorm (float x) const noexcept;
    float normToX (double n) const noexcept;
    void zoomAround (double anchorNorm, double factor);

    void drawWaveform (juce::Graphics& g, juce::Rectangle<float> area) const;
    void drawHandles (juce::Graphics& g) const;
    void drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const;

    // Playback region and fade lengths, all normalised to the sample, fitted as the engine does.
    struct Region { double start, end, fadeIn, fadeOut; };
    Region region() const;

    // Normalised to the sample, for the root note; 0 = decay is off.
    double decayLength (float amount) const;

    float levelToY (float level) const noexcept;
    // Where the curve handle sits, or nothing if the fade is too short on screen to hold one.
    std::optional<juce::Point<float>> curveHandle (Handle h) const;

    ChompProcessor& processor;
    double viewStart = 0.0, viewEnd = 1.0; // visible range, normalised to the sample
    Handle dragging = Handle::none, hovered = Handle::none;

    float grabOffsetY = 0.0f; // keeps a curve handle from jumping to the mouse when grabbed

    static constexpr float envelopeTop = 14.0f; // full level; the marker flags sit above it
    static constexpr float flagSize = 9.0f;
};
