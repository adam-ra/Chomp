#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>
#include <cmath>

// All parameter IDs live here. Once a version has been used in a saved project,
// never rename an ID or change its range: hosts store automation by ID and by
// normalised value. Add new parameters with a higher version hint instead.
namespace chomp::param
{
inline constexpr auto keys         = "keys";
inline constexpr auto rootNote     = "rootNote";
inline constexpr auto coarse       = "coarse";
inline constexpr auto fine         = "fine";
inline constexpr auto trigger      = "trigger";
inline constexpr auto voices       = "voices";
inline constexpr auto release      = "release";
inline constexpr auto velocity     = "velocity";
inline constexpr auto pan          = "pan";
inline constexpr auto gain         = "gain";
inline constexpr auto decayOn       = "decayOn";
inline constexpr auto decayShortest = "decayShortest";
inline constexpr auto decayLongest  = "decayLongest";
inline constexpr auto decayAmount   = "decayAmount";

// Version hints: 1 = the first set, 2 = start range (added after projects existed).
inline constexpr int version = 1;
inline constexpr int versionStartRange = 2;

// Bites: regions of the sample, named after the white keys that play them.
inline constexpr int numBites = 7;
inline constexpr std::array<const char*, numBites> biteNames { "C", "D", "E", "F", "G", "A", "B" };

// What each bite has of its own. Start range came later, so hosts list it after all the
// other bite settings (see createLayout).
enum class BiteField { start, end, fadeIn, fadeInCurve, fadeOut, fadeOutCurve, gain, tune, startRange };
inline constexpr int numBiteFields = 9;

// Parameter ID of one setting of one bite, such as "biteCStart". From a table, because
// the editor asks for these often while drawing.
inline const juce::String& biteId (int bite, BiteField field)
{
    static const auto ids = []
    {
        constexpr std::array<const char*, numBiteFields> suffixes { "Start", "End", "FadeIn", "FadeInCurve",
                                                                    "FadeOut", "FadeOutCurve", "Gain", "Tune",
                                                                    "StartRange" };
        std::array<std::array<juce::String, numBiteFields>, numBites> table;
        for (size_t b = 0; b < table.size(); ++b)
            for (size_t f = 0; f < suffixes.size(); ++f)
                table[b][f] = juce::String ("bite") + biteNames[b] + suffixes[f];
        return table;
    }();
    return ids[(size_t) bite][(size_t) field];
}

// The bite played by a note: white keys C to B in any octave, or -1 for black keys.
inline int biteForNote (int note) noexcept
{
    constexpr std::array<int, 12> map { 0, -1, 1, -1, 2, 3, -1, 4, -1, 5, -1, 6 };
    return map[(size_t) (note % 12)];
}

// A bite that has not been placed has its end at the very start of the sample.
// Not "start >= end": automation or a typed value may cross the markers for a while.
inline bool isBitePlaced (float endNorm) noexcept { return endNorm > 0.0f; }

inline constexpr float minDecayMs = 5.0f;
inline constexpr float maxDecayMs = 5000.0f;

enum class TriggerMode { oneShot = 0, gate = 1 };

// What the keys do: play bite C at the pitch of the key, play bite C always at the same
// pitch, or play a different bite on each white key.
enum class KeysMode { pitch = 0, fixed = 1, bites = 2 };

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

    // Global settings first, then the bites
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { keys, version }, "Keys",
                                                        StringArray { "Pitch", "Fixed", "Bites" }, 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { rootNote, version }, "Root Note", 0, 127, 60,
                    AudioParameterIntAttributes().withStringFromValueFunction (
                        [] (int v, int) { return MidiMessage::getMidiNoteName (v, true, true, 3); })));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { coarse, version }, "Coarse", -48, 48, 0,
                                                     AudioParameterIntAttributes().withLabel ("st")));
    addFloat (fine, "Fine", { -100.0f, 100.0f }, 0.0f, [] (float v, int) { return String (v, 1) + " ct"; });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { trigger, version }, "Trigger",
                                                        StringArray { "One-shot", "Gate" }, 0));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { voices, version }, "Voices", 1, 8, 1));
    NormalisableRange<float> relRange { 1.0f, 5000.0f };
    relRange.setSkewForCentre (100.0f);
    addFloat (release, "Release", relRange, 20.0f, ms);

    addFloat (velocity, "Velocity", { 0.0f, 1.0f }, 1.0f, pct);
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { pan, version }, "Pan", NormalisableRange<float> { -1.0f, 1.0f }, 0.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return panToText (v); })
            .withValueFromStringFunction (panFromText)));
    addFloat (gain, "Gain", { -48.0f, 12.0f }, 0.0f, [] (float v, int) { return String (v, 1) + " dB"; });

    // Decay runs from note-on in real time, so it keeps its length whatever the pitch.
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { decayOn, version }, "Decay On", false));
    addFloat (decayShortest, "Decay Shortest", decayRange(), 20.0f, ms);
    addFloat (decayLongest,  "Decay Longest",  decayRange(), 300.0f, ms);
    addFloat (decayAmount,   "Decay Amount",   { 0.0f, 1.0f }, 1.0f, pct);

    // Fades are measured in source-sample time, so they stay glued to the waveform
    // whatever the playback pitch.
    NormalisableRange<float> fadeRange { 0.0f, 5000.0f };
    fadeRange.setSkewForCentre (100.0f);

    for (int bite = 0; bite < numBites; ++bite)
    {
        auto add = [&] (BiteField field, const char* name, NormalisableRange<float> range, float def,
                        std::function<String (float, int)> toText)
        {
            addFloat (biteId (bite, field).toRawUTF8(), (String (biteNames[(size_t) bite]) + " " + name).toRawUTF8(),
                      range, def, std::move (toText));
        };

        // Positions are normalised to the whole sample (0 = first frame, 1 = last).
        // Continuous range (no interval) so automation is not quantised.
        // Bite C starts as the whole sample, the others are not placed yet.
        add (BiteField::start, "Start", { 0.0f, 1.0f }, 0.0f, pct);
        add (BiteField::end,   "End",   { 0.0f, 1.0f }, bite == 0 ? 1.0f : 0.0f, pct);

        // Curves: 0 = linear, positive = gentle start and steep finish, negative = the opposite
        add (BiteField::fadeIn,       "Fade In",        fadeRange, 0.0f, ms);
        add (BiteField::fadeInCurve,  "Fade In Curve",  { -1.0f, 1.0f }, 0.0f, bipolar);
        add (BiteField::fadeOut,      "Fade Out",       fadeRange, 0.0f, ms);
        add (BiteField::fadeOutCurve, "Fade Out Curve", { -1.0f, 1.0f }, 0.0f, bipolar);

        // Only used when the keys play bites
        add (BiteField::gain, "Gain", { -24.0f, 24.0f }, 0.0f, [] (float v, int) { return String (v, 1) + " dB"; });
        add (BiteField::tune, "Tune", { -24.0f, 24.0f }, 0.0f, [] (float v, int) { return String (v, 2) + " st"; });
    }

    // Added in version 2, after everything else, so the order of the older parameters
    // stays as it was. Each note starts somewhere between start and start + range, at
    // random. A length normalised to the whole sample like start and end, so it moves
    // with the bite and keeps its place on the waveform when the bite is moved.
    for (int bite = 0; bite < numBites; ++bite)
        addFloat (biteId (bite, BiteField::startRange).toRawUTF8(),
                  (String (biteNames[(size_t) bite]) + " Start Range").toRawUTF8(),
                  { 0.0f, 1.0f }, 0.0f, pct, versionStartRange);

    return layout;
}
} // namespace chomp::param
