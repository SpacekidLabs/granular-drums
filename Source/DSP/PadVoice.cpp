#include "PadVoice.h"
#include <bit>
#include <cmath>

namespace
{
// Level falls with velocity to this power: -9 dB at half, -30 dB at a tenth
constexpr float velocityCurve = 1.5f;

// Soft hits are darker: octaves the low-pass roles' filter comes down, and octaves
// a gentle low-pass comes down from 20 kHz on every role, from full velocity to none
constexpr double velocityFilterOctaves = 2.0;
constexpr double velocityToneOctaves = 4.0;

// After the hold the level falls to this, at this speed, whatever the decay; the
// decay shapes what is left. It keeps the punch of long hits.
constexpr double punchFloor = 0.45;
constexpr double punchSeconds = 0.018;

constexpr double bodyGain = 0.8;

// Grain density at the end of its sweep, as a share of where it starts
constexpr double sparsest = 1.0 / 30.0;

// Pitch and filter follow their sweeps in steps of this many samples
constexpr int controlInterval = 8;

struct HannTable
{
    HannTable()
    {
        for (int i = 0; i <= size; ++i)
            values[i] = (float) (0.5 - 0.5 * std::cos (juce::MathConstants<double>::twoPi * i / size));
        values[size + 1] = 0.0f;
    }
    static constexpr int size = 2048;
    float values[size + 2];
};
const HannTable hannTable;

inline float hann (double phase)
{
    const double at = phase * HannTable::size;
    const int index = juce::jlimit (0, (int) HannTable::size, (int) at);
    return hannTable.values[index] + (hannTable.values[index + 1] - hannTable.values[index]) * (float) (at - index);
}

inline float interpolateCubic (float ym1, float y0, float y1, float y2, float frac)
{
    const float a = -0.5f * ym1 + 1.5f * y0 - 1.5f * y1 + 0.5f * y2;
    const float b = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c = -0.5f * ym1 + 0.5f * y1;
    return ((a * frac + b) * frac + c) * frac + y0;
}

inline float readSource (const float* data, int length, int index, float frac)
{
    // Away from the ends no tap needs keeping inside the sample
    if (index >= 1 && index + 2 < length)
        return interpolateCubic (data[index - 1], data[index], data[index + 1], data[index + 2], frac);
    auto at = [data, length] (int i) { return data[juce::jlimit (0, length - 1, i)]; };
    return interpolateCubic (at (index - 1), at (index), at (index + 1), at (index + 2), frac);
}
}

namespace
{
// Equal power, and unchanged in the middle
void panGains (const PadSettings& s, double* gains)
{
    const double angle = (s.pan + 1.0) * juce::MathConstants<double>::pi * 0.25;
    gains[0] = s.level * std::cos (angle) * juce::MathConstants<double>::sqrt2;
    gains[1] = s.level * std::sin (angle) * juce::MathConstants<double>::sqrt2;
}
}

