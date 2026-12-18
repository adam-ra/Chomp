#include "PluginEditor.h"

#include "Palette.h"
#include "Parameters.h"

namespace
{
constexpr int margin = 10;
constexpr int gap = 6; // between panels
constexpr int headerHeight = 40;
constexpr int tabsHeight = 24;
constexpr int readoutHeight = 28;
constexpr int decayHeight = 44;
constexpr int panelHeight = 124;
constexpr int rowHeight = 24; // buttons and boxed fields
constexpr int knobWidth = 62;
constexpr int captionHeight = 14;
constexpr int valueHeight = 16;
constexpr int titleWidth = 68;
constexpr int artistWidth = 60;
constexpr int loadWidth = 52;
constexpr juce::uint32 clipHoldMs = 3000; // how long the clip indicator stays on
} // namespace

ChompEditor::ArtistLink::ArtistLink()
    : HyperlinkButton (juce::String::fromUTF8 ("Adam R\xc3\xa5"), juce::URL ("https://adamra.bandcamp.com/"))
{
    setFont (ChompLookAndFeel::font (12.0f), false, juce::Justification::centredRight);
    setTooltip ("Open adamra.bandcamp.com");
    // Otherwise the space bar would open the page again after a click
    setMouseClickGrabsKeyboardFocus (false);
}

void ChompEditor::ArtistLink::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    auto font = ChompLookAndFeel::font (12.0f);
    font.setUnderline (highlighted || down);
    g.setFont (font);
    g.setColour (highlighted || down ? colours::text : colours::textDim);
    g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centredRight);
}

ChompEditor::ChompEditor (ChompProcessor& p)
    : AudioProcessorEditor (&p), processor (p), waveform (p), decayStrip (p.getState())
{
    namespace id = chomp::param;
    setLookAndFeel (&lookAndFeel);

    biteTabs.onClick = [this] (int bite)
    {
        processor.setSelectedBite (bite);
        if (! id::isBitePlaced (processor.getState().getRawParameterValue (id::biteId (bite, id::BiteField::end))->load()))
            waveform.placeBite (bite);
        updateBites();
    };
    biteTabs.onClear = [this] (int bite) { clearBite (bite); };
    waveform.onSelectBite = [this] (int bite) { processor.setSelectedBite (bite); };
    addChildComponent (biteTabs);
    addAndMakeVisible (waveform);
    addAndMakeVisible (decayStrip);

    loadButton.setColour (juce::TextButton::buttonColourId, colours::panel);
    loadButton.setColour (juce::TextButton::textColourOffId, colours::text);
    loadButton.onClick = [this] { openFileChooser(); };
    addAndMakeVisible (loadButton);
    addAndMakeVisible (artistLink);

    setUp (coarseKnob, id::coarse, "Coarse", valuetext::signedNumber (0, " st"));
    setUp (fineKnob, id::fine, "Fine", valuetext::signedNumber (0, " ct"));
    setUp (rootField, id::rootNote, "Root note", valuetext::note());
    setUp (voicesField, id::voices, "Voices", valuetext::integer());
    voicesField.slider.setMouseDragSensitivity (150); // only eight steps
    setUp (releaseKnob, id::release, "Release", valuetext::milliseconds());
    setUp (velocityKnob, id::velocity, "Velocity", valuetext::percent (0));
    setUp (panKnob, id::pan, "Pan", valuetext::pan());
    setUp (gainKnob, id::gain, "Gain", valuetext::signedNumber (1, " dB"));

    // Both are latched at note-on, which is not obvious when nothing changes mid-note
    panKnob.slider.setTooltip ("Applies from the next note");

    const std::array<std::pair<const char*, const char*>, 3> keysTexts {
        std::pair { "Pitch", "Each key plays bite C at its own pitch" },
        std::pair { "Fixed", "Every key plays bite C at the same pitch" },
        std::pair { "Bites", "The white keys C to B play separate bites, in any octave" }
    };
    for (size_t i = 0; i < keysButtons.size(); ++i)
    {
        auto& button = keysButtons[i];
        button.setButtonText (keysTexts[i].first);
        button.setTooltip (keysTexts[i].second);
        button.onClick = [this, i] { keysAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (button);
    }
    keysAttachment = std::make_unique<juce::ParameterAttachment> (
        *processor.getState().getParameter (id::keys),
        [this] (float value)
        {
            const auto mode = juce::roundToInt (value);
            for (size_t i = 0; i < keysButtons.size(); ++i)
                keysButtons[i].setToggleState ((int) i == mode, juce::dontSendNotification);
            // The root note only matters when keys change the pitch: dimmed, but still editable
            rootField.slider.setAlpha (mode == (int) id::KeysMode::pitch ? 1.0f : 0.45f);
        });
    keysAttachment->sendInitialUpdate();

    addAndMakeVisible (oneShotButton);
    addAndMakeVisible (gateButton);
    triggerAttachment = std::make_unique<juce::ParameterAttachment> (
        *processor.getState().getParameter (id::trigger),
        [this] (float value)
        {
            const auto gate = juce::roundToInt (value) == (int) id::TriggerMode::gate;
            oneShotButton.setToggleState (! gate, juce::dontSendNotification);
            gateButton.setToggleState (gate, juce::dontSendNotification);
            // Release does nothing in one-shot mode: dimmed, but still editable
            releaseKnob.slider.setAlpha (gate ? 1.0f : 0.45f);
            releaseKnob.label.setAlpha (gate ? 1.0f : 0.45f);
        });
    oneShotButton.onClick = [this] { triggerAttachment->setValueAsCompleteGesture ((float) id::TriggerMode::oneShot); };
    gateButton.onClick = [this] { triggerAttachment->setValueAsCompleteGesture ((float) id::TriggerMode::gate); };
    triggerAttachment->sendInitialUpdate();

    updateBites();

    setResizable (true, true);
    setResizeLimits (840, 420, 2400, 1400); // the readouts row needs 840 in bites mode
    setSize (860, 470);

    processor.takeOutputPeak(); // forget what happened while the editor was closed
    startTimerHz (30);
}

ChompEditor::~ChompEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ChompEditor::attach (juce::Slider& slider, std::unique_ptr<SliderAttachment>& attachment, const juce::String& paramId,
                          valuetext::Format format)
{
    // The old one has to go first: it would write the new value to its own parameter
    attachment.reset();
    attachment = std::make_unique<SliderAttachment> (processor.getState(), paramId, slider);
    // After the attachment, which installs the host's texts
    slider.textFromValueFunction = std::move (format.toText);
    slider.valueFromTextFunction = std::move (format.fromText);
    slider.updateText();
}

void ChompEditor::setUp (Knob& k, const char* paramId, const juce::String& title, valuetext::Format format)
{
    k.slider.setTitle (title);
    addAndMakeVisible (k.slider); // first, so the text box is created with our look and feel
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobWidth, valueHeight);
    k.slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    k.label.setText (title, juce::dontSendNotification);
    k.label.setFont (ChompLookAndFeel::font (11.0f));
    k.label.setBorderSize ({});
    k.label.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (k.label);
    attach (k.slider, k.attachment, paramId, std::move (format));
}

