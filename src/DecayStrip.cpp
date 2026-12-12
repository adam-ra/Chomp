#include "DecayStrip.h"

#include "Palette.h"
#include "Parameters.h"

namespace
{
constexpr float trackY = 15.0f;     // centre line of the track
constexpr float trackHeight = 6.0f;
constexpr float dotRadius = 6.0f;
constexpr float flagTop = 24.0f;    // flags and their values sit below the track
constexpr float flagWidth = 8.0f;
constexpr float flagHeight = 12.0f;
constexpr float valueWidth = 56.0f;

juce::String msText (float ms)
{
    if (ms >= 1000.0f)
        return juce::String (ms / 1000.0f, 2) + " s";
    // juce::String (value, 0) means "as many decimals as needed", hence the rounding
    return (ms < 10.0f ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
}
} // namespace

DecayStrip::DecayStrip (juce::AudioProcessorValueTreeState& s)
    : state (s), onAttachment (s, chomp::param::decayOn, onButton)
{
    addAndMakeVisible (onButton);
}

DecayStrip::~DecayStrip()
{
    endDrag();
}

void DecayStrip::resized()
{
    auto area = getLocalBounds();
    onButton.setBounds (area.removeFromLeft (76).reduced (4, 0));
    readout = area.removeFromRight (76).toFloat();
    // Side margins leave room for the flag values at both ends of the track.
    track = area.toFloat().reduced (valueWidth + flagWidth, 0.0f);
}

// ---------------------------------------------------------------------------
// Coordinates and parameters
// ---------------------------------------------------------------------------

float DecayStrip::plain (const char* id) const
{
    return state.getRawParameterValue (id)->load();
}

juce::RangedAudioParameter* DecayStrip::parameterFor (Handle h) const
{
    using namespace chomp::param;
    switch (h)
    {
        case Handle::shortest: return state.getParameter (decayShortest);
        case Handle::longest:  return state.getParameter (decayLongest);
        case Handle::amount:   return state.getParameter (decayAmount);
        case Handle::none:     break;
    }
    return nullptr;
}

float DecayStrip::msToX (float ms) const
{
    return track.getX() + chomp::param::decayRange().convertTo0to1 (ms) * track.getWidth();
}

float DecayStrip::xToMs (float x) const
{
    const auto v = (x - track.getX()) / juce::jmax (1.0f, track.getWidth());
    return chomp::param::decayRange().convertFrom0to1 (juce::jlimit (0.0f, 1.0f, v));
}

DecayStrip::Positions DecayStrip::positions() const
{
    using namespace chomp::param;
    const auto lo = plain (decayShortest);
    const auto hi = juce::jmax (lo, plain (decayLongest));
    return { msToX (lo), msToX (hi), msToX (decayTimeMs (lo, hi, plain (decayAmount))) };
}

DecayStrip::Handle DecayStrip::hitTestHandle (juce::Point<float> pos) const
{
    const auto p = positions();

    // The dot lives on the track and the flags below it, so they stay separately
    // reachable even when they share a position (amount at 0 or 100 %).
    if (pos.y < flagTop - 2.0f)
    {
        const auto reach = dotRadius + 4.0f;
        return pos.x >= p.shortest - reach && pos.x <= p.longest + reach ? Handle::amount : Handle::none;
    }

    // Flags point outwards and their values belong to them, so neither hides the other.
    const auto middle = (p.shortest + p.longest) * 0.5f;
    const auto reach = flagWidth + valueWidth;
    if (pos.x < middle)
        return pos.x >= p.shortest - reach && pos.x <= p.shortest + 6.0f ? Handle::shortest : Handle::none;
    return pos.x <= p.longest + reach && pos.x >= p.longest - 6.0f ? Handle::longest : Handle::none;
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void DecayStrip::paint (juce::Graphics& g)
{
    using namespace chomp::param;

    g.setColour (colours::background);
    g.fillRect (getLocalBounds());

    const auto p = positions();
    const auto alpha = plain (decayOn) >= 0.5f ? 1.0f : 0.35f;
    const auto main = colours::decay.withAlpha (alpha);
    const auto text = colours::text.withAlpha (alpha);
    auto isHot = [this] (Handle h) { return dragging == h || (dragging == Handle::none && hovered == h); };

    // Whole track, then the range
    const auto line = track.withY (trackY - trackHeight * 0.5f).withHeight (trackHeight);
    g.setColour (colours::track.withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (line, trackHeight * 0.5f);
    g.setColour (colours::decay.withAlpha (alpha * 0.45f));
    g.fillRoundedRectangle (line.withLeft (p.shortest).withRight (juce::jmax (p.longest, p.shortest + 1.0f)),
                            trackHeight * 0.5f);

    // Flags, pointing outwards from their edge of the range
    auto drawFlag = [&] (float x, float direction, Handle h)
    {
        juce::Path flag;
        flag.addTriangle (x, flagTop, x, flagTop + flagHeight, x + direction * flagWidth, flagTop + flagHeight);
        g.setColour (isHot (h) ? main.brighter (0.6f) : main);
        g.fillPath (flag);
    };
    drawFlag (p.shortest, -1.0f, Handle::shortest);
    drawFlag (p.longest, 1.0f, Handle::longest);

    g.setColour (text);
    g.setFont (12.0f);
    const auto gap = flagWidth + 4.0f;
    g.drawText (msText (plain (decayShortest)),
                juce::Rectangle<float> (p.shortest - gap - valueWidth, flagTop, valueWidth, flagHeight + 2.0f),
                juce::Justification::centredRight, false);
    g.drawText (msText (juce::jmax (plain (decayShortest), plain (decayLongest))),
                juce::Rectangle<float> (p.longest + gap, flagTop, valueWidth, flagHeight + 2.0f),
                juce::Justification::centredLeft, false);

    // Amount
    const auto r = isHot (Handle::amount) ? dotRadius + 1.0f : dotRadius;
    g.setColour (colours::background);
    g.fillEllipse (p.amount - r - 1.5f, trackY - r - 1.5f, (r + 1.5f) * 2.0f, (r + 1.5f) * 2.0f);
    g.setColour (main);
    g.fillEllipse (p.amount - r, trackY - r, r * 2.0f, r * 2.0f);

    // The decay time in use now
    auto box = readout.reduced (6.0f, 4.0f);
    g.setColour (text);
    g.setFont (11.0f);
    g.drawText ("Now", box.removeFromTop (13.0f), juce::Justification::centredRight, false);
    g.setColour (main);
    g.setFont (16.0f);
    g.drawText (msText (decayTimeMs (plain (decayShortest), plain (decayLongest), plain (decayAmount))), box,
                juce::Justification::centredRight, false);
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

void DecayStrip::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTestHandle (e.position);
    if (h != hovered)
    {
        hovered = h;
        setMouseCursor (h == Handle::none ? juce::MouseCursor::NormalCursor
                                          : juce::MouseCursor::LeftRightResizeCursor);
        repaint();
    }
}

void DecayStrip::mouseExit (const juce::MouseEvent&)
{
    hovered = Handle::none;
    repaint();
}

void DecayStrip::mouseDown (const juce::MouseEvent& e)
{
    endDrag();
    dragging = hitTestHandle (e.position);
    if (dragging == Handle::none)
        return;

    const auto p = positions();
    const auto x = dragging == Handle::shortest ? p.shortest : dragging == Handle::longest ? p.longest : p.amount;
    grabOffset = x - e.position.x;

    // Clicking the range away from the dot brings the dot to the mouse.
    const bool jump = dragging == Handle::amount && std::abs (grabOffset) > dotRadius + 4.0f;
    if (jump)
        grabOffset = 0.0f;

    parameterFor (dragging)->beginChangeGesture();
    if (jump)
        mouseDrag (e);
    repaint();
}

void DecayStrip::mouseDrag (const juce::MouseEvent& e)
{
    auto* param = parameterFor (dragging);
    if (param == nullptr)
        return;

    using namespace chomp::param;
    const auto x = e.position.x + grabOffset;

    if (dragging == Handle::amount)
    {
        const auto p = positions();
        const auto width = p.longest - p.shortest;
        if (width >= 1.0f) // a collapsed range leaves the dot nowhere to go
            param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, (x - p.shortest) / width));
    }
    else
    {
        // The flags stop at each other and never cross.
        const auto ms = dragging == Handle::shortest ? juce::jmin (xToMs (x), plain (decayLongest))
                                                     : juce::jmax (xToMs (x), plain (decayShortest));
        param->setValueNotifyingHost (param->convertTo0to1 (ms));
    }
    repaint();
}

void DecayStrip::mouseUp (const juce::MouseEvent&)
{
    endDrag();
    repaint();
}

void DecayStrip::mouseDoubleClick (const juce::MouseEvent&)
{
    // Arrives after the second mouseDown, so the change gesture is already open.
    auto* param = parameterFor (dragging);
    if (param == nullptr)
        return;

    using namespace chomp::param;
    auto ms = param->convertFrom0to1 (param->getDefaultValue());
    if (dragging == Handle::shortest)
        ms = juce::jmin (ms, plain (decayLongest));
    else if (dragging == Handle::longest)
        ms = juce::jmax (ms, plain (decayShortest));
    param->setValueNotifyingHost (param->convertTo0to1 (ms));
    repaint();
}

void DecayStrip::endDrag()
{
    if (auto* param = parameterFor (dragging))
        param->endChangeGesture();
    dragging = Handle::none;
}
