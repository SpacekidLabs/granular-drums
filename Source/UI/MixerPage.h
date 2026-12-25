#pragma once

#include "FxSlot.h"

// The Mixer tab (mockup "GRANULAR DRUMS · mixer tab", 1 Effects on top, 2026-12-22): the two
// sends with their effects, and under them a strip for every pad, the returns and Out. It takes
// the place of the kit row and the pads; the waveform and the steps stay.
class MixerPage : public juce::Component
{
public:
    explicit MixerPage (GranularDrumsProcessor&);
    ~MixerPage() override;

    std::function<void (int)> onPadClicked;  // a strip's name: plays and picks the pad, as the pads do
    std::function<void (int)> onPadSelected; // elsewhere on a strip

    void setSelectedPad (int pad);
    void showKinds(); // after pads were swapped
    // On the editor's timer: what the host, a hit or an undo changed. outMeter: left and right, dB
    void update (const std::array<float, 2>& outMeter);

    // The menu of a strip's DAW channel: what is in use, a free one, and all strips at once
    juce::PopupMenu makeChannelMenu (int strip);

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    class Strip;
    class OutStrip;
    void updateSlots();

    GranularDrumsProcessor& processor;
    juce::OwnedArray<FxSlot> slots;   // A's three, then B's
    juce::OwnedArray<Strip> strips;   // the sixteen pads, then the returns A and B
    std::unique_ptr<OutStrip> out;
    std::array<juce::Rectangle<int>, fx::numSends> sendBoxes;
    juce::Rectangle<int> padsBox, returnsBox;
};
