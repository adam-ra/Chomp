#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>

#include "Parameters.h"

// One tab per bite, above the waveform. Click selects a bite, or places one that has no
// region yet; right-click offers to clear it. A line under the letter shows what is sounding.
class BiteTabs final : public juce::Component
{
public:
    BiteTabs();

    void resized() override;

    // Bits in the masks: 0 = C ... 6 = B
    void update (int selected, juce::uint32 placed, juce::uint32 sounding);

    std::function<void (int bite)> onClick, onClear;

private:
    struct Tab final : public juce::Button
    {
        Tab (BiteTabs& owner, int bite);
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        void mouseDown (const juce::MouseEvent&) override;

        BiteTabs& owner;
        const int bite;
        bool selected = false, placed = false, sounding = false;
    };

    void showMenu (Tab&);

    std::array<std::unique_ptr<Tab>, chomp::param::numBites> tabs;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BiteTabs)
};
