#pragma once

#include "ModKnobs.h"
#include "SampleBrowser.h"

// Every setting of the selected pad. While a step is being locked, the settings a
// step can lock edit that step, and the others wait.
class PadPanel : public ModKnobs
{
public:
    explicit PadPanel (GranularDrumsProcessor&);
    ~PadPanel() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void showPad (int pad, int lockStep = -1, int lockHit = 0); // lockStep -1: the pad itself
    void update();

    // Shape: the settings. Files: your sample folders
    void showFiles (bool);
    bool isShowingFiles() const { return files; }
    SampleBrowser& getBrowser() { return browser; }
    void chooseFile(); // for this pad, with the system's file window

    void showModulation (int source) override;

private:
    enum class Graph { envelope, filter, grains, sound };
    class SamplePicture;
    ValueSlider* sliderOf (StepLock) const override;
    bool canModulate() const override { return ! files && step < 0; }
    void showFileMenu();
    bool isOwn() const { return own != nullptr; }
    void fadeUnheard(); // the knobs that a one-shot of the pad's own doesn't use now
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

    int step = -1, hit = 0;
    juce::OwnedArray<Group> groups;
    juce::OwnedArray<ValueSlider> outputs;

    // A one-shot of the pad's own has a column for its file, before the others
    SampleData::Ptr own;
    Group sound { Graph::sound, {}, {}, {} };
    std::unique_ptr<SamplePicture> samplePicture;
    std::unique_ptr<ValueSlider> grainsAmount;
    juce::TextButton filesButton { "Files" }, previousButton { "<" }, fileButton { "File" }, nextButton { ">" }, backButton { "Back" };
    SampleBrowser browser;
    bool files = false;
    std::unique_ptr<juce::FileChooser> chooser;

    juce::TextButton monoButton { "Mono" }, randomButton { "Random sound" }, clearLocksButton { "Clear locks" };
    juce::OwnedArray<juce::TextButton> chokeButtons;
    juce::Label chokeLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> monoAttachment;
    std::unique_ptr<juce::ParameterAttachment> chokeAttachment;
    std::array<float, 13> drawn {};
    juce::Rectangle<int> nameBox, note;
    int dividerY = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadPanel)
};

// The locks of one step, for when the pad panel is hidden: in place of the Kit row (mockups
// "The step's values in place of Kit" and "Knobs in groups", 2026-12-25)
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
    int pad = 0, step = 0, hit = 0, count = 0; // count: how many are locked
    juce::OwnedArray<ValueSlider> sliders; // in the order of groupedKnobs
    PadSound::Ptr shownSound;
    static constexpr int columnWidth = 140, groupGap = 20;
    juce::TextButton clearButton { "Clear locks" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LockStrip)
};
