#include "PadSound.h"
#include <cmath>

namespace
{
constexpr float maxBoost = 30.0f;
}

PadSound::PadSound (const juce::AudioBuffer<float>& source, double fileSampleRate, int startSample, int numSamples, int seedToUse, int pad,
                    const SourceProfile* profile)
    : sampleRate (fileSampleRate > 0.0 ? fileSampleRate : 44100.0), seed (seedToUse != 0 ? seedToUse : 1), shape (roleShape (pad))
{
    startSample = juce::jlimit (0, source.getNumSamples(), startSample);
    numSamples = juce::jlimit (0, source.getNumSamples() - startSample, numSamples);

    const int channels = juce::jmin (2, source.getNumChannels());
    auto& audio = *samples;
    audio.setSize (channels, numSamples);

    for (int ch = 0; ch < channels; ++ch)
        audio.copyFrom (ch, 0, source, ch, startSample, numSamples);

    if (profile != nullptr)
    {
        isSource = true;
        shape = SourceCharacter::shapeFor (pad, *profile);
        cutoffRatio = shape.cutoff / roleShape (pad).cutoff;
        body = SourceCharacter::findBody (audio, sampleRate, shape.bodyHz);
    }

    gain = measureGain();

    const int fadeIn = juce::jmin (juce::roundToInt (sampleRate * 0.0005), numSamples / 10);
    const int fadeOut = juce::jmin (juce::roundToInt (sampleRate * 0.015), numSamples / 5);
    audio.applyGainRamp (0, fadeIn, 0.0f, 1.0f);
    audio.applyGainRamp (numSamples - fadeOut, fadeOut, 1.0f, 0.0f);
}

PadSound::Ptr PadSound::makeOwn (const juce::AudioBuffer<float>& file, double fileSampleRate, int seedToUse, int pad)
{
    Ptr sound (new PadSound());
    sound->isOwn = true;
    sound->sampleRate = fileSampleRate > 0.0 ? fileSampleRate : 44100.0;
    sound->seed = seedToUse != 0 ? seedToUse : 1;

    // The role keeps its filter's kind and its body's note; what it does to a slice by itself goes
    sound->shape = roleShape (pad);
    sound->shape.pitch = 0.0;
    sound->shape.pitchSweepScale = 0.0;
    sound->shape.pitchSweepSeconds = 0.0;
    sound->shape.sweepOctaves = 0.0f;

    auto& audio = *sound->samples;
    const int channels = juce::jmin (2, file.getNumChannels());
    audio.setSize (channels, file.getNumSamples());
    for (int ch = 0; ch < channels; ++ch)
        audio.copyFrom (ch, 0, file, ch, 0, file.getNumSamples());
    sound->gain = juce::jmin (maxBoost, 0.8f / juce::jmax (0.0001f, audio.getMagnitude (0, audio.getNumSamples())));
    return sound;
}

void PadSound::shareAudioOf (const PadSound& other)
{
    jassert (audio().getNumSamples() == other.audio().getNumSamples() && audio().getNumChannels() == other.audio().getNumChannels());
    samples = other.samples;
}

// Peak near 0.8 of what the role's filter lets through, with the boost capped
float PadSound::measureGain() const
{
    const double ratio = std::pow (2.0, shape.pitch / 12.0);
    const double cutoff = juce::jlimit (10.0, sampleRate * 0.45, shape.cutoff / ratio);
    const auto coefficients = shape.filter == PadFilter::highPass ? juce::IIRCoefficients::makeHighPass (sampleRate, cutoff)
                                                                  : juce::IIRCoefficients::makeLowPass (sampleRate, cutoff);
    float peak = 0.0f;
    for (int ch = 0; ch < audio().getNumChannels(); ++ch)
    {
        juce::IIRFilter filters[2];
        for (auto& f : filters)
            f.setCoefficients (coefficients);
        const auto* data = audio().getReadPointer (ch);
        for (int i = 0; i < audio().getNumSamples(); ++i)
        {
            float v = data[i];
            for (int stage = 0; stage < shape.filterStages; ++stage)
                v = filters[stage].processSingleSampleRaw (v);
            peak = juce::jmax (peak, std::abs (v));
        }
    }
    return juce::jmin (maxBoost, 0.8f / juce::jmax (0.0001f, peak));
}
