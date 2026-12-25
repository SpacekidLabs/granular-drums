#pragma once

#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include <complex>

namespace gdtest
{
// The kits after Init: the factory kits first, then yours
inline std::vector<GranularDrumsProcessor::Kit> kitsAfterInit()
{
    auto kits = GranularDrumsProcessor::getKits();
    kits.erase (kits.begin());
    return kits;
}

using Buffer = juce::AudioBuffer<float>;

// Lets JUCE deliver what was posted to the message thread
void pumpMessages (int milliseconds);

struct PlayHead : juce::AudioPlayHead
{
    juce::Optional<PositionInfo> getPosition() const override { return info; }
    PositionInfo info;
};

inline juce::File tempDir()
{
    auto dir = juce::File (juce::SystemStats::getEnvironmentVariable ("TMPDIR", "/tmp")).getChildFile ("granular-drums-tests");
    dir.createDirectory();
    return dir;
}

inline juce::File writeWav (const juce::String& name, const Buffer& buffer, double sampleRate, int bits = 24)
{
    auto file = tempDir().getChildFile (name);
    file.deleteFile();
    juce::WavAudioFormat format;
    std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
        new juce::FileOutputStream (file), sampleRate, (unsigned) buffer.getNumChannels(), bits, {}, 0));
    writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples());
    return file;
}

inline Buffer sine (double frequency, double seconds, double sampleRate, float level = 0.5f, int channels = 1)
{
    Buffer b (channels, juce::roundToInt (seconds * sampleRate));
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (ch, i, level * (float) std::sin (juce::MathConstants<double>::twoPi * frequency * i / sampleRate));
    return b;
}

inline Buffer noise (double seconds, double sampleRate, float level = 0.5f, int channels = 1, int seed = 1)
{
    juce::Random r (seed);
    Buffer b (channels, juce::roundToInt (seconds * sampleRate));
    for (int ch = 0; ch < channels; ++ch)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (ch, i, level * (r.nextFloat() * 2.0f - 1.0f));
    return b;
}

// A bar of decaying hits (low, noisy, tonal) with the onsets known
inline Buffer hitLoop (int hits, double secondsPerHit, double sampleRate, double firstOnset = 0.05, int channels = 1)
{
    juce::Random r (7);
    Buffer b (channels, juce::roundToInt ((firstOnset + hits * secondsPerHit) * sampleRate));
    b.clear();
    for (int h = 0; h < hits; ++h)
    {
        const int start = juce::roundToInt ((firstOnset + h * secondsPerHit) * sampleRate);
        const double f = 70.0 * std::pow (1.5, h);
        for (int i = 0; start + i < b.getNumSamples() && i < (int) (secondsPerHit * sampleRate); ++i)
        {
            const double t = i / sampleRate;
            const double env = std::exp (-t * 18.0) * juce::jmin (1.0, t / 0.0005);
            const float s = (float) (env * 0.6 * (h % 3 == 0 ? std::sin (juce::MathConstants<double>::twoPi * juce::jmin (f, 8000.0) * t)
                                                             : (r.nextFloat() * 2.0 - 1.0)));
            for (int ch = 0; ch < channels; ++ch)
                b.setSample (ch, start + i, s);
        }
    }
    return b;
}

inline float rms (const Buffer& b, int start, int num, int channel = 0)
{
    num = juce::jmin (num, b.getNumSamples() - start);
    return num > 0 ? b.getRMSLevel (channel, start, num) : 0.0f;
}

inline float db (float gain) { return juce::Decibels::gainToDecibels (gain, -200.0f); }

// Largest sample-to-sample step in a range
inline float maxStep (const Buffer& b, int start, int end, int channel = 0)
{
    float m = 0.0f;
    for (int i = juce::jmax (1, start); i < juce::jmin (end, b.getNumSamples()); ++i)
        m = juce::jmax (m, std::abs (b.getSample (channel, i) - b.getSample (channel, i - 1)));
    return m;
}

