#pragma once

#include "PluginProcessor.h"
#include "UI/GranularDrumsLookAndFeel.h"
#include "UI/MainWaveformDisplay.h"
#include "UI/PadGridComponent.h"
#include "UI/PadPanel.h"
#include "UI/EffectsPage.h"
#include "UI/MixerPage.h"
#include "UI/SequencerGridComponent.h"
#include "UI/SpaceKidLabsLogo.h"
#include "UI/UpdateBanner.h"

// Laid out once at theme::width by theme::height, and scaled to the window
class GranularDrumsEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    explicit GranularDrumsEditor (GranularDrumsProcessor&);
    ~GranularDrumsEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    void selectPad (int pad);
    SequencerGridComponent& getSequencer() { return sequencer; }
    void tickForBench() { timerCallback(); }
    EffectsPage& getEffectsPage() { return effectsPage; }
    MixerPage& getMixerPage() { return mixerPage; }

    // What is between the waveform and the steps. The kit row is over the pads and the
    // effects; the Mixer has the room of both
    enum class Page { pads, mixer, effects };
    void showPage (Page);
    Page getPage() const { return page; }

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;

    // The window width you last set, for every new Granular Drums
    static juce::File windowSizeFile();

private:
    struct Globals : juce::Component
    {
        explicit Globals (GranularDrumsProcessor&);
        void paint (juce::Graphics&) override;
        void resized() override;
        void updateMeter();

        GranularDrumsProcessor& processor;
        juce::OwnedArray<ValueSlider> sliders; // the last one is Mackity's Drive
        juce::Slider level;
        // Classic | Source, joined like Choke (mockup 1, 2026-12-22)
        juce::OwnedArray<juce::TextButton> characterButtons;
        std::unique_ptr<juce::ParameterAttachment> characterAttachment;
        juce::Rectangle<int> characterName;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAttachment;
        juce::Rectangle<int> mainBox, outBox, kitTitle, sweepTitle, outTitle, meterArea, levelName, levelValue;
        int divider = 0;
        std::array<float, 2> meter { -60.0f, -60.0f }; // dB
    };

    void timerCallback() override;
    void layout();
    void updateSound();
    void updatePadPanel();
    void updateHitPictures();
    void chooseSound();
    void showKitMenu();
    void stepKit (int delta);
    void loadKit (const GranularDrumsProcessor::Kit&, bool withPattern = false);
    void openKitFile();
    void saveKit();
    void showKitError (const juce::String& error);
    static bool isKit (const juce::StringArray& files);

    GranularDrumsProcessor& audioProcessor;
    GranularDrumsLookAndFeel lookAndFeel;
    juce::TooltipWindow tooltips { nullptr, 700 }; // inside the editor (made in the constructor), in its look

    juce::Component content;
    juce::Label title;
    SpaceKidLabsLogo logo;
    juce::TextButton padsButton { "Pads" }, mixerButton { "Mixer" }, effectsButton { "Effects" };
    Page page = Page::pads;
    juce::TextButton soundsButton { "Sounds" }, previousKitButton { "<" }, kitButton { "Kits" }, nextKitButton { ">" }, saveKitButton { "Save" }, randomKitButton { "Random" }, undoButton { "Undo" }, playButton { "Play" }, clockButton { "INT" };
    juce::Slider bpmSlider;
    MainWaveformDisplay waveform;
    Globals globals;
    PadGridComponent padGrid;
    PadPanel padPanel;
    EffectsPage effectsPage;
    MixerPage mixerPage;
    SequencerGridComponent sequencer;
    LockStrip lockStrip;
    UpdateBanner updateBanner { "granular-drums", "Granular Drums", JucePlugin_VersionString };

    std::unique_ptr<juce::FileChooser> kitChooser;
    int selectedPad = 0;
    int shownKitVersion = -1;
    bool shownSource = false; // the character shown

    // The pads are drawn as they sound: each is rendered again when what shapes it changes
    static constexpr int numHitSettings = 22; // 15 of the pad's, 7 of the kit's
    using HitSettings = std::array<float, numHitSettings>;
    std::array<std::array<std::atomic<float>*, numHitSettings>, numPads> hitParameters {}; // looked up once
    std::array<HitSettings, numPads> drawnSettings {};
    std::array<bool, numPads> settingsDrawn {}; // false: draw it again
    std::array<juce::AudioBuffer<float>, numPads> hits;
    int hitSpan = 0;
    juce::uint32 peaksToFind = 0; // pads whose picture is out of date, by bit

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsEditor)
};
