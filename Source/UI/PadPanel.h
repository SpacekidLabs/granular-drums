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

    GranularDrumsProcessor& processor;
    int pad = 0, step = -1, hit = 0;
    juce::OwnedArray<Group> groups;
    juce::OwnedArray<ValueSlider> outputs;
    juce::TextButton monoButton { "Mono" }, randomButton { "Random sound" }, clearLocksButton { "Clear locks" },
                     randomRowButton { "Random pattern" }, clearRowButton { "Clear" };
    juce::OwnedArray<juce::TextButton> chokeButtons;
    juce::Label chokeLabel, chokeValue;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAttachment;
    std::unique_ptr<juce::ParameterAttachment> chokeAttachment;
    std::array<float, 10> drawn {};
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
    static constexpr int columnWidth = 170;
    juce::TextButton clearButton { "Clear locks" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LockStrip)
};
