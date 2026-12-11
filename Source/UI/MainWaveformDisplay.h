#pragma once

#include "../DSP/PadSettings.h"
#include "WavePeaks.h"

class MainWaveformDisplay : public juce::Component
{
public:
    void paint (juce::Graphics&) override;

    static bool canLoad (const juce::StringArray& files);

    void setSample (SampleData::Ptr);
    void setPadRegion (int pad, const RegionMarker& region);
    void setSelectedPad (int pad);
    void setMessage (const juce::String& text);
    void setAnalysisState (bool analyzing, float progress);
    void setSelectionRatios (float start, float end);
    void setDropHint (const juce::String& text); // empty: nothing is being dragged over

    std::function<void (float, float)> onSelectionFinished;
    std::function<void (int)> onPadFlagClicked;

    void mouseMove (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    enum class Edge { none, start, end };
    bool hasSound() const { return sample != nullptr && sample->buffer.getNumSamples() > 0; }
    juce::Rectangle<float> sliceOf (int pad) const;
    juce::Rectangle<float> flag (int pad) const;
    std::array<float, numPads> labelPositions() const;
    int flagAt (juce::Point<float>) const;
    Edge edgeAt (juce::Point<float>) const;
    void drawFlag (juce::Graphics&, int pad);

    SampleData::Ptr sample;
    WavePeaks peaks;
    std::array<RegionMarker, numPads> regions;
    int selectedPad = 0;
    juce::String message, dropHint;
    bool analyzing = false;
    float progress = 0.0f;
    float selectionStart = 0.0f, selectionEnd = 1.0f;
    Edge dragging = Edge::none;
};
