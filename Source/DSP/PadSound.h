#pragma once

#include "PadRole.h"

// The audio of one pad, with its level set for the pad's role. Never changes once made,
// so the audio thread reads it without locking.
class PadSound : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<PadSound>;

    PadSound (const juce::AudioBuffer<float>& source, double fileSampleRate, int startSample, int numSamples, int seed, int pad);

    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0; // of the file, not of the host
    float gain = 1.0f;
    int seed = 1;
    RoleShape shape;

private:
    float measureGain() const;
};
