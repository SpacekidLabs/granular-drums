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

// Modulated knobs move in steps of this many
constexpr int modulationInterval = 16;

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

void PadVoice::start (PadSound::Ptr soundToPlay, int padIndex, float velocity, const PadSettings& padSettings, const StepLocks& stepLocks, double newSampleRate, juce::uint32 hitSeed,
                      float randomWalk, double beat)
{
    locks = stepLocks;
    auto s = padSettings;
    locks.apply (s);

    sound = soundToPlay;
    pad = padIndex;
    active = sound != nullptr && sound->audio().getNumSamples() > 1;
    if (! active)
        return;

    hitVelocity = velocity;
    walkRandom = randomWalk;
    VoiceRandom chance; // its own, so that the hit's other variation stays as it was
    chance.seed (hitSeed ^ 0x5bd1e995u);
    chance.next();
    hitRandom = chance.nextBipolar();
    phase = 0;
    sampleRate = newSampleRate;
    if (s.modulation != nullptr)
        s.modulation->apply (s, modulationNow (*s.modulation, 0, beat));

    findRegion (s);
    ownPlayhead = 0.0;
    applyCharacter (s);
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
    partialPhase.fill (0.0);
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

// The stretch of the file a hit plays: all of a slice, and Start to End of a one-shot of the pad's own
void PadVoice::findRegion (const PadSettings& s)
{
    const int length = sound->audio().getNumSamples();
    regionStart = 0;
    regionLength = length;
    if (! sound->isOwn)
        return;
    const int shortest = juce::jmin (length, juce::jmax (2, juce::roundToInt (sound->sampleRate * 0.003)));
    regionStart = juce::jlimit (0, length - shortest, juce::roundToInt (s.sampleStart * (float) length));
    regionLength = juce::jlimit (shortest, length - regionStart, juce::roundToInt (s.sampleEnd * (float) length) - regionStart);
}

PadModulation::Values PadVoice::modulationNow (const PadModulation& m, int at, double beat) const
{
    const double seconds = at / sampleRate;
    const double fade = modFadeSeconds (m[ModKnob::lfo1Fade]);
    PadModulation::Values v;
    v[(size_t) ModSource::envelope] = modEnvelope (m[ModKnob::envShape] > 0.5f, seconds, m[ModKnob::envLength], m[ModKnob::envCurve]);
    v[(size_t) ModSource::lfo1] = lfoValue ((LfoShape) juce::roundToInt (m[ModKnob::lfo1Shape]), beat / lfoBeats (juce::roundToInt (m[ModKnob::lfo1Rate])), 0.0f, 1)
                                  * (fade > 0.0 ? (float) juce::jmin (1.0, seconds / fade) : 1.0f);
    v[(size_t) ModSource::lfo2] = lfoValue ((LfoShape) juce::roundToInt (m[ModKnob::lfo2Shape]), beat / lfoBeats (juce::roundToInt (m[ModKnob::lfo2Rate])),
                                            m[ModKnob::lfo2Smooth], 2);
    // Lean pulls the throw to one side, all the way to always that side
    const float lean = 2.0f * m[ModKnob::randomLean] - 1.0f, thrown = m[ModKnob::randomMode] > 0.5f ? walkRandom : hitRandom;
    v[(size_t) ModSource::random] = m[ModKnob::randomRange] * (thrown * (1.0f - std::abs (lean)) + lean * std::abs (thrown));
    v[(size_t) ModSource::velocity] = modVelocity (hitVelocity, m[ModKnob::velocityCurve], m[ModKnob::velocityFloor]);
    return v;
}

double PadVoice::longestSeconds (const PadSettings& s, double ownSeconds)
{
    float attack = s.attackMs, hold = s.holdMs, decay = s.decay, pitch = s.pitch;
    if (s.modulation != nullptr)
    {
        const float macro = juce::jmax (0.01f, s.decayMacro);
        attack = s.modulation->highest (StepLock::attack, attack);
        hold = s.modulation->highest (StepLock::hold, hold);
        decay = s.modulation->highest (StepLock::decay, decay / macro) * macro;
        pitch = s.modulation->lowest (StepLock::pitch, pitch);
    }
    const double enveloped = 0.001 * (attack + hold) + decay * 1.3; // the decay varies by up to 30%
    if (ownSeconds <= 0.0)
        return enveloped;
    // To the end of the file at its slowest, the hit's own variation in pitch with it
    const double share = juce::jlimit (0.0, 1.0, (double) (s.sampleEnd - s.sampleStart)) + 0.01;
    const double whole = juce::jmin (60.0, ownSeconds * share * juce::jmax (1.0, std::pow (2.0, -(pitch + s.pitchMacro - 1.5) / 12.0)));
    return hold >= longestHoldMs ? whole : juce::jmin (whole, enveloped);
}

// The knobs keep their meaning: the cutoff moves by as much as the source moved the role's own
void PadVoice::applyCharacter (PadSettings& s) const
{
    if (sound->isOwn)
        s.directToGrains = s.sampleGrains;
    if (! sound->isSource)
        return;
    s.cutoff = juce::jlimit (20.0f, 20000.0f, s.cutoff * sound->cutoffRatio);
    s.body = SourceCharacter::bodyLevel (sound->shape.role, s.body);
}

// The slice's own partials in place of the sine
double PadVoice::sourceBody() const
{
    double sum = 0.0;
    for (size_t k = 0; k < (size_t) sound->body.size; ++k)
        sum += sound->body.level[k] * std::sin (juce::MathConstants<double>::twoPi * partialPhase[k]);
    return sum;
}

void PadVoice::advanceSourceBody()
{
    for (size_t k = 0; k < (size_t) sound->body.size; ++k)
    {
        partialPhase[k] += bodyStep * sound->body.ratio[k];
        partialPhase[k] -= std::floor (partialPhase[k]);
    }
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
    const int sourceLength = regionLength;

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

void PadVoice::render (float* left, float* right, int numSamples, const PadSettings& padSettings, const ModClock& clock)
{
    if (! active)
        return;

    auto s = padSettings;
    locks.apply (s);
    if (s.modulation == nullptr)
    {
        renderPart (left, right, numSamples, s);
        return;
    }

    // Counted from the hit's start, so that the host's block size changes nothing
    for (int done = 0; done < numSamples && active;)
    {
        const int into = phase % modulationInterval; // of a step that the last block began
        const int count = juce::jmin (numSamples - done, modulationInterval - into);
        auto moved = s;
        s.modulation->apply (moved, modulationNow (*s.modulation, phase - into, clock.beat + (done - into) * clock.beatsPerSample));
        renderPart (left + done, right != nullptr ? right + done : nullptr, count, moved);
        done += count;
    }
}

void PadVoice::renderPart (float* left, float* right, int numSamples, PadSettings s)
{
    applyCharacter (s);

    const auto& source = sound->audio();
    const int sourceLength = regionLength;
    const float* sourceL = source.getReadPointer (0) + regionStart;
    const float* sourceR = source.getNumChannels() > 1 ? source.getReadPointer (1) + regionStart : nullptr;

    // A one-shot of the pad's own keeps its own shape: it holds until its end with Hold all the
    // way up, without a slice's punch, and its grains don't thin out
    const bool own = sound->isOwn;
    const bool toTheEnd = own && s.holdMs >= longestHoldMs;
    const double levelFloor = own ? 1.0 : punchFloor;
    const double fadeSamples = juce::jmax (1.0, sound->sampleRate * s.sampleFadeMs * 0.001);
    const double startFade = regionStart > 0 ? sound->sampleRate * 0.0005 : 0.0; // cut into, it would click
    const auto edgeGain = [&] (double at) // of the direct sound, by where in the file it is
    {
        const double out = (sourceLength - 1 - at) / fadeSamples;
        const double in = startFade > 0.0 ? at / startFade : 1.0;
        return (float) juce::jlimit (0.0, 1.0, juce::jmin (out, in));
    };

    const double attackStep = 1.0 / juce::jmax (1.0, sampleRate * s.attackMs * 0.001);
    const double holdStep = toTheEnd ? 0.0 : 1.0 / juce::jmax (1.0, sampleRate * s.holdMs * 0.001);
    const double decayStep = 1.0 / juce::jmax (1.0, sampleRate * s.decay * hitDecayJitter);
    const double smoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.005)); // of levels while they are moved
    const double controlSmoothing = 1.0 - std::exp (-controlInterval / (sampleRate * 0.005));
    driveStage.setDrive (s.drive);
    double targetGain[2];
    panGains (s, targetGain);
    const double punchCoeff = std::exp (-1.0 / (sampleRate * punchSeconds));
    const double filterDarkening = sound->shape.filter == PadFilter::lowPass ? velocityFilterOctaves * velocityDarkening : 0.0;
    const double filterStep = 1.0 / juce::jmax (1.0, sampleRate * s.filterSweepTime * sound->shape.filterSweepScale * hitFilterSweepScale);
    const double densityStep = own ? 0.0 : 1.0 / juce::jmax (1.0, sampleRate * s.decay * sound->shape.densitySweepRatio * hitDensitySweepJitter);
    const int transientStartFade = (int) (sampleRate * 0.008);
    const int transientEndFade = (int) (sampleRate * 0.020);
    const double maxPlayhead = own ? (double) sourceLength : juce::jmax (0.0, sourceLength - sound->sampleRate * 0.060);

    // The same for the whole block: read once, not past every write to the output
    const auto& shape = sound->shape;
    const int filterStages = shape.filterStages;
    const bool highPass = shape.filter == PadFilter::highPass;
    const float level = sound->gain * velocityGain;
    const bool mono = s.mono;
    const bool ownBody = sound->isSource && sound->body.size > 0;

    auto curve = [this] (double length, double power)
    {
        const double progress = length > 0.0 ? juce::jmin (1.0, phase / length) : 1.0;
        return std::pow (1.0 - progress, power);
    };
    auto cube = [] (double x) { return x * x * x; };

    // A few samples at a time, in steps that each run through all of them: the envelopes, the sample
    // itself, one grain after the other, the filter and what follows. Nothing in a piece reaches back
    // from a later step to an earlier one, so every sample comes out as if made on its own.
    for (int done = 0; done < numSamples;)
    {
        // Pitch and filter move here only: a piece never runs past a step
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

        const auto levelNow = [&] (double attack, double decay, double punchNow)
        {
            return attack < 1.0 ? attack : (levelFloor + (1.0 - levelFloor) * punchNow) * cube (1.0 - decay);
        };
        const auto isOver = [&] (double decay, double amp, float fade) { return decay >= 1.0 || (decay > 0.0 && amp <= 0.0005) || (fading && fade <= 0.0f); };
        if (isOver (decayPhase, levelNow (attackPhase, decayPhase, punch), fadeGain))
        {
            stop();
            return;
        }

        // The end of a one-shot of the pad's own, for what can be heard of it: the sample, the grains
        const bool grainsOff = own && s.directToGrains <= 0.0f && direct < 1.0e-4;
        if (own && ! fading)
        {
            const bool directOver = directPlayhead >= sourceLength - 1 || (direct >= 0.5 && phase >= transientEndFade);
            if (directOver && (grainsOff || ownPlayhead >= sourceLength))
                fadeOut();
        }

        // A new grain starts a new piece
        if (samplesUntilNextGrain <= 0.0 && grainsOff)
        {
            samplesUntilNextGrain = 64.0; // none to be heard; look again soon
        }
        else if (samplesUntilNextGrain <= 0.0)
        {
            // The playhead is held near the end, so the tail stays granular
            const double densityCurve = cube (1.0 - densityPhase) * (1.0 - densityPhase);
            const double density = s.grainDensity * (sparsest + (1.0 - sparsest) * densityCurve);
            spawnGrain (juce::jmin (mainPlayhead, maxPlayhead), pitch, s);
            samplesUntilNextGrain = (sampleRate / density) * (1.0 + vary (0.1));
        }

        double amps[controlInterval] = {};
        float ownFades[controlInterval]; // the grains' and the body's way out at the end of a one-shot
        float directGains[controlInterval] = {}, grainGains[controlInterval] = {}, grainAmps[controlInterval] = {}, fades[controlInterval] = {};

        // Up to the next step, the next grain or the end of the hit
        const int most = juce::jmin (numSamples - done, controlInterval - phase % controlInterval);
        bool ended = false;
        int count = 0;
        {
            double playhead = mainPlayhead, density = densityPhase, filter = filterPhase, attack = attackPhase, hold = holdPhase, decay = decayPhase, punchNow = punch,
                   directNow = direct, untilGrain = samplesUntilNextGrain;
            float fade = fadeGain;
            for (; count < most; ++count)
            {
                const double amp = levelNow (attack, decay, punchNow);
                if (count > 0)
                {
                    if (untilGrain <= 0.0)
                        break;
                    if (isOver (decay, amp, fade))
                    {
                        ended = true;
                        break;
                    }
                }
                untilGrain -= 1.0;

                const int at = phase + count;
                double directMix = 1.0;
                if (at >= transientEndFade)
                {
                    directMix = 0.0;
                }
                else if (at >= transientStartFade)
                {
                    const double p = (double) (at - transientStartFade) / (transientEndFade - transientStartFade);
                    directMix = 1.0 - p * p * (3.0 - 2.0 * p);
                }

                // Up to the middle the grains fade in, from there the sample's start fades out;
                // below it the sample carries on under the grains
                directNow += (s.directToGrains - directNow) * smoothing;
                const float d = (float) directNow;
                const float directStart = juce::jmin (1.0f, 2.0f - 2.0f * d), directTail = juce::jmax (0.0f, 1.0f - 2.0f * d);
                const float grainStart = juce::jmax (0.0f, 2.0f * d - 1.0f), grainTail = juce::jmin (1.0f, 2.0f * d);

                amps[count] = amp;
                directGains[count] = directTail + (directStart - directTail) * (float) directMix;
                grainGains[count] = grainTail + (grainStart - grainTail) * (float) directMix;
                // Sparse grains are boosted, so the texture doesn't thin out with the density
                const double densityCurve = cube (1.0 - density) * (1.0 - density);
                grainAmps[count] = (float) (amp * (1.0 + (1.0 - densityCurve) * 1.5));
                if (fading)
                {
                    fade = juce::jmax (0.0f, fade - fadeStep);
                    fades[count] = fade * fade * (3.0f - 2.0f * fade);
                }

                if (own)
                {
                    const double remaining = (sourceLength - ownPlayhead) / juce::jmax (fadeSamples, sound->sampleRate * 0.010);
                    ownFades[count] = (float) juce::jlimit (0.0, 1.0, remaining);
                    grainAmps[count] *= ownFades[count];
                    ownPlayhead += sourceStep;
                }
                playhead = juce::jmin (playhead, maxPlayhead) + sourceStep;
                filter = juce::jmin (1.0, filter + filterStep);
                density = juce::jmin (1.0, density + densityStep);
                if (attack < 1.0)
                    attack += attackStep;
                else if (hold < 1.0 && s.holdMs > 0.0f)
                    hold += holdStep;
                else
                {
                    decay = juce::jmin (1.0, decay + decayStep);
                    punchNow *= punchCoeff;
                }
            }
            mainPlayhead = playhead;
            densityPhase = density;
            filterPhase = filter;
            attackPhase = attack;
            holdPhase = hold;
            decayPhase = decay;
            punch = punchNow;
            direct = directNow;
            samplesUntilNextGrain = untilGrain;
            fadeGain = fade;
            phase += count;
        }

        float directL[controlInterval] = {}, directR[controlInterval] = {};
        for (int i = 0; i < count; ++i)
        {
            if (directGains[i] <= 0.0f)
                continue;
            const int index = (int) directPlayhead;
            if (index + 1 < sourceLength)
            {
                const float frac = (float) (directPlayhead - index);
                float l = readSource (sourceL, sourceLength, index, frac);
                float r = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : l;
                if (mono)
                    l = r = (l + r) * 0.5f * 0.7071f;
                if (own)
                {
                    const float edge = edgeGain (directPlayhead);
                    l *= edge;
                    r *= edge;
                }
                directL[i] = l * (float) amps[i];
                directR[i] = r * (float) amps[i];
            }
            directPlayhead += pitch;
        }

        float grainL[controlInterval] = {}, grainR[controlInterval] = {};
        for (auto playing = activeGrains; playing != 0; playing &= playing - 1)
        {
            const int grainIndex = std::countr_zero (playing);
            auto& grain = grains[(size_t) grainIndex];
            double position = grain.position, windowPhase = grain.windowPhase;
            const double rate = grain.rate, windowInc = grain.windowInc;
            const float grainLevel = grain.amp, panL = grain.panL, panR = grain.panR;

            for (int i = 0; i < count; ++i)
            {
                const int index = (int) position;
                if (index >= 0 && index + 1 < sourceLength)
                {
                    const float window = hann (windowPhase);
                    const float frac = (float) (position - index);
                    const float l = readSource (sourceL, sourceLength, index, frac);
                    const float rr = sourceR != nullptr ? readSource (sourceR, sourceLength, index, frac) : l;
                    const float gainNow = window * grainLevel * grainAmps[i];
                    if (mono)
                    {
                        const float m = (l + rr) * 0.5f * 0.7071f * gainNow;
                        grainL[i] += m;
                        grainR[i] += m;
                    }
                    else
                    {
                        grainL[i] += l * gainNow * panL;
                        grainR[i] += rr * gainNow * panR;
                    }
                }

                position += rate;
                windowPhase += windowInc;
                if (windowPhase >= 1.0 || position >= sourceLength || position < 0.0)
                {
                    activeGrains &= ~(juce::uint64 (1) << grainIndex);
                    break;
                }
            }
            grain.position = position;
            grain.windowPhase = windowPhase;
        }

        // What carries over from sample to sample stays in locals for the piece, where the next one finds it sooner
        const double g = filterG;
        double s1[2][2], s2[2][2], low[2] = { tone[0], tone[1] }, gains[2] = { outputGain[0], outputGain[1] };
        std::copy_n (&filterS1[0][0], 4, &s1[0][0]);
        std::copy_n (&filterS2[0][0], 4, &s2[0][0]);
        double bodyNow = bodyLevel, bodyAt = bodyPhase;
        for (int i = 0; i < count; ++i)
        {
            double out[2] = { (double) ((directL[i] * directGains[i] + grainL[i] * grainGains[i]) * level),
                              (double) ((directR[i] * directGains[i] + grainR[i] * grainGains[i]) * level) };

            for (int stage = 0; stage < filterStages; ++stage)
            {
                const double dampingPlusG = filterDampingPlusG[stage];
                const double a1 = filterA1[stage];
                for (int ch = 0; ch < 2; ++ch)
                {
                    const double hp = (out[ch] - dampingPlusG * s1[stage][ch] - s2[stage][ch]) * a1;
                    const double bp = g * hp + s1[stage][ch];
                    const double lp = g * bp + s2[stage][ch];
                    s1[stage][ch] = 2.0 * bp - s1[stage][ch];
                    s2[stage][ch] = 2.0 * lp - s2[stage][ch];
                    out[ch] = highPass ? hp : lp;
                }
            }

            for (int ch = 0; ch < 2; ++ch)
            {
                low[ch] += (out[ch] - low[ch]) * toneCoeff;
                out[ch] = low[ch];
            }

            // The body goes past the filter and follows the pad's own pitch, not the sample's
            bodyNow += (s.body - bodyNow) * smoothing;
            if (bodyNow > 0.0001)
            {
                const double wave = ownBody ? sourceBody() : std::sin (juce::MathConstants<double>::twoPi * bodyAt);
                double body = wave * bodyNow * bodyGain * amps[i] * velocityGain;
                if (own)
                    body *= ownFades[i];
                out[0] += body;
                out[1] += body;
            }
            bodyAt += bodyStep;
            if (bodyAt >= 1.0 || bodyAt < 0.0) // floor is 0 in between
                bodyAt -= std::floor (bodyAt);
            if (ownBody)
                advanceSourceBody();

            driveStage.process (out);

            for (int ch = 0; ch < 2; ++ch)
            {
                gains[ch] += (targetGain[ch] - gains[ch]) * smoothing;
                out[ch] *= gains[ch];
            }

            if (fading)
            {
                out[0] *= fades[i];
                out[1] *= fades[i];
            }

            lastLeft = (float) out[0];
            lastRight = (float) out[1];
            left[done + i] += lastLeft;
            if (right != nullptr)
                right[done + i] += lastRight;
        }

        std::copy_n (&s1[0][0], 4, &filterS1[0][0]);
        std::copy_n (&s2[0][0], 4, &filterS2[0][0]);
        for (int ch = 0; ch < 2; ++ch)
        {
            tone[ch] = low[ch];
            outputGain[ch] = gains[ch];
        }
        bodyLevel = bodyNow;
        bodyPhase = bodyAt;

        if (ended)
        {
            stop();
            return;
        }
        done += count;
    }
}
