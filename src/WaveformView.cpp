#include "WaveformView.h"

#include <algorithm>
#include <numeric>

#include "ChompLookAndFeel.h"
#include "Palette.h"
#include "Parameters.h"
#include "PluginProcessor.h"
#include "SamplerEngine.h"

using chomp::param::BiteField;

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

float WaveformView::plain (const juce::String& id) const
{
    return processor.getState().getRawParameterValue (id)->load();
}

bool WaveformView::hasBite() const
{
    return processor.getSample() != nullptr && (! allBites || chomp::param::isBitePlaced (plain (BiteField::end)));
}

void WaveformView::setBite (int newBite, bool showAllBites)
{
    if (newBite == bite && showAllBites == allBites)
        return;

    if (gestureOpen)
        endGesture (dragging); // while `bite` still tells which parameters it belongs to
    gestureOpen = false;
    dragging = hovered = Handle::none;
    bite = newBite;
    allBites = showAllBites;
    repaint();
}

void WaveformView::placeBite (int newBite)
{
    const auto sample = processor.getSample();
    if (sample == nullptr)
        return;

    // Bite C counts only once it has been narrowed down: it starts as the whole sample
    double lastEnd = 0.0;
    for (int i = 0; i < chomp::param::numBites; ++i)
    {
        const double s = plain (chomp::param::biteId (i, BiteField::start));
        const double e = plain (chomp::param::biteId (i, BiteField::end));
        if (i != newBite && ! (s <= 0.0 && e >= 1.0))
            lastEnd = juce::jmax (lastEnd, e);
    }

    const auto span = viewEnd - viewStart;
    const auto length = juce::jmin (1.0, juce::jmax (span * 0.12, 0.001 / sample->getLengthSeconds()));
    auto start = lastEnd > 0.0 ? lastEnd + span * 0.01 : 0.0;
    if (start < viewStart || start + length > viewEnd)
        start = juce::jlimit (0.0, 1.0 - length, viewStart + (span - length) * 0.5);

    for (auto [field, value] : { std::pair { BiteField::start, start }, std::pair { BiteField::end, start + length } })
    {
        auto* p = processor.getState().getParameter (chomp::param::biteId (newBite, field));
        p->beginChangeGesture();
        setPlain (p, (float) value);
        p->endChangeGesture();
    }
    repaint();
}

juce::RangedAudioParameter* WaveformView::parameterFor (Handle h) const
{
    auto get = [this] (BiteField f) { return processor.getState().getParameter (chomp::param::biteId (bite, f)); };
    switch (h)
    {
        case Handle::start:   return get (BiteField::start);
        case Handle::end:     return get (BiteField::end);
        case Handle::fadeIn:  return get (BiteField::fadeIn);
        case Handle::fadeOut: return get (BiteField::fadeOut);
        case Handle::inCurve:  return get (BiteField::fadeInCurve);
        case Handle::outCurve: return get (BiteField::fadeOutCurve);
        case Handle::startRange: return get (BiteField::startRange);
        case Handle::range:
        case Handle::none:    break;
    }
    return nullptr;
}

void WaveformView::beginGesture (Handle h)
{
    if (h == Handle::range)
    {
        beginGesture (Handle::start);
        beginGesture (Handle::end);
    }
    else if (auto* p = parameterFor (h))
    {
        p->beginChangeGesture();
    }
}

void WaveformView::endGesture (Handle h)
{
    if (h == Handle::range)
    {
        endGesture (Handle::start);
        endGesture (Handle::end);
    }
    else if (auto* p = parameterFor (h))
    {
        p->endChangeGesture();
    }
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
    const double s = plain (BiteField::start);
    const double e = juce::jmax (s + SamplerEngine::minRegionMs * toNorm, (double) plain (BiteField::end));
    const auto fades = SamplerEngine::fitFades (plain (BiteField::fadeIn) * toNorm, plain (BiteField::fadeOut) * toNorm, e - s,
                                                SamplerEngine::minEdgeFadeMs * toNorm);
    const auto latest = juce::jlimit (s, juce::jmax (s, e - SamplerEngine::minRegionMs * toNorm),
                                      s + (double) plain (BiteField::startRange));
    return { s, e, fades.in, fades.out, latest };
}

