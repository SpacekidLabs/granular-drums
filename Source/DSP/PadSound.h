#pragma once

#include <JuceHeader.h>

// The audio of one pad and what its seed chose for it. Never changes once made,
// so the audio thread reads it without locking.
class PadSound : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<PadSound>;

    PadSound (const juce::AudioBuffer<float>& source, double fileSampleRate, int startSample, int numSamples, int seed, const juce::String& category);

    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0; // of the file, not of the host
    float gain = 1.0f;
    int seed = 1;
    double pitchSweepLen = 0.0;
    double densitySweepRatio = 0.0;
    double pitchOffset = 0.0;
    bool noisy = false;
};
