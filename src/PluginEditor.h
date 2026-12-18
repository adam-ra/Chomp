#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "BiteTabs.h"
#include "ChompLookAndFeel.h"
#include "DecayStrip.h"
#include "PluginProcessor.h"
#include "ValueField.h"
#include "WaveformView.h"

class ChompEditor final : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer
{
public:
    explicit ChompEditor (ChompProcessor&);
    ~ChompEditor() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    struct Knob
    {
        explicit Knob (int dialSize) : size (dialSize) {}

        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        const int size; // diameter of the dial
        std::unique_ptr<SliderAttachment> attachment;
    };

    struct Field
    {
        Field (const juce::String& caption, ValueField::Look look) : slider (caption, look) {}

        ValueField slider;
        std::unique_ptr<SliderAttachment> attachment;
    };

    // The artist's name in the header: brighter and underlined under the mouse
    struct ArtistLink final : juce::HyperlinkButton
    {
        ArtistLink();
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
    };

    void timerCallback() override;
    void openFileChooser();
    void updateClipIndicator();
    void updateBites();          // follows the keys mode, the selected bite and what is sounding
    void attachBite (int bite);  // points the fields under the waveform at a bite
    void clearBite (int bite);
    void setUp (Knob&, const char* paramId, const juce::String& title, valuetext::Format);
    void setUp (Field&, const juce::String& paramId, const juce::String& title, valuetext::Format);
    void attach (juce::Slider&, std::unique_ptr<SliderAttachment>&, const juce::String& paramId, valuetext::Format);

    ChompLookAndFeel lookAndFeel; // first, so it outlives the components using it
    ChompProcessor& processor;
    BiteTabs biteTabs;
    WaveformView waveform;
    DecayStrip decayStrip;
    juce::TextButton loadButton { "Load" };
    ArtistLink artistLink;
    juce::TooltipWindow tooltipWindow { this }; // a child, so it stays inside the plugin window
    std::unique_ptr<juce::FileChooser> chooser;

    // Under the waveform: numbers for the handles drawn on it
    using Look = ValueField::Look;
    Field startField { "Start", Look::plainLeft }, startRangeField { "Range", Look::plainLeft }, fadeInField { "Fade in", Look::plainLeft },
          inCurveField { "Curve", Look::plainLeft }, outCurveField { "Curve", Look::plainRight },
          biteGainField { "Gain", Look::plainLeft }, biteTuneField { "Tune", Look::plainLeft },
          fadeOutField { "Fade out", Look::plainRight }, endField { "End", Look::plainRight };

    static constexpr int largeDial = 52, smallDial = 36;
    Knob coarseKnob { largeDial }, fineKnob { smallDial }, releaseKnob { smallDial }, velocityKnob { smallDial },
         panKnob { smallDial }, gainKnob { largeDial };
    Field rootField { "Root", Look::boxed }, voicesField { "Voices", Look::boxed };

    int attachedBite = -1;
    bool bitesMode = false;

    std::array<juce::TextButton, 3> keysButtons; // in the order of chomp::param::KeysMode
    std::unique_ptr<juce::ParameterAttachment> keysAttachment;
    juce::TextButton oneShotButton { "One-shot" }, gateButton { "Gate" };
    std::unique_ptr<juce::ParameterAttachment> triggerAttachment;

    juce::String sampleName, sampleLength; // as shown in the header
    juce::Rectangle<int> header, readouts, pitchPanel, playbackPanel, levelPanel;
    bool dragHover = false;

    // Clip indicator in the level panel: the highest overshoot, kept for a while
    juce::String clipText; // empty = off
    float clipPeak = 0.0f; // linear
    juce::uint32 lastClipTime = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChompEditor)
};
