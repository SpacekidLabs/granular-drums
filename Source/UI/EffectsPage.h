#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

// The Effects page (mockup "GRANULAR DRUMS · effects page", 1 Kit rack + a ink, 2026-12-17):
// five slots of kit effects in a row where the pads and the pad panel are. Empty by default;
// click an empty slot to pick an effect. Each effect is in the rack at most once.
class EffectsPage : public juce::Component
{
public:
    explicit EffectsPage (GranularDrumsProcessor&);
    ~EffectsPage() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void update(); // on the editor's timer: what the host or an undo changed

    // Tests: open slot's add menu
    void showAddMenu (int slot);

private:
    class Slot;
    GranularDrumsProcessor& processor;
    juce::OwnedArray<Slot> slots;
    juce::Rectangle<int> caption;
    juce::String captionText;

    int typeOf (int slot) const;
    void setEffect (int slot, int type);
};
