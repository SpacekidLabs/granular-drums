#pragma once

#include <JuceHeader.h>
#include "DSP/AnalysisEngine.h"
#include "DSP/PadEngine.h"
#include "DSP/StepSequencer.h"
#include "DSP/MackityProcessor.h"

class GranularDrumsProcessor  : public juce::AudioProcessor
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

    const juce::AudioBuffer<float>& getCurrentBuffer() const { return currentBuffer; }
    const std::vector<RegionMarker>& getCurrentMarkers() const { return currentMarkers; }
    const std::vector<RegionMarker>& getActiveMarkers() const { return activeMarkers; }
    int getMarkerIndexForPad (int padIndex) const { return padMarkerIndices[padIndex]; }

    void updateActiveSlices (bool isNewFileLoaded = false);
    void randomizeAllPads();
    void randomizePad (int padIndex);
    bool isPadPlaying (int padIndex) const { return padEngine.isPadPlaying (padIndex); }

    const PadEngine& getPadEngine() const { return padEngine; }
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    
    bool isAnalyzing() const { return analysisEngine.isAnalyzing(); }
    float getAnalysisProgress() const { return analysisEngine.getProgress(); }

    // Sequencer API
    bool getSequencerStep (int pad, int step) const { return sequencer.isStepOn (pad, step); }
    void setSequencerStep (int pad, int step, bool state) { sequencer.setStepOn (pad, step, state); }
    bool isSequencerPlaying() const { return sequencerPlaying; }
    void setSequencerPlaying (bool play) { sequencerPlaying = play; }
    double getSequencerBpm() const { return sequencerBpm; }
    void setSequencerBpm (double bpm) { sequencerBpm = bpm; }
    int getCurrentActiveStep() const { return sequencer.getCurrentStep(); }
    bool isSyncedToHost() const { return isSyncedToHostCached.load(); }
    double getHostBpm() const { return hostBPMCached.load(); }
    
    void clearPattern() { sequencer.clear(); }
    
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
                if (p < 4 && s % 4 == 0) sequencer.setStepOn (p, s, (r.nextDouble() < 0.6));
                else if (p >= 4 && p < 8 && s % 8 == 4) sequencer.setStepOn (p, s, (r.nextDouble() < 0.7));
                else sequencer.setStepOn (p, s, (r.nextDouble() < prob));
            }
        }
    }

private:
    void _clearPads();
    void _assignSliceToPad (int padIndex);
    int _createPadSoundSeed() const;
    void _restoreSampleState (const juce::ValueTree& state);
    void _writeSampleState (juce::ValueTree& state) const;
    bool _loadAudioFileIntoBuffer (const juce::File& file, juce::AudioBuffer<float>& destination, double& sampleRateOut) const;
    bool _restoreEmbeddedAudio (const juce::ValueTree& sampleTree);
    void _restorePadAssignments();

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
    
    juce::AudioBuffer<float> currentBuffer;
    std::vector<RegionMarker> currentMarkers;
    std::vector<RegionMarker> activeMarkers;
    int padMarkerIndices[16] = {0};
    int padSoundSeeds[16] = {0};
    juce::String currentSamplePath;
    double currentSampleRate = 44100.0;

    // Sequencer state and tracking
    StepSequencer sequencer;
    std::atomic<bool> sequencerPlaying { false };
    std::atomic<double> sequencerBpm { 120.0 };

    std::atomic<bool> isSyncedToHostCached { false };
    std::atomic<double> hostBPMCached { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsProcessor)
};
