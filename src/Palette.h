#pragma once

#include <juce_graphics/juce_graphics.h>

// Every colour the editor draws with. Change the look here, not in the components.
// Canary belongs to the sample and its controls, green to the decay, grey to whatever
// is switched off or not heard. Red is only for clipping.
namespace colours
{
inline const juce::Colour window   { 0xff2a2a2a };
inline const juce::Colour panel    { 0xff343434 };
inline const juce::Colour field    { 0xff1c1c1c }; // waveform, boxes, inactive buttons
inline const juce::Colour track    { 0xff505050 }; // unlit part of a knob
inline const juce::Colour text     { 0xffe2e2e2 };
inline const juce::Colour textDim  { 0xffacacac }; // captions
inline const juce::Colour accent   { 0xffffc53a };
inline const juce::Colour onAccent { 0xff1c1c1c }; // text on accent or decay
inline const juce::Colour wave     { 0xffffc53a };
inline const juce::Colour waveOff  { 0xff5a564c }; // parts of the sample that are not heard
inline const juce::Colour marker   { 0xfff4f0e4 }; // start, end and fades
inline const juce::Colour decay    { 0xff5fb855 };
inline const juce::Colour playhead { 0xffffffff };
inline const juce::Colour clip     { 0xffff5a4a };
} // namespace colours
