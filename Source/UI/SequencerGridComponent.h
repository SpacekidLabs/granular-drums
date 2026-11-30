#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "FileDragButton.h"

class SequencerGridComponent : public juce::Component, public juce::Timer
{
public:
    SequencerGridComponent (GranularDrumsProcessor&);
    ~SequencerGridComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;
    
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;

    // What the mouse changes in the grid
    enum class EditMode { steps, velocity, chance, ratchet, locks };
    void setEditMode (EditMode);

    juce::Rectangle<int> getCellBounds (int pad, int step) const { return { gridX + step * (cellW + gapX), gridY + pad * (cellH + gapY), cellW, cellH }; }

private:
    bool findCell (juce::Point<int> position, int& pad, int& step) const;
    void dragValue (const juce::MouseEvent&);
    void paintStep (juce::Graphics&, juce::Rectangle<float> cell, const Step&, juce::Colour, int stepIndex, float scale);

    GranularDrumsProcessor& processor;

    juce::TextButton playButton;
    juce::Slider bpmSlider;
    juce::Label bpmLabel;
    juce::TextButton clearButton;
    juce::TextButton randomizeButton;
    juce::Label syncLabel;
    juce::TextButton backButton { "BACK" };
    juce::Slider densitySlider;
    FileDragButton dragMidiButton { "DRAG MIDI" };
    FileDragButton dragWavsButton { "DRAG KIT WAVS" };

    juce::OwnedArray<juce::TextButton> modeButtons;
    EditMode editMode = EditMode::steps;

    // Grid coordinates
    int gridX = 100;
    int gridY = 50;
    int gridW = 500;
    int gridH = 300;
    int cellW = 30;
    int cellH = 18;
    int gapX = 4;
    int gapY = 4;

    // Locks of the selected step
    struct LockControl
    {
        juce::Label label;
        juce::Slider slider;
        juce::TextButton clear { "X" };
    };
    juce::OwnedArray<LockControl> lockControls;
    juce::TextButton clearLocksButton { "CLEAR LOCKS" };
    int lockPad = 0;
    int lockStep = 0;
    void updateLockControls();

    int pressedPad = -1;
    int pressedStep = -1;
    bool paintOn = false;
    Pattern patternAtPress;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencerGridComponent)
};
