#pragma once

#include <juce_audio_basics/juce_audio_basics.h>

#include <functional>

#include "Parameters.h"

// How the editor writes values and reads typed ones back. Separate from the texts in
// Parameters.h, which are what hosts show (only pan is the same in both).
namespace valuetext
{
struct Format
{
    std::function<juce::String (double)> toText;
    std::function<double (const juce::String&)> fromText;
};

inline juce::String time (double ms)
{
    if (ms >= 1000.0)
        return juce::String (ms / 1000.0, 2) + " s";
    // juce::String (value, 0) means "as many decimals as needed", hence the rounding
    return (ms < 10.0 ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
}

inline juce::String withSign (double v, int decimals, const juce::String& unit)
{
    const auto scale = std::pow (10.0, decimals);
    const auto rounded = std::round (v * scale) / scale + 0.0; // + 0.0 turns -0 into 0
    const auto number = decimals > 0 ? juce::String (rounded, decimals) : juce::String (juce::roundToInt (rounded));
    return (rounded > 0.0 ? "+" : "") + number + unit;
}

inline Format milliseconds()
{
    // "1.5 s" is in seconds; a bare number or "ms" is in milliseconds
    return { time, [] (const juce::String& t)
             {
                 const auto seconds = t.containsIgnoreCase ("s") && ! t.containsIgnoreCase ("ms");
                 return t.getDoubleValue() * (seconds ? 1000.0 : 1.0);
             } };
}

// A length normalised to the sample, shown as time. As a percentage when there is no sample.
inline Format sampleTime (std::function<double()> sampleLengthMs)
{
    return { [sampleLengthMs] (double v)
             {
                 const auto lengthMs = sampleLengthMs();
                 return lengthMs > 0.0 ? time (v * lengthMs) : juce::String (v * 100.0, 1) + " %";
             },
             [sampleLengthMs] (const juce::String& t)
             {
                 const auto lengthMs = sampleLengthMs();
                 if (lengthMs <= 0.0 || t.contains ("%"))
                     return t.getDoubleValue() / 100.0;
                 const auto seconds = t.containsIgnoreCase ("s") && ! t.containsIgnoreCase ("ms");
                 return t.getDoubleValue() * (seconds ? 1000.0 : 1.0) / lengthMs;
             } };
}

inline Format percent (int decimals)
{
    return { [decimals] (double v)
             {
                 return (decimals > 0 ? juce::String (v * 100.0, decimals) : juce::String (juce::roundToInt (v * 100.0)))
                      + " %";
             },
             [] (const juce::String& t) { return t.getDoubleValue() / 100.0; } };
}

inline Format signedNumber (int decimals, const juce::String& unit = {})
{
    return { [decimals, unit] (double v) { return withSign (v, decimals, unit); },
             [] (const juce::String& t) { return t.trim().trimCharactersAtStart ("+").getDoubleValue(); } };
}

inline Format integer()
{
    return { [] (double v) { return juce::String (juce::roundToInt (v)); },
             [] (const juce::String& t) { return (double) t.getIntValue(); } };
}

inline Format pan()
{
    return { [] (double v) { return chomp::param::panToText ((float) v); },
             [] (const juce::String& t) { return (double) chomp::param::panFromText (t); } };
}

// Middle C (60) is C3. Accepts a name, such as "F#2" or "Bb1", or a MIDI note number.
inline Format note()
{
    return { [] (double v) { return juce::MidiMessage::getMidiNoteName (juce::roundToInt (v), true, true, 3); },
             [] (const juce::String& typed)
             {
                 const auto t = typed.trim().toLowerCase();
                 const auto letter = juce::String ("c d ef g a b").indexOfChar (t[0]);
                 if (t.isEmpty() || t[0] == ' ' || letter < 0)
                     return (double) t.getIntValue();

                 const auto accidental = t[1] == '#' ? 1 : t[1] == 'b' ? -1 : 0;
                 const auto octave = t.substring (accidental != 0 ? 2 : 1).getIntValue();
                 return (double) ((octave + 2) * 12 + letter + accidental);
             } };
}
} // namespace valuetext