void ChompEditor::setUp (Field& f, const juce::String& paramId, const juce::String& title, valuetext::Format format)
{
    f.slider.setTitle (title);
    addAndMakeVisible (f.slider);
    attach (f.slider, f.attachment, paramId, std::move (format));
}

void ChompEditor::attachBite (int bite)
{
    using chomp::param::BiteField;
    auto set = [&] (Field& f, BiteField field, const juce::String& title, valuetext::Format format)
    {
        setUp (f, chomp::param::biteId (bite, field), title, std::move (format));
    };
    set (startField, BiteField::start, "Start", valuetext::percent (1));
    set (startRangeField, BiteField::startRange, "Start range", valuetext::sampleTime ([this]
    {
        const auto sample = processor.getSample();
        return sample != nullptr ? sample->getLengthSeconds() * 1000.0 : 0.0;
    }));
    set (fadeInField, BiteField::fadeIn, "Fade in", valuetext::milliseconds());
    set (inCurveField, BiteField::fadeInCurve, "Fade in curve", valuetext::signedNumber (2));
    set (biteGainField, BiteField::gain, "Bite gain", valuetext::signedNumber (1, " dB"));
    set (biteTuneField, BiteField::tune, "Bite tune", valuetext::signedNumber (2, " st"));
    set (outCurveField, BiteField::fadeOutCurve, "Fade out curve", valuetext::signedNumber (2));
    set (fadeOutField, BiteField::fadeOut, "Fade out", valuetext::milliseconds());
    set (endField, BiteField::end, "End", valuetext::percent (1));

    // The default of the other bites means "not placed", which is not what a reset is for
    endField.slider.setDoubleClickReturnValue (true, 1.0);
    // Latched at note-on, which is not obvious when nothing changes mid-note
    startField.slider.setTooltip ("Applies from the next note");
    startRangeField.slider.setTooltip ("Each note starts somewhere between the start and this much later, "
                                       "at random. Applies from the next note");
    attachedBite = bite;
}

