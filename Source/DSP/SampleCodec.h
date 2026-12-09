#pragma once

#include <JuceHeader.h>

// How a sample is kept inside a session: 16 or 24-bit FLAC, exact for integer files. Float
// files become 24-bit FLAC too, within one 24-bit step, louder ones shifted under 0 dB (#48).
// Sessions up to 0.5.0 kept float audio raw ("float32"), and still open.
namespace SampleCodec
{
struct Encoded
{
    juce::String format; // "flac16", "flac24", "flac24shift<n>" (times 2^n), or "float32" from older sessions
    juce::MemoryBlock data;
};

Encoded encode (const juce::AudioBuffer<float>&, double sampleRate);
bool decode (const juce::String& format, const juce::MemoryBlock&, int numChannels, int numSamples, juce::AudioBuffer<float>& destination);
}
