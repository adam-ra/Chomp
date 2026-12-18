#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <functional>
#include <optional>

#include "Parameters.h"

class ChompProcessor;

// Waveform with draggable start/end markers, fade handles (the squares) and fade curve
// handles (the circles half way through each fade; double-click makes the fade linear).
// Only what can be heard is in colour: the fades shrink the coloured wave, the rest is grey.
// Shows the handles of one bite. Below the waveform, a bar per bite moves its start and end
// together (so does Shift-dragging either marker), and double-clicking it zooms to the bite.
// A thin bracket along the top edge, from the start flag to a small handle, is the start
// range: each note starts somewhere in it. With no range, the handle shows next to the
// start flag while the mouse is near it.
// When the keys play bites, the bars are labelled and stacked where bites overlap, clicking
// one selects its bite, and the other bites show as dim lines. Otherwise there is only the
// bar of bite C, without a label.
// Dragging a handle writes the matching parameter with proper begin/end
// gestures, so the host records it as automation. The decay is drawn here but edited
// in DecayStrip. Zoom: scroll wheel or pinch,
// pan: horizontal scroll, reset: double-click.
class WaveformView final : public juce::Component,
                           public juce::TooltipClient
{
public:
    explicit WaveformView (ChompProcessor& p);

    // The bite to edit, and whether to show the others
    void setBite (int newBite, bool showAllBites);
    std::function<void (int bite)> onSelectBite;

    // Gives a bite a region: after the last one, or in the middle of the view if that is
    // out of sight or there is no room.
    void placeBite (int newBite);

    void paint (juce::Graphics& g) override;
    void mouseMove (const juce::MouseEvent& e) override;
    void mouseExit (const juce::MouseEvent& e) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    void mouseDoubleClick (const juce::MouseEvent& e) override;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override;
    juce::String getTooltip() override;

private:
    // range = the bar under the waveform that moves the whole bite; startRange = the handle
    // of the start range
    enum class Handle { none, start, end, fadeIn, fadeOut, inCurve, outCurve, range, startRange };

    Handle hitTestHandle (juce::Point<float> pos) const;
    Handle handleFor (const juce::MouseEvent& e) const; // hit test plus the Shift key
    void updateHover (const juce::MouseEvent& e);
    juce::RangedAudioParameter* parameterFor (Handle h) const; // nullptr for range, which has two
    void beginGesture (Handle h);
    void endGesture (Handle h);
    void moveRange (double mouseNorm);
    void setPlain (juce::RangedAudioParameter* p, float value);
    float plain (const juce::String& id) const;
    float plain (chomp::param::BiteField field) const { return plain (chomp::param::biteId (bite, field)); }
    bool hasBite() const; // there is a sample, and the edited bite has a region to show

    double xToNorm (float x) const noexcept;
    float normToX (double n) const noexcept;
    void zoomAround (double anchorNorm, double factor);
    void zoomToBite (int index);
    double minViewSpan() const;

    void drawWaveform (juce::Graphics& g, juce::Rectangle<float> area) const;
    void drawHandles (juce::Graphics& g) const;
    void drawBites (juce::Graphics& g) const;
    void drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const;

    // Playback region and fade lengths, all normalised to the sample, fitted as the engine does.
    // latestStart: the end of the start range, limited as the engine limits it.
    struct Region { double start, end, fadeIn, fadeOut, latestStart; };
    Region region() const;
    float fadeGain (const Region& r, double n) const; // level at a position inside the region

    bool isHot (Handle h) const noexcept; // dragged, or under the mouse

    // Normalised to the sample, for the root note; 0 = decay is off.
    double decayLength (float amount) const;

    // The bars of all bites, below the waveform. Rows are fixed during a drag, so that the
    // waveform does not change height under the mouse.
    void updateBiteRows();
    float waveBottom() const noexcept;
    std::optional<juce::Rectangle<float>> biteBar (int index) const;
    int biteBarAt (juce::Point<float> pos) const; // -1 = none; the selected bite comes first

    float levelToY (float level) const noexcept;
    // Where the start range handle is grabbed: at the end of the range, but never on the flag
    float startRangeGripX (const Region& r) const noexcept;
    // Where the curve handle sits, or nothing if the fade is too short on screen to hold one.
    std::optional<juce::Point<float>> curveHandle (Handle h) const;


    ChompProcessor& processor;
    int bite = 0;
    bool allBites = false;
    std::array<int, chomp::param::numBites> biteRows {};
    int numBiteRows = 0;
    int hoveredBite = -1;
    bool gestureOpen = false; // a range drag only starts once the mouse has really moved

    double viewStart = 0.0, viewEnd = 1.0; // visible range, normalised to the sample
    Handle dragging = Handle::none, hovered = Handle::none;

    float grabOffsetY = 0.0f; // keeps a curve handle from jumping to the mouse when grabbed
    float grabOffsetX = 0.0f; // the same for the start range handle, which sits beside its value when short

    // Where the range and the mouse were when the range was grabbed, normalised to the sample
    struct RangeGrab { double start, end, mouse; };
    RangeGrab rangeGrab { 0.0, 1.0, 0.0 };

    static constexpr float envelopeTop = 14.0f; // full level; the marker flags sit above it
    static constexpr float flagSize = 9.0f;
    static constexpr float biteRowHeight = 13.0f;
};
