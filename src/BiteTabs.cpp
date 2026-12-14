#include "BiteTabs.h"

#include "ChompLookAndFeel.h"
#include "Palette.h"

BiteTabs::Tab::Tab (BiteTabs& o, int b) : Button (chomp::param::biteNames[(size_t) b]), owner (o), bite (b)
{
    setTitle ("Bite " + getName());
    onClick = [this] { owner.onClick (bite); };
}

void BiteTabs::Tab::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
        owner.showMenu (*this);
    else
        Button::mouseDown (e);
}

void BiteTabs::Tab::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto base = selected ? colours::accent : placed ? colours::panel : colours::field;
    g.fillAll (down ? base.darker (0.15f) : highlighted ? base.brighter (0.12f) : base);

    const auto text = selected ? colours::onAccent : placed ? colours::text : colours::textDim.withAlpha (0.5f);
    g.setColour (text);
    g.setFont (ChompLookAndFeel::font (13.0f, selected));
    g.drawText (getName(), getLocalBounds(), juce::Justification::centred);

    if (sounding)
    {
        g.setColour (selected ? colours::onAccent : colours::accent);
        g.fillRect (getLocalBounds().removeFromBottom (3));
    }
}

BiteTabs::BiteTabs()
{
    for (int i = 0; i < chomp::param::numBites; ++i)
    {
        auto& tab = tabs[(size_t) i];
        tab = std::make_unique<Tab> (*this, i);
        addAndMakeVisible (*tab);
    }
}

void BiteTabs::resized()
{
    constexpr int gap = 2;
    const auto count = (int) tabs.size();
    for (int i = 0; i < count; ++i)
    {
        const auto left = i * (getWidth() + gap) / count;
        const auto right = (i + 1) * (getWidth() + gap) / count - gap;
        tabs[(size_t) i]->setBounds (left, 0, right - left, getHeight());
    }
}

void BiteTabs::update (int selected, juce::uint32 placed, juce::uint32 sounding)
{
    for (auto& tab : tabs)
    {
        const auto bit = 1u << tab->bite;
        const bool isSelected = tab->bite == selected, isPlaced = (placed & bit) != 0, isSounding = (sounding & bit) != 0;
        if (std::tie (tab->selected, tab->placed, tab->sounding) != std::tie (isSelected, isPlaced, isSounding))
        {
            tab->selected = isSelected;
            tab->placed = isPlaced;
            tab->sounding = isSounding;
            tab->setTooltip (isPlaced ? juce::String() : "Click to place bite " + tab->getName());
            tab->repaint();
        }
    }
}

void BiteTabs::showMenu (Tab& tab)
{
    // Bite C always exists, because the other keys modes play it
    const auto text = tab.bite == 0 ? juce::String ("Reset bite C to the whole sample") : "Clear bite " + tab.getName();
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addItem (text, tab.placed || tab.bite == 0, false,
                  [safe = SafePointer<BiteTabs> (this), bite = tab.bite]
                  {
                      if (safe != nullptr)
                          safe->onClear (bite);
                  });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (tab).withParentComponent (getTopLevelComponent()));
}
