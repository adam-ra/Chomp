#include "PluginEditor.h"

#include "Palette.h"
#include "Parameters.h"

namespace
{
constexpr int knobsPerRow = 7;
constexpr int knobWidth = 84;
constexpr int knobHeight = 96;
constexpr int margin = 10;
constexpr int decayHeight = 44;
constexpr int decayGap = 4; // keeps the strip visually attached to the waveform
} // namespace

ChompEditor::ChompEditor (ChompProcessor& p)
    : AudioProcessorEditor (&p), processor (p), waveform (p), decayStrip (p.getState())
{
    using namespace chomp::param;

    addAndMakeVisible (waveform);
    addAndMakeVisible (decayStrip);

    addAndMakeVisible (loadButton);
    loadButton.onClick = [this] { openFileChooser(); };

    sampleLabel.setJustificationType (juce::Justification::centredLeft);
    sampleLabel.setColour (juce::Label::textColourId, colours::text);
    addAndMakeVisible (sampleLabel);

    // Row 1: what you carve. Row 2: how it plays.
    addKnob (start, "Start");
    addKnob (end, "End");
    addKnob (fadeIn, "Fade in");
    addKnob (fadeInCurve, "In curve");
    addKnob (fadeOut, "Fade out");
    addKnob (fadeOutCurve, "Out curve");
    addKnob (gain, "Gain");

    addKnob (coarse, "Coarse");
    addKnob (fine, "Fine");
    addKnob (velocity, "Velocity");
    addKnob (voices, "Voices");
    addKnob (release, "Release");
    addKnob (rootNote, "Root");

    triggerBox.addItemList ({ "One-shot", "Gate" }, 1);
    addAndMakeVisible (triggerBox);
    triggerAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (
        processor.getState(), trigger, triggerBox);

    addAndMakeVisible (keyTrackButton);
    keyTrackAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.getState(), keyTrack, keyTrackButton);

    setResizable (true, true);
    setResizeLimits (2 * margin + knobsPerRow * knobWidth, 468, 2400, 1400);
    setSize (2 * margin + knobsPerRow * knobWidth, 528);

    startTimerHz (30);
}

ChompEditor::~ChompEditor()
{
    stopTimer();
}

ChompEditor::Knob& ChompEditor::addKnob (const char* paramId, const juce::String& title)
{
    auto k = std::make_unique<Knob>();
    k->slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobWidth - 8, 18);
    k->label.setText (title, juce::dontSendNotification);
    k->label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k->slider);
    addAndMakeVisible (k->label);
    k->attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.getState(), paramId, k->slider);
    knobs.push_back (std::move (k));
    return *knobs.back();
}

void ChompEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::window);

    if (dragHover)
    {
        g.setColour (colours::region);
        g.drawRect (waveform.getBounds().expanded (2), 2);
    }
}

void ChompEditor::resized()
{
    auto area = getLocalBounds().reduced (margin);

    auto top = area.removeFromTop (28);
    loadButton.setBounds (top.removeFromLeft (70));
    top.removeFromLeft (8);
    keyTrackButton.setBounds (top.removeFromRight (100));
    top.removeFromRight (8);
    triggerBox.setBounds (top.removeFromRight (110));
    top.removeFromRight (8);
    sampleLabel.setBounds (top);

    area.removeFromTop (margin);
    auto knobArea = area.removeFromBottom (knobHeight * 2);
    area.removeFromBottom (margin);
    decayStrip.setBounds (area.removeFromBottom (decayHeight));
    area.removeFromBottom (decayGap);
    waveform.setBounds (area);

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const auto row = (int) i / knobsPerRow;
        const auto col = (int) i % knobsPerRow;
        const auto cellW = knobArea.getWidth() / knobsPerRow;
        juce::Rectangle<int> cell (knobArea.getX() + col * cellW, knobArea.getY() + row * knobHeight, cellW, knobHeight);
        knobs[i]->label.setBounds (cell.removeFromTop (16));
        knobs[i]->slider.setBounds (cell);
    }
}

bool ChompEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1
        && processor.getFormatManager().findFormatForFileExtension (juce::File (files[0]).getFileExtension()) != nullptr;
}

void ChompEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    dragHover = true;
    repaint();
}

void ChompEditor::fileDragExit (const juce::StringArray&)
{
    dragHover = false;
    repaint();
}

void ChompEditor::filesDropped (const juce::StringArray& files, int, int)
{
    dragHover = false;
    if (! files.isEmpty())
        processor.loadSampleFromFile (juce::File (files[0]));
    repaint();
}

void ChompEditor::openFileChooser()
{
    chooser = std::make_unique<juce::FileChooser> ("Load a sample", juce::File(),
                                                   processor.getFormatManager().getWildcardForAllFormats());
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              if (const auto f = fc.getResult(); f.existsAsFile())
                                  processor.loadSampleFromFile (f);
                          });
}

void ChompEditor::timerCallback()
{
    const auto sample = processor.getSample();
    sampleLabel.setText (sample != nullptr ? sample->name : juce::String ("No sample"), juce::dontSendNotification);
    waveform.repaint(); // follows automation and the playhead
    decayStrip.repaint();
}