// Power per band from one Hann-windowed FFT
struct Spectrum
{
    Spectrum (const Buffer& b, int start, int order, double sr, int channel = 0) : sampleRate (sr), size (1 << order), power ((size_t) size / 2)
    {
        juce::dsp::FFT fft (order);
        std::vector<float> data ((size_t) size * 2, 0.0f);
        for (int i = 0; i < size; ++i)
            if (start + i < b.getNumSamples())
                data[(size_t) i] = b.getSample (channel, start + i)
                                   * (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / size));
        fft.performFrequencyOnlyForwardTransform (data.data());
        for (size_t i = 0; i < power.size(); ++i)
            power[i] = (double) data[i] * data[i];
    }

    double band (double lo, double hi) const
    {
        double sum = 0.0;
        for (size_t i = 1; i < power.size(); ++i)
        {
            const double f = (double) i * sampleRate / size;
            if (f >= lo && f < hi)
                sum += power[i];
        }
        return sum;
    }

    double centroid() const
    {
        double sum = 0.0, weighted = 0.0;
        for (size_t i = 1; i < power.size(); ++i)
        {
            sum += power[i];
            weighted += power[i] * (double) i * sampleRate / size;
        }
        return sum > 0.0 ? weighted / sum : 0.0;
    }

    // Strongest partial, with parabolic interpolation
    double peakFrequency() const
    {
        size_t best = 1;
        for (size_t i = 1; i + 1 < power.size(); ++i)
            if (power[i] > power[best])
                best = i;
        const double a = std::log (power[best - 1] + 1e-30), m = std::log (power[best] + 1e-30), c = std::log (power[best + 1] + 1e-30);
        return ((double) best + 0.5 * (a - c) / (a - 2.0 * m + c)) * sampleRate / size;
    }

    double sampleRate;
    int size;
    std::vector<double> power;
};

struct MidiHit
{
    int sample = 0;
    juce::MidiMessage message;
};

// A processor with a host around it
struct Rig
{
    explicit Rig (double sr = 48000.0, int block = 512) : sampleRate (sr), blockSize (block)
    {
        proc.setRandomSeed (1);
        proc.setPlayConfigDetails (0, 2, sr, block);
        proc.prepareToPlay (sr, block);
        proc.setMasterBypassForTests (true);
    }

    void set (const juce::String& id, float value)
    {
        auto* p = proc.getAPVTS().getParameter (id);
        jassert (p != nullptr);
        if (p != nullptr)
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    }

    float get (const juce::String& id) { return proc.getAPVTS().getRawParameterValue (id)->load(); }

    bool load (const juce::File& file)
    {
        proc.startAnalysis (file);
        for (int i = 0; i < 2000 && proc.isAnalyzing(); ++i)
            pumpMessages (5);
        pumpMessages (30);
        return proc.getSample() != nullptr && proc.getLoadError().isEmpty();
    }

    bool load (const Buffer& buffer, double fileRate, const juce::String& name = "source.wav")
    {
        return load (writeWav (name, buffer, fileRate, 32));
    }

    Buffer render (int numSamples, std::vector<MidiHit> hits = {})
    {
        const int channels = everyOutput ? proc.getTotalNumOutputChannels() : 2;
        Buffer out (channels, numSamples);
        for (int pos = 0; pos < numSamples; pos += blockSize)
        {
            const int n = juce::jmin (blockSize, numSamples - pos);
            Buffer block (channels, n);
            block.clear();
            juce::MidiBuffer midi;
            for (auto& h : hits)
                if (h.sample >= pos && h.sample < pos + n)
                    midi.addEvent (h.message, h.sample - pos);
            if (beforeBlock)
                beforeBlock (pos, n);
            proc.processBlock (block, midi);
            for (int ch = 0; ch < channels; ++ch)
                out.copyFrom (ch, pos, block, ch, 0, n);
        }
        return out;
    }

    static MidiHit on (int pad, int sample = 0, float velocity = 1.0f)
    {
        return { sample, juce::MidiMessage::noteOn (1, 36 + pad, velocity) };
    }

    static MidiHit off (int pad, int sample) { return { sample, juce::MidiMessage::noteOff (1, 36 + pad) }; }

    GranularDrumsProcessor proc;
    double sampleRate;
    int blockSize;
    std::function<void (int, int)> beforeBlock;
    bool everyOutput = false; // render() gives the DAW channels too
};
}
