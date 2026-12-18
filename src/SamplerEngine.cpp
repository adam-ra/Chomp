#include "SamplerEngine.h"

#include <cmath>

using chomp::param::KeysMode;
using chomp::param::TriggerMode;

void SamplerEngine::prepare (double hostSampleRate, int)
{
    hostRate = hostSampleRate;
    outputGain.reset (hostSampleRate, 0.02);
    reset();
}

void SamplerEngine::reset()
{
    for (auto& v : voices)
        stopVoice (v);
    lastSlot.fill (-1);
    wasPlaying = false;
    displayPosition.store (-1.0);
    soundingBites.store (0);
}

// x in [0, 1] = progress through the fade. curve in [-1, 1]:
// 0 = linear, positive = gentle start / steep finish, negative = steep start / gentle finish.
float SamplerEngine::fadeInGain (float x, float curve) noexcept
{
    const auto e = std::exp2 (curve * 3.0f);
    return std::pow (juce::jlimit (0.0f, 1.0f, x), e);
}

float SamplerEngine::fadeOutGain (float x, float curve) noexcept
{
    // x = progress through the fade-out (0 = fade begins, 1 = silence)
    const auto e = std::exp2 (curve * 3.0f);
    return 1.0f - std::pow (juce::jlimit (0.0f, 1.0f, x), e);
}

// x = progress through the decay (0 = note-on, 1 = silence).
// An exponential drop, like a natural decay, shifted and scaled so that it starts at
// exactly 1 and reaches exactly 0. Half way through it is at about -22 dB.
float SamplerEngine::decayGain (float x) noexcept
{
    constexpr float steepness = 5.0f;
    const auto floor = std::exp (-steepness);
    return (std::exp (-steepness * juce::jlimit (0.0f, 1.0f, x)) - floor) / (1.0f - floor);
}

