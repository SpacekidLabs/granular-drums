#pragma once

#include "ValueSlider.h"

// Every setting of the selected pad. While a step is being locked, the settings a
// step can lock edit that step, and the others wait.
class PadPanel : public juce::Component
{
public:
    explicit PadPanel (GranularDrumsProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;

    void showPad (int pad, int lockStep = -1, int lockHit = 0); // lockStep -1: the pad itself
    void update();

private:
    enum class Graph { envelope, filter, grains };
    struct Group
    {
        Graph graph;
        juce::OwnedArray<ValueSlider> sliders;
        juce::Rectangle<int> title, picture;
    };

    float norm (const char* id) const;
    juce::Path makeGraph (Graph, juce::Rectangle<float>) const;
    void drawGrainDots (juce::Graphics&, juce::Rectangle<float>) const;

    // Character: Source (mockup C, 2026-12-22): the slice's spectrum behind the filter, and the
    // notes that stand in for the body's sine
    void refreshSound();
    double pitchRatio() const;
    juce::Path makeSpectrum (juce::Rectangle<float>) const;
    void drawBodyNotes (juce::Graphics&) const;
    PadSound::Ptr shownSound;    // what the pad plays now
    std::vector<float> spectrum; // of a Source sound, dB below its peak, in bands from 20 Hz to 20 kHz
    juce::Rectangle<int> notes;

    GranularDrumsProcessor& processor;
    int pad = 0, step = -1, hit = 0;
    juce::OwnedArray<Group> groups;
    juce::OwnedArray<ValueSlider> outputs;
    juce::TextButton monoButton { "Mono" }, randomButton { "Random sound" }, clearLocksButton { "Clear locks" },
                     clearRowButton { "Clear steps" };
    juce::OwnedArray<juce::TextButton> chokeButtons;
    juce::Label chokeLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAttachment;
    std::unique_ptr<juce::ParameterAttachment> chokeAttachment;
    std::array<float, 13> drawn {};
    juce::Rectangle<int> nameBox, note;
    int dividerY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadPanel)
};

// The locks of one step, for when the pad panel is hidden
class LockStrip : public juce::Component
{
public:
    explicit LockStrip (GranularDrumsProcessor&);

    void paint (juce::Graphics&) override;
    void resized() override;
    void showStep (int pad, int step, int hit = 0);
    void update();

private:
    GranularDrumsProcessor& processor;
    int pad = 0, step = 0, hit = 0;
    juce::OwnedArray<ValueSlider> sliders;
    std::vector<StepLock> locks; // of each slider
    PadSound::Ptr shownSound;
    static constexpr int columnWidth = 170;
    juce::TextButton clearButton { "Clear locks" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LockStrip)
};
