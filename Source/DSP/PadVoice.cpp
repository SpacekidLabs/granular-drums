#include "PadVoice.h"
#include <cmath>

namespace
{
// Level falls with velocity to this power: -9 dB at half, -30 dB at a tenth
constexpr float velocityCurve = 1.5f;

inline float interpolateCubic (float ym1, float y0, float y1, float y2, float frac)
{
    const float a = -0.5f * ym1 + 1.5f * y0 - 1.5f * y1 + 0.5f * y2;
    const float b = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c = -0.5f * ym1 + 0.5f * y1;
    return ((a * frac + b) * frac + c) * frac + y0;
}

inline float readSource (const float* data, int length, int index, float frac)
{
    auto at = [data, length] (int i) { return data[juce::jlimit (0, length - 1, i)]; };
    return interpolateCubic (at (index - 1), at (index), at (index + 1), at (index + 2), frac);
}
}

void PadVoice::start (PadSound::Ptr soundToPlay, int padIndex, float velocity, const PadSettings& s, double newSampleRate, juce::uint32 hitSeed)
{
    sound = soundToPlay;
    pad = padIndex;
    active = sound != nullptr && sound->audio.getNumSamples() > 1;
    if (! active)
        return;

    random.seed (hitSeed);
    sampleRate = newSampleRate;
    sourceStep = sound->sampleRate / sampleRate;
    fading = false;
    fadeGain = 1.0f;
    phase = 0;
    velocityGain = std::pow (juce::jlimit (0.0f, 1.0f, velocity), velocityCurve);

    hitDecayJitter = 1.0 + 0.15 * random.nextBipolar();
    hitFilterSweepScale = (0.8 + velocity * 0.4) * (1.0 + 0.2 * random.nextBipolar());
    hitPitchSweepLength = sampleRate * sound->pitchSweepLen * (1.0 + 0.2 * random.nextBipolar());
    hitDensitySweepJitter = 1.0 + 0.2 * random.nextBipolar();

    // Harder hits start higher
    startPitch = (sound->noisy ? 0.0 : s.pitchSweepDepth) + (velocity - 0.7) * 3.0 + 1.5 * random.nextBipolar();
    hitPitchJitter = random.nextBipolar() * s.drift;

    filterS1[0] = filterS1[1] = filterS2[0] = filterS2[1] = 0.0;
    mainPlayhead = 0.0;
    directPlayhead = 0.0;
    samplesUntilNextGrain = 0.0;
    for (auto& g : grains)
        g.active = false;
}

void PadVoice::fadeOut()
{
    if (active && ! fading)
    {
        fading = true;
        fadeStep = (float) (1.0 / juce::jmax (1.0, sampleRate * fadeOutSeconds));
    }
}

void PadVoice::stop()
{
    active = false;
    sound = nullptr;
}

void PadVoice::spawnGrain (double startPos, double rate, const PadSettings& s)
{
    const int sourceLength = sound->audio.getNumSamples();

    for (auto& g : grains)
    {
        if (g.active)
            continue;

        g.active = true;
        const double progress = ampLength > 0 ? juce::jmin (1.0, (double) phase / ampLength) : 0.0;

        const double jitterSamples = juce::jmin (sound->sampleRate * s.grainSprayMs * 0.001, sourceLength * 0.25);
        const double offset = random.nextBipolar() * jitterSamples;

        const double pitchJitter = random.nextBipolar() * s.grainPitchJitter * (1.0 + progress * 2.0);
        const double step = rate * (1.0 + 0.02 * random.nextBipolar()) * std::pow (2.0, pitchJitter / 12.0);

        // The grain's length in the output, kept to what the source can feed at this rate
        double grainSamples = sampleRate * s.grainSizeMs * 0.001
                              * juce::jmax (0.01, 1.0 + s.grainSizeJitter * random.nextBipolar());
        grainSamples = juce::jmax (grainSamples, sampleRate * 0.002);
        grainSamples = juce::jmax (4.0, juce::jmin (grainSamples, sourceLength * 0.5 / step));
        g.windowInc = 1.0 / grainSamples;

        const double span = grainSamples * step;
        const double start = juce::jlimit (0.0, juce::jmax (0.0, sourceLength - span - 1.0), startPos + offset);
        const bool reversed = random.next() < s.reverse * (0.5 + progress * 0.5);
        g.rate = reversed ? -step : step;
        g.position = reversed ? juce::jmin (start + span, sourceLength - 1.0) : start;

        g.windowPhase = 0.0;
        g.amp = 1.0f + 0.1f * random.nextBipolar();

        const float maxPan = juce::jmin (1.0f, s.panJitter * (1.0f + (float) progress));
        const float angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + random.nextBipolar() * maxPan);
        g.panL = std::cos (angle);
        g.panR = std::sin (angle);
        return;
    }
}

