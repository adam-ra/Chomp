#include "WaveformView.h"

#include "ChompLookAndFeel.h"
#include "Palette.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "SamplerEngine.h"

WaveformView::WaveformView (ChompProcessor& p) : processor (p) {}

// ---------------------------------------------------------------------------
// Coordinates and parameters
// ---------------------------------------------------------------------------

double WaveformView::xToNorm (float x) const noexcept
{
    return viewStart + (double) x / juce::jmax (1, getWidth()) * (viewEnd - viewStart);
}

float WaveformView::normToX (double n) const noexcept
{
    return (float) ((n - viewStart) / (viewEnd - viewStart) * getWidth());
}

float WaveformView::plain (const char* id) const
{
    return processor.getState().getRawParameterValue (id)->load();
}

juce::RangedAudioParameter* WaveformView::parameterFor (Handle h) const
{
    using namespace chomp::param;
    auto& s = processor.getState();
    switch (h)
    {
        case Handle::start:   return s.getParameter (start);
        case Handle::end:     return s.getParameter (end);
        case Handle::fadeIn:  return s.getParameter (fadeIn);
        case Handle::fadeOut: return s.getParameter (fadeOut);
        case Handle::inCurve:  return s.getParameter (fadeInCurve);
        case Handle::outCurve: return s.getParameter (fadeOutCurve);
        case Handle::none:    break;
    }
    return nullptr;
}

