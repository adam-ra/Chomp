#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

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

inline constexpr int version = 1;

enum class TriggerMode { oneShot = 0, gate = 1 };

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    auto pct = [] (float v, int) { return String (v * 100.0f, 3) + " %"; };
    auto ms  = [] (float v, int) { return v < 1000.0f ? String (v, 1) + " ms" : String (v / 1000.0f, 2) + " s"; };
    auto bipolar = [] (float v, int) { return String (v, 2); };

    auto addFloat = [&] (const char* id, const char* name, NormalisableRange<float> range, float def,
                         std::function<String (float, int)> toText)
    {
        layout.add (std::make_unique<AudioParameterFloat> (
            ParameterID { id, version }, name, range, def,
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

    return layout;
}
} // namespace chomp::param
