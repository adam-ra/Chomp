#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#include "Parameters.h"
#include "SampleData.h"
#include "SamplerEngine.h"

class ChompProcessor final : public juce::AudioProcessor,
                             private juce::Timer
{
public:
    ChompProcessor();
    ~ChompProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // --- message-thread API for the editor --------------------------------
    bool loadSampleFromFile (const juce::File& file);
    SampleData::Ptr getSample() const;
    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }

    // The bite being edited. Not a parameter, but saved with the project.
    int getSelectedBite() const;
    void setSelectedBite (int bite);

    double getPlayheadPosition() const noexcept { return engine.getDisplayPosition(); }
    juce::uint32 getSoundingBites() const noexcept { return engine.getSoundingBites(); }
    float takeOutputPeak() noexcept { return engine.takePeak(); }
    juce::AudioFormatManager& getFormatManager() noexcept { return formatManager; }

private:
    void timerCallback() override;
    void setSample (SampleData::Ptr newSample);
    EngineParams readParams() const noexcept;

    juce::AudioProcessorValueTreeState apvts;

    struct RawParams
    {
        std::atomic<float>* coarse = nullptr;
        std::atomic<float>* fine = nullptr;
        std::atomic<float>* gain = nullptr;
        std::atomic<float>* velocity = nullptr;
        std::atomic<float>* voices = nullptr;
        std::atomic<float>* trigger = nullptr;
        std::atomic<float>* release = nullptr;
        std::atomic<float>* keys = nullptr;
        std::atomic<float>* rootNote = nullptr;
        std::atomic<float>* decayOn = nullptr;
        std::atomic<float>* decayShortest = nullptr;
        std::atomic<float>* decayLongest = nullptr;
        std::atomic<float>* decayAmount = nullptr;
        std::atomic<float>* pan = nullptr;

        // Indexed by bite, then by chomp::param::BiteField
        std::array<std::array<std::atomic<float>*, chomp::param::numBiteFields>, chomp::param::numBites> bites {};
    } raw;

    SamplerEngine engine;
    juce::AudioFormatManager formatManager;

    // Sample hand-over between threads (see SampleData.h).
    juce::SpinLock sampleLock;
    SampleData::Ptr currentSample;              // guarded by sampleLock
    SampleData::Ptr audioThreadSample;          // audio thread only
    juce::ReferenceCountedArray<SampleData> samplePool; // message thread only

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChompProcessor)
};