float WaveformView::startRangeGripX (const Region& r) const noexcept
{
    return juce::jmax (normToX (r.latestStart), normToX (r.start) + flagSize + 4.0f);
}

float WaveformView::fadeGain (const Region& r, double n) const
{
    using namespace chomp::param;
    float level = 1.0f;
    if (n - r.start < r.fadeIn)
        level *= SamplerEngine::fadeInGain ((float) ((n - r.start) / r.fadeIn), plain (BiteField::fadeInCurve));
    if (r.end - n < r.fadeOut)
        level *= SamplerEngine::fadeOutGain ((float) (1.0 - (r.end - n) / r.fadeOut), plain (BiteField::fadeOutCurve));
    return level;
}

bool WaveformView::isHot (Handle h) const noexcept
{
    return dragging == h || (dragging == Handle::none && hovered == h);
}

double WaveformView::decayLength (float amount) const
{
    using namespace chomp::param;
    if (plain (decayOn) < 0.5f)
        return 0.0;

    // Decay runs in real time, the waveform in source time: a note pitched up covers
    // more of the waveform before it dies away.
    const auto tuning = allBites ? plain (BiteField::tune) : 0.0f;
    const auto ratio = std::exp2 ((plain (coarse) + plain (fine) / 100.0 + tuning) / 12.0);
    return decayTimeMs (plain (decayShortest), plain (decayLongest), amount) * 0.001 * ratio
         / processor.getSample()->getLengthSeconds();
}

float WaveformView::levelToY (float level) const noexcept
{
    return waveBottom() - level * (waveBottom() - envelopeTop);
}

void WaveformView::updateBiteRows()
{
    if (dragging != Handle::none)
        return;

    numBiteRows = 0;
    if (processor.getSample() == nullptr)
        return;

    // Only the range grip of bite C, which is what the other modes play
    if (! allBites)
    {
        biteRows[0] = 0;
        numBiteRows = 1;
        return;
    }

    auto startOf = [this] (int i) { return plain (chomp::param::biteId (i, BiteField::start)); };
    auto endOf = [this] (int i) { return plain (chomp::param::biteId (i, BiteField::end)); };

    std::array<int, chomp::param::numBites> order;
    std::iota (order.begin(), order.end(), 0);
    std::stable_sort (order.begin(), order.end(), [&] (int a, int b) { return startOf (a) < startOf (b); });

    // Each bite goes into the first row with room. Never more than a third of the height:
    // beyond that the last row is shared.
    const auto maxRows = juce::jlimit (1, chomp::param::numBites, (int) ((float) getHeight() / (3.0f * biteRowHeight)));
    std::array<float, chomp::param::numBites> rowEnds {};
    numBiteRows = 1;
    for (const auto i : order)
    {
        if (! chomp::param::isBitePlaced (endOf (i)))
            continue;
        int row = 0;
        while (row < maxRows - 1 && startOf (i) < rowEnds[(size_t) row])
            ++row;
        biteRows[(size_t) i] = row;
        rowEnds[(size_t) row] = juce::jmax (rowEnds[(size_t) row], endOf (i));
        numBiteRows = juce::jmax (numBiteRows, row + 1);
    }
}

float WaveformView::waveBottom() const noexcept
{
    return (float) getHeight() - (float) numBiteRows * biteRowHeight;
}

std::optional<juce::Rectangle<float>> WaveformView::biteBar (int index) const
{
    const auto e = plain (chomp::param::biteId (index, BiteField::end));
    if (numBiteRows == 0 || ! chomp::param::isBitePlaced (e) || (! allBites && index != 0))
        return {};

    const auto x0 = normToX (plain (chomp::param::biteId (index, BiteField::start)));
    const auto left = juce::jmax (0.0f, x0);
    const auto right = juce::jmin ((float) getWidth(), juce::jmax (x0 + 12.0f, normToX (e))); // wide enough for the letter
    if (right <= left)
        return {};
    return juce::Rectangle<float> { left, waveBottom() + (float) biteRows[(size_t) index] * biteRowHeight + 1.0f,
                                    right - left, biteRowHeight - 1.0f };
}