// Constant power: left^2 + right^2 is always 1, so a sound keeps its loudness as it moves
// from side to side. Each side is 3 dB down at the centre and at full level at its own
// edge, so panning alone never pushes a channel above the level of the sample.
SamplerEngine::PanGains SamplerEngine::panGains (float pan) noexcept
{
    const auto angle = (juce::jlimit (-1.0f, 1.0f, pan) + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    // cos (pi / 2) is not exactly 0 in floating point
    return { juce::jmax (0.0f, std::cos (angle)), juce::jmax (0.0f, std::sin (angle)) };
}

// Both fades last at least minEdge (the anti-click ramp). If they overlap, only the
// part above minEdge shrinks, proportionally: otherwise a very long fade-out would
// squeeze the ramp at the start to almost nothing and the note would click.
SamplerEngine::Fades SamplerEngine::fitFades (double fadeIn, double fadeOut, double region, double minEdge) noexcept
{
    const auto edge = juce::jmin (minEdge, region * 0.5);
    const auto extraIn = juce::jmax (0.0, fadeIn - edge);
    const auto extraOut = juce::jmax (0.0, fadeOut - edge);
    const auto extra = extraIn + extraOut;
    const auto room = juce::jmax (0.0, region - 2.0 * edge);
    const auto scale = extra > room ? room / extra : 1.0;
    return { edge + extraIn * scale, edge + extraOut * scale };
}

juce::uint64 SamplerEngine::mix (juce::uint64 key) noexcept
{
    auto z = key + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}

// Low bits choose the slot, high bits the place inside it. With a previous slot, one of
// the other slots is chosen, all equally likely, so the start always moves on.
SamplerEngine::StartPick SamplerEngine::pickStart (juce::uint64 random, int previousSlot, double span) noexcept
{
    const auto n = (juce::uint64) numStartSlots;
    const auto slot = previousSlot < 0 || previousSlot >= numStartSlots
                        ? (int) (random % n)
                        : (int) (((juce::uint64) previousSlot + 1 + random % (n - 1)) % n);
    const auto within = (double) (random >> 32) / 4294967296.0; // [0, 1)
    return { (slot + within) / (double) n * juce::jmax (0.0, span), slot };
}

// While the transport plays, the random value comes from where the note is in the song,
// so a render sounds like the playback before it. Rounded to 1/3840 of a quarter note:
// fine enough for any grid, coarse enough that rounding errors in the host's position do
// not change it. Stopped, the notes just take the next value of a counter.
juce::uint64 SamplerEngine::randomForNote (int note, int bite, int offset) noexcept
{
    const auto who = (juce::uint64) (bite * 128 + note);
    const auto& t = transportNow;
    if (t.playing && t.ppq.has_value())
    {
        const auto ppq = *t.ppq + (double) offset / hostRate * t.bpm / 60.0;
        const auto tick = (juce::uint64) (juce::int64) std::llround (ppq * 3840.0);
        return mix (mix (tick) ^ (who << 1));
    }
    if (t.playing && t.samples.has_value())
        return mix (mix ((juce::uint64) (*t.samples + offset)) ^ (who << 1 | 1));
    return mix (++liveCounter ^ 0x5bd1e995ull);
}

void SamplerEngine::stopVoice (Voice& v) noexcept
{
    v.active = false;
    v.choking = false;
    v.releasing = false;
    v.pastEnd = false;
    v.inFadeOut = false;
    v.decayProgress = 0.0f;
    v.lastFade = 0.0f;
    v.frozenFade = 0.0f;
    v.note = -1;
    // Dropping the reference here is safe: the processor's pool still holds the
    // sample, so this never triggers a deallocation on the audio thread.
    v.sample = nullptr;
}

void SamplerEngine::process (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                             const EngineParams& params, const SampleData::Ptr& sample,
                             const TransportInfo& transport)
{
    output.clear();

    // A new run of the song: forget the slots of the last run, so that it plays as before
    transportNow = transport;
    if (transport.playing && ! wasPlaying)
        lastSlot.fill (-1);
    wasPlaying = transport.playing;
    outputGain.setTargetValue (juce::Decibels::decibelsToGain (params.gainDb, -100.0f));

    for (auto& v : voices)
        if (v.active)
        {
            updateIncrement (v, params);
            v.biteGain.setTargetValue (biteGainFor (v, params));
        }

    int cursor = 0;
    const int total = output.getNumSamples();

    // Sample-accurate MIDI: render up to each event, then apply it.
    for (const auto metadata : midi)
    {
        const auto when = juce::jlimit (0, total, metadata.samplePosition);
        if (when > cursor)
        {
            render (output, cursor, when - cursor, params);
            cursor = when;
        }
        handleMidi (metadata.getMessage(), when, params, sample);
    }

    if (cursor < total)
        render (output, cursor, total - cursor, params);

    outputGain.applyGain (output, total);
    updatePeak (output);

    // Publish the newest sounding voice's position for the playhead.
    const Voice* newest = nullptr;
    juce::uint32 sounding = 0;
    for (const auto& v : voices)
    {
        if (! v.active || v.choking)
            continue;
        sounding |= 1u << v.bite;
        if (newest == nullptr || v.age > newest->age)
            newest = &v;
    }
    soundingBites.store (sounding, std::memory_order_relaxed);

    displayPosition.store (newest != nullptr && newest->sample != nullptr
                               ? newest->position / juce::jmax (1, newest->sample->getLength() - 1)
                               : -1.0,
                           std::memory_order_relaxed);
}

void SamplerEngine::updatePeak (const juce::AudioBuffer<float>& output) noexcept
{
    const auto level = output.getMagnitude (0, output.getNumSamples());
    // Keep the maximum until the GUI takes it. The exchange only fails if the GUI took
    // the value in between, so this repeats at most once or twice.
    auto previous = peak.load (std::memory_order_relaxed);
    while (level > previous && ! peak.compare_exchange_weak (previous, level, std::memory_order_relaxed))
    {
    }
}

void SamplerEngine::handleMidi (const juce::MidiMessage& m, int offset, const EngineParams& params,
                                const SampleData::Ptr& sample)
{
    if (m.isNoteOn())
        startNote (m.getNoteNumber(), m.getFloatVelocity(), offset, params, sample);
    else if (m.isNoteOff())
        stopNote (m.getNoteNumber(), params);
    else if (m.isAllNotesOff() || m.isAllSoundOff())
        chokeAll();
}

void SamplerEngine::startNote (int note, float velocity, int offset, const EngineParams& params,
                               const SampleData::Ptr& sample)
{
    if (sample == nullptr || sample->getLength() < 2)
        return;

    // A key without a bite is silent, and leaves sounding notes alone
    const auto bite = params.keys == KeysMode::bites ? chomp::param::biteForNote (note) : 0;
    if (bite < 0 || (params.keys == KeysMode::bites && ! chomp::param::isBitePlaced (params.bites[(size_t) bite].endNorm)))
        return;

    // Make room: choke the oldest sounding voices beyond the polyphony limit.
    auto sounding = [this] { int n = 0; for (auto& v : voices) n += (v.active && ! v.choking) ? 1 : 0; return n; };

    const auto chokeStep = (float) (1.0 / juce::jmax (1.0, chokeMs * 0.001 * hostRate));

    while (sounding() >= juce::jmax (1, params.maxVoices))
    {
        Voice* oldest = nullptr;
        for (auto& v : voices)
            if (v.active && ! v.choking && (oldest == nullptr || v.age < oldest->age))
                oldest = &v;
        if (oldest == nullptr)
            break;
        oldest->choking = true;
        oldest->chokeStep = chokeStep;
    }

    // Find a free slot; if every slot is busy (only possible with many choking
    // voices), hard-steal the oldest choking one. It is nearly silent already.
    Voice* slot = nullptr;
    for (auto& v : voices)
        if (! v.active) { slot = &v; break; }

    if (slot == nullptr)
    {
        for (auto& v : voices)
            if (v.choking && (slot == nullptr || v.chokeGain < slot->chokeGain))
                slot = &v;
        if (slot == nullptr)
            return;
    }

    auto& v = *slot;
    v.sample = sample;
    v.active = true;
    v.choking = false;
    v.releasing = false;
    v.note = note;
    v.bite = bite;
    v.keys = params.keys;
    v.biteGain.reset (hostRate, 0.02);
    v.biteGain.setCurrentAndTargetValue (biteGainFor (v, params));
    v.age = ++noteCounter;
    v.chokeGain = 1.0f;
    v.releaseGain = 1.0f;
    v.pastEnd = false;
    v.inFadeOut = false;
    v.decayProgress = 0.0f;
    v.lastFade = 0.0f;
    v.frozenFade = 0.0f;

    const auto vel = juce::jlimit (0.0f, 1.0f, velocity);
    v.velocityGain = 1.0f + params.velocitySens * (vel * vel - 1.0f);

    // Latched too: a note stays where it started, so an automated pan places each note
    // separately and never sweeps a sounding one.
    v.pan = panGains (params.pan);

    // Start is latched at note-on (hardware-sampler semantics). End, fades and
    // pitch are read continuously, so automating them affects sounding notes.
    // With a start range, the start moves forward by a random amount, never so far that
    // less than the shortest region is left before the end. The fade-in moves with it.
    const auto& b = params.bites[(size_t) bite];
    const auto lastFrame = (double) (sample->getLength() - 1);
    v.regionStart = juce::jlimit (0.0, lastFrame, (double) b.startNorm * lastFrame);
    if (b.startRangeNorm > 0.0f)
    {
        const auto endFrame = juce::jlimit (0.0, lastFrame, (double) b.endNorm * lastFrame);
        const auto latest = juce::jmin (v.regionStart + (double) b.startRangeNorm * lastFrame,
                                        endFrame - minRegionMs * 0.001 * sample->sampleRate);
        if (latest > v.regionStart)
        {
            const auto pick = pickStart (randomForNote (note, bite, offset), lastSlot[(size_t) bite],
                                         latest - v.regionStart);
            v.regionStart += pick.offset;
            lastSlot[(size_t) bite] = pick.slot;
        }
    }
    v.position = v.regionStart;
    updateIncrement (v, params);
}

void SamplerEngine::stopNote (int note, const EngineParams& params)
{
    if (params.trigger != TriggerMode::gate)
        return; // one-shot: note-off is ignored

    const auto step = (float) (1.0 / juce::jmax (1.0, params.releaseMs * 0.001 * hostRate));
    for (auto& v : voices)
        if (v.active && ! v.releasing && v.note == note)
        {
            v.releasing = true;
            v.releaseStep = step;
        }
}

void SamplerEngine::chokeAll()
{
    const auto step = (float) (1.0 / juce::jmax (1.0, chokeMs * 0.001 * hostRate));
    for (auto& v : voices)
        if (v.active)
        {
            v.choking = true;
            v.chokeStep = step;
        }
}

float SamplerEngine::biteGainFor (const Voice& v, const EngineParams& params) noexcept
{
    return v.keys == KeysMode::bites ? juce::Decibels::decibelsToGain (params.bites[(size_t) v.bite].gainDb) : 1.0f;
}

void SamplerEngine::updateIncrement (Voice& v, const EngineParams& params) const noexcept
{
    if (v.sample == nullptr)
        return;
    // The mode is the one at note-on: switching it must not make a sounding note jump
    const auto fromKey = v.keys == KeysMode::pitch ? (double) (v.note - params.rootNote)
                       : v.keys == KeysMode::bites ? (double) params.bites[(size_t) v.bite].tune
                                                   : 0.0;
    const auto semis = fromKey
                     + params.coarse + params.fineCents / 100.0;
    v.increment = std::exp2 (semis / 12.0) * v.sample->sampleRate / hostRate;
}

void SamplerEngine::render (juce::AudioBuffer<float>& out, int startSample, int numSamples, const EngineParams& params)
{
    for (auto& v : voices)
        if (v.active)
            renderVoice (v, out, startSample, numSamples, params);
}

void SamplerEngine::renderVoice (Voice& v, juce::AudioBuffer<float>& out, int startSample, int numSamples,
                                 const EngineParams& params)
{
    const auto& s = *v.sample;
    const auto& bite = params.bites[(size_t) v.bite];
    const int len = s.getLength();
    const double frameMs = s.sampleRate * 0.001;
    const double lastFrame = (double) (len - 1);

    // End is live: if it is moved before the latched start, keep a minimal region.
    const double minEnd = v.regionStart + minRegionMs * frameMs;
    const double endPos = juce::jlimit (minEnd, juce::jmax (lastFrame, minEnd), (double) bite.endNorm * lastFrame);
    const double regionLen = endPos - v.regionStart;

    const auto [fadeIn, fadeOut] = fitFades (bite.fadeInMs * frameMs, bite.fadeOutMs * frameMs,
                                             regionLen, minEdgeFadeMs * frameMs);

    // The decay is a running position, not a function of elapsed time: changing its
    // length (or switching it on or off) changes the speed of the fall from the current
    // level, so a sounding note never jumps. Switched off, a note holds its level.
    const auto decayStep = params.decayOn
                             ? (float) (1.0 / juce::jmax (1.0, params.decayMs * 0.001 * hostRate))
                             : 0.0f;

    const float* left = s.audio.getReadPointer (0);
    const float* right = s.audio.getNumChannels() > 1 ? s.audio.getReadPointer (1) : left;
    const bool stereoSource = s.audio.getNumChannels() > 1;

    float* outL = out.getWritePointer (0);
    float* outR = out.getNumChannels() > 1 ? out.getWritePointer (1) : nullptr;

    // On a mono output there is nowhere to pan to
    const auto [panLeft, panRight] = outR != nullptr ? v.pan : PanGains { 1.0f, 1.0f };

    for (int i = startSample; i < startSample + numSamples; ++i)
    {
        if (! v.pastEnd && v.position >= endPos)
        {
            // Natural end: the voice walked through its fade-out and stepped over the
            // marker. The level is already at the last step of the fade ramp.
            if (v.inFadeOut && v.position - endPos <= v.increment)
            {
                stopVoice (v);
                return;
            }

            // The end marker was moved behind the playhead while the note sounded.
            // Hold the current level and fade out like a stolen voice, instead of cutting.
            v.pastEnd = true;
            v.frozenFade = v.lastFade;
            if (! v.choking)
            {
                v.choking = true;
                v.chokeGain = 1.0f;
                v.chokeStep = (float) (1.0 / juce::jmax (1.0, chokeMs * 0.001 * hostRate));
            }
        }

        float fade = 1.0f;
        if (v.pastEnd)
        {
            fade = v.frozenFade;
        }
        else
        {
            const double fromStart = v.position - v.regionStart;
            const double toEnd = endPos - v.position;
            if (fromStart < fadeIn)
                fade *= fadeInGain ((float) (fromStart / fadeIn), bite.fadeInCurve);
            v.inFadeOut = toEnd < fadeOut;
            if (v.inFadeOut)
                fade *= fadeOutGain ((float) (1.0 - toEnd / fadeOut), bite.fadeOutCurve);
            v.lastFade = fade;
        }

        float amp = v.velocityGain * v.biteGain.getNextValue() * fade;

        if (v.decayProgress > 0.0f || decayStep > 0.0f)
        {
            if (v.decayProgress >= 1.0f) { stopVoice (v); return; }
            amp *= decayGain (v.decayProgress);
            v.decayProgress += decayStep;
        }

        if (v.choking)
        {
            v.chokeGain -= v.chokeStep;
            if (v.chokeGain <= 0.0f) { stopVoice (v); return; }
            amp *= v.chokeGain;
        }

        if (v.releasing)
        {
            v.releaseGain -= v.releaseStep;
            if (v.releaseGain <= 0.0f) { stopVoice (v); return; }
            amp *= v.releaseGain;
        }

        const float l = resampler.read (left, len, v.position);
        const float r = stereoSource ? resampler.read (right, len, v.position) : l;

        outL[i] += l * amp * panLeft;
        if (outR != nullptr)
            outR[i] += r * amp * panRight;

        v.position += v.increment;
    }
}
