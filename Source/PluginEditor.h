#pragma once

#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "UI/GranularDrumsLookAndFeel.h"
#include "UI/MainWaveformDisplay.h"
#include "UI/PadGridComponent.h"
#include "UI/SequencerGridComponent.h"
#include "UI/Knob.h"

class GranularDrumsEditor  : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, public juce::Timer
{
public:
    GranularDrumsEditor (GranularDrumsProcessor&);
    ~GranularDrumsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    
    void updateWaveforms();
    
    enum class Tab
    {
        sampler,
        sequencer,
        engine
    };
    void setTabActive (Tab newTab);
    void selectPad (int padIndex);
    
    // Timer override
    void timerCallback() override;
    
    // FileDragAndDropTarget overrides
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;

private:
    static void layoutKnobs (const juce::Array<Knob*>& knobs, juce::Rectangle<int> area, int columns, float scale);

    GranularDrumsProcessor& audioProcessor;
    
    GranularDrumsLookAndFeel customLookAndFeel;
    MainWaveformDisplay waveformDisplay;
    PadGridComponent padGrid;
    SequencerGridComponent sequencerGrid;

    // Navigation Tabs
    juce::TextButton samplerTabButton;
    juce::TextButton sequencerTabButton;
    juce::TextButton engineTabButton;
    juce::TextButton saveKitButton { "SAVE KIT" }, loadKitButton { "LOAD KIT" };
    std::unique_ptr<juce::FileChooser> kitChooser;
    void chooseKit (bool save);
    void loadKit (const juce::File& file);
    Tab activeTab = Tab::sampler;
    int shownKitVersion = -1;

    juce::TextButton globalRandomButton;

    Knob globalPitchKnob, globalDecayKnob;
    juce::OwnedArray<Knob> engineKnobs;

    // Settings of the selected pad
    struct PadKnob
    {
        std::unique_ptr<Knob> knob;
        juce::String id;
    };
    std::vector<PadKnob> padKnobs;
    juce::OwnedArray<juce::TextButton> padSelectButtons;
    int selectedPad = 0;
    juce::Rectangle<int> mackityArea;

    // Master Distortion controls
    juce::TextButton distortionEnableButton;
    Knob distortionDriveKnob, distortionOutputKnob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> distortionEnableAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsEditor)
};