int WaveformView::biteBarAt (juce::Point<float> pos) const
{
    // The selected bite is drawn on top, so it wins where bars share a row
    if (const auto bar = biteBar (bite); bar && bar->contains (pos))
        return bite;
    for (int i = chomp::param::numBites; --i >= 0;)
        if (const auto bar = biteBar (i); bar && bar->contains (pos))
            return i;
    return -1;
}

std::optional<juce::Point<float>> WaveformView::curveHandle (Handle h) const
{
    using namespace chomp::param;
    constexpr float minWidth = 16.0f;
    const auto r = region();

    if (h == Handle::inCurve && normToX (r.start + r.fadeIn) - normToX (r.start) >= minWidth)
        return juce::Point { normToX (r.start + r.fadeIn * 0.5),
                             levelToY (SamplerEngine::fadeInGain (0.5f, plain (BiteField::fadeInCurve))) };
    if (h == Handle::outCurve && normToX (r.end) - normToX (r.end - r.fadeOut) >= minWidth)
        return juce::Point { normToX (r.end - r.fadeOut * 0.5),
                             levelToY (SamplerEngine::fadeOutGain (0.5f, plain (BiteField::fadeOutCurve))) };
    return {};
}

WaveformView::Handle WaveformView::hitTestHandle (juce::Point<float> pos) const
{
    if (! hasBite() || pos.y >= waveBottom())
        return Handle::none;

    const auto r = region();
    const auto xs = normToX (r.start), xe = normToX (r.end);
    constexpr float tolerance = 6.0f;
    auto near = [&] (float x) { return std::abs (x - pos.x) <= tolerance; };

    // Flags above, fade squares right below them, marker lines the rest of
    // the way down: all stay reachable when a fade is zero and its square sits on the marker.
    if (pos.y < flagSize)
    {
        // Past the tip of the start flag, so that both stay reachable when there is no range
        if (std::abs (pos.x - startRangeGripX (r)) <= 4.0f && pos.x < xe - flagSize) return Handle::startRange;
        if (pos.x >= xs - tolerance && pos.x <= xs + flagSize) return Handle::start;
        if (pos.x >= xe - flagSize && pos.x <= xe + tolerance) return Handle::end;
    }
    for (auto h : { Handle::inCurve, Handle::outCurve })
        if (const auto centre = curveHandle (h); centre && centre->getDistanceFrom (pos) <= 8.0f)
            return h;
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

    updateBiteRows();
    area.setBottom (waveBottom());
    drawWaveform (g, area.withTrimmedTop (envelopeTop));
    drawBites (g);
    if (hasBite())
    {
        drawEnvelope (g, area);
        drawHandles (g);
    }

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
    const auto placed = hasBite();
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
        auto drawPeak = [&] (juce::Colour colour, float gain)
        {
            const auto top = midY - hi * gain * halfH;
            g.setColour (colour);
            g.drawVerticalLine (px, top, juce::jmax (top + 1.0f, midY - lo * gain * halfH));
        };

        // The fades shrink the coloured wave; what they take away stays visible in grey
        const auto gain = placed && n >= r.start && n <= heardUntil ? fadeGain (r, n) : 0.0f;
        if (gain < 1.0f)
            drawPeak (colours::waveOff, 1.0f);
        if (gain > 0.0f)
            drawPeak (colours::wave, gain);
    }
}

