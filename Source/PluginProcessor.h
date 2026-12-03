#pragma once

#include <JuceHeader.h>
#include "DSP/AnalysisEngine.h"
#include "DSP/PadEngine.h"
#include "DSP/PatternTools.h"
#include "DSP/MackityProcessor.h"

class GranularDrumsProcessor  : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    GranularDrumsProcessor();
    ~GranularDrumsProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void startAnalysis (const juce::File& file);
    static juce::StringArray getFactorySounds();
    void loadFactorySound (int index);
    void triggerPad (int padIndex);

    // A kit is one file with its sound, settings and pattern. Both return an error, or nothing.
    // A factory kit names its factory sound instead of carrying it.
    juce::String saveKit (const juce::File& file, bool referToFactorySound = false);
    juce::String loadKit (const juce::File& file);
    static constexpr auto kitExtension = ".gdkit";

    // The factory kits, then the user's from getUserKitFolder(), each by name
    struct Kit
    {
        juce::String name;
        juce::File file;       // a user kit
        int factoryIndex = -1; // a factory kit
        juce::String source() const { return factoryIndex >= 0 ? "factory:" + name : file.getFullPathName(); }
    };
    static std::vector<Kit> getKits();
    static int getNumFactoryKits();
    static juce::File getUserKitFolder();
    juce::String loadKit (const Kit&);

    // The kit loaded or saved last; empty once another sound is loaded
    juce::String getKitName() const;
    juce::String getKitSource() const;
    void showError (const juce::String& error);

    // Copies, safe on any thread but the audio thread
    SampleData::Ptr getSample() const;
    RegionMarker getPadRegion (int padIndex) const; // zero length if the pad is empty
    juce::String getLoadError() const;

    // Goes up whenever the sample or the pads change
    int getKitVersion() const { return kitVersion.load(); }

    void updateActiveSlices (bool isNewFileLoaded = false);
    void randomizeAllPads();
    void randomizePad (int padIndex);
    void setPadRegion (int padIndex, const RegionMarker& region); // for making kits
    bool isPadPlaying (int padIndex) const { return padEngine.isPadPlaying (padIndex); }

    const PadEngine& getPadEngine() const { return padEngine; }
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    
    bool isAnalyzing() const { return analysisEngine.isAnalyzing(); }
    float getAnalysisProgress() const { return analysisEngine.getProgress(); }

    // Sequencer API
    Step getSequencerStep (int pad, int step) const { return sequencer.getStep (pad, step); }
    void setSequencerStep (int pad, int step, const Step& s) { sequencer.setStep (pad, step, s); }
    Pattern getPattern() const { return sequencer.getPattern(); }
    void setPattern (const Pattern& p) { sequencer.setPattern (p); }
    bool isSequencerPlaying() const { return sequencerPlaying; }
    void setSequencerPlaying (bool play) { sequencerPlaying = play; }
    double getSequencerBpm() const { return sequencerBpm; }
    void setSequencerBpm (double bpm) { sequencerBpm = bpm; }
    int getCurrentActiveStep() const { return sequencer.getCurrentStep(); }
    bool isSyncedToHost() const { return isSyncedToHostCached.load(); }
    bool isSequencerRunning() const { return sequencerPlaying && (! isSyncedToHostCached || hostPlayingCached); }
    double getHostBpm() const { return hostBPMCached.load(); }
    
    void clearPattern();
    void randomizePattern();
    bool canGoBack() const { return ! patternHistory.empty(); }
    void previousPattern(); // undoes the last clear or randomise
    float getPatternDensity() const { return patternDensity; }
    void setPatternDensity (float density) { patternDensity = juce::jlimit (0.0f, 1.0f, density); }

    // One pad's hit at full velocity with its whole tail, as it plays before the master section
    juce::AudioBuffer<float> renderPad (int padIndex) const;

    // Written into a folder, for dragging out
    juce::File exportMidi (const juce::File& folder) const;
    juce::Array<juce::File> exportWavs (const juce::File& folder) const;

    void setRandomSeed (juce::int64 seed) { random.setSeed (seed); } // for repeatable tests

private:
    void handleAsyncUpdate() override;
    bool untouched = true; // nothing was loaded or restored yet
    void _rememberPattern();
    juce::ValueTree _createState();
    void _applyState (juce::ValueTree newState);
    void _setNoSample();
    void _clearPads();
    void _assignSliceToPad (int padIndex);
    int _createPadSoundSeed();
    void _restoreSampleState (const juce::ValueTree& state);
    void _writeSampleState (juce::ValueTree& state) const;
    static bool _restoreEmbeddedAudio (const juce::ValueTree& sampleTree, SampleData& destination);
    static bool _readFactorySound (const juce::String& name, SampleData& destination);
    juce::String _loadKitData (const juce::MemoryBlock& contents, const Kit& kit);
    void _restorePadAssignments (const juce::ValueTree& sampleTree);
    std::vector<RegionMarker> _regionsInSelection() const;

    juce::AudioProcessorValueTreeState apvts;
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    AnalysisEngine analysisEngine;
    PadEngine padEngine;
    PadEventList blockEvents;
    KitSettingsReader kitSettings;
    MackityProcessor mackityProcessor;
    std::atomic<float>* distortionEnable;
    std::atomic<float>* distortionDrive;
    std::atomic<float>* distortionOutput;
    
    // Guards what follows; never taken on the audio thread
    juce::CriticalSection kitLock;
    SampleData::Ptr sample;
    struct PadSlot
    {
        RegionMarker region; // what the pad plays
        RegionMarker home;   // what it was given by loading or randomising; the selection may keep it away for a while
        int seed = 0;
    };
    PadSlot padSlots[numPads];
    juce::String loadError;
    juce::Random random;
    std::atomic<int> kitVersion { 0 };

    // Sequencer state and tracking
    StepSequencer sequencer;
    std::vector<Pattern> patternHistory;
    std::atomic<float> patternDensity { 0.5f };
    std::atomic<bool> sequencerPlaying { false };
    std::atomic<double> sequencerBpm { 120.0 };

    std::atomic<bool> isSyncedToHostCached { false };
    std::atomic<bool> hostPlayingCached { false };
    std::atomic<double> hostBPMCached { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsProcessor)
};
