#pragma once

#include <JuceHeader.h>
#include "GranularSynth.h"

class PadPlaybackEngine
{
public:
    PadPlaybackEngine();
    ~PadPlaybackEngine();

    void prepareToPlay (double sampleRate, int samplesPerBlock);
    void releaseResources();
    void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages);

    void triggerPad (int padIndex, float velocity);
    bool isPadPlaying (int padIndex) const;

    // Clears all currently loaded slices
    void clearPads();

    // Assign an audio slice to a pad
    void setPadSlice (int padIndex, const juce::AudioBuffer<float>& sourceBuffer, int startSample, int numSamples, int soundSeed, std::atomic<float>* pitchParam, std::atomic<float>* decayParam, std::atomic<float>* monoParam, const juce::String& category, std::atomic<float>* globalPitchParam, std::atomic<float>* globalDecayParam, std::atomic<float>* globalGrainSizeParam, std::atomic<float>* globalGrainSprayParam, std::atomic<float>* globalFilterResParam, std::atomic<float>* globalReverseParam, std::atomic<float>* globalAnalogDriftParam, std::atomic<float>* globalGrainSizeJitterParam, std::atomic<float>* globalGrainPitchJitterParam, std::atomic<float>* globalPanJitterParam, std::atomic<float>* globalFilterSweepTimeParam, std::atomic<float>* globalPitchSweepDepthParam, std::atomic<float>* globalLayerBalanceParam, std::atomic<float>* globalLayerDelayParam, std::atomic<float>* globalLayerDetuneParam);

private:
    juce::Synthesiser synth;
    mutable juce::CriticalSection synthLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadPlaybackEngine)
};
