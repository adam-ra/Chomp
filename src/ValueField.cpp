#include "ValueField.h"

#include "ChompLookAndFeel.h"
#include "Palette.h"

ValueField::ValueField (const juce::String& c, Look l)
    : Slider (RotaryHorizontalVerticalDrag, NoTextBox), caption (c), look (l)
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
    setMouseDragSensitivity (400);

    typing.setFont (ChompLookAndFeel::font (12.0f));
    typing.setJustificationType (juce::Justification::centred);
    typing.setBorderSize ({});
    typing.onTextChange = [this]
    {
        if (typing.getText().trim().isEmpty())
            return;

        const ScopedDragNotification gesture (*this); // one complete change for the host
        setValue (getValueFromText (typing.getText()), juce::sendNotificationSync);
    };
    typing.onEditorHide = [this] { typing.setVisible (false); };
    addChildComponent (typing);
}

void ValueField::resized()
{
    Slider::resized();
    typing.setBounds (getLocalBounds());
}

void ValueField::paint (juce::Graphics& g)
{
    if (typing.isVisible())
        return;

    const auto hot = isMouseOverOrDragging();
    const auto font = ChompLookAndFeel::font (12.0f);
    const auto value = getTextFromValue (getValue());
    const auto valueColour = hot ? juce::Colours::white : colours::text;
    const auto captionColour = hot ? colours::text : colours::textDim;
    auto area = getLocalBounds();
    g.setFont (font);

    if (look == Look::boxed)
    {
        g.fillAll (colours::field);
        area.reduce (8, 0);
        g.setColour (captionColour);
        g.drawText (caption, area, juce::Justification::centredLeft);
        g.setColour (valueColour);
        g.drawText (value, area, juce::Justification::centredRight);
        return;
    }

    constexpr float gap = 5.0f;
    const auto captionWidth = juce::GlyphArrangement::getStringWidth (font, caption) + gap;
    const auto width = juce::roundToInt (std::ceil (captionWidth + juce::GlyphArrangement::getStringWidth (font, value))) + 1;
    auto content = look == Look::plainLeft ? area.withWidth (width) : area.removeFromRight (width);
    g.setColour (captionColour);
    g.drawText (caption, content.removeFromLeft (juce::roundToInt (captionWidth)), juce::Justification::centredLeft, false);
    g.setColour (valueColour);
    g.drawText (value, content, juce::Justification::centredLeft, false);
}

void ValueField::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
    {
        Slider::mouseDown (e);
        return;
    }

    typing.setText (getTextFromValue (getValue()), juce::dontSendNotification);
    typing.setVisible (true);
    typing.showEditor();
    repaint();
}

void ValueField::mouseDrag (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        Slider::mouseDrag (e);
}

void ValueField::mouseUp (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        Slider::mouseUp (e);
}

void ValueField::mouseEnter (const juce::MouseEvent& e)
{
    Slider::mouseEnter (e);
    repaint();
}

void ValueField::mouseExit (const juce::MouseEvent& e)
{
    Slider::mouseExit (e);
    repaint();
}
