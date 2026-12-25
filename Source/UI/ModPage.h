#pragma once

#include "ModKnobs.h"

// Mod with All pads on (mockup "Big knobs under the sources", 2026-12-25): which pad, and every
// knob of it that a source can move, large
class ModPage : public ModKnobs
{
public:
    explicit ModPage (GranularDrumsProcessor&);
    ~ModPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void showPad (int pad);
    void update();

    std::function<void (int pad)> onPadClicked;

private:
    class PadButton;
    ValueSlider* sliderOf (StepLock lock) const override { return sliders[(int) lock]; }
    void fadeUnheard();

    juce::OwnedArray<ValueSlider> sliders; // in the order of StepLock
    juce::OwnedArray<PadButton> padButtons;
    std::array<float, numStepLocks> drawn {};
    SampleData::Ptr own;
    PadSound::Ptr shownSound;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModPage)
};
