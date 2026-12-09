#include "SampleCodec.h"
#include <cmath>

namespace SampleCodec
{
namespace
{
bool fitsIntegers (const juce::AudioBuffer<float>& buffer, int bits)
{
    const float scale = (float) (1 << (bits - 1));
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const auto* data = buffer.getReadPointer (ch);
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            const float scaled = data[i] * scale;
            if (! (scaled >= -scale && scaled < scale) || scaled != std::floor (scaled) || (scaled == 0.0f && std::signbit (scaled)))
                return false;
        }
    }
    return true;
}

juce::MemoryBlock encodeFlac (const juce::AudioBuffer<float>& buffer, double sampleRate, int bits, float gain = 1.0f)
{
    juce::MemoryBlock block;
    juce::FlacAudioFormat flac;
    auto* stream = new juce::MemoryOutputStream (block, false);
    std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (stream, juce::jlimit (1.0, 655350.0, sampleRate),
                                                                           (unsigned) buffer.getNumChannels(), bits, {}, 5));
    if (writer == nullptr)
    {
        delete stream;
        return {};
    }

    const float scale = (float) (1 << (bits - 1));
    constexpr int chunk = 4096;
    std::vector<std::vector<int>> ints ((size_t) buffer.getNumChannels(), std::vector<int> (chunk));
    std::vector<const int*> pointers;
    for (auto& channel : ints)
        pointers.push_back (channel.data());
    pointers.push_back (nullptr);

    for (int pos = 0; pos < buffer.getNumSamples(); pos += chunk)
    {
        const int n = juce::jmin (chunk, buffer.getNumSamples() - pos);
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            for (int i = 0; i < n; ++i)
                ints[(size_t) ch][(size_t) i] = juce::jlimit ((int) -scale, (int) scale - 1, juce::roundToInt (buffer.getSample (ch, pos + i) / gain * scale)) * (1 << (32 - bits));
        if (! writer->write (pointers.data(), n))
            return {};
    }
    writer.reset();
    return block;
}

bool identical (const juce::AudioBuffer<float>& a, const juce::AudioBuffer<float>& b)
{
    if (a.getNumChannels() != b.getNumChannels() || a.getNumSamples() != b.getNumSamples())
        return false;
    for (int ch = 0; ch < a.getNumChannels(); ++ch)
        if (std::memcmp (a.getReadPointer (ch), b.getReadPointer (ch), sizeof (float) * (size_t) a.getNumSamples()) != 0)
            return false;
    return true;
}
}

Encoded encode (const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    for (int bits : { 16, 24 })
    {
        if (! fitsIntegers (buffer, bits))
            continue;

        Encoded encoded { "flac" + juce::String (bits), encodeFlac (buffer, sampleRate, bits) };
        juce::AudioBuffer<float> check;
        if (decode (encoded.format, encoded.data, buffer.getNumChannels(), buffer.getNumSamples(), check) && identical (buffer, check))
            return encoded;
    }

    // Float audio as 24-bit FLAC, about five times smaller than raw floats (#48). It differs from
    // the file by at most one 24-bit step (-144 dB). Peaks above 0 dB are first brought under it
    // by a power of two, which the format names and decoding undoes.
    const float peak = buffer.getMagnitude (0, buffer.getNumSamples());
    const int shift = peak >= 1.0f ? (int) std::floor (std::log2 (peak)) + 1 : 0;
    const float gain = std::ldexp (1.0f, shift);
    return { shift == 0 ? juce::String ("flac24") : "flac24shift" + juce::String (shift), encodeFlac (buffer, sampleRate, 24, gain) };
}

bool decode (const juce::String& format, const juce::MemoryBlock& data, int numChannels, int numSamples, juce::AudioBuffer<float>& destination)
{
    if (numChannels <= 0 || numSamples <= 0 || data.isEmpty())
        return false;

    if (format.startsWith ("flac"))
    {
        juce::FlacAudioFormat flac;
        std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, false), true));
        if (reader == nullptr || (int) reader->numChannels != numChannels || reader->lengthInSamples != numSamples)
            return false;
        destination.setSize (numChannels, numSamples);
        if (! reader->read (&destination, 0, numSamples, 0, true, true))
            return false;
        if (format.startsWith ("flac24shift"))
            destination.applyGain (std::ldexp (1.0f, format.fromFirstOccurrenceOf ("shift", false, false).getIntValue()));
        return true;
    }

    // Sessions up to 0.5.0 kept float audio raw
    if (format != "float32" || data.getSize() < (size_t) numChannels * (size_t) numSamples * sizeof (float))
        return false;

    destination.setSize (numChannels, numSamples);
    juce::MemoryInputStream in (data, false);
    for (int i = 0; i < numSamples; ++i)
        for (int ch = 0; ch < numChannels; ++ch)
            destination.setSample (ch, i, in.readFloat());
    return true;
}
}
