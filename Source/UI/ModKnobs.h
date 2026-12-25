#pragma once

#include "ModStrip.h"
#include "ValueSlider.h"

// The knobs of one pad that the modulation can move, with a ring around each: what moves it and
// how far, and in the Mod tab the chosen source's amount to drag. The pad panel and the opened
// Mod page are both this
class ModKnobs : public juce::Component
{
public:
    explicit ModKnobs (GranularDrumsProcessor&);
    ~ModKnobs() override;

    // source: the one whose amounts can be dragged, or -1 outside the Mod tab
    virtual void showModulation (int source);
    int targetAt (juce::Point<int>) const; // the StepLock whose knob is there, or -1
    void setDropTarget (int target);
    void connect (int source, int target); // with an amount to start from, if it has none
    std::function<void (int source)> onSourceUsed;

    void resized() override; // to call from a subclass's

protected:
    virtual ValueSlider* sliderOf (StepLock) const = 0;
    virtual bool canModulate() const { return true; } // false: the knobs are away, or a step's

    void addRings(); // when every knob is there: they lie over them
    void refreshModulation();
    void repaintRings();
    void showModMenu (int target);
    // A file played to its end has no use for Decay, and without grains the grains' knobs do nothing
    bool isUnheard (StepLock) const;

    GranularDrumsProcessor& processor;
    int pad = 0, modSource = -1;

private:
    class Rings;
    std::unique_ptr<Rings> rings;
    float valueOf (StepLock) const; // the pad's own, 0 to 1
    void changeAmount (int source, int target, float amount);

    int dropTarget = -1;
    PadModulation shownModulation;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModKnobs)
};