void PadVoice::start (PadSound::Ptr soundToPlay, int padIndex, float velocity, const PadSettings& padSettings, const StepLocks& stepLocks, double newSampleRate, juce::uint32 hitSeed)
{
    locks = stepLocks;
    auto s = padSettings;
    locks.apply (s);

    sound = soundToPlay;
    pad = padIndex;
    active = sound != nullptr && sound->audio.getNumSamples() > 1;
    if (! active)
        return;

    character.seed ((juce::uint32) sound->seed);
    random.seed (hitSeed);
    variation = s.variation * 2.0f;
    sampleRate = newSampleRate;
    sourceStep = sound->sampleRate / sampleRate;
    fading = false;
    fadeGain = 1.0f;
    phase = 0;
    attackPhase = holdPhase = decayPhase = densityPhase = filterPhase = 0.0;
    punch = 1.0;
    bodyPhase = 0.0;
    bodyLevel = s.body;
    panGains (s, outputGain);
    direct = s.directToGrains;
    cutoffNow = s.cutoff;
    resonanceNow = s.resonance;
    driveStage.start (s.drive, sampleRate);
    velocityDarkening = 1.0 - juce::jlimit (0.0, 1.0, (double) velocity);
    const double toneHz = 20000.0 * std::pow (2.0, -velocityToneOctaves * velocityDarkening);
    toneCoeff = velocityDarkening > 0.0 ? 1.0 - std::exp (-juce::MathConstants<double>::twoPi * juce::jmin (toneHz, sampleRate * 0.45) / sampleRate) : 1.0;
    tone[0] = tone[1] = 0.0;
    velocityGain = std::pow (juce::jlimit (0.0f, 1.0f, velocity), velocityCurve);

    hitDecayJitter = 1.0 + vary (0.15);
    hitFilterSweepScale = (0.8 + velocity * 0.4) * (1.0 + vary (0.2));
    hitPitchSweepLength = sampleRate * sound->shape.pitchSweepSeconds * (1.0 + vary (0.2));
    hitDensitySweepJitter = 1.0 + vary (0.2);

    // Harder hits start higher
    startPitch = s.pitchSweepDepth * sound->shape.pitchSweepScale + (velocity - 0.7) * 3.0 + vary (1.5);
    hitPitchJitter = vary (0.75);

    for (int stage = 0; stage < 2; ++stage)
        filterS1[stage][0] = filterS1[stage][1] = filterS2[stage][0] = filterS2[stage][1] = 0.0;
    mainPlayhead = 0.0;
    directPlayhead = 0.0;
    samplesUntilNextGrain = 0.0;
    activeGrains = 0;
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

    // The first free grain
    const auto freeGrains = ~activeGrains;
    if (freeGrains == 0)
        return;
    const int index = std::countr_zero (freeGrains);
    activeGrains |= juce::uint64 (1) << index;
    auto& g = grains[(size_t) index];
    {
        const double progress = decayPhase;

        const double jitterSamples = juce::jmin (sound->sampleRate * s.grainSprayMs * 0.001, sourceLength * 0.25);
        const float fixedOffset = character.nextBipolar(), otherOffset = random.nextBipolar();
        const double offset = varied (fixedOffset, otherOffset) * jitterSamples;

        const double pitchJitter = vary (1.0 + progress * 2.0);
        const double step = rate * (1.0 + vary (0.02)) * std::pow (2.0, pitchJitter / 12.0);

        // The grain's length in the output, kept to what the source can feed at this rate
        double grainSamples = sampleRate * s.grainSizeMs * 0.001
                              * juce::jmax (0.01, 1.0 + vary (0.2));
        grainSamples = juce::jmax (grainSamples, sampleRate * 0.002);
        grainSamples = juce::jmax (4.0, juce::jmin (grainSamples, sourceLength * 0.5 / step));
        g.windowInc = 1.0 / grainSamples;

        const double span = grainSamples * step;
        const double start = juce::jlimit (0.0, juce::jmax (0.0, sourceLength - span - 1.0), startPos + offset);
        const float fixedChance = character.next(), otherChance = random.next();
        const bool otherDecides = random.next() < variation;
        const bool reversed = (otherDecides ? otherChance : fixedChance) < s.reverse * (0.5 + progress * 0.5);
        g.rate = reversed ? -step : step;
        g.position = reversed ? juce::jmin (start + span, sourceLength - 1.0) : start;

        g.windowPhase = 0.0;
        g.amp = 1.0f + (float) vary (0.1);

        const float pan = juce::jlimit (-1.0f, 1.0f, (float) vary (0.45 * (1.0 + progress)));
        const float angle = juce::MathConstants<float>::pi * 0.25f * (1.0f + pan);
        g.panL = std::cos (angle);
        g.panR = std::sin (angle);
    }
}

