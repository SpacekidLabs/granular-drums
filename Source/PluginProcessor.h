#pragma once

#include <JuceHeader.h>
#include "DSP/AnalysisEngine.h"
#include "DSP/PadEngine.h"
#include "DSP/StepSequencer.h"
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
    void triggerPad (int padIndex);

    // Copies, safe on any thread but the audio thread
    SampleData::Ptr getSample() const;
    RegionMarker getPadRegion (int padIndex) const; // zero length if the pad is empty
    juce::String getLoadError() const;

    // Goes up whenever the sample or the pads change
    int getKitVersion() const { return kitVersion.load(); }

    void updateActiveSlices (bool isNewFileLoaded = false);
    void randomizeAllPads();
    void randomizePad (int padIndex);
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
    
    void clearPattern() { sequencer.setPattern ({}); }
    
    void randomizePattern()
    {
        auto& r = juce::Random::getSystemRandom();
        for (int p = 0; p < 16; ++p)
        {
            double prob = 0.15;
            if (p < 4) prob = 0.3;      // Kicks
            else if (p < 8) prob = 0.2; // Snares
            else if (p < 12) prob = 0.5;// Hats
            
            for (int s = 0; s < 16; ++s)
            {
                if (p < 4 && s % 4 == 0) sequencer.setStep (p, s, { (r.nextDouble() < 0.6) });
                else if (p >= 4 && p < 8 && s % 8 == 4) sequencer.setStep (p, s, { (r.nextDouble() < 0.7) });
                else sequencer.setStep (p, s, { (r.nextDouble() < prob) });
            }
        }
    }

private:
    void handleAsyncUpdate() override;
    void _setNoSample();
    void _clearPads();
    void _assignSliceToPad (int padIndex);
    int _createPadSoundSeed() const;
    void _restoreSampleState (const juce::ValueTree& state);
    void _writeSampleState (juce::ValueTree& state) const;
    static bool _restoreEmbeddedAudio (const juce::ValueTree& sampleTree, SampleData& destination);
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
    std::atomic<int> kitVersion { 0 };

    // Sequencer state and tracking
    StepSequencer sequencer;
    std::atomic<bool> sequencerPlaying { false };
    std::atomic<double> sequencerBpm { 120.0 };

    std::atomic<bool> isSyncedToHostCached { false };
    std::atomic<bool> hostPlayingCached { false };
    std::atomic<double> hostBPMCached { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsProcessor)
};