void PadVoice::render (float* left, float* right, int numSamples, const PadSettings& s)
{
    if (! active)
        return;

    const auto& source = sound->audio;
    const int sourceLength = source.getNumSamples();
    const float* sourceL = source.getReadPointer (0);
    const float* sourceR = source.getNumChannels() > 1 ? source.getReadPointer (1) : nullptr;

    ampLength = (int) (sampleRate * s.decay * hitDecayJitter);
    int attackSamples = (int) (sampleRate * 0.0015);
    int decaySamples = (int) (sampleRate * 0.050);
    const double sustainLevel = 0.05 + 0.1 * s.decay;
    int releaseSamples = ampLength - attackSamples - decaySamples;
    if (releaseSamples < 1)
    {
        attackSamples = (int) (ampLength * 0.05);
        decaySamples = (int) (ampLength * 0.25);
        releaseSamples = juce::jmax (1, ampLength - attackSamples - decaySamples);
    }

    const double filterLength = sampleRate * s.filterSweepTime * hitFilterSweepScale;
    const double densityLength = sampleRate * s.decay * sound->densitySweepRatio * hitDensitySweepJitter;
    const int layerDelaySamples = (int) (sampleRate * s.layerDelayMs * 0.001);
    const double layerDetuneMult = std::pow (2.0, s.layerDetune / 12.0);
    const int transientStartFade = (int) (sampleRate * 0.008);
    const int transientEndFade = (int) (sampleRate * 0.020);
    const double maxPlayhead = juce::jmax (0.0, sourceLength - sound->sampleRate * 0.060);
    const float directWeight = (1.0f - s.layerBalance) * 2.0f;
    const float granularWeight = s.layerBalance * 2.0f;

    auto curve = [this] (double length, double power)
    {
        const double progress = length > 0.0 ? juce::jmin (1.0, phase / length) : 1.0;
        return std::pow (1.0 - progress, power);
    };

    for (int i = 0; i < numSamples; ++i)
    {
        double directMix = 1.0;
        if (phase >= transientEndFade)
        {
            directMix = 0.0;
        }
        else if (phase >= transientStartFade)
        {
            const double p = (double) (phase - transientStartFade) / (transientEndFade - transientStartFade);
            directMix = 1.0 - p * p * (3.0 - 2.0 * p);
        }

        // Hold the playhead near the end, so the tail stays granular
        mainPlayhead = juce::jmin (mainPlayhead, maxPlayhead);

        const double filterCurve = curve (filterLength, 3.0);
        const double pitchSemitones = sound->pitchOffset + s.pitch + hitPitchJitter + curve (hitPitchSweepLength, 6.0) * startPitch;
        const double pitch = sourceStep * std::pow (2.0, pitchSemitones / 12.0);
        const double density = 5.0 + curve (densityLength, 4.0) * 145.0;

        const double cutoff = sound->noisy ? 200.0 + filterCurve * 5800.0 : 1200.0 + filterCurve * 18800.0;
        const double g = juce::jlimit (0.001, 20.0, std::tan (juce::MathConstants<double>::pi * juce::jmin (cutoff / sampleRate, 0.49)));
        const double r = 1.0 / s.filterRes;
        const double a1 = 1.0 / (1.0 + g * (g + r));

        double amp;
        if (phase < attackSamples)
            amp = (double) phase / attackSamples;
        else if (phase < attackSamples + decaySamples)
            amp = sustainLevel + (1.0 - sustainLevel) * std::pow (1.0 - (double) (phase - attackSamples) / decaySamples, 3.0);
        else
            amp = sustainLevel * std::pow (1.0 - juce::jmin (1.0, (double) (phase - attackSamples - decaySamples) / releaseSamples), 3.0);

        if (phase >= ampLength || (phase > attackSamples && amp <= 0.001) || (fading && fadeGain <= 0.0f))
        {
            stop();
            return;
        }

        if (phase >= layerDelaySamples)
        {
            if (samplesUntilNextGrain <= 0.0)
            {
                spawnGrain (mainPlayhead, pitch * layerDetuneMult, s);
                samplesUntilNextGrain = (sampleRate / density) * (1.0 + 0.1 * random.nextBipolar());
            }
            samplesUntilNextGrain -= 1.0;
        }

        float directL = 0.0f, directR = 0.0f;
        if (directMix > 0.0)
        {
            const int index = (int) directPlayhead;
            if (index + 1 < sourceLength)
            {
                const float frac = (float) (directPlayhead - index);
                directL = readSource (sourceL, sourceLength, index, frac);
                directR = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : directL;
                if (s.mono)
                    directL = directR = (directL + directR) * 0.5f * 0.7071f;
                directL *= (float) amp;
                directR *= (float) amp;
            }
            directPlayhead += pitch;
        }

        // Sparse grains are boosted, so the texture doesn't thin out with the density
        const float grainAmp = (float) (amp * (1.0 + (1.0 - (density - 5.0) / 145.0) * 1.5));
        float grainL = 0.0f, grainR = 0.0f;
        for (auto& grain : grains)
        {
            if (! grain.active)
                continue;

            const int index = (int) grain.position;
            if (index >= 0 && index + 1 < sourceLength)
            {
                const float window = (float) (0.5 * (1.0 - std::cos (juce::MathConstants<double>::twoPi * grain.windowPhase)));
                const float frac = (float) (grain.position - index);
                float l = readSource (sourceL, sourceLength, index, frac);
                float rr = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : l;
                const float gainNow = window * grain.amp * grainAmp;
                if (s.mono)
                {
                    const float m = (l + rr) * 0.5f * 0.7071f * gainNow;
                    grainL += m;
                    grainR += m;
                }
                else
                {
                    grainL += l * gainNow * grain.panL;
                    grainR += rr * gainNow * grain.panR;
                }
            }

            grain.position += grain.rate;
            grain.windowPhase += grain.windowInc;
            if (grain.windowPhase >= 1.0 || grain.position >= sourceLength || grain.position < 0.0)
                grain.active = false;
        }

        const float level = sound->gain * velocityGain;
        double out[2] = { (double) ((directL * (float) directMix * directWeight + grainL * (float) (1.0 - directMix) * granularWeight) * level),
                          (double) ((directR * (float) directMix * directWeight + grainR * (float) (1.0 - directMix) * granularWeight) * level) };

        for (int ch = 0; ch < 2; ++ch)
        {
            const double hp = (out[ch] - (r + g) * filterS1[ch] - filterS2[ch]) * a1;
            const double bp = g * hp + filterS1[ch];
            const double lp = g * bp + filterS2[ch];
            filterS1[ch] = 2.0 * bp - filterS1[ch];
            filterS2[ch] = 2.0 * lp - filterS2[ch];
            out[ch] = sound->noisy ? hp : lp;
        }

        if (fading)
        {
            fadeGain = juce::jmax (0.0f, fadeGain - fadeStep);
            const float smooth = fadeGain * fadeGain * (3.0f - 2.0f * fadeGain);
            out[0] *= smooth;
            out[1] *= smooth;
        }

        lastLeft = (float) out[0];
        lastRight = (float) out[1];
        left[i] += lastLeft;
        if (right != nullptr)
            right[i] += lastRight;

        mainPlayhead += sourceStep;
        ++phase;
    }
}