void PadVoice::render (float* left, float* right, int numSamples, const PadSettings& padSettings)
{
    if (! active)
        return;

    auto s = padSettings;
    locks.apply (s);

    const auto& source = sound->audio;
    const int sourceLength = source.getNumSamples();
    const float* sourceL = source.getReadPointer (0);
    const float* sourceR = source.getNumChannels() > 1 ? source.getReadPointer (1) : nullptr;

    const double attackStep = 1.0 / juce::jmax (1.0, sampleRate * s.attackMs * 0.001);
    const double holdStep = 1.0 / juce::jmax (1.0, sampleRate * s.holdMs * 0.001);
    const double decayStep = 1.0 / juce::jmax (1.0, sampleRate * s.decay * hitDecayJitter);
    const double smoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.005)); // of levels while they are moved
    const double controlSmoothing = 1.0 - std::exp (-controlInterval / (sampleRate * 0.005));
    driveStage.setDrive (s.drive);
    double targetGain[2];
    panGains (s, targetGain);
    const double punchCoeff = std::exp (-1.0 / (sampleRate * punchSeconds));
    const double filterDarkening = sound->shape.filter == PadFilter::lowPass ? velocityFilterOctaves * velocityDarkening : 0.0;
    const double filterStep = 1.0 / juce::jmax (1.0, sampleRate * s.filterSweepTime * sound->shape.filterSweepScale * hitFilterSweepScale);
    const double densityStep = 1.0 / juce::jmax (1.0, sampleRate * s.decay * sound->shape.densitySweepRatio * hitDensitySweepJitter);
    const int transientStartFade = (int) (sampleRate * 0.008);
    const int transientEndFade = (int) (sampleRate * 0.020);
    const double maxPlayhead = juce::jmax (0.0, sourceLength - sound->sampleRate * 0.060);

    // The same for the whole block: read once, not past every write to the output
    const auto& shape = sound->shape;
    const int filterStages = shape.filterStages;
    const bool highPass = shape.filter == PadFilter::highPass;
    const float level = sound->gain * velocityGain;
    const bool mono = s.mono;

    auto curve = [this] (double length, double power)
    {
        const double progress = length > 0.0 ? juce::jmin (1.0, phase / length) : 1.0;
        return std::pow (1.0 - progress, power);
    };
    auto cube = [] (double x) { return x * x * x; };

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

        const double densityCurve = cube (1.0 - densityPhase) * (1.0 - densityPhase);
        const double density = s.grainDensity * (sparsest + (1.0 - sparsest) * densityCurve);

        if (phase % controlInterval == 0)
        {
            const double semitones = s.pitch + s.pitchMacro + hitPitchJitter + curve (hitPitchSweepLength, 6.0) * startPitch;
            const double ratio = std::pow (2.0, semitones / 12.0);
            pitch = sourceStep * ratio * std::pow (2.0, shape.pitch / 12.0);
            bodyStep = shape.bodyHz * ratio / sampleRate;

            cutoffNow += (s.cutoff - cutoffNow) * controlSmoothing;
            resonanceNow += (s.resonance - resonanceNow) * controlSmoothing;
            const double filterCurve = cube (1.0 - filterPhase);
            const double cutoff = cutoffNow * std::pow (2.0, shape.sweepOctaves * filterCurve - filterDarkening);
            filterG = std::tan (juce::MathConstants<double>::pi * juce::jlimit (0.0002, 0.45, cutoff / sampleRate));

            // Only g and the resonance change them, and those change only here
            const double g = filterG;
            const double r = 1.0 / resonanceNow;
            for (int stage = 0; stage < 2; ++stage)
            {
                // The resonance belongs to the first stage
                const double damping = stage == 0 ? r : 1.0 / 0.707;
                filterDampingPlusG[stage] = damping + g;
                filterA1[stage] = 1.0 / (1.0 + g * (g + damping));
            }
        }
        const double g = filterG;

        // Up to the middle the grains fade in, from there the sample's start fades out;
        // below it the sample carries on under the grains
        direct += (s.directToGrains - direct) * smoothing;
        const float d = (float) direct;
        const float directStart = juce::jmin (1.0f, 2.0f - 2.0f * d), directTail = juce::jmax (0.0f, 1.0f - 2.0f * d);
        const float grainStart = juce::jmax (0.0f, 2.0f * d - 1.0f), grainTail = juce::jmin (1.0f, 2.0f * d);

        const bool attacking = attackPhase < 1.0;
        const bool holding = ! attacking && holdPhase < 1.0 && s.holdMs > 0.0f;
        const double amp = attacking ? attackPhase : (punchFloor + (1.0 - punchFloor) * punch) * cube (1.0 - decayPhase);

        if (decayPhase >= 1.0 || (decayPhase > 0.0 && amp <= 0.0005) || (fading && fadeGain <= 0.0f))
        {
            stop();
            return;
        }

        if (samplesUntilNextGrain <= 0.0)
        {
            spawnGrain (mainPlayhead, pitch, s);
            samplesUntilNextGrain = (sampleRate / density) * (1.0 + vary (0.1));
        }
        samplesUntilNextGrain -= 1.0;

        const float directGain = directTail + (directStart - directTail) * (float) directMix;
        const float grainGain = grainTail + (grainStart - grainTail) * (float) directMix;

        float directL = 0.0f, directR = 0.0f;
        if (directGain > 0.0f)
        {
            const int index = (int) directPlayhead;
            if (index + 1 < sourceLength)
            {
                const float frac = (float) (directPlayhead - index);
                directL = readSource (sourceL, sourceLength, index, frac);
                directR = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : directL;
                if (mono)
                    directL = directR = (directL + directR) * 0.5f * 0.7071f;
                directL *= (float) amp;
                directR *= (float) amp;
            }
            directPlayhead += pitch;
        }

        // Sparse grains are boosted, so the texture doesn't thin out with the density
        const float grainAmp = (float) (amp * (1.0 + (1.0 - densityCurve) * 1.5));
        float grainL = 0.0f, grainR = 0.0f;
        for (auto playing = activeGrains; playing != 0; playing &= playing - 1)
        {
            const int grainIndex = std::countr_zero (playing);
            auto& grain = grains[(size_t) grainIndex];

            const int index = (int) grain.position;
            if (index >= 0 && index + 1 < sourceLength)
            {
                const float window = hann (grain.windowPhase);
                const float frac = (float) (grain.position - index);
                float l = readSource (sourceL, sourceLength, index, frac);
                float rr = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : l;
                const float gainNow = window * grain.amp * grainAmp;
                if (mono)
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
                activeGrains &= ~(juce::uint64 (1) << grainIndex);
        }

        double out[2] = { (double) ((directL * directGain + grainL * grainGain) * level),
                          (double) ((directR * directGain + grainR * grainGain) * level) };

        for (int stage = 0; stage < filterStages; ++stage)
        {
            const double dampingPlusG = filterDampingPlusG[stage];
            const double a1 = filterA1[stage];
            for (int ch = 0; ch < 2; ++ch)
            {
                const double hp = (out[ch] - dampingPlusG * filterS1[stage][ch] - filterS2[stage][ch]) * a1;
                const double bp = g * hp + filterS1[stage][ch];
                const double lp = g * bp + filterS2[stage][ch];
                filterS1[stage][ch] = 2.0 * bp - filterS1[stage][ch];
                filterS2[stage][ch] = 2.0 * lp - filterS2[stage][ch];
                out[ch] = highPass ? hp : lp;
            }
        }

        for (int ch = 0; ch < 2; ++ch)
        {
            tone[ch] += (out[ch] - tone[ch]) * toneCoeff;
            out[ch] = tone[ch];
        }

        // The body goes past the filter and follows the pad's own pitch, not the sample's
        bodyLevel += (s.body - bodyLevel) * smoothing;
        if (bodyLevel > 0.0001)
        {
            const double body = std::sin (juce::MathConstants<double>::twoPi * bodyPhase) * bodyLevel * bodyGain * amp * velocityGain;
            out[0] += body;
            out[1] += body;
        }
        bodyPhase += bodyStep;
        if (bodyPhase >= 1.0 || bodyPhase < 0.0) // floor is 0 in between
            bodyPhase -= std::floor (bodyPhase);

        driveStage.process (out);

        for (int ch = 0; ch < 2; ++ch)
        {
            outputGain[ch] += (targetGain[ch] - outputGain[ch]) * smoothing;
            out[ch] *= outputGain[ch];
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
        filterPhase = juce::jmin (1.0, filterPhase + filterStep);
        densityPhase = juce::jmin (1.0, densityPhase + densityStep);
        if (attacking)
            attackPhase += attackStep;
        else if (holding)
            holdPhase += holdStep;
        else
        {
            decayPhase = juce::jmin (1.0, decayPhase + decayStep);
            punch *= punchCoeff;
        }
        ++phase;
    }
}