void WaveformView::setPlain (juce::RangedAudioParameter* p, float value)
{
    if (p != nullptr)
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

WaveformView::Region WaveformView::region() const
{
    using namespace chomp::param;
    const auto toNorm = 0.001 / processor.getSample()->getLengthSeconds(); // ms to normalised
    const double s = plain (start);
    const double e = juce::jmax (s + SamplerEngine::minRegionMs * toNorm, (double) plain (end));
    const auto fades = SamplerEngine::fitFades (plain (fadeIn) * toNorm, plain (fadeOut) * toNorm, e - s,
                                                SamplerEngine::minEdgeFadeMs * toNorm);
    return { s, e, fades.in, fades.out };
}

double WaveformView::decayLength (float amount) const
{
    using namespace chomp::param;
    if (plain (decayOn) < 0.5f)
        return 0.0;

    // Decay runs in real time, the waveform in source time: a note pitched up covers
    // more of the waveform before it dies away.
    const auto ratio = std::exp2 ((plain (coarse) + plain (fine) / 100.0) / 12.0);
    return decayTimeMs (plain (decayShortest), plain (decayLongest), amount) * 0.001 * ratio
         / processor.getSample()->getLengthSeconds();
}

float WaveformView::levelToY (float level) const noexcept
{
    return (float) getHeight() - level * ((float) getHeight() - envelopeTop);
}

std::optional<juce::Point<float>> WaveformView::curveHandle (Handle h) const
{
    using namespace chomp::param;
    constexpr float minWidth = 16.0f;
    const auto r = region();

    if (h == Handle::inCurve && normToX (r.start + r.fadeIn) - normToX (r.start) >= minWidth)
        return juce::Point { normToX (r.start + r.fadeIn * 0.5),
                             levelToY (SamplerEngine::fadeInGain (0.5f, plain (fadeInCurve))) };
    if (h == Handle::outCurve && normToX (r.end) - normToX (r.end - r.fadeOut) >= minWidth)
        return juce::Point { normToX (r.end - r.fadeOut * 0.5),
                             levelToY (SamplerEngine::fadeOutGain (0.5f, plain (fadeOutCurve))) };
    return {};
}

WaveformView::Handle WaveformView::hitTestHandle (juce::Point<float> pos) const
{
    if (processor.getSample() == nullptr)
        return Handle::none;

    for (auto h : { Handle::inCurve, Handle::outCurve })
        if (const auto centre = curveHandle (h); centre && centre->getDistanceFrom (pos) <= 8.0f)
            return h;

    const auto r = region();
    const auto xs = normToX (r.start), xe = normToX (r.end);
    constexpr float tolerance = 6.0f;
    auto near = [&] (float x) { return std::abs (x - pos.x) <= tolerance; };

    // Flags above, fade squares right below them, marker lines the rest of the way down:
    // all three stay reachable when a fade is zero and its square sits on the marker.
    if (pos.y < flagSize)
    {
        if (pos.x >= xs - tolerance && pos.x <= xs + flagSize) return Handle::start;
        if (pos.x >= xe - flagSize && pos.x <= xe + tolerance) return Handle::end;
    }
    if (pos.y <= envelopeTop + 8.0f)
    {
        if (near (normToX (r.start + r.fadeIn))) return Handle::fadeIn;
        if (near (normToX (r.end - r.fadeOut))) return Handle::fadeOut;
    }
    if (near (xs)) return Handle::start;
    if (near (xe)) return Handle::end;
    return Handle::none;
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void WaveformView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.fillAll (colours::field);

    if (processor.getSample() == nullptr)
    {
        g.setColour (colours::textDim);
        g.setFont (ChompLookAndFeel::font (14.0f));
        g.drawText ("Drop a sample here, or click Load", area, juce::Justification::centred);
        return;
    }

    drawWaveform (g, area.withTrimmedTop (envelopeTop));
    drawEnvelope (g, area);
    drawHandles (g);

    // Playhead of the newest voice
    if (const auto pos = processor.getPlayheadPosition(); pos >= 0.0)
    {
        g.setColour (colours::playhead.withAlpha (0.8f));
        g.fillRect (normToX (pos), 0.0f, 1.0f, area.getHeight());
    }

    if (const auto zoom = 1.0 / (viewEnd - viewStart); zoom > 1.01)
    {
        g.setColour (colours::textDim);
        g.setFont (ChompLookAndFeel::font (11.0f));
        g.drawText ("x" + juce::String (zoom, 1), area.reduced (6.0f, 4.0f), juce::Justification::bottomRight);
    }
}

void WaveformView::drawWaveform (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto sample = processor.getSample();
    const auto& audio = sample->audio;
    const int len = sample->getLength();
    const int width = getWidth();
    const auto midY = area.getCentreY();
    const auto halfH = area.getHeight() * 0.5f * 0.95f;

    // Heard: inside the region, and before even the longest decay has died away
    const auto r = region();
    const auto longestDecay = decayLength (1.0f);
    const auto heardUntil = longestDecay > 0.0 ? juce::jmin (r.end, r.start + longestDecay) : r.end;

    for (int px = 0; px < width; ++px)
    {
        const auto f0 = juce::jlimit (0, len, (int) (xToNorm ((float) px) * (len - 1)));
        const auto f1 = juce::jlimit (f0 + 1, len, (int) (xToNorm ((float) px + 1.0f) * (len - 1)) + 1);
        if (f0 >= len)
            break;

        float lo = 0.0f, hi = 0.0f;

        if (f1 - f0 < SampleData::peakBlockSize * 2) // zoomed in: read raw frames
        {
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                const auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (ch, f0), f1 - f0);
                lo = juce::jmin (lo, range.getStart());
                hi = juce::jmax (hi, range.getEnd());
            }
        }
        else // zoomed out: use the peak overview
        {
            const auto b0 = (size_t) (f0 / SampleData::peakBlockSize);
            const auto b1 = juce::jmin (sample->peakMin.size(), (size_t) (f1 / SampleData::peakBlockSize + 1));
            for (auto b = b0; b < b1; ++b)
            {
                lo = juce::jmin (lo, sample->peakMin[b]);
                hi = juce::jmax (hi, sample->peakMax[b]);
            }
        }

        const auto n = xToNorm ((float) px);
        g.setColour (n >= r.start && n <= heardUntil ? colours::wave : colours::waveOff);
        g.drawVerticalLine (px, midY - hi * halfH, juce::jmax (midY - hi * halfH + 1.0f, midY - lo * halfH));
    }
}