void WaveformView::drawEnvelope (juce::Graphics& g, juce::Rectangle<float> area) const
{
    using namespace chomp::param;
    const auto r = region();
    const auto bottom = area.getBottom();
    const auto x0 = juce::jmax (0.0f, normToX (r.start));
    const auto x1 = juce::jmin (area.getRight(), normToX (r.end));
    if (x1 <= x0)
        return;

    // Level at a position, exactly as the engine computes it. Decay length is
    // normalised to the sample like everything else here; 0 = no decay.
    auto gainAt = [&] (double n, double decay)
    {
        auto level = fadeGain (r, n);
        if (decay > 0.0)
            level *= SamplerEngine::decayGain ((float) ((n - r.start) / decay));
        return level;
    };

    auto envelopeBetween = [&] (float from, float to, double decay)
    {
        juce::Path path;
        path.startNewSubPath (from, levelToY (gainAt (xToNorm (from), decay)));
        for (auto x = from + 1.0f; x < to; x += 1.0f)
            path.lineTo (x, levelToY (gainAt (xToNorm (x), decay)));
        path.lineTo (to, levelToY (gainAt (xToNorm (to), decay)));
        return path;
    };
    auto envelope = [&] (double decay) { return envelopeBetween (x0, x1, decay); };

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

        // The dark outline keeps the decay readable on top of the waveform
        const auto line = envelope (decayNow);
        g.setColour (colours::field);
        g.strokePath (line, juce::PathStrokeType (5.0f));
        g.setColour (colours::decay);
        g.strokePath (line, juce::PathStrokeType (2.0f));
    }

    // Dimmed, so that the range comes first and the fades second
    g.setColour (colours::marker.withAlpha (0.45f));
    g.strokePath (envelope (0.0), juce::PathStrokeType (1.0f));

    // A fade lights up while one of its handles is in use
    auto highlight = [&] (double from, double to)
    {
        const auto left = juce::jmax (x0, normToX (from)), right = juce::jmin (x1, normToX (to));
        if (right <= left)
            return;
        g.setColour (colours::marker);
        g.strokePath (envelopeBetween (left, right, 0.0), juce::PathStrokeType (1.3f));
    };
    if (isHot (Handle::fadeIn) || isHot (Handle::inCurve))
        highlight (r.start, r.start + r.fadeIn);
    if (isHot (Handle::fadeOut) || isHot (Handle::outCurve))
        highlight (r.end - r.fadeOut, r.end);
}

void WaveformView::drawBites (juce::Graphics& g) const
{
    g.setFont (ChompLookAndFeel::font (10.0f, true));

    // The selected bite last, so that it is on top where bars share a row
    std::array<int, chomp::param::numBites> order;
    std::iota (order.begin(), order.end(), 0);
    std::rotate (order.begin(), order.begin() + bite + 1, order.end());

    for (const auto i : order)
    {
        const auto bar = biteBar (i);
        if (! bar)
            continue;

        const auto hot = i == bite ? isHot (Handle::range) : i == hoveredBite;
        if (i != bite)
        {
            // Where the other bites start and end. Lines only: grey already means "not heard".
            g.setColour (colours::marker.withAlpha (hot ? 0.6f : 0.28f));
            for (const auto f : { BiteField::start, BiteField::end })
                g.fillRect (normToX (plain (chomp::param::biteId (i, f))) - 0.5f, envelopeTop, 1.0f, bar->getY() - envelopeTop);
        }

        g.setColour (i != bite ? (hot ? colours::track.brighter (0.2f) : colours::track)
                               : hot ? colours::accent : colours::accent.withAlpha (0.75f));
        g.fillRect (*bar);
        if (! allBites)
            continue;
        g.setColour (i == bite ? colours::onAccent : colours::text);
        g.drawText (chomp::param::biteNames[(size_t) i], bar->withTrimmedLeft (3.0f), juce::Justification::centredLeft, false);
    }
}

