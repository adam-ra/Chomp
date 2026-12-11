#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>

// An immutable loaded sample. Created on the message thread, shared with the
// audio thread by reference count. The processor keeps every instance in a pool
// and frees it on the message thread once nothing else holds it, so the audio
// thread never performs the final release (no deallocation in processBlock).
struct SampleData final : juce::ReferenceCountedObject
{
    using Ptr = juce::ReferenceCountedObjectPtr<SampleData>;

    juce::AudioBuffer<float> audio; // 1 or 2 channels
    double sampleRate = 44100.0;
    juce::String name;
    juce::String sourcePath;

    // Min/max overview for drawing, one pair per peakBlockSize frames (channels mixed).
    static constexpr int peakBlockSize = 256;
    std::vector<float> peakMin, peakMax;

    int getLength() const noexcept { return audio.getNumSamples(); }
    double getLengthSeconds() const noexcept { return getLength() / sampleRate; }

    // Loading / persistence. All of these allocate: message thread only.
    static Ptr fromReader (juce::AudioFormatReader& reader, const juce::String& name, const juce::String& path);
    static Ptr fromFile (juce::AudioFormatManager& formats, const juce::File& file);
    static Ptr fromFlacBlock (const juce::MemoryBlock& block, const juce::String& name, const juce::String& path);
    juce::MemoryBlock toFlacBlock() const;

private:
    void computePeaks();
};
