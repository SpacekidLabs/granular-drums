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
    void setSelectedPad (int padIndex);
    void update(); // what plays, and the patterns

private:
    class PadComponent;
    juce::OwnedArray<PadComponent> pads;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadGridComponent)
};
