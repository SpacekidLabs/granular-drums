#pragma once

#include "../PluginProcessor.h"
#include "WavePeaks.h"

class PadGridComponent : public juce::Component
{
public:
    explicit PadGridComponent (GranularDrumsProcessor&);
    ~PadGridComponent() override;

    void resized() override;

    std::function<void (int)> onPadClicked;

    void setPadWaveformData (int padIndex, SampleData::Ptr sample, int startSample, int numSamples);
    void setPadPeaks (int padIndex, const WavePeaks&); // the hit as it sounds
    void setOwnName (int padIndex, const juce::String& name); // of a one-shot of the pad's own; empty: a slice
    void setSelectedPad (int padIndex);
    juce::Rectangle<int> padBounds (int padIndex) const;
    int padAt (juce::Point<int>) const; // -1: between them
    void update(); // what plays, and the patterns

private:
    class PadComponent;
    juce::OwnedArray<PadComponent> pads;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadGridComponent)
};
