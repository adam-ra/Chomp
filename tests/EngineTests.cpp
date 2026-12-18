// Offline tests for the sampler engine: no host, no GUI.
// Build and run:  cmake --build <build-dir> --target ChompTests && ctest --test-dir <build-dir>

#include "SamplerEngine.h"

#include <cmath>
#include <cstdio>
#include <numbers>
#include <vector>

namespace
{
int failures = 0;

void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok)
        ++failures;
}

constexpr double rate = 48000.0;
constexpr float centreGain = 0.70710678f; // constant-power pan: each side is 3 dB down at the centre

SampleData::Ptr makeSine (double seconds, double freq, float amp)
{
    SampleData::Ptr s = new SampleData();
    const auto n = (int) (seconds * rate);
    s->audio.setSize (1, n);
    s->sampleRate = rate;
    s->name = "sine";
    for (int i = 0; i < n; ++i)
        s->audio.setSample (0, i, amp * (float) std::sin (2.0 * std::numbers::pi * freq * i / rate));
    return s;
}

juce::AudioBuffer<float> render (SamplerEngine& engine, const EngineParams& p, const SampleData::Ptr& s,
                                 const juce::MidiBuffer& midi, int numSamples)
{
    juce::AudioBuffer<float> out (2, numSamples);
    engine.process (out, midi, p, s);
    return out;
}

// A rising line from 0 to 1, so the level of the output says where in the sample it is
SampleData::Ptr makeRamp (double seconds)
{
    SampleData::Ptr s = new SampleData();
    const auto n = (int) (seconds * rate);
    s->audio.setSize (1, n);
    s->sampleRate = rate;
    s->name = "ramp";
    for (int i = 0; i < n; ++i)
        s->audio.setSample (0, i, (float) i / (float) (n - 1));
    return s;
}

// Plays one note at the start of a block and says at which frame of the ramp it started.
// Read after the choke time, so a previous note has faded out by then.
double startFrame (SamplerEngine& engine, const EngineParams& p, const SampleData::Ptr& ramp,
                   const TransportInfo& transport = {}, int offset = 0)
{
    constexpr int readAt = 300;
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), offset);
    juce::AudioBuffer<float> out (2, offset + readAt + 1);
    engine.process (out, midi, p, ramp, transport);
    return out.getSample (0, offset + readAt) / centreGain * (ramp->getLength() - 1) - readAt;
}

float maxStep (const juce::AudioBuffer<float>& b)
{
    float m = 0.0f;
    for (int i = 1; i < b.getNumSamples(); ++i)
        m = std::max (m, std::abs (b.getSample (0, i) - b.getSample (0, i - 1)));
    return m;
}

float peakAfter (const juce::AudioBuffer<float>& b, int from)
{
    return from < b.getNumSamples() ? b.getMagnitude (0, from, b.getNumSamples() - from) : 0.0f;
}
} // namespace

