#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>

// All parameter IDs live here. Once a version has been used in a saved project,
// never rename an ID or change its range: hosts store automation by ID and by
// normalised value. Add new parameters with a higher version hint instead.
namespace chomp::param
{
inline constexpr auto start        = "start";
inline constexpr auto end          = "end";
inline constexpr auto fadeIn       = "fadeIn";
inline constexpr auto fadeInCurve  = "fadeInCurve";
inline constexpr auto fadeOut      = "fadeOut";
inline constexpr auto fadeOutCurve = "fadeOutCurve";
inline constexpr auto coarse       = "coarse";
inline constexpr auto fine         = "fine";
inline constexpr auto gain         = "gain";
inline constexpr auto velocity     = "velocity";
inline constexpr auto voices       = "voices";
inline constexpr auto trigger      = "trigger";
inline constexpr auto release      = "release";
inline constexpr auto keyTrack     = "keyTrack";
inline constexpr auto rootNote     = "rootNote";

// Added in version 2
inline constexpr auto decayOn       = "decayOn";
inline constexpr auto decayShortest = "decayShortest";
inline constexpr auto decayLongest  = "decayLongest";
inline constexpr auto decayAmount   = "decayAmount";

// Added in version 3
inline constexpr auto pan = "pan";

inline constexpr int version = 1;
inline constexpr int versionDecay = 2;
inline constexpr int versionPan = 3;

inline constexpr float minDecayMs = 5.0f;
inline constexpr float maxDecayMs = 5000.0f;

enum class TriggerMode { oneShot = 0, gate = 1 };

// The decay time that is actually used: `amount` (0..1) moves between shortest and
// longest along a logarithmic time scale, so equal movements give equal ratios and
// half way between 10 and 1000 ms is 100 ms. If automation pushes shortest above
// longest, shortest wins: the range collapses rather than reversing the movement.
// Single source of truth for the engine and the GUI.
inline float decayTimeMs (float shortest, float longest, float amount) noexcept
{
    const auto lo = juce::jmax (minDecayMs, shortest);
    const auto hi = juce::jmax (lo, longest);
    return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, amount));
}

// Pan as text, for both the host and the editor: "L 35", "C", "R 35".
inline juce::String panToText (float value)
{
    const auto amount = juce::roundToInt (value * 100.0f);
    return amount == 0 ? juce::String ("C") : (amount < 0 ? "L " : "R ") + juce::String (std::abs (amount));
}

// Accepts "L 35", "35L", "R35", "C" or a signed number, negative to the left.
inline float panFromText (const juce::String& text)
{
    const auto amount = text.retainCharacters ("-.0123456789").getFloatValue() / 100.0f;
    if (text.containsIgnoreCase ("l"))
        return -std::abs (amount);
    return text.containsIgnoreCase ("r") ? std::abs (amount) : amount;
}

// Logarithmic over the whole range, unlike a skewed range.
inline juce::NormalisableRange<float> decayRange()
{
    return { minDecayMs, maxDecayMs,
             [] (float lo, float hi, float v) { return lo * std::pow (hi / lo, v); },
             [] (float lo, float hi, float ms) { return std::log (ms / lo) / std::log (hi / lo); },
             [] (float lo, float hi, float ms) { return juce::jlimit (lo, hi, ms); } };
}

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto pct = [] (float v, int) { return String (v * 100.0f, 3) + " %"; };
    auto ms  = [] (float v, int) { return v < 1000.0f ? String (v, 1) + " ms" : String (v / 1000.0f, 2) + " s"; };
    auto bipolar = [] (float v, int) { return String (v, 2); };

    auto addFloat = [&] (const char* id, const char* name, NormalisableRange<float> range, float def,
                         std::function<String (float, int)> toText, int versionHint = version)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, versionHint }, name, range, def,
            AudioParameterFloatAttributes().withStringFromValueFunction (std::move (toText))));
    };

    // Positions are normalised to the whole sample (0 = first frame, 1 = last).
    // Continuous range (no interval) so automation is not quantised.
    addFloat (start, "Start", { 0.0f, 1.0f }, 0.0f, pct);
    addFloat (end,   "End",   { 0.0f, 1.0f }, 1.0f, pct);

    // Fades are measured in source-sample time, so they stay glued to the waveform
    // whatever the playback pitch.
    NormalisableRange<float> fadeRange { 0.0f, 5000.0f };
    fadeRange.setSkewForCentre (100.0f);
    addFloat (fadeIn,  "Fade In",  fadeRange, 0.0f, ms);
    addFloat (fadeOut, "Fade Out", fadeRange, 0.0f, ms);

    // -1 = fast (logarithmic-ish), 0 = linear, +1 = slow (exponential-ish)
    addFloat (fadeInCurve,  "Fade In Curve",  { -1.0f, 1.0f }, 0.0f, bipolar);
    addFloat (fadeOutCurve, "Fade Out Curve", { -1.0f, 1.0f }, 0.0f, bipolar);

    layout.add (std::make_unique<AudioParameterInt> (ParameterID { coarse, version }, "Coarse", -48, 48, 0,
                                                     AudioParameterIntAttributes().withLabel ("st")));
    addFloat (fine, "Fine", { -100.0f, 100.0f }, 0.0f, [] (float v, int) { return String (v, 1) + " ct"; });

    addFloat (gain, "Gain", { -48.0f, 12.0f }, 0.0f, [] (float v, int) { return String (v, 1) + " dB"; });
    addFloat (velocity, "Velocity", { 0.0f, 1.0f }, 1.0f, pct);

    layout.add (std::make_unique<AudioParameterInt> (ParameterID { voices, version }, "Voices", 1, 8, 1));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { trigger, version }, "Trigger",
                                                        StringArray { "One-shot", "Gate" }, 0));

    NormalisableRange<float> relRange { 1.0f, 5000.0f };
    relRange.setSkewForCentre (100.0f);
    addFloat (release, "Release", relRange, 20.0f, ms);

    layout.add (std::make_unique<AudioParameterBool> (ParameterID { keyTrack, version }, "Key Track", true));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { rootNote, version }, "Root Note", 0, 127, 60,
                    AudioParameterIntAttributes().withStringFromValueFunction (
                        [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));

    // Decay runs from note-on in real time, so it keeps its length whatever the pitch.
    // Off by default: projects saved before it existed must sound the same.
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { decayOn, versionDecay }, "Decay On", false));
    addFloat (decayShortest, "Decay Shortest", decayRange(), 20.0f, ms, versionDecay);
    addFloat (decayLongest,  "Decay Longest",  decayRange(), 300.0f, ms, versionDecay);
    addFloat (decayAmount,   "Decay Amount",   { 0.0f, 1.0f }, 1.0f, pct, versionDecay);

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { pan, versionPan }, "Pan", NormalisableRange<float> { -1.0f, 1.0f }, 0.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return panToText (v); })
            .withValueFromStringFunction (panFromText)));

    return layout;
}
} // namespace chomp::param