void ChompEditor::updateBites()
{
    using namespace chomp::param;
    auto value = [this] (const juce::String& id) { return processor.getState().getRawParameterValue (id)->load(); };

    const auto inBites = juce::roundToInt (value (keys)) == (int) KeysMode::bites;
    const auto bite = inBites ? processor.getSelectedBite() : 0; // the other modes play bite C
    const auto modeChanged = inBites != bitesMode;

    // Not in the middle of a drag: it belongs to the bite it started on
    if ((bite != attachedBite || modeChanged) && ! isMouseButtonDown (true))
    {
        if (bite != attachedBite)
            attachBite (bite);
        waveform.setBite (bite, inBites);
        bitesMode = inBites;
        biteTabs.setVisible (inBites);
        biteGainField.slider.setVisible (inBites);
        biteTuneField.slider.setVisible (inBites);
        if (modeChanged)
            resized();
    }

    if (inBites)
    {
        juce::uint32 placed = 0;
        for (int i = 0; i < numBites; ++i)
            placed |= isBitePlaced (value (biteId (i, BiteField::end))) ? 1u << i : 0u;
        biteTabs.update (bite, placed, processor.getSoundingBites());
    }
}

void ChompEditor::clearBite (int bite)
{
    using namespace chomp::param;
    for (int field = 0; field < numBiteFields; ++field)
    {
        auto* p = processor.getState().getParameter (biteId (bite, (BiteField) field));
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->getDefaultValue());
        p->endChangeGesture();
    }
}

void ChompEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::window);

    auto top = header;
    g.setColour (colours::accent);
    g.setFont (ChompLookAndFeel::font (18.0f, true));
    g.drawText ("Chomp", top.removeFromLeft (titleWidth), juce::Justification::centredLeft);

    g.setFont (ChompLookAndFeel::font (12.0f));
    top.removeFromRight (artistWidth); // the link

    // Sample name, shortened if needed, and its length right after it
    top.removeFromLeft (loadWidth + 12);
    const auto font = g.getCurrentFont();
    const auto lengthWidth = sampleLength.isEmpty() ? 0 : 64;
    const auto nameWidth = juce::jmin (top.getWidth() - lengthWidth,
                                       juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, sampleName)) + 2);
    g.setColour (sampleLength.isEmpty() ? colours::textDim : colours::text);
    g.drawText (sampleName, top.removeFromLeft (nameWidth), juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.drawText (sampleLength, top.withTrimmedLeft (10), juce::Justification::centredLeft);

    g.setColour (colours::panel);
    g.fillRect (readouts);
    for (const auto& [area, title] : { std::pair { pitchPanel, "Pitch" }, std::pair { playbackPanel, "Playback" },
                                       std::pair { levelPanel, "Level" } })
    {
        g.setColour (colours::panel);
        g.fillRect (area);
        g.setColour (colours::text);
        g.setFont (ChompLookAndFeel::font (11.0f, true));
        g.drawText (title, area.reduced (10, 8).removeFromTop (14), juce::Justification::centredLeft);
    }

    g.setColour (colours::clip);
    g.drawText (clipText, levelPanel.reduced (10, 8).removeFromTop (14), juce::Justification::centredRight);
}

void ChompEditor::paintOverChildren (juce::Graphics& g)
{
    if (dragHover)
    {
        g.setColour (colours::accent);
        g.drawRect (waveform.getBounds(), 2);
    }
}

