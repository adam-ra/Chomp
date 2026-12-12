#pragma once

#include <juce_graphics/juce_graphics.h>

// Every colour the editor draws with. Change the look here, not in the components.
namespace colours
{
inline const juce::Colour window     { 0xff1e2125 };
inline const juce::Colour background { 0xff15171a }; // waveform and strip
inline const juce::Colour track      { 0xff3a4047 };
inline const juce::Colour wave       { 0xff8fb3c9 };
inline const juce::Colour region     { 0xffe8a33d };
inline const juce::Colour fade       { 0xffe86a3d };
inline const juce::Colour decay      { 0xff5cc8a8 };
inline const juce::Colour playhead   { 0xffffffff };
inline const juce::Colour text       { 0xff9aa3ab };
} // namespace colours