void WaveformView::drawHandles (juce::Graphics& g) const
{
    const auto r = region();
    const auto height = waveBottom();

    // Markers, with flags pointing into the region. Both light up when they move together.
    g.setColour (colours::marker);
    for (auto [n, h, direction] : { std::tuple { r.start, Handle::start, 1.0f }, std::tuple { r.end, Handle::end, -1.0f } })
    {
        const auto x = normToX (n);
        const auto thick = isHot (h) || isHot (Handle::range) ? 2.5f : 1.3f;
        g.fillRect (x - thick * 0.5f, 0.0f, thick, height);
        juce::Path flag;
        flag.addTriangle (x, 0.0f, x + direction * flagSize, 0.0f, x, flagSize + 1.0f);
        g.fillPath (flag);
    }

    // Start range: a bracket along the top from the start flag, a handle at its end, and
    // while it is in use, a dim line where the latest start is. With no range, the handle
    // appears only while the mouse is near the start marker.
    {
        const auto xs = normToX (r.start), xr = normToX (r.latestStart), grip = startRangeGripX (r);
        const auto hot = isHot (Handle::startRange);
        const auto hasRange = r.latestStart > r.start;
        if (hasRange)
        {
            g.setColour (colours::accent.withAlpha (0.22f));
            g.fillRect (xs, 0.0f, xr - xs, flagSize);
            g.setColour (colours::accent);
            g.fillRect (xs, 0.0f, xr - xs, 2.0f);
            if (hot)
            {
                g.setColour (colours::accent.withAlpha (0.5f));
                g.fillRect (xr - 0.5f, 0.0f, 1.0f, height);
            }
        }
        if (hasRange || hot || isHot (Handle::start))
        {
            g.setColour (hasRange || hot ? colours::accent : colours::accent.withAlpha (0.5f));
            const auto width = hot ? 3.0f : 2.0f;
            g.fillRect (grip - width * 0.5f, 0.0f, width, flagSize + 1.0f);
            if (grip > xr + 1.0f && hasRange) // a range too short to hold the handle
                g.fillRect (xr, 0.0f, grip - xr, 2.0f);
        }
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

WaveformView::Handle WaveformView::handleFor (const juce::MouseEvent& e) const
{
    const auto h = hitTestHandle (e.position);
    return e.mods.isShiftDown() && (h == Handle::start || h == Handle::end) ? Handle::range : h;
}

juce::String WaveformView::getTooltip()
{
    if (dragging != Handle::none)
        return {};
    if (hovered == Handle::start || hovered == Handle::end)
        return "Shift-drag to move start and end together";
    if (hovered == Handle::startRange)
        return "Start range: each note starts somewhere in it, at random. Applies from the next note";
    if (hoveredBite >= 0)
        return allBites ? "Click to select, drag to move, double-click to zoom in"
                        : "Drag to move, double-click to zoom in";
    return {};
}

void WaveformView::mouseMove (const juce::MouseEvent& e)
{
    updateHover (e);
}

void WaveformView::updateHover (const juce::MouseEvent& e)
{
    const auto bar = biteBarAt (e.position);
    const auto h = bar >= 0 && bar == bite ? Handle::range : handleFor (e);
    if (h != hovered || bar != hoveredBite)
    {
        hovered = h;
        hoveredBite = bar;
        const auto isCurve = h == Handle::inCurve || h == Handle::outCurve;
        setMouseCursor (bar >= 0 ? juce::MouseCursor::DraggingHandCursor
                        : h == Handle::none ? juce::MouseCursor::NormalCursor
                        : h == Handle::range ? juce::MouseCursor::DraggingHandCursor
                        : isCurve         ? juce::MouseCursor::UpDownResizeCursor
                                          : juce::MouseCursor::LeftRightResizeCursor);
        repaint();
    }
}

void WaveformView::mouseExit (const juce::MouseEvent&)
{
    hovered = Handle::none;
    hoveredBite = -1;
    repaint();
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    updateHover (e); // Shift may have changed since the mouse last moved
    if (hoveredBite >= 0)
    {
        // Selected at once, so the same drag can move it. The editor follows on mouse-up.
        if (hoveredBite != bite)
        {
            const auto chosen = hoveredBite;
            setBite (chosen, allBites);
            hoveredBite = chosen;
            if (onSelectBite != nullptr)
                onSelectBite (chosen);
        }
        dragging = Handle::range;
    }
    else
    {
        dragging = handleFor (e);
    }

    if (dragging == Handle::inCurve || dragging == Handle::outCurve)
        grabOffsetY = curveHandle (dragging)->y - e.position.y;
    if (dragging == Handle::startRange)
        grabOffsetX = normToX (region().latestStart) - e.position.x;
    if (dragging == Handle::range)
        rangeGrab = { plain (BiteField::start), plain (BiteField::end), xToNorm (e.position.x) };

    // A range only moves once the mouse has: a click on a bar just selects it
    gestureOpen = dragging != Handle::none && dragging != Handle::range;
    if (gestureOpen)
        beginGesture (dragging);
}

void WaveformView::moveRange (double mouseNorm)
{
    // Stop at the edges of the sample rather than shrink. Measured from the grab, so the
    // length does not drift during a long drag. Automation can leave end before start.
    const auto [first, last] = std::minmax (rangeGrab.start, rangeGrab.end);
    const auto shift = juce::jlimit (-first, 1.0 - last, mouseNorm - rangeGrab.mouse);

    auto* s = parameterFor (Handle::start);
    auto* e = parameterFor (Handle::end);
    const auto newStart = (float) (rangeGrab.start + shift), newEnd = (float) (rangeGrab.end + shift);

    // The audio thread may read between the two writes: move the leading edge first, so
    // it never sees the markers crossed.
    if (newStart > plain (BiteField::start))
    {
        setPlain (e, newEnd);
        setPlain (s, newStart);
    }
    else
    {
        setPlain (s, newStart);
        setPlain (e, newEnd);
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    const auto sample = processor.getSample();
    if (sample == nullptr || dragging == Handle::none)
        return;

    if (! gestureOpen)
    {
        if (e.getDistanceFromDragStart() < 4)
            return;
        beginGesture (dragging);
        gestureOpen = true;
    }

    using namespace chomp::param;
    const auto n = (float) juce::jlimit (0.0, 1.0, xToNorm (e.position.x));
    const auto s = plain (BiteField::start), en = plain (BiteField::end);
    const auto lenMs = (float) (sample->getLengthSeconds() * 1000.0);
    // The markers never meet, so dragging one cannot make the bite disappear
    const auto shortest = juce::jmin (1.0f, (float) SamplerEngine::minRegionMs / lenMs);
    auto* p = parameterFor (dragging);

    switch (dragging)
    {
        case Handle::start:   setPlain (p, juce::jlimit (0.0f, 1.0f, juce::jmin (n, en - shortest))); break;
        case Handle::end:     setPlain (p, juce::jlimit (0.0f, 1.0f, juce::jmax (n, s + shortest))); break;
        case Handle::fadeIn:  setPlain (p, juce::jmax (0.0f, n - s) * lenMs); break;
        case Handle::fadeOut: setPlain (p, juce::jmax (0.0f, en - n) * lenMs); break;
        case Handle::startRange:
        {
            const auto latest = (float) xToNorm (e.position.x + grabOffsetX);
            setPlain (p, juce::jlimit (0.0f, juce::jmax (0.0f, en - s), latest - s));
            break;
        }
        case Handle::inCurve:
        case Handle::outCurve:
        {
            // The handle shows the level half way through the fade, so solve
            // level = 0.5 ^ (2 ^ (3 * curve)) for the curve (see SamplerEngine::fadeInGain).
            const auto height = waveBottom();
            const auto level = (height - (e.position.y + grabOffsetY)) / juce::jmax (1.0f, height - envelopeTop);
            const auto power = juce::jlimit (0.001f, 0.999f, dragging == Handle::inCurve ? level : 1.0f - level);
            setPlain (p, juce::jlimit (-1.0f, 1.0f, std::log2 (-std::log2 (power)) / 3.0f));
            break;
        }
        case Handle::range:   moveRange (xToNorm (e.position.x)); break;
        case Handle::none:    break;
    }
    repaint();
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    if (gestureOpen)
        endGesture (dragging);
    gestureOpen = false;
    dragging = Handle::none;
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (const auto index = biteBarAt (e.position); index >= 0)
    {
        zoomToBite (index);
        return;
    }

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

double WaveformView::minViewSpan() const
{
    const auto sample = processor.getSample();
    return sample != nullptr ? juce::jmin (1.0, 64.0 / juce::jmax (1, sample->getLength())) : 1.0;
}

// The bite with a margin of 15 % of its length on each side, so it is clear what is being
// shown. At the edges of the sample the view shifts instead of losing the margin there.
void WaveformView::zoomToBite (int index)
{
    const auto s = plain (chomp::param::biteId (index, BiteField::start));
    const auto e = plain (chomp::param::biteId (index, BiteField::end));
    const double first = juce::jmin (s, e), last = juce::jmax (s, e); // automation may cross them
    const auto length = last - first;
    const auto span = juce::jlimit (minViewSpan(), 1.0, length * 1.3);
    viewStart = juce::jlimit (0.0, 1.0 - span, (first + last) * 0.5 - span * 0.5);
    viewEnd = viewStart + span;
    repaint();
}

void WaveformView::zoomAround (double anchor, double factor)
{
    const auto sample = processor.getSample();
    if (sample == nullptr)
        return;

    const auto span = viewEnd - viewStart;
    const auto newSpan = juce::jlimit (minViewSpan(), 1.0, span * factor);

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
