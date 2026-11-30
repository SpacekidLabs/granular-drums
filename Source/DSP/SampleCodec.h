#pragma once

#include <JuceHeader.h>

// How a sample is kept inside a session: FLAC when that is exact, 32-bit float when
// it isn't (peaks above 0 dB, float files).
namespace SampleCodec
{
struct Encoded
{
    juce::String format; // "flac16", "flac24" or "float32"
    juce::MemoryBlock data;
};

Encoded encode (const juce::AudioBuffer<float>&, double sampleRate);
bool decode (const juce::String& format, const juce::MemoryBlock&, int numChannels, int numSamples, juce::AudioBuffer<float>& destination);
}
