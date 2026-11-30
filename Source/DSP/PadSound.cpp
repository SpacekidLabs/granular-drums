#include "PadSound.h"

PadSound::PadSound (const juce::AudioBuffer<float>& source, double fileSampleRate, int startSample, int numSamples, int seedToUse, const juce::String& category)
    : sampleRate (fileSampleRate > 0.0 ? fileSampleRate : 44100.0), seed (seedToUse != 0 ? seedToUse : 1), noisy (category == "noise")
{
    startSample = juce::jlimit (0, source.getNumSamples(), startSample);
    numSamples = juce::jlimit (0, source.getNumSamples() - startSample, numSamples);

    const int channels = juce::jmin (2, source.getNumChannels());
    audio.setSize (channels, numSamples);

    float peak = 0.0001f;
    for (int ch = 0; ch < channels; ++ch)
    {
        audio.copyFrom (ch, 0, source, ch, startSample, numSamples);
        peak = juce::jmax (peak, audio.getMagnitude (ch, 0, numSamples));
    }

    // Peak near 0.8, with the boost capped
    gain = juce::jmin (10.0f, 0.8f / peak);

    const int fadeIn = juce::jmin (juce::roundToInt (sampleRate * 0.0005), numSamples / 10);
    const int fadeOut = juce::jmin (juce::roundToInt (sampleRate * 0.015), numSamples / 5);
    audio.applyGainRamp (0, fadeIn, 0.0f, 1.0f);
    audio.applyGainRamp (numSamples - fadeOut, fadeOut, 1.0f, 0.0f);

    juce::Random rand (seed);
    rand.nextDouble();
    pitchSweepLen = 0.03 + rand.nextDouble() * 0.03;
    densitySweepRatio = 0.7 + rand.nextDouble() * 0.2;
    rand.nextDouble();
    pitchOffset = -6.0 + rand.nextDouble() * 12.0;

    if (category == "body")
    {
        rand.nextDouble();
        pitchSweepLen = 0.015 + rand.nextDouble() * 0.015;
        pitchOffset = -18.0 - rand.nextDouble() * 12.0;
        densitySweepRatio = 0.4 + rand.nextDouble() * 0.2;
    }
    else if (category == "noise")
    {
        pitchSweepLen = 0.0;
        pitchOffset = 12.0 + rand.nextDouble() * 18.0;
        densitySweepRatio = 0.8 + rand.nextDouble() * 0.2;
    }
}
