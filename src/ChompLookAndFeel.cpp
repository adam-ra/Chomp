#include "ChompLookAndFeel.h"

#include "Palette.h"

ChompLookAndFeel::ChompLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, colours::window);

    setColour (juce::TextButton::buttonColourId, colours::field);
    setColour (juce::TextButton::buttonOnColourId, colours::accent);
    setColour (juce::TextButton::textColourOffId, colours::textDim);
    setColour (juce::TextButton::textColourOnId, colours::onAccent);

    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, colours::accent.withAlpha (0.4f));

    setColour (juce::Label::textColourId, colours::textDim);
    setColour (juce::Label::backgroundWhenEditingColourId, colours::field);
    setColour (juce::Label::textWhenEditingColourId, colours::text);
    setColour (juce::Label::outlineWhenEditingColourId, colours::accent);
    setColour (juce::TextEditor::highlightColourId, colours::accent.withAlpha (0.4f));
    setColour (juce::TextEditor::highlightedTextColourId, colours::text);
    setColour (juce::PopupMenu::backgroundColourId, colours::field);
    setColour (juce::PopupMenu::textColourId, colours::text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::accent);
    setColour (juce::PopupMenu::highlightedTextColourId, colours::onAccent);
    setColour (juce::CaretComponent::caretColourId, colours::text);
}

juce::Font ChompLookAndFeel::font (float height, bool bold)
{
    const auto style = bold ? juce::Font::bold : juce::Font::plain;
#if JUCE_MAC
    return juce::Font (juce::FontOptions ("Helvetica Neue", height, style));
#else
    return juce::Font (juce::FontOptions (height, style));
#endif
}

void ChompLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                         float startAngle, float endAngle, juce::Slider& slider)
{
    constexpr float thickness = 3.0f;
    const auto area = juce::Rectangle<int> (x, y, width, height).toFloat();
    const auto centre = area.getCentre();
    const auto radius = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - thickness * 0.5f;
    const auto angleAt = [&] (float p) { return startAngle + p * (endAngle - startAngle); };

    auto strokeArc = [&] (float from, float to, juce::Colour colour)
    {
        juce::Path arc;
        arc.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour (colour);
        g.strokePath (arc, juce::PathStrokeType (thickness));
    };

    strokeArc (startAngle, endAngle, colours::track);

    // The lit part grows from zero, wherever that is on the scale: the left end, the
    // top (pitch) or somewhere in between (gain).
    const auto hasZeroInside = slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0;
    const auto origin = hasZeroInside ? (float) slider.valueToProportionOfLength (0.0) : 0.0f;
    if (std::abs (position - origin) > 0.001f)
        strokeArc (angleAt (juce::jmin (origin, position)), angleAt (juce::jmax (origin, position)), colours::accent);

    const auto hot = slider.isMouseOverOrDragging();
    g.setColour (hot ? juce::Colours::white : colours::text);
    g.drawLine ({ centre,
                  centre.getPointOnCircumference (radius * 0.84f, angleAt (position)) },
                hot ? 2.5f : 2.0f);
}

juce::Label* ChompLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* box = LookAndFeel_V4::createSliderTextBox (slider);
    box->setFont (font (11.0f));
    box->setBorderSize ({});
    return box;
}

void ChompLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour& colour,
                                             bool highlighted, bool down)
{
    g.setColour (down ? colour.darker (0.15f) : highlighted ? colour.brighter (0.12f) : colour);
    g.fillRect (button.getLocalBounds());
}

void ChompLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    g.fillAll (colours::field);
    g.setColour (colours::text);
    g.setFont (font (12.0f));
    g.drawText (text, 0, 0, width, height, juce::Justification::centred);
}
