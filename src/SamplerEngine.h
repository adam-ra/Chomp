#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <atomic>
#include <array>
#include <optional>

#include "Parameters.h"
#include "Resampler.h"
#include "SampleData.h"

// One region of the sample. Gain and tune only apply when the keys play bites.
struct BiteParams
{
    float startNorm = 0.0f, endNorm = 0.0f; // end 0 = not placed
    float fadeInMs = 0.0f, fadeOutMs = 0.0f;
    float fadeInCurve = 0.0f, fadeOutCurve = 0.0f;
    float gainDb = 0.0f;
    float tune = 0.0f; // semitones
    float startRangeNorm = 0.0f; // each note starts somewhere in [start, start + range]
};

// Plain snapshot of the parameter values, read once per block by the processor.
struct EngineParams
{
    EngineParams() { bites[0].endNorm = 1.0f; } // bite C is the whole sample by default

    std::array<BiteParams, chomp::param::numBites> bites;
    chomp::param::KeysMode keys = chomp::param::KeysMode::pitch;
    int coarse = 0;
    float fineCents = 0.0f;
    float gainDb = 0.0f;
    float pan = 0.0f; // -1 = left, +1 = right
    float velocitySens = 1.0f;
    int maxVoices = 1;
    chomp::param::TriggerMode trigger = chomp::param::TriggerMode::oneShot;
    float releaseMs = 20.0f;
    int rootNote = 60;
    bool decayOn = false;
    float decayMs = 300.0f; // already resolved with chomp::param::decayTimeMs
};

// Where the host's transport is at the start of a block. Only used to choose the random
// starts, so that the same note in a song starts in the same place every time it is played
// or rendered. ppq is preferred to samples: it survives a tempo change.
struct TransportInfo
{
    bool playing = false;
    std::optional<double> ppq;          // quarter notes at the first sample of the block
    double bpm = 120.0;
    std::optional<juce::int64> samples; // timeline position in samples, if there is no ppq
};

// Voice handling and rendering. Everything here runs on the audio thread and
// must not allocate, lock or do I/O.
//
// Polyphony: `maxVoices` audible voices (1 = mono choke). The voice array is
// larger than that so a stolen voice can fade out over a few ms while the new
// one starts: that short fade is what prevents clicks when notes cut each other.
class SamplerEngine
{
public:
    static constexpr int numVoiceSlots = 16;
    static constexpr double chokeMs = 5.0;        // fade applied to stolen voices
    static constexpr double minEdgeFadeMs = 0.5;  // always-on anti-click fade at region edges
    static constexpr double minRegionMs = 1.0;

    // The start range is cut into this many slots, and a note never starts in the same
    // slot as the previous note of its bite: pure chance often repeats a start closely
    // enough to sound like the same hit twice.
    static constexpr int numStartSlots = 4;

    void prepare (double hostSampleRate, int maxBlockSize);
    void reset();

    void process (juce::AudioBuffer<float>& output, const juce::MidiBuffer& midi,
                  const EngineParams& params, const SampleData::Ptr& sample,
                  const TransportInfo& transport = {});

    // Where a note starts, in source frames from the start of the region, for a random
    // value `random` (64 bits) and the previous slot of the bite (-1 = none). Returns the
    // offset and the slot used. `span` = how far the start may move.
    struct StartPick { double offset; int slot; };
    static StartPick pickStart (juce::uint64 random, int previousSlot, double span) noexcept;

    // A well-mixed 64-bit value from any key (splitmix64).
    static juce::uint64 mix (juce::uint64 key) noexcept;

    // Normalised position (0..1) of the most recent sounding voice, or -1. For the GUI.
    double getDisplayPosition() const noexcept { return displayPosition.load (std::memory_order_relaxed); }

    // Bites with a sounding voice, one bit each (bit 0 = C). For the GUI.
    juce::uint32 getSoundingBites() const noexcept { return soundingBites.load (std::memory_order_relaxed); }

    // Highest output level (linear, after gain) since the previous call. For the GUI.
    float takePeak() noexcept { return peak.exchange (0.0f, std::memory_order_relaxed); }

    // Exposed for tests and the GUI so drawing matches what you hear.
    static float fadeInGain (float x, float curve) noexcept;
    static float fadeOutGain (float x, float curve) noexcept;
    static float decayGain (float x) noexcept;

    struct PanGains { float left, right; };
    static PanGains panGains (float pan) noexcept;

    // Fade lengths that fit the region. All lengths share one unit (frames, ms, ...).
    struct Fades { double in, out; };
    static Fades fitFades (double fadeIn, double fadeOut, double region, double minEdge) noexcept;

private:
    struct Voice
    {
        SampleData::Ptr sample;
        bool active = false;
        bool choking = false;
        bool releasing = false;
        int note = -1;
        int bite = 0;              // latched at note-on, as is the keys mode
        chomp::param::KeysMode keys = chomp::param::KeysMode::pitch;
        juce::SmoothedValue<float> biteGain { 1.0f };
        float velocityGain = 1.0f;
        PanGains pan { 1.0f, 1.0f }; // latched at note-on
        double position = 0.0;     // in source frames
        double regionStart = 0.0;  // latched at note-on
        double increment = 1.0;
        float chokeGain = 1.0f, chokeStep = 0.0f;
        float releaseGain = 1.0f, releaseStep = 0.0f;
        float decayProgress = 0.0f; // 0 = note-on, 1 = silence
        float lastFade = 0.0f;     // fade envelope at the previous frame
        float frozenFade = 0.0f;   // envelope held while fading out past a moved end marker
        bool pastEnd = false;
        bool inFadeOut = false;    // previous frame was inside the fade-out zone
        juce::uint64 age = 0;
    };

    void handleMidi (const juce::MidiMessage& m, int offset, const EngineParams& params, const SampleData::Ptr& sample);
    void startNote (int note, float velocity, int offset, const EngineParams& params, const SampleData::Ptr& sample);
    juce::uint64 randomForNote (int note, int bite, int offset) noexcept;
    void stopNote (int note, const EngineParams& params);
    void chokeAll();
    void render (juce::AudioBuffer<float>& out, int startSample, int numSamples, const EngineParams& params);
    void renderVoice (Voice& v, juce::AudioBuffer<float>& out, int startSample, int numSamples, const EngineParams& params);
    void updatePeak (const juce::AudioBuffer<float>& output) noexcept;
    static float biteGainFor (const Voice& v, const EngineParams& params) noexcept;
    void updateIncrement (Voice& v, const EngineParams& params) const noexcept;
    static void stopVoice (Voice& v) noexcept;

    std::array<Voice, numVoiceSlots> voices;
    SincResampler resampler;
    juce::SmoothedValue<float> outputGain { 1.0f };
    double hostRate = 44100.0;
    juce::uint64 noteCounter = 0;

    // Random starts: the transport of the current block, the slot of the last note of each
    // bite, and a counter for when the transport is stopped (playing live).
    TransportInfo transportNow;
    bool wasPlaying = false;
    std::array<int, chomp::param::numBites> lastSlot = [] { std::array<int, chomp::param::numBites> a; a.fill (-1); return a; }();
    juce::uint64 liveCounter = 0;
    std::atomic<double> displayPosition { -1.0 };
    std::atomic<juce::uint32> soundingBites { 0 };
    std::atomic<float> peak { 0.0f };
};
