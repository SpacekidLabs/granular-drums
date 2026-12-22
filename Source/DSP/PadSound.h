#pragma once

#include "SourceCharacter.h"

// The audio of one pad, with its level set for the pad's role. Never changes once made,
// so the audio thread reads it without locking.
class PadSound : public juce::ReferenceCountedObject
{
public:
    using Ptr = juce::ReferenceCountedObjectPtr<PadSound>;

    // With a profile it is the pad's sound for Character: Source
    PadSound (const juce::AudioBuffer<float>& source, double fileSampleRate, int startSample, int numSamples, int seed, int pad,
              const SourceProfile* profile = nullptr);

    // This pad's Source sound made of the same slice: it lets go of its own copy and plays the other's
    void shareAudioOf (const PadSound& other);

    const juce::AudioBuffer<float>& audio() const { return *samples; }
    double sampleRate = 44100.0; // of the file, not of the host
    float gain = 1.0f;
    int seed = 1;
    RoleShape shape;

    // Character: Source
    bool isSource = false;
    SourceBody body;          // of a Source sound: the slice's own partials
    float cutoffRatio = 1.0f; // of a Source sound: where its filter rests, to the role's
    Ptr source;               // of a Classic sound: the same pad's Source sound, so that a hit can pick either

private:
    std::shared_ptr<juce::AudioBuffer<float>> samples = std::make_shared<juce::AudioBuffer<float>>();
    float measureGain() const;
};
