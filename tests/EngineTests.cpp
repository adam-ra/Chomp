// Offline tests for the sampler engine: no host, no GUI.
// Build and run:  cmake --build <build-dir> --target ChompTests && ctest --test-dir <build-dir>

#include "SamplerEngine.h"

#include <cmath>
#include <cstdio>
#include <numbers>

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
        p.startNorm = 0.3f; // retrigger lands on a different phase than the sounding note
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
        p.endNorm = 0.1f; // 0.1 s = 4800 frames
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
        p.endNorm = 0.1f;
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
        p.keyTrack = false;
        juce::MidiBuffer midi;
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        midi.addEvent (juce::MidiMessage::noteOn (1, 60, 1.0f), 0);
        const auto out = render (engine, p, sine, midi, 4096);
        check (out.getMagnitude (0, 1000, 2000) > 1.5f, "two voices sum when polyphonic");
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

        p.endNorm = 0.01f;   // 480 frames: far behind the playhead at ~4000
        p.startNorm = 0.5f;  // must not affect the sounding note
        const auto second = render (engine, p, sine, {}, 4000);

        juce::AudioBuffer<float> joined (1, 8000);
        joined.copyFrom (0, 0, first, 0, 0, 4000);
        joined.copyFrom (0, 4000, second, 0, 0, 4000);

        check (maxStep (joined) < 0.08f, "end moved behind playhead fades out without a click");
        check (peakAfter (second, 260) == 0.0f, "...and is silent within the choke time");

        // Start latched: the continuation matches the sine where the note left off.
        const auto expected = 0.9f * (float) std::sin (2.0 * std::numbers::pi * 220.0 * 4000 / rate);
        check (std::abs (second.getSample (0, 0) - expected) < 0.02f, "moving start mid-note does not rewind");
    }

    std::printf ("\n%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
