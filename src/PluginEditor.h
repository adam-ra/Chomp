#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "DecayStrip.h"
#include "PluginProcessor.h"
#include "WaveformView.h"

class ChompEditor final : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer
{
public:
    explicit ChompEditor (ChompProcessor&);
    ~ChompEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void openFileChooser();

    struct Knob
    {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    Knob& addKnob (const char* paramId, const juce::String& title);

    ChompProcessor& processor;
    WaveformView waveform;
    DecayStrip decayStrip;

    juce::TextButton loadButton { "Load" };
    juce::Label sampleLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    std::vector<std::unique_ptr<Knob>> knobs; // order = layout order
    juce::ComboBox triggerBox;
    juce::ToggleButton keyTrackButton { "Key track" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> triggerAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> keyTrackAttachment;

    bool dragHover = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChompEditor)
};
