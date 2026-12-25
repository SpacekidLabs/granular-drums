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
    std::function<void (int pad, const juce::MouseEvent&, bool dropped)> onPadDragged;
    juce::File dragOut (int pad, std::function<void()> whenOver); // from here on the drag is a file's, for the DAW or the Finder
    juce::Image padPicture (int pad, int place, float scale); // with the number of that place
    void showKinds(); // after pads were swapped

    void setPadWaveformData (int padIndex, SampleData::Ptr sample, int startSample, int numSamples);
    void setPadPeaks (int padIndex, const WavePeaks&); // the hit as it sounds
    void setOwnName (int padIndex, const juce::String& name); // of a one-shot of the pad's own; empty: a slice
    void setSelectedPad (int padIndex);
    juce::Rectangle<int> padBounds (int padIndex) const;
    int nearestPad (juce::Point<int>) const;
    void playUnlit (int pad); // its next hit, or the one it plays, doesn't light it
    void update(); // what plays, and the patterns

private:
    class PadComponent;
    juce::OwnedArray<PadComponent> pads;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadGridComponent)
};