int main()
{
    // Fade curve shapes
    check (SamplerEngine::fadeInGain (0.0f, 0.0f) == 0.0f && SamplerEngine::fadeInGain (1.0f, 0.0f) == 1.0f,
           "fade-in goes 0 -> 1");
    check (std::abs (SamplerEngine::fadeInGain (0.5f, 0.0f) - 0.5f) < 1.0e-6f, "fade-in curve 0 is linear");
    check (SamplerEngine::fadeOutGain (0.0f, 0.5f) == 1.0f && SamplerEngine::fadeOutGain (1.0f, -0.5f) == 0.0f,
           "fade-out goes 1 -> 0");

    const auto sine = makeSine (1.0, 220.0, 0.9f);

    // Mono choke must not click: retrigger mid-cycle, output stays smooth.
    {
        SamplerEngine engine;
        engine.prepare (rate, 8192);
        EngineParams p;
        p.maxVoices = 1;
        p.bites[0].startNorm = 0.3f; // retrigger lands on a different phase than the sounding note
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 1037);
        const auto out = render (engine, p, sine, midi, 8192);
        // A 220 Hz sine at 0.9 moves at most ~0.026 per sample; a hard cut would jump up to ~1.8.
        check (maxStep (out) < 0.08f, "mono retrigger is click-free");
    }

    // End point is respected (and live)
    {
        SamplerEngine engine;
        engine.prepare (rate, 9600);
        EngineParams p;
        p.bites[0].endNorm = 0.1f; // 0.1 s = 4800 frames
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 9600);
        check (peakAfter (out, 4810) == 0.0f, "playback stops at the end marker");
        check (out.getMagnitude (0, 1000, 2000) > 0.5f, "region in between is audible");
    }

    // Pitch: +12 semitones plays the same region in half the time
    {
        SamplerEngine engine;
        engine.prepare (rate, 9600);
        EngineParams p;
        p.bites[0].endNorm = 0.1f;
        p.coarse = 12;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 9600);
        check (peakAfter (out, 2410) == 0.0f, "+12 st halves the playback time");
    }

    // Polyphony: with 2 voices both notes keep sounding
    {
        SamplerEngine engine;
        engine.prepare (rate, 4096);
        EngineParams p;
        p.maxVoices = 2;
        p.keys = chomp::param::KeysMode::fixed;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 4096);
        check (out.getMagnitude (0, 1000, 2000) > 1.5f * centreGain, "two voices sum when polyphonic");
    }

    // Gate mode: note-off fades out within the release time
    {
        SamplerEngine engine;
        engine.prepare (rate, 9600);
        EngineParams p;
        p.trigger = chomp::param::TriggerMode::gate;
        p.releaseMs = 10.0f; // 480 frames
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOff (1, 60), 2000);
        const auto out = render (engine, p, sine, midi, 9600);
        check (peakAfter (out, 2490) == 0.0f, "gate release ends on time");
        check (maxStep (out) < 0.08f, "gate release is click-free");
    }

    // Moving the end marker behind the playhead mid-note fades out instead of cutting,
    // and moving the start marker mid-note does not rewind the sounding note.
    {
        SamplerEngine engine;
        engine.prepare (rate, 4000);
        EngineParams p;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto first = render (engine, p, sine, midi, 4000);

        p.bites[0].endNorm = 0.01f;   // 480 frames: far behind the playhead at ~4000
        p.bites[0].startNorm = 0.5f;  // must not affect the sounding note
        const auto second = render (engine, p, sine, {}, 4000);

        juce::AudioBuffer<float> joined (1, 8000);
        joined.copyFrom (0, 0, first, 0, 0, 4000);
        joined.copyFrom (0, 4000, second, 0, 0, 4000);

        check (maxStep (joined) < 0.08f, "end moved behind playhead fades out without a click");
        check (peakAfter (second, 260) == 0.0f, "...and is silent within the choke time");

        // Start latched: the continuation matches the sine where the note left off.
        const auto expected = centreGain * 0.9f * (float) std::sin (2.0 * std::numbers::pi * 220.0 * 4000 / rate);
        check (std::abs (second.getSample (0, 0) - expected) < 0.02f, "moving start mid-note does not rewind");
    }

    // Overlapping fades shrink to fit the region, but never below the anti-click ramp:
    // a long fade-out must not squeeze the ramp at a start marker placed mid-wave.
    {
        SamplerEngine engine;
        engine.prepare (rate, 9600);
        EngineParams p;
        const auto lastFrame = (double) (sine->getLength() - 1);
        p.bites[0].startNorm = (float) (rate * 66.25 / 220.0 / lastFrame); // crest of the sine
        p.bites[0].endNorm = p.bites[0].startNorm + 0.1f;
        p.bites[0].fadeOutMs = 5000.0f;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 100);
        const auto out = render (engine, p, sine, midi, 9600);
        check (out.getMagnitude (0, 0, 9600) > 0.5f, "overlapping fades: note is audible");
        check (maxStep (out) < 0.08f, "overlapping fades keep the anti-click ramp");
    }

    // Decay shape, and how shortest, longest and amount combine
    {
        using chomp::param::decayTimeMs;
        check (SamplerEngine::decayGain (0.0f) == 1.0f && SamplerEngine::decayGain (1.0f) == 0.0f, "decay goes 1 -> 0");
        check (std::abs (decayTimeMs (10.0f, 1000.0f, 0.0f) - 10.0f) < 0.01f
                   && std::abs (decayTimeMs (10.0f, 1000.0f, 0.5f) - 100.0f) < 0.1f
                   && std::abs (decayTimeMs (10.0f, 1000.0f, 1.0f) - 1000.0f) < 0.5f,
               "decay amount moves logarithmically from shortest to longest");
        check (std::abs (decayTimeMs (200.0f, 50.0f, 0.0f) - 200.0f) < 0.01f
                   && std::abs (decayTimeMs (200.0f, 50.0f, 1.0f) - 200.0f) < 0.01f,
               "crossed decay limits collapse to shortest");
    }

    // Decay ends on time, and lasts equally long at any pitch
    for (const int semitones : { 0, 12, -12 })
    {
        SamplerEngine engine;
        engine.prepare (rate, 9600);
        EngineParams p;
        p.coarse = semitones;
        p.decayOn = true;
        p.decayMs = 100.0f; // 4800 frames
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 9600);
        check (peakAfter (out, 4810) == 0.0f, "decay reaches silence on time");
        check (out.getMagnitude (0, 3600, 600) > 0.005f, "...and not early");
    }

    // Starting mid-wave, the shortest decay still has the anti-click ramp
    {
        SamplerEngine engine;
        engine.prepare (rate, 4096);
        EngineParams p;
        p.bites[0].startNorm = (float) (rate * 66.25 / 220.0 / (sine->getLength() - 1));
        p.decayOn = true;
        p.decayMs = chomp::param::minDecayMs;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 100);
        check (maxStep (render (engine, p, sine, midi, 4096)) < 0.08f, "shortest decay is click-free");
    }

    // Decay is live: changing it, or switching it on and off, must not jump a sounding note
    {
        SamplerEngine engine;
        engine.prepare (rate, 1000);
        EngineParams p;
        juce::MidiBuffer noteOn;
        noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);

        struct Step { bool on; float ms; };
        constexpr Step steps[] = { { false, 300.0f }, { true, 300.0f }, { true, 2000.0f },
                                   { true, 100.0f },  { false, 100.0f }, { true, 30.0f }, { true, 30.0f } };
        juce::AudioBuffer<float> joined (1, 1000 * (int) std::size (steps));
        int at = 0;
        for (const auto& step : steps)
        {
            p.decayOn = step.on;
            p.decayMs = step.ms;
            joined.copyFrom (0, at, render (engine, p, sine, at == 0 ? noteOn : juce::MidiBuffer(), 1000), 0, 0, 1000);
            at += 1000;
        }
        // From frame 100: the 0.5 ms ramp at note-on is steeper than the sine itself.
        const juce::AudioBuffer<float> afterOnset (joined.getArrayOfWritePointers(), 1, 100, joined.getNumSamples() - 100);
        check (maxStep (afterOnset) < 0.03f, "changing decay mid-note is click-free");
        check (joined.getMagnitude (0, 4400, 500) > 0.05f, "switching decay off mid-note holds the level");
        check (joined.getMagnitude (0, 6900, 100) == 0.0f, "...and switching it on again finishes the decay");
    }

    // Pan law: constant power, 3 dB down at the centre, silent on the far side
    {
        bool constantPower = true;
        for (float pan = -1.0f; pan <= 1.0f; pan += 0.125f)
        {
            const auto [l, r] = SamplerEngine::panGains (pan);
            constantPower = constantPower && std::abs (l * l + r * r - 1.0f) < 1.0e-5f;
        }
        check (constantPower, "pan keeps the power constant");
        const auto centre = SamplerEngine::panGains (0.0f);
        check (std::abs (centre.left - centreGain) < 1.0e-5f && std::abs (centre.right - centreGain) < 1.0e-5f,
               "pan centre is 3 dB down on both sides");
        const auto left = SamplerEngine::panGains (-1.0f), right = SamplerEngine::panGains (1.0f);
        check (left.left == 1.0f && left.right < 1.0e-6f && right.right == 1.0f && right.left < 1.0e-6f,
               "pan reaches both sides");
    }

    // Pan is latched at note-on: moving it leaves the sounding note alone, the next one uses it
    {
        SamplerEngine engine;
        engine.prepare (rate, 2000);
        EngineParams p;
        p.pan = -1.0f;
        juce::MidiBuffer noteOn;
        noteOn.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        render (engine, p, sine, noteOn, 2000);

        p.pan = 1.0f;
        const auto held = render (engine, p, sine, {}, 2000);
        check (held.getMagnitude (0, 0, 2000) > 0.85f && held.getMagnitude (1, 0, 2000) < 1.0e-6f,
               "moving pan mid-note does not move the sounding note");

        // The first note is choked where it was, while the next one starts on the other side
        const auto next = render (engine, p, sine, noteOn, 2000);
        check (next.getMagnitude (0, 0, 200) > 0.05f, "a choked note fades out on its own side");
        check (next.getMagnitude (0, 260, 1740) < 1.0e-6f && next.getMagnitude (1, 260, 1740) > 0.85f,
               "the next note uses the new pan");

        juce::AudioBuffer<float> joined (1, 4000);
        joined.copyFrom (0, 0, held, 0, 0, 2000);
        joined.copyFrom (0, 2000, next, 0, 0, 2000);
        check (maxStep (joined) < 0.08f, "changing pan between notes is click-free");
    }

    // A mono output ignores pan
    {
        SamplerEngine engine;
        engine.prepare (rate, 2000);
        EngineParams p;
        p.pan = 1.0f;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        juce::AudioBuffer<float> out (1, 2000);
        engine.process (out, midi, p, sine);
        check (out.getMagnitude (0, 0, 2000) > 0.85f, "pan has no effect on a mono output");
    }

    // Output peak for the clip indicator: measured after gain, on either channel, kept until read
    {
        SamplerEngine engine;
        engine.prepare (rate, 4096);
        EngineParams p;
        p.pan = 1.0f;
        p.gainDb = 6.0f;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 4096);
        p.bites[0].endNorm = 0.0f; // ends the note, so the last block is silent
        render (engine, p, sine, {}, 4096);
        render (engine, p, sine, {}, 4096);
        const auto peak = engine.takePeak();
        check (peak > 1.5f && peak >= out.getMagnitude (1, 0, 4096), "output peak is kept until it is read");
        check (engine.takePeak() == 0.0f, "...and then starts again from zero");
    }

    // Bites: every white key plays its own region in any octave, always at the same pitch
    using chomp::param::KeysMode;
    {
        // Silence everywhere except in the region of bite E, so that only E can be heard
        auto marked = makeSine (1.0, 220.0, 0.9f);
        marked->audio.clear (0, 0, 19200);
        marked->audio.clear (0, 24000, marked->getLength() - 24000);

        EngineParams p;
        p.keys = KeysMode::bites;
        p.bites[0].endNorm = 0.1f;
        p.bites[1].startNorm = 0.2f;
        p.bites[1].endNorm = 0.3f;
        p.bites[2].startNorm = 0.4f;
        p.bites[2].endNorm = 0.5f; // 4800 frames; the others are not placed

        auto play = [&] (const SampleData::Ptr& s, int note)
        {
            SamplerEngine engine;
            engine.prepare (rate, 9600);
            juce::MidiBuffer midi;
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 1.0f), 0);
            return render (engine, p, s, midi, 9600);
        };

        bool onlyE = true, sameLength = true;
        for (int note = 0; note < 128; ++note)
        {
            const auto out = play (marked, note);
            onlyE = onlyE && (out.getMagnitude (0, 0, 9600) > 0.5f) == (note % 12 == 4);
            sameLength = sameLength && peakAfter (out, 4810) == 0.0f;
        }
        check (onlyE, "bites: a white key plays its own region in every octave");
        check (sameLength, "...at a pitch that does not depend on the octave");

        bool silent = true;
        for (const int note : { 61, 63, 66, 68, 70, 65, 67, 69, 71 })
            silent = silent && play (sine, note).getMagnitude (0, 0, 9600) == 0.0f;
        check (silent, "black keys and bites that are not placed are silent");

        p.bites[2].tune = 12.0f;
        p.bites[2].gainDb = -6.0f;
        const auto tuned = play (sine, 64);
        check (peakAfter (tuned, 2410) == 0.0f && tuned.getMagnitude (0, 1000, 1200) > 0.25f, "bite tune changes the pitch");
        check (std::abs (tuned.getMagnitude (0, 300, 1800) - 0.9f * centreGain * 0.501f) < 0.01f, "bite gain changes the level");
        check (peakAfter (play (sine, 60), 4700) > 0.0f
                   && std::abs (play (sine, 60).getMagnitude (0, 300, 4000) - 0.9f * centreGain) < 0.01f,
               "...of that bite only");

        // Bite gain and tune are out of the editor's sight in the other modes, so they must not apply
        for (const auto keys : { KeysMode::pitch, KeysMode::fixed })
        {
            p.keys = keys;
            p.bites[0].tune = 12.0f;
            p.bites[0].gainDb = -24.0f;
            const auto out = play (sine, 60);
            check (out.getMagnitude (0, 3000, 1500) > 0.6f, "bite gain and tune are ignored outside bites mode");
        }
    }

    // With one voice, bites cut each other off without a click; a silent key cuts nothing
    {
        SamplerEngine engine;
        engine.prepare (rate, 8192);
        EngineParams p;
        p.keys = KeysMode::bites;
        p.bites[1].startNorm = 0.5037f;
        p.bites[1].endNorm = 0.9f;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 61, 1.0f), 1000);
        midi.addEvent (juce::MidiMessage::noteOn (1, 64, 1.0f), 1500);
        const auto first = render (engine, p, sine, midi, 4000);
        check (first.getMagnitude (0, 3000, 1000) > 0.6f, "a silent key does not cut a sounding bite");
        check (engine.getSoundingBites() == 1u, "the sounding bite is reported");

        juce::MidiBuffer next;
        next.addEvent (juce::MidiMessage::noteOn (1, 62, 1.0f), 37);
        const auto second = render (engine, p, sine, next, 4000);
        check (maxStep (second) < 0.08f, "one bite cuts another without a click");
        check (engine.getSoundingBites() == 2u, "...and replaces it");
        check (second.getMagnitude (0, 1000, 3000) < 0.9f * centreGain + 0.01f, "...so they do not add up");
    }

    // Bite gain, clearing a bite, and the keys mode can all change under a sounding note
    {
        SamplerEngine engine;
        engine.prepare (rate, 1091);
        EngineParams p;
        p.keys = KeysMode::bites;
        p.bites[1].startNorm = 0.25f;
        p.bites[1].endNorm = 1.0f;
        p.bites[0].endNorm = 0.1f;
        juce::MidiBuffer noteOn;
        noteOn.addEvent (juce::MidiMessage::noteOn (1, 62, 1.0f), 0);

        // Blocks of five quarter cycles: they meet away from the zero crossings
        constexpr int block = 1091;
        juce::AudioBuffer<float> joined (1, 5 * block);
        for (int i = 0; i < 5; ++i)
        {
            if (i == 1) p.bites[1].gainDb = -24.0f;
            if (i == 2) p.bites[1].gainDb = 0.0f;
            if (i == 3) p.keys = KeysMode::pitch; // would play bite C, two semitones up
            if (i == 4) p.bites[1] = {};          // cleared
            joined.copyFrom (0, i * block, render (engine, p, sine, i == 0 ? noteOn : juce::MidiBuffer(), block), 0, 0, block);
        }
        check (maxStep (joined) < 0.08f, "changing a sounding bite is click-free");

        const auto at = 3 * block + 500;
        const auto expected = centreGain * 0.9f
                            * (float) std::sin (2.0 * std::numbers::pi * 220.0 * (0.25 * (sine->getLength() - 1) + at) / rate);
        check (std::abs (joined.getSample (0, at) - expected) < 0.02f, "switching the keys mode does not affect a sounding bite");
        check (peakAfter (joined, 4 * block + 260) == 0.0f, "clearing a sounding bite fades it out");
    }

    // Start range: each note starts somewhere in [start, start + range], never twice in a
    // row in the same quarter of it
    {
        const auto ramp = makeRamp (1.0);
        const auto lastFrame = (double) (ramp->getLength() - 1);
        SamplerEngine engine;
        engine.prepare (rate, 1024);
        EngineParams p;
        p.bites[0].startNorm = 0.2f;
        p.bites[0].startRangeNorm = 0.2f;

        const auto first = 0.2 * lastFrame, span = 0.2 * lastFrame;
        bool inside = true, movesOn = true;
        double lowest = 1.0e9, highest = -1.0;
        int previous = -1;
        for (int i = 0; i < 64; ++i)
        {
            const auto at = startFrame (engine, p, ramp);
            inside = inside && at > first - 2.0 && at < first + span + 2.0;
            const auto slot = juce::jlimit (0, SamplerEngine::numStartSlots - 1,
                                            (int) ((at - first) / span * SamplerEngine::numStartSlots));
            movesOn = movesOn && slot != previous;
            previous = slot;
            lowest = std::min (lowest, at);
            highest = std::max (highest, at);
        }
        check (inside, "start range: notes start inside the range");
        check (highest - lowest > 0.7 * span, "...spread over the whole of it");
        check (movesOn, "...and never in the same slot twice in a row");

        p.bites[0].startRangeNorm = 0.0f;
        check (std::abs (startFrame (engine, p, ramp) - first) < 2.0, "no start range: notes start at the start");

        // The end limits the range: at least the shortest region is left
        p.bites[0].startNorm = 0.5f;
        p.bites[0].startRangeNorm = 0.5f;
        p.bites[0].endNorm = 0.6f;
        bool beforeEnd = true;
        for (int i = 0; i < 32; ++i)
            beforeEnd = beforeEnd && startFrame (engine, p, ramp) < 0.6 * lastFrame - SamplerEngine::minRegionMs * 48.0 + 2.0;
        check (beforeEnd, "the start range stops before the end marker");

        bool skipsPrevious = true;
        for (juce::uint64 r = 0; r < 1000; ++r)
            skipsPrevious = skipsPrevious && SamplerEngine::pickStart (SamplerEngine::mix (r), (int) (r % 4), 1.0).slot != (int) (r % 4);
        check (skipsPrevious, "pickStart never repeats the previous slot");
    }

    // Start range while the song plays: the same notes start in the same places every time,
    // wherever the block boundaries fall
    {
        const auto ramp = makeRamp (1.0);
        EngineParams p;
        p.bites[0].startNorm = 0.1f;
        p.bites[0].startRangeNorm = 0.5f;

        auto playSong = [&]
        {
            SamplerEngine engine;
            engine.prepare (rate, 1024);
            std::vector<double> starts;
            for (int beat = 0; beat < 8; ++beat)
            {
                TransportInfo t;
                t.playing = true;
                t.bpm = 120.0;
                t.ppq = (double) beat;
                starts.push_back (startFrame (engine, p, ramp, t));
            }
            return starts;
        };
        const auto once = playSong();
        check (once == playSong(), "start range: a song plays the same every time");

        bool differ = false;
        for (size_t i = 1; i < once.size(); ++i)
            differ = differ || std::abs (once[i] - once[0]) > 10.0;
        check (differ, "...with different starts for different notes");

        // One beat at 120 bpm is 24000 samples: half a beat into a block is the same place
        // in the song as the start of the next one
        auto single = [&] (double ppq, int offset)
        {
            SamplerEngine engine;
            engine.prepare (rate, 16384);
            TransportInfo t;
            t.playing = true;
            t.ppq = ppq;
            return startFrame (engine, p, ramp, t, offset);
        };
        check (std::abs (single (3.0, 0) - single (2.5, 12000)) < 1.0e-3,
               "...wherever the note falls in a block");

        // A stopped transport gives each note a new start
        SamplerEngine engine;
        engine.prepare (rate, 1024);
        const auto a = startFrame (engine, p, ramp), b = startFrame (engine, p, ramp);
        check (std::abs (a - b) > 10.0, "playing live, each note gets a new start");
    }

    // A random start in the middle of a waveform must not click, even without a fade-in
    {
        SamplerEngine engine;
        engine.prepare (rate, 8192);
        EngineParams p;
        p.maxVoices = 1;
        p.bites[0].startNorm = 0.1f;
        p.bites[0].startRangeNorm = 0.3f;
        juce::MidiBuffer midi;
        for (int i = 0; i < 8; ++i)
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 37 + i * 1013);
        check (maxStep (render (engine, p, sine, midi, 8192)) < 0.08f, "random starts are click-free");
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
