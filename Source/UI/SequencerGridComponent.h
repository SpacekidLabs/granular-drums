#pragma once

#include <JuceHeader.h>
#include "../PluginProcessor.h"
#include "FileDragButton.h"
#include "ModPage.h"
#include "WavePeaks.h"

class SequencerGridComponent : public juce::Component, public juce::TooltipClient
{
public:
    explicit SequencerGridComponent (GranularDrumsProcessor&);
    ~SequencerGridComponent() override { if (editOpen) processor.endEdit(); }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;
    void update();

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

    // One row for the selected pad, or a row for each
    void setAllPads (bool);
    bool isShowingAllPads() const { return allPads; }
    // With All pads on: each row a lane in its pad's colour, or a box for every step
    void setLanes (bool);
    bool isShowingLanes() const { return lanes; }
    void setSelectedPad (int pad);
    void setPadWaveformData (int pad, SampleData::Ptr sample, int startSample, int numSamples);
    // The hit as it sounds: over the time every pad's picture has, and for the lanes over its own length
    void setPadPeaks (int pad, const WavePeaks& p, const WavePeaks& whole) { peaks[(size_t) pad] = p; shapes[(size_t) pad] = whole; repaint(); }
    int getLockStep() const { return lockStep; }
    int getLockHit() const { return lockHit; } // within a ratchet; 0 is the first

    std::function<void()> onViewChanged;             // the edit mode, or which pads show
    std::function<void()> onLanesChanged;            // by its button
    std::function<void (int pad)> onPadClicked;      // a row's name
    std::function<void (int pad, const juce::MouseEvent&, bool dropped)> onPadDragged; // by its name, with All pads on
    std::function<void (int pad)> onStepPressed;     // any of its steps

    // What the mouse changes in the grid
    enum class EditMode { steps, velocity, chance, ratchet, locks, mod }; // mod: the modulation in place of the grid
    void setEditMode (EditMode);

    EditMode getEditMode() const { return editMode; }
    ModStrip& getModStrip() { return modStrip; }
    ModPage& getModPage() { return modPage; }
    // Mod with All pads on: the sources in a panel of their own on top, so it needs the Kit row's place too
    bool isModOpen() const { return allPads && editMode == EditMode::mod; }

    juce::Rectangle<int> getCellBounds (int row, int step) const;
    juce::String getTooltip() override;
    juce::Rectangle<int> getRowBounds (int row) const { return rowBounds (row); }
    juce::Image rowPicture (int row, int place, float scale); // at rest, with the number of that place, for the hand that carries it

private:
    int numRows() const { return allPads ? numPads : 1; }
    int padOfRow (int row) const { return allPads ? row : selectedPad; }
    juce::Rectangle<int> rowBounds (int row) const;
    juce::Rectangle<int> nameBounds (int row) const { return rowBounds (row).removeFromLeft (nameWidth); }
    enum class Toggle { random, mute, solo };
    juce::Rectangle<int> toggleBounds (int row, Toggle) const; // the row's dice, M or S
    bool showsToggles (int row) const; // in lanes only the chosen pad's and the one under the mouse
    void setHoveredRow (int row);
    void paintLane (juce::Graphics&, int row) const;
    void paintLaneName (juce::Graphics&, int row, bool lit) const;
    void showRowMenu (int pad);
    int stepAt (int x) const; // -1: left of the first
    int rowAt (int y) const;
    bool findCell (juce::Point<int> position, int& pad, int& step) const;
    int hitAt (juce::Point<int> position, int row, int step, int ratchet) const;
    void dragValue (const juce::MouseEvent&);
    void showClearMenu();
    void paintStep (juce::Graphics&, juce::Rectangle<float> cell, const Step&, juce::Colour, int stepIndex, bool now) const;
    void paintOffLocks (juce::Graphics&, juce::Rectangle<float> cell, const Step&) const;
    bool shiftClick (int pad, int step); // false: nothing left to edit
    void dragSelection (float change);

    static constexpr int nameWidth = 150, gap = 3, beatGap = 10;

    GranularDrumsProcessor& processor;

    void showView();

    ModStrip modStrip;
    ModPage modPage;
    juce::OwnedArray<juce::TextButton> modeButtons;
    juce::TextButton allPadsButton { "All pads" }, lanesButton { "Lanes" }, randomizeButton { "Random pattern" }, clearButton { "Clear steps" };
    juce::Label densityLabel;
    juce::Slider densitySlider;
    FileDragButton dragMidiButton { "MIDI" }, dragWavsButton { "Loop" }, dragTracksButton { "Tracks" };
    int dragDivider = 0;
    juce::Rectangle<int> densityBox;
    juce::Rectangle<int> numbersArea; // the step numbers over the grid

    EditMode editMode = EditMode::steps;
    bool allPads = false, lanes = true;
    int hoveredRow = -1; // the mouse is on its name
    int selectedPad = 0;
    int lockStep = 0, lockHit = 0;
    juce::Rectangle<int> gridArea;
    std::array<WavePeaks, numPads> peaks, shapes;

    int carriedPad = -1; // pressed on its name
    bool carrying = false, atRest = false;
    int shownPlace = -1;
    int pressedPad = -1;
    int pressedStep = -1;
    int pressedHit = 0;
    bool paintOn = false;
    bool selecting = false; // the press was a Shift-click
    int lastPad = -1, lastStep = -1; // the step pressed before, which a first Shift-click takes along
    Pattern patternAtPress;
    bool editOpen = false; // an undo step, from mouse down to mouse up

    // What the grid last drew from the processor and the view, so the timer repaints only on a change
    struct Shown
    {
        int now = -2;
        juce::uint32 playing = 0, muted = 0, soloed = 0, audible = 0;
        Pattern pattern {};
        std::vector<GranularDrumsProcessor::StepRef> selection;
        EditMode editMode = EditMode::steps;
        bool allPads = false;
        int selectedPad = -1, lockStep = -1, lockHit = -1;
        bool operator== (const Shown&) const = default;
    };
    Shown shown;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SequencerGridComponent)
};
