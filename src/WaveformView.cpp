#include "WaveformView.h"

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

WaveformView::Handle WaveformView::hitTestHandle (juce::Point<float> pos) const
{
    const auto sample = processor.getSample();
    if (sample == nullptr)
        return Handle::none;

    const auto [s, e, fadeInLen, fadeOutLen] = region();
    const auto fi = s + fadeInLen, fo = e - fadeOutLen;

    constexpr float tolerance = 6.0f;
    auto near = [&] (double n) { return std::abs (normToX (n) - pos.x) <= tolerance; };

    if (pos.y <= handleZone)
    {
        if (near (fi)) return Handle::fadeIn;
        if (near (fo)) return Handle::fadeOut;
    }
    if (near (s)) return Handle::start;
    if (near (e)) return Handle::end;
    return Handle::none;
}

// ---------------------------------------------------------------------------
// Painting
// ---------------------------------------------------------------------------

void WaveformView::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.fillAll (colours::background);

    const auto sample = processor.getSample();
    if (sample == nullptr)
    {
        g.setColour (colours::text);
        g.setFont (16.0f);
        g.drawText ("Drop a sample here, or click Load", area, juce::Justification::centred);
        return;
    }

    drawWaveform (g, area.withTrimmedTop (handleZone));

    using namespace chomp::param;
    const auto xs = normToX (plain (start));
    const auto xe = normToX (plain (end));

    // Dim everything outside the playback region
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    if (xs > 0.0f) g.fillRect (area.withRight (xs));
    if (xe < area.getRight()) g.fillRect (area.withLeft (xe));

    drawEnvelope (g, area);

    // Start and end markers
    g.setColour (colours::region);
    for (auto [x, h] : { std::pair { xs, Handle::start }, std::pair { xe, Handle::end } })
    {
        const auto thick = (hovered == h || dragging == h) ? 2.5f : 1.5f;
        g.fillRect (x - thick * 0.5f, 0.0f, thick, area.getHeight());
    }

    // Playhead of the newest voice
    if (const auto pos = processor.getPlayheadPosition(); pos >= 0.0)
    {
        g.setColour (colours::playhead.withAlpha (0.8f));
        g.fillRect (normToX (pos), 0.0f, 1.0f, area.getHeight());
    }

    // Info
    g.setColour (colours::text);
    g.setFont (12.0f);
    const auto zoom = 1.0 / (viewEnd - viewStart);
    g.drawText (sample->name + "   " + juce::String (sample->getLengthSeconds(), 3) + " s"
                    + (zoom > 1.01 ? "   x" + juce::String (zoom, 1) : juce::String()),
                area.reduced (6.0f, 2.0f).removeFromBottom (16.0f), juce::Justification::bottomLeft);
}

void WaveformView::drawWaveform (juce::Graphics& g, juce::Rectangle<float> area) const
{
    const auto sample = processor.getSample();
    const auto& audio = sample->audio;
    const int len = sample->getLength();
    const int width = getWidth();
    const auto midY = area.getCentreY();
    const auto halfH = area.getHeight() * 0.5f * 0.95f;

    g.setColour (colours::wave);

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
                const auto r = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (ch, f0), f1 - f0);
                lo = juce::jmin (lo, r.getStart());
                hi = juce::jmax (hi, r.getEnd());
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

        g.drawVerticalLine (px, midY - hi * halfH, juce::jmax (midY - hi * halfH + 1.0f, midY - lo * halfH));
    }
}

void WaveformView::drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const
{
    using namespace chomp::param;
    const auto lenSec = processor.getSample()->getLengthSeconds();
    const auto r = region();
    const auto inCurve = plain (fadeInCurve), outCurve = plain (fadeOutCurve);

    const auto top = handleZone;
    const auto bottom = area.getBottom();
    const auto x0 = juce::jmax (0.0f, normToX (r.start));
    const auto x1 = juce::jmin (area.getRight(), normToX (r.end));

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
        path.startNewSubPath (x0, bottom - gainAt (xToNorm (x0), decay) * (bottom - top));
        for (auto x = x0 + 1.0f; x < x1; x += 1.0f)
            path.lineTo (x, bottom - gainAt (xToNorm (x), decay) * (bottom - top));
        path.lineTo (x1, bottom - gainAt (xToNorm (x1), decay) * (bottom - top));
        return path;
    };

    const bool decaying = plain (decayOn) >= 0.5f;
    double decayNow = 0.0;

    if (decaying && x1 > x0)
    {
        // Decay runs in real time, the waveform in source time: a note pitched up covers
        // more of the waveform before it dies away. Drawn for the root note.
        const auto ratio = std::exp2 ((plain (coarse) + plain (fine) / 100.0) / 12.0);
        auto toNorm = [&] (float ms) { return ms * 0.001 * ratio / lenSec; };
        const auto lo = plain (decayShortest), hi = plain (decayLongest);
        const auto decayShort = toNorm (decayTimeMs (lo, hi, 0.0f));
        const auto decayLong = toNorm (decayTimeMs (lo, hi, 1.0f));
        decayNow = toNorm (decayTimeMs (lo, hi, plain (decayAmount)));

        // Even the longest decay never gets past this point
        const auto silentFrom = juce::jmax (x0, normToX (r.start + decayLong));
        if (silentFrom < x1)
        {
            g.setColour (juce::Colours::black.withAlpha (0.45f));
            g.fillRect (area.withLeft (silentFrom).withRight (x1));
        }

        // Everything the amount can reach, between the shortest and the longest decay
        auto reach = envelope (decayLong);
        reach.lineTo (x1, bottom);
        reach.lineTo (x0, bottom);
        reach.closeSubPath();
        auto below = envelope (decayShort);
        below.lineTo (x1, bottom);
        below.lineTo (x0, bottom);
        below.closeSubPath();
        reach.addPath (below);
        reach.setUsingNonZeroWinding (false); // even-odd: cuts the shorter one out
        g.setColour (colours::decay.withAlpha (0.22f));
        g.fillPath (reach);
    }

    if (x1 > x0)
    {
        g.setColour (decaying ? colours::decay : colours::fade);
        g.strokePath (envelope (decayNow), juce::PathStrokeType (decaying ? 2.0f : 1.5f));
    }

    // Fade handles in the top strip
    g.setColour (colours::fade);
    for (auto [n, h] : { std::pair { r.start + r.fadeIn, Handle::fadeIn }, std::pair { r.end - r.fadeOut, Handle::fadeOut } })
    {
        const auto radius = (hovered == h || dragging == h) ? 6.0f : 4.5f;
        g.fillEllipse (normToX (n) - radius, handleZone * 0.5f - radius, radius * 2.0f, radius * 2.0f);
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
        setMouseCursor (h == Handle::none ? juce::MouseCursor::NormalCursor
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