void WaveformView::drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const
{
    using namespace chomp::param;
    const auto r = region();
    const auto inCurve = plain (fadeInCurve), outCurve = plain (fadeOutCurve);
    const auto bottom = area.getBottom();
    const auto x0 = juce::jmax (0.0f, normToX (r.start));
    const auto x1 = juce::jmin (area.getRight(), normToX (r.end));
    if (x1 <= x0)
        return;

    // Level at a position, exactly as the engine computes it. Decay length is
    // normalised to the sample like everything else here; 0 = no decay.
    auto gainAt = [&] (double n, double decay)
    {
        float level = 1.0f;
        if (n - r.start < r.fadeIn)
            level *= SamplerEngine::fadeInGain ((float) ((n - r.start) / r.fadeIn), inCurve);
        if (r.end - n < r.fadeOut)
            level *= SamplerEngine::fadeOutGain ((float) (1.0 - (r.end - n) / r.fadeOut), outCurve);
        if (decay > 0.0)
            level *= SamplerEngine::decayGain ((float) ((n - r.start) / decay));
        return level;
    };

    auto envelope = [&] (double decay)
    {
        juce::Path path;
        path.startNewSubPath (x0, levelToY (gainAt (xToNorm (x0), decay)));
        for (auto x = x0 + 1.0f; x < x1; x += 1.0f)
            path.lineTo (x, levelToY (gainAt (xToNorm (x), decay)));
        path.lineTo (x1, levelToY (gainAt (xToNorm (x1), decay)));
        return path;
    };

    if (const auto decayNow = decayLength (plain (decayAmount)); decayNow > 0.0)
    {
        // Everything the amount can reach, between the shortest and the longest decay
        auto reach = envelope (decayLength (1.0f));
        reach.lineTo (x1, bottom);
        reach.lineTo (x0, bottom);
        reach.closeSubPath();
        auto below = envelope (decayLength (0.0f));
        below.lineTo (x1, bottom);
        below.lineTo (x0, bottom);
        below.closeSubPath();
        reach.addPath (below);
        reach.setUsingNonZeroWinding (false); // even-odd: cuts the shorter one out
        g.setColour (colours::decay.withAlpha (0.2f));
        g.fillPath (reach);

        // The dark outline keeps the green readable on top of the waveform
        const auto line = envelope (decayNow);
        g.setColour (colours::field);
        g.strokePath (line, juce::PathStrokeType (5.0f));
        g.setColour (colours::decay);
        g.strokePath (line, juce::PathStrokeType (2.0f));
    }

    g.setColour (colours::marker);
    g.strokePath (envelope (0.0), juce::PathStrokeType (1.3f));
}

void WaveformView::drawHandles (juce::Graphics& g) const
{
    const auto r = region();
    const auto height = (float) getHeight();
    auto isHot = [this] (Handle h) { return dragging == h || (dragging == Handle::none && hovered == h); };
    g.setColour (colours::marker);

    // Markers, with flags pointing into the region
    for (auto [n, h, direction] : { std::tuple { r.start, Handle::start, 1.0f }, std::tuple { r.end, Handle::end, -1.0f } })
    {
        const auto x = normToX (n);
        const auto thick = isHot (h) ? 2.5f : 1.3f;
        g.fillRect (x - thick * 0.5f, 0.0f, thick, height);
        juce::Path flag;
        flag.addTriangle (x, 0.0f, x + direction * flagSize, 0.0f, x, flagSize + 1.0f);
        g.fillPath (flag);
    }

    // Fade lengths
    for (auto [n, h] : { std::pair { r.start + r.fadeIn, Handle::fadeIn }, std::pair { r.end - r.fadeOut, Handle::fadeOut } })
    {
        const auto size = isHot (h) ? 11.0f : 8.0f;
        g.fillRect (juce::Rectangle<float> (size, size).withCentre ({ normToX (n), envelopeTop }));
    }

    // Fade curves
    for (auto h : { Handle::inCurve, Handle::outCurve })
    {
        if (const auto centre = curveHandle (h))
        {
            const auto radius = isHot (h) ? 5.5f : 4.0f;
            const auto circle = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (*centre);
            g.setColour (colours::field);
            g.fillEllipse (circle);
            g.setColour (colours::marker);
            g.drawEllipse (circle, 1.5f);
        }
    }
}

