#pragma once

#include <juce_graphics/juce_graphics.h>

// Every colour the editor draws with. Change the look here, not in the components.
// Forest green belongs to the sample and its controls, sand to the decay, grey to
// whatever is switched off or not heard. The greys lean slightly green. Red is only for clipping.
namespace colours
{
inline const juce::Colour window   { 0xff222624 };
inline const juce::Colour panel    { 0xff2c312e };
inline const juce::Colour field    { 0xff151917 }; // waveform, boxes, inactive buttons
inline const juce::Colour track    { 0xff48504b }; // unlit part of a knob
inline const juce::Colour text     { 0xffe2e2e2 };
inline const juce::Colour textDim  { 0xffa5aea8 }; // captions
inline const juce::Colour accent   { 0xff4fae46 }; // a little lighter than the wave, so dark text on it reads
inline const juce::Colour onAccent { 0xff151917 }; // text on accent or decay
inline const juce::Colour wave     { 0xff3b9532 };
inline const juce::Colour waveOff  { 0xff3d4a3f }; // parts of the sample that are not heard
inline const juce::Colour marker   { 0xfff4f0e4 }; // start, end and fades
inline const juce::Colour decay    { 0xffe0c595 };
inline const juce::Colour playhead { 0xffffffff };
inline const juce::Colour clip     { 0xffff5a4a };
} // namespace colours