void ChompEditor::resized()
{
    auto area = getLocalBounds().withTrimmedLeft (margin).withTrimmedRight (margin).withTrimmedBottom (margin);

    header = area.removeFromTop (headerHeight);
    if (bitesMode)
    {
        biteTabs.setBounds (area.removeFromTop (tabsHeight));
        area.removeFromTop (2);
    }
    loadButton.setBounds (header.withTrimmedLeft (titleWidth).withWidth (loadWidth).withSizeKeepingCentre (loadWidth, rowHeight));

    artistLink.changeWidthToFitText(); // only the name itself is clickable
    artistLink.setBounds (header.withTrimmedLeft (header.getWidth() - artistLink.getWidth())
                              .withSizeKeepingCentre (artistLink.getWidth(), rowHeight));

    auto panels = area.removeFromBottom (panelHeight);
    area.removeFromBottom (gap);
    decayStrip.setBounds (area.removeFromBottom (decayHeight));
    area.removeFromBottom (gap);
    readouts = area.removeFromBottom (readoutHeight);
    waveform.setBounds (area);

    auto row = readouts.reduced (10, 2);
    startField.slider.setBounds (row.removeFromLeft (84));
    startRangeField.slider.setBounds (row.removeFromLeft (84));
    fadeInField.slider.setBounds (row.removeFromLeft (100));
    inCurveField.slider.setBounds (row.removeFromLeft (84));
    endField.slider.setBounds (row.removeFromRight (84));
    fadeOutField.slider.setBounds (row.removeFromRight (110));
    outCurveField.slider.setBounds (row.removeFromRight (90));
    // What is left in the middle belongs to the bite as a whole
    row = row.withSizeKeepingCentre (juce::jmin (row.getWidth(), 184), row.getHeight());
    biteGainField.slider.setBounds (row.removeFromLeft (row.getWidth() / 2));
    biteTuneField.slider.setBounds (row);

    // In proportion to what their controls need: these are the widths in the smallest window
    const auto unit = (panels.getWidth() - 2 * gap) / (284.0 + 224.0 + 210.0);
    pitchPanel = panels.removeFromLeft (juce::roundToInt (unit * 284.0));
    panels.removeFromLeft (gap);
    playbackPanel = panels.removeFromLeft (juce::roundToInt (unit * 224.0));
    panels.removeFromLeft (gap);
    levelPanel = panels;

    // All values in a row of knobs sit on one line, whatever the size of the dial
    auto place = [] (Knob& k, juce::Rectangle<int> cell)
    {
        cell = cell.removeFromBottom (captionHeight + 3 + k.size + valueHeight);
        k.label.setBounds (cell.removeFromTop (captionHeight));
        k.slider.setBounds (cell.withTrimmedTop (3));
    };
    // In a wide window the controls stay together on the left of their panel
    auto content = [] (juce::Rectangle<int> panel, int maxWidth)
    {
        panel = panel.reduced (10, 6);
        return panel.withWidth (juce::jmin (panel.getWidth(), maxWidth));
    };
    auto twoRows = [] (juce::Rectangle<int> column)
    {
        auto rows = column.withTrimmedTop (18).withSizeKeepingCentre (column.getWidth(), 2 * rowHeight + gap);
        return std::pair { rows.removeFromTop (rowHeight), rows.removeFromBottom (rowHeight) };
    };

    auto pitch = content (pitchPanel, 340);
    auto [keysRow, rootRow] = twoRows (pitch.removeFromRight (138));
    for (auto& button : keysButtons)
        button.setBounds (keysRow.removeFromLeft (138 / 3));
    rootField.slider.setBounds (rootRow);
    place (coarseKnob, pitch.removeFromLeft (knobWidth));
    place (fineKnob, pitch.withSizeKeepingCentre (knobWidth, pitch.getHeight()));

    auto playback = content (playbackPanel, 290);
    place (releaseKnob, playback.removeFromRight (knobWidth));
    auto [triggerRow, voicesRow] = twoRows (playback.removeFromLeft (136));
    oneShotButton.setBounds (triggerRow.removeFromLeft (triggerRow.getWidth() / 2));
    gateButton.setBounds (triggerRow);
    voicesField.slider.setBounds (voicesRow);

    auto level = content (levelPanel, 250);
    place (velocityKnob, level.removeFromLeft (knobWidth));
    place (gainKnob, level.removeFromRight (knobWidth));
    place (panKnob, level.withSizeKeepingCentre (knobWidth, level.getHeight()));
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

// Shows by how much the output went over 0 dBFS, so it is clear how far to turn it down.
// Stays on for clipHoldMs after the last overshoot.
void ChompEditor::updateClipIndicator()
{
    const auto now = juce::Time::getMillisecondCounter();
    const auto peak = processor.takeOutputPeak();

    if (juce::Decibels::gainToDecibels (peak) >= 0.05f) // less would read "+0.0 dB"
    {
        clipPeak = juce::jmax (clipPeak, peak);
        lastClipTime = now;
    }
    else if (now - lastClipTime > clipHoldMs)
    {
        clipPeak = 0.0f;
    }

    const auto text = clipPeak > 0.0f ? "Clip " + valuetext::withSign (juce::Decibels::gainToDecibels (clipPeak), 1, " dB")
                                      : juce::String();
    if (text != clipText)
    {
        clipText = text;
        repaint (levelPanel);
    }
}

void ChompEditor::timerCallback()
{
    updateClipIndicator();
    updateBites();

    const auto sample = processor.getSample();
    const auto name = sample != nullptr ? sample->name : juce::String ("No sample");
    const auto length = sample != nullptr ? juce::String (sample->getLengthSeconds(), 3) + " s" : juce::String();
    if (name != sampleName || length != sampleLength)
    {
        sampleName = name;
        sampleLength = length;
        repaint (header);
        startRangeField.slider.updateText(); // shown in time, which depends on the sample
        startRangeField.slider.repaint();
    }
    waveform.repaint(); // follows automation and the playhead
    decayStrip.repaint();
}