// ---------------------------------------------------------------------------
// Mouse
// ---------------------------------------------------------------------------

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    const auto h = hitTestHandle (e.position);
    if (h != hovered)
    {
        hovered = h;
        const auto isCurve = h == Handle::inCurve || h == Handle::outCurve;
        setMouseCursor (h == Handle::none ? juce::MouseCursor::NormalCursor
                        : isCurve         ? juce::MouseCursor::UpDownResizeCursor
                                          : juce::MouseCursor::LeftRightResizeCursor);
        repaint();
    }
}

void WaveformView::mouseExit (const juce::MouseEvent&)
{
    hovered = Handle::none;
    repaint();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragging = hitTestHandle (e.position);
    if (dragging == Handle::inCurve || dragging == Handle::outCurve)
        grabOffsetY = curveHandle (dragging)->y - e.position.y;
    if (auto* p = parameterFor (dragging))
        p->beginChangeGesture();
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    const auto sample = processor.getSample();
    if (sample == nullptr || dragging == Handle::none)
        return;

    using namespace chomp::param;
    const auto n = (float) juce::jlimit (0.0, 1.0, xToNorm (e.position.x));
    const auto s = plain (start), en = plain (end);
    const auto lenMs = (float) (sample->getLengthSeconds() * 1000.0);
    auto* p = parameterFor (dragging);

    switch (dragging)
    {
        case Handle::start:   setPlain (p, juce::jmin (n, en)); break;
        case Handle::end:     setPlain (p, juce::jmax (n, s)); break;
        case Handle::fadeIn:  setPlain (p, juce::jmax (0.0f, n - s) * lenMs); break;
        case Handle::fadeOut: setPlain (p, juce::jmax (0.0f, en - n) * lenMs); break;
        case Handle::inCurve:
        case Handle::outCurve:
        {
            // The handle shows the level half way through the fade, so solve
            // level = 0.5 ^ (2 ^ (3 * curve)) for the curve (see SamplerEngine::fadeInGain).
            const auto height = (float) getHeight();
            const auto level = (height - (e.position.y + grabOffsetY)) / juce::jmax (1.0f, height - envelopeTop);
            const auto power = juce::jlimit (0.001f, 0.999f, dragging == Handle::inCurve ? level : 1.0f - level);
            setPlain (p, juce::jlimit (-1.0f, 1.0f, std::log2 (-std::log2 (power)) / 3.0f));
            break;
        }
        case Handle::none:    break;
    }
    repaint();
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    if (auto* p = parameterFor (dragging))
        p->endChangeGesture();
    dragging = Handle::none;
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent&)
{
    // On a curve handle: back to linear. The second mouseDown has opened the gesture.
    if (dragging == Handle::inCurve || dragging == Handle::outCurve)
    {
        setPlain (parameterFor (dragging), 0.0f);
        repaint();
        return;
    }

    viewStart = 0.0;
    viewEnd = 1.0;
    repaint();
}

void WaveformView::zoomAround (double anchor, double factor)
{
    const auto sample = processor.getSample();
    if (sample == nullptr)
        return;

    const auto span = viewEnd - viewStart;
    const auto minSpan = juce::jmin (1.0, 64.0 / juce::jmax (1, sample->getLength()));
    const auto newSpan = juce::jlimit (minSpan, 1.0, span * factor);

    auto newStart = anchor - (anchor - viewStart) * (newSpan / span);
    newStart = juce::jlimit (0.0, 1.0 - newSpan, newStart);
    viewStart = newStart;
    viewEnd = newStart + newSpan;
    repaint();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    if (std::abs (wheel.deltaX) > std::abs (wheel.deltaY)) // horizontal scroll pans
    {
        const auto span = viewEnd - viewStart;
        const auto newStart = juce::jlimit (0.0, 1.0 - span, viewStart - wheel.deltaX * span);
        viewStart = newStart;
        viewEnd = newStart + span;
        repaint();
    }
    else
    {
        zoomAround (xToNorm (e.position.x), std::exp (-wheel.deltaY * 2.0));
    }
}

void WaveformView::mouseMagnify (const juce::MouseEvent& e, float scaleFactor)
{
    if (scaleFactor > 0.0f)
        zoomAround (xToNorm (e.position.x), 1.0 / scaleFactor);
}
