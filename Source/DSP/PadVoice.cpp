#include "PadVoice.h"
#include <bit>
#include <cmath>

// Four samples of a grain at a time. Elsewhere they go one by one, as the compiler of that system has
// always made them
#if defined(__aarch64__) && defined(__clang__)
 #include <arm_neon.h>
 #define GRANULARDRUMS_FAST_GRAINS 1
#else
 #define GRANULARDRUMS_FAST_GRAINS 0
#endif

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
#if GRANULARDRUMS_FAST_GRAINS
// The window's values, each with the way to the next one
struct HannSteps
{
    HannSteps()
    {
        for (int i = 0; i <= HannTable::size; ++i)
        {
            steps[2 * i] = hannTable.values[i];
            steps[2 * i + 1] = hannTable.values[i + 1] - hannTable.values[i];
        }
    }
    float steps[2 * (HannTable::size + 1)];
};
const HannSteps hannSteps;

// interpolateCubic for four places: every sum in the order, and with the fused steps, that the
// compiler gives the one above
inline float32x4_t cubicOfFour (const float* const (&at)[4], float32x4_t frac)
{
    const float32x4_t a = vld1q_f32 (at[0]), b = vld1q_f32 (at[1]), c = vld1q_f32 (at[2]), d = vld1q_f32 (at[3]);
    const float32x4_t ab0 = vtrn1q_f32 (a, b), ab1 = vtrn2q_f32 (a, b), cd0 = vtrn1q_f32 (c, d), cd1 = vtrn2q_f32 (c, d);
    const auto lows = [] (float32x4_t x, float32x4_t y) { return vreinterpretq_f32_f64 (vtrn1q_f64 (vreinterpretq_f64_f32 (x), vreinterpretq_f64_f32 (y))); };
    const auto highs = [] (float32x4_t x, float32x4_t y) { return vreinterpretq_f32_f64 (vtrn2q_f64 (vreinterpretq_f64_f32 (x), vreinterpretq_f64_f32 (y))); };
    const float32x4_t ym1 = lows (ab0, cd0), y0 = lows (ab1, cd1), y1 = highs (ab0, cd0), y2 = highs (ab1, cd1);

    const float32x4_t half = vdupq_n_f32 (0.5f), minusHalf = vdupq_n_f32 (-0.5f);
    const float32x4_t k3 = vfmaq_f32 (vfmaq_f32 (vfmaq_f32 (vmulq_f32 (y0, vdupq_n_f32 (1.5f)), ym1, minusHalf), y1, vdupq_n_f32 (-1.5f)), y2, half);
    const float32x4_t k2 = vfmaq_f32 (vfmaq_f32 (vfmaq_f32 (ym1, y0, vdupq_n_f32 (-2.5f)), y1, vdupq_n_f32 (2.0f)), y2, minusHalf);
    const float32x4_t k1 = vfmaq_f32 (vmulq_f32 (y1, half), ym1, minusHalf);
    return vfmaq_f32 (y0, vfmaq_f32 (k1, vfmaq_f32 (k2, k3, frac), frac), frac);
}

// A grain's next `count` samples, four at a time, if it neither ends in them nor comes near the
// sample's ends; else nothing, and the caller goes one by one. Samples past `count` add nothing:
// amps is 0 there
inline bool renderGrain (const float* sourceL, const float* sourceR, int length, double& position, double rate, double& windowPhase, double windowInc,
                         float grainLevel, float panL, float panR, bool mono, const float32x4_t (&amps)[2], int count, float32x4_t (&sumL)[2], float32x4_t (&sumR)[2])
{
    // Added up one after the other, as they always were
    float64x2_t at[9]; // place and window phase
    at[0] = vsetq_lane_f64 (windowPhase, vdupq_n_f64 (position), 1);
    const float64x2_t step = vsetq_lane_f64 (windowInc, vdupq_n_f64 (rate), 1);
    const int lanes = count > 4 ? 8 : 4;
    for (int i = 0; i < lanes; ++i)
        at[i + 1] = vaddq_f64 (at[i], step);

    const double first = position, last = vgetq_lane_f64 (at[lanes], 0), after = vgetq_lane_f64 (at[count], 1);
    if (! (after < 1.0) || ! (juce::jmin (first, last) >= 1.0) || ! (juce::jmax (first, last) < (double) (length - 3)))
        return false;

    const float64x2_t tableSize = vdupq_n_f64 (HannTable::size);
    for (int from = 0; from < lanes; from += 4)
    {
        const float64x2_t p0 = vzip1q_f64 (at[from], at[from + 1]), p1 = vzip1q_f64 (at[from + 2], at[from + 3]);
        const float64x2_t w0 = vmulq_f64 (vzip2q_f64 (at[from], at[from + 1]), tableSize), w1 = vmulq_f64 (vzip2q_f64 (at[from + 2], at[from + 3]), tableSize);
        const float64x2_t p0Whole = vrndq_f64 (p0), p1Whole = vrndq_f64 (p1);
        const float64x2_t w0Whole = vminq_f64 (vrndq_f64 (w0), tableSize), w1Whole = vminq_f64 (vrndq_f64 (w1), tableSize);
        const float32x4_t frac = vcvt_high_f32_f64 (vcvt_f32_f64 (vsubq_f64 (p0, p0Whole)), vsubq_f64 (p1, p1Whole));
        const float32x4_t windowFrac = vcvt_high_f32_f64 (vcvt_f32_f64 (vsubq_f64 (w0, w0Whole)), vsubq_f64 (w1, w1Whole));
        const int64x2_t i0 = vcvtq_s64_f64 (p0Whole), i1 = vcvtq_s64_f64 (p1Whole), k0 = vcvtq_s64_f64 (w0Whole), k1 = vcvtq_s64_f64 (w1Whole);

        const auto window = [] (int64_t k) { return vld1_f32 (hannSteps.steps + 2 * k); };
        const float32x4_t wa = vcombine_f32 (window (vgetq_lane_s64 (k0, 0)), window (vgetq_lane_s64 (k0, 1)));
        const float32x4_t wb = vcombine_f32 (window (vgetq_lane_s64 (k1, 0)), window (vgetq_lane_s64 (k1, 1)));
        const float32x4_t gain = vmulq_f32 (vmulq_n_f32 (vfmaq_f32 (vuzp1q_f32 (wa, wb), vuzp2q_f32 (wa, wb), windowFrac), grainLevel), amps[from / 4]);

        const int64_t index[4] = { vgetq_lane_s64 (i0, 0) - 1, vgetq_lane_s64 (i0, 1) - 1, vgetq_lane_s64 (i1, 0) - 1, vgetq_lane_s64 (i1, 1) - 1 };
        const float* const placesL[4] = { sourceL + index[0], sourceL + index[1], sourceL + index[2], sourceL + index[3] };
        const float32x4_t l = cubicOfFour (placesL, frac);
        float32x4_t r = l;
        if (sourceR != nullptr)
        {
            const float* const placesR[4] = { sourceR + index[0], sourceR + index[1], sourceR + index[2], sourceR + index[3] };
            r = cubicOfFour (placesR, frac);
        }

        auto& toL = sumL[from / 4];
        auto& toR = sumR[from / 4];
        if (mono)
        {
            const float32x4_t m = vmulq_f32 (vmulq_n_f32 (vmulq_n_f32 (vaddq_f32 (l, r), 0.5f), 0.7071f), gain);
            toL = vaddq_f32 (toL, m);
            toR = vaddq_f32 (toR, m);
        }
        else
        {
            toL = vfmaq_n_f32 (toL, vmulq_f32 (l, gain), panL);
            toR = vfmaq_n_f32 (toR, vmulq_f32 (r, gain), panR);
        }
    }

    position = vgetq_lane_f64 (at[count], 0);
    windowPhase = after;
    return true;
}
#endif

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
    modulationMemo = {};
    if (s.modulation != nullptr)
        s.modulation->apply (s, modulationNow (*s.modulation, s.modulationSources, 0, beat), modulationMemo);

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
    std::copy_n (gainsFor (s), 2, outputGain);
    smoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.005));
    controlSmoothing = 1.0 - std::exp (-controlInterval / (sampleRate * 0.005));
    punchCoeff = std::exp (-1.0 / (sampleRate * punchSeconds));
    shapePitchRatio = std::pow (2.0, sound->shape.pitch / 12.0);
    knownRatio = 0.0;
    knownCutoff = -1.0;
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

const double* PadVoice::gainsFor (const PadSettings& s)
{
    if (! juce::exactlyEqual (s.level, knownLevel) || ! juce::exactlyEqual (s.pan, knownPan))
    {
        panGains (s, knownGain);
        knownLevel = s.level;
        knownPan = s.pan;
    }
    return knownGain;
}

// Only of the sources that move something; the others stay 0
PadModulation::Values PadVoice::modulationNow (const PadModulation& m, juce::uint32 sources, int at, double beat)
{
    const auto moves = [sources] (ModSource s) { return ((sources >> (int) s) & 1u) != 0; };
    const double seconds = at / sampleRate;
    const double fade = modFadeSeconds (m[ModKnob::lfo1Fade]);
    PadModulation::Values v {};
    if (moves (ModSource::envelope))
        v[(size_t) ModSource::envelope] = modulationMemo.envelope (m, seconds);
    if (moves (ModSource::lfo1))
        v[(size_t) ModSource::lfo1] = lfoValue ((LfoShape) juce::roundToInt (m[ModKnob::lfo1Shape]), beat / lfoBeats (juce::roundToInt (m[ModKnob::lfo1Rate])), 0.0f, 1)
                                  * (fade > 0.0 ? (float) juce::jmin (1.0, seconds / fade) : 1.0f);
    if (moves (ModSource::lfo2))
        v[(size_t) ModSource::lfo2] = lfoValue ((LfoShape) juce::roundToInt (m[ModKnob::lfo2Shape]), beat / lfoBeats (juce::roundToInt (m[ModKnob::lfo2Rate])),
                                            m[ModKnob::lfo2Smooth], 2);
    // Lean pulls the throw to one side, all the way to always that side
    const float lean = 2.0f * m[ModKnob::randomLean] - 1.0f, thrown = m[ModKnob::randomMode] > 0.5f ? walkRandom : hitRandom;
    v[(size_t) ModSource::random] = m[ModKnob::randomRange] * (thrown * (1.0f - std::abs (lean)) + lean * std::abs (thrown));
    if (moves (ModSource::velocity))
        v[(size_t) ModSource::velocity] = modulationMemo.velocity (m, hitVelocity);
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
// Each partial through all of the samples; at every sample they add up from the lowest, as ever
void PadVoice::sourceBody (const Work& work, int from, int count, double* sum)
{
    std::fill_n (sum, count, 0.0);
    for (size_t k = 0; k < (size_t) sound->body.size; ++k)
    {
        const double level = sound->body.level[k], ratio = sound->body.ratio[k];
        double at = partialPhase[k];
        for (int i = 0; i < count; ++i)
        {
            sum[i] += level * std::sin (juce::MathConstants<double>::twoPi * at);
            at += work.steps[work.stepAt[from + i]].bodyStep * ratio;
            at -= std::floor (at);
        }
        partialPhase[k] = at;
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

void PadVoice::render (PadVoice* const* voices, Work* works, int count, int numSamples, const KitSettings& kit, const ModClock& clock)
{
    jassert (count <= groupSize && numSamples <= longestPiece);
    PadVoice* playing[groupSize];
    Work* theirs[groupSize];
    int lanes = 0;
    for (int v = 0; v < count; ++v)
    {
        auto& work = works[v];
        voices[v]->collect (work, numSamples, kit[(size_t) voices[v]->pad], clock);
        for (auto* side : work.out)
            juce::FloatVectorOperations::clear (side + work.made, numSamples - work.made);
        if (work.made > 0)
        {
            playing[lanes] = voices[v];
            theirs[lanes++] = &work;
        }
    }

    // All together as far as every one of them goes: one that ended goes on through silence, unheard
    switch (lanes)
    {
        case 1: finish<1> (playing, theirs, numSamples); break;
        case 2: finish<2> (playing, theirs, numSamples); break;
        case 3: finish<3> (playing, theirs, numSamples); break;
        case 4: finish<4> (playing, theirs, numSamples); break;
        default: break;
    }

    for (int v = 0; v < count; ++v)
        if (works[v].ended)
            voices[v]->stop();
}

void PadVoice::collect (Work& work, int numSamples, const PadSettings& padSettings, const ModClock& clock)
{
    work.numSteps = work.made = 0;
    work.ended = false;

    auto s = padSettings;
    locks.apply (s);
    if (s.modulation == nullptr)
    {
        collectPart (work, numSamples, s);
        return;
    }

    // Counted from the hit's start, so that the host's block size changes nothing
    for (int done = 0; done < numSamples && ! work.ended;)
    {
        const int into = phase % modulationInterval; // of a step that the last block began
        const int count = juce::jmin (numSamples - done, modulationInterval - into);
        auto moved = s;
        s.modulation->apply (moved, modulationNow (*s.modulation, s.modulationSources, phase - into, clock.beat + (done - into) * clock.beatsPerSample), modulationMemo);
        collectPart (work, count, moved);
        done += count;
    }
}

void PadVoice::collectPart (Work& work, int numSamples, PadSettings s)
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
    const double* targetGain = gainsFor (s);
    const double filterDarkening = sound->shape.filter == PadFilter::lowPass ? velocityFilterOctaves * velocityDarkening : 0.0;
    const double filterStep = 1.0 / juce::jmax (1.0, sampleRate * s.filterSweepTime * sound->shape.filterSweepScale * hitFilterSweepScale);
    const double densityStep = own ? 0.0 : 1.0 / juce::jmax (1.0, sampleRate * s.decay * sound->shape.densitySweepRatio * hitDensitySweepJitter);
    const int transientStartFade = (int) (sampleRate * 0.008);
    const int transientEndFade = (int) (sampleRate * 0.020);
    const double maxPlayhead = own ? (double) sourceLength : juce::jmax (0.0, sourceLength - sound->sampleRate * 0.060);

    // The same for the whole block: read once, not past every write to the output
    const auto& shape = sound->shape;
    const float level = sound->gain * velocityGain;
    const bool mono = s.mono;

    auto curve = [this] (double length, double power)
    {
        const double progress = length > 0.0 ? juce::jmin (1.0, phase / length) : 1.0;
        return progress < 1.0 ? std::pow (1.0 - progress, power) : 0.0;
    };
    auto cube = [] (double x) { return x * x * x; };

    // A few samples at a time, in steps that each run through all of them: the envelopes, the sample
    // itself, one grain after the other; the filter and what follows come in finish(). Nothing in a piece reaches back
    // from a later step to an earlier one, so every sample comes out as if made on its own.
    for (int done = 0; done < numSamples;)
    {
        // Pitch and filter move here only: a piece never runs past a step
        if (phase % controlInterval == 0)
        {
            const double semitones = s.pitch + s.pitchMacro + hitPitchJitter + curve (hitPitchSweepLength, 6.0) * startPitch;
            if (knownRatio <= 0.0 || ! juce::exactlyEqual (semitones, knownSemitones))
            {
                const double ratio = std::pow (2.0, semitones / 12.0);
                pitch = sourceStep * ratio * shapePitchRatio;
                bodyStep = shape.bodyHz * ratio / sampleRate;
                knownSemitones = semitones;
                knownRatio = ratio;
            }

            cutoffNow += (s.cutoff - cutoffNow) * controlSmoothing;
            resonanceNow += (s.resonance - resonanceNow) * controlSmoothing;
            const double filterCurve = cube (1.0 - filterPhase);
            const double octaves = shape.sweepOctaves * filterCurve - filterDarkening;
            if (! juce::exactlyEqual (octaves, knownOctaves) || ! juce::exactlyEqual (cutoffNow, knownCutoff) || ! juce::exactlyEqual (resonanceNow, knownResonance))
            {
                knownOctaves = octaves;
                knownCutoff = cutoffNow;
                knownResonance = resonanceNow;
                const double cutoff = cutoffNow * std::pow (2.0, octaves);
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
        }

        const auto levelNow = [&] (double attack, double decay, double punchNow)
        {
            return attack < 1.0 ? attack : (levelFloor + (1.0 - levelFloor) * punchNow) * cube (1.0 - decay);
        };
        const auto isOver = [&] (double decay, double amp, float fade) { return decay >= 1.0 || (decay > 0.0 && amp <= 0.0005) || (fading && fade <= 0.0f); };
        if (isOver (decayPhase, levelNow (attackPhase, decayPhase, punch), fadeGain))
        {
            work.ended = true;
            return;
        }

        // The end of a one-shot of the pad's own, for what can be heard of it: the sample, the grains
        const bool grainsOff = own && s.directToGrains <= 0.0f && direct < 1.0e-4;
        if (own && ! fading)
        {
            // As a float, as the gains take it: turned to 50 % while it rings, `direct` stops just under it
            const bool directOver = directPlayhead >= sourceLength - 1 || ((float) direct >= 0.5f && phase >= transientEndFade);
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

            // Most of a hit: past its start, falling or held to the end, with nothing being moved. The same
            // sums as below with what is known left out
            const bool falling = hold >= 1.0 || s.holdMs <= 0.0f;
            if (! fading && phase >= transientEndFade && attack >= 1.0 && (falling || toTheEnd) && juce::exactlyEqual (directNow, (double) s.directToGrains))
            {
                const double decayBy = falling ? decayStep : 0.0, punchBy = falling ? punchCoeff : 1.0;
                const double fadeLength = juce::jmax (fadeSamples, sound->sampleRate * 0.010);
                double ownAt = ownPlayhead;
                const float d = (float) directNow;
                const float directTail = juce::jmax (0.0f, 1.0f - 2.0f * d), grainTail = juce::jmin (1.0f, 2.0f * d);
                for (; count < most; ++count)
                {
                    const double amp = (levelFloor + (1.0 - levelFloor) * punchNow) * cube (1.0 - decay);
                    if (count > 0)
                    {
                        if (untilGrain <= 0.0)
                            break;
                        if (decay >= 1.0 || amp <= 0.0005) // at decay 0 it is never that soft
                        {
                            ended = true;
                            break;
                        }
                    }
                    untilGrain -= 1.0;
                    amps[count] = amp;
                    const double densityCurve = cube (1.0 - density) * (1.0 - density);
                    grainAmps[count] = (float) (amp * (1.0 + (1.0 - densityCurve) * 1.5));
                    playhead = juce::jmin (playhead, maxPlayhead) + sourceStep;
                    filter = juce::jmin (1.0, filter + filterStep);
                    density = juce::jmin (1.0, density + densityStep);
                    decay = juce::jmin (1.0, decay + decayBy);
                    punchNow *= punchBy;
                }
                if (own)
                {
                    for (int i = 0; i < count; ++i)
                    {
                        ownFades[i] = (float) juce::jlimit (0.0, 1.0, (sourceLength - ownAt) / fadeLength);
                        grainAmps[i] *= ownFades[i];
                        ownAt += sourceStep;
                    }
                    ownPlayhead = ownAt;
                }
                std::fill_n (directGains, count, directTail);
                std::fill_n (grainGains, count, grainTail);
            }
            else for (; count < most; ++count)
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
       #if GRANULARDRUMS_FAST_GRAINS
        // One by one, as they were written: read in fours the processor would wait for every one of them
        const auto four = [] (const float* v) { return vld1q_lane_f32 (v + 3, vld1q_lane_f32 (v + 2, vld1q_lane_f32 (v + 1, vld1q_dup_f32 (v), 1), 2), 3); };
        const float32x4_t ampsInFours[2] = { four (grainAmps), four (grainAmps + 4) };
        float32x4_t sumL[2] = { vdupq_n_f32 (0.0f), vdupq_n_f32 (0.0f) }, sumR[2] = { vdupq_n_f32 (0.0f), vdupq_n_f32 (0.0f) };
       #endif
        for (auto playing = activeGrains; playing != 0; playing &= playing - 1)
        {
            const int grainIndex = std::countr_zero (playing);
            auto& grain = grains[(size_t) grainIndex];
            double position = grain.position, windowPhase = grain.windowPhase;
            const double rate = grain.rate, windowInc = grain.windowInc;
            const float grainLevel = grain.amp, panL = grain.panL, panR = grain.panR;

           #if GRANULARDRUMS_FAST_GRAINS
            if (count > 2 && renderGrain (sourceL, sourceR, sourceLength, position, rate, windowPhase, windowInc, grainLevel, panL, panR, mono, ampsInFours, count, sumL, sumR))
            {
                grain.position = position;
                grain.windowPhase = windowPhase;
                continue;
            }
            vst1q_f32 (grainL, sumL[0]); // the grains are always added up in their order
            vst1q_f32 (grainL + 4, sumL[1]);
            vst1q_f32 (grainR, sumR[0]);
            vst1q_f32 (grainR + 4, sumR[1]);
           #endif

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
           #if GRANULARDRUMS_FAST_GRAINS
            sumL[0] = four (grainL);
            sumL[1] = four (grainL + 4);
            sumR[0] = four (grainR);
            sumR[1] = four (grainR + 4);
           #endif
        }
       #if GRANULARDRUMS_FAST_GRAINS
        vst1q_f32 (grainL, sumL[0]);
        vst1q_f32 (grainL + 4, sumL[1]);
        vst1q_f32 (grainR, sumR[0]);
        vst1q_f32 (grainR + 4, sumR[1]);
       #endif

        const int from = work.made;
        auto& step = work.steps[work.numSteps];
        step.g = filterG;
        for (int stage = 0; stage < 2; ++stage)
        {
            step.dampingPlusG[stage] = filterDampingPlusG[stage];
            step.a1[stage] = filterA1[stage];
            step.gain[stage] = targetGain[stage]; // these are by side
        }
        step.bodyStep = bodyStep;
        step.bodyTarget = s.body;
        step.drive = s.drive;
        for (int i = 0; i < count; ++i)
        {
            work.in[0][from + i] = (directL[i] * directGains[i] + grainL[i] * grainGains[i]) * level;
            work.in[1][from + i] = (directR[i] * directGains[i] + grainR[i] * grainGains[i]) * level;
        }
        std::copy_n (amps, count, work.amp + from);
        if (fading)
            std::copy_n (fades, count, work.fade + from);
        else
            std::fill_n (work.fade + from, count, 1.0f);
        if (own)
            std::copy_n (ownFades, count, work.ownFade + from);
        std::fill_n (work.stepAt + from, count, (juce::uint16) work.numSteps++);
        work.made += count;

        if (ended)
        {
            work.ended = true;
            return;
        }
        done += count;
    }
}

// From the filter on, each step for a stretch of samples, with what carries over in locals. A lane is
// a voice; nothing goes from one to the other
template <int lanes>
void PadVoice::finish (PadVoice* const* voices, Work* const* works, int numSamples)
{
    // A lane that ended has samples left to fill
    for (int v = 0; v < lanes; ++v)
    {
        auto& w = *works[v];
        const int rest = numSamples - w.made;
        if (rest <= 0)
            continue;
        for (auto* side : w.in)
            std::fill_n (side + w.made, rest, 0.0f);
        std::fill_n (w.amp + w.made, rest, 0.0);
        std::fill_n (w.fade + w.made, rest, 0.0f);
        std::fill_n (w.ownFade + w.made, rest, 0.0f);
        std::fill_n (w.stepAt + w.made, rest, (juce::uint16) (w.numSteps - 1));
    }

    constexpr int stretch = 64;
    double x[lanes][stretch][2];
    for (int from = 0; from < numSamples; from += stretch)
    {
        const int count = juce::jmin (stretch, numSamples - from);
        for (int v = 0; v < lanes; ++v)
            for (int i = 0; i < count; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    x[v][i][ch] = (double) works[v]->in[ch][from + i];

        for (int stage = 0; stage < 2; ++stage)
        {
            int with[lanes], numWith = 0;
            for (int v = 0; v < lanes; ++v)
                if (voices[v]->sound->shape.filterStages > stage)
                    with[numWith++] = v;
            const auto filter = [&]<int n>()
            {
                double s1[n][2], s2[n][2];
                double (*io[n])[2];
                const Work* w[n];
                bool highPass[n];
                for (int k = 0; k < n; ++k)
                {
                    auto& voice = *voices[with[k]];
                    std::copy_n (voice.filterS1[stage], 2, s1[k]);
                    std::copy_n (voice.filterS2[stage], 2, s2[k]);
                    io[k] = x[with[k]];
                    w[k] = works[with[k]];
                    highPass[k] = voice.sound->shape.filter == PadFilter::highPass;
                }
                for (int i = 0; i < count; ++i)
                    for (int k = 0; k < n; ++k)
                    {
                        const auto& step = w[k]->steps[w[k]->stepAt[from + i]];
                        const double g = step.g, dampingPlusG = step.dampingPlusG[stage], a1 = step.a1[stage];
                        double* out = io[k][i];
                        for (int ch = 0; ch < 2; ++ch)
                        {
                            const double hp = (out[ch] - dampingPlusG * s1[k][ch] - s2[k][ch]) * a1;
                            const double bp = g * hp + s1[k][ch];
                            const double lp = g * bp + s2[k][ch];
                            s1[k][ch] = 2.0 * bp - s1[k][ch];
                            s2[k][ch] = 2.0 * lp - s2[k][ch];
                            out[ch] = highPass[k] ? hp : lp;
                        }
                    }
                for (int k = 0; k < n; ++k)
                {
                    std::copy_n (s1[k], 2, voices[with[k]]->filterS1[stage]);
                    std::copy_n (s2[k], 2, voices[with[k]]->filterS2[stage]);
                }
            };
            if constexpr (lanes >= 4) if (numWith == 4) filter.template operator()<4>();
            if constexpr (lanes >= 3) if (numWith == 3) filter.template operator()<3>();
            if constexpr (lanes >= 2) if (numWith == 2) filter.template operator()<2>();
            if (numWith == 1) filter.template operator()<1>();
        }

        // Softer hits are darker
        {
            double low[lanes][2], coeff[lanes];
            for (int v = 0; v < lanes; ++v)
            {
                std::copy_n (voices[v]->tone, 2, low[v]);
                coeff[v] = voices[v]->toneCoeff;
            }
            for (int i = 0; i < count; ++i)
                for (int v = 0; v < lanes; ++v)
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        low[v][ch] += (x[v][i][ch] - low[v][ch]) * coeff[v];
                        x[v][i][ch] = low[v][ch];
                    }
            for (int v = 0; v < lanes; ++v)
                std::copy_n (low[v], 2, voices[v]->tone);
        }

        // The body goes past the filter and follows the pad's own pitch, not the sample's
        for (int v = 0; v < lanes; ++v)
        {
            auto& voice = *voices[v];
            const auto& w = *works[v];
            const bool own = voice.sound->isOwn, ownBody = voice.sound->isSource && voice.sound->body.size > 0;
            const double follow = voice.smoothing;
            const float loudness = voice.velocityGain;
            double bodyNow = voice.bodyLevel, bodyAt = voice.bodyPhase;
            double waves[stretch];
            if (ownBody)
                voice.sourceBody (w, from, count, waves);
            for (int i = 0; i < count; ++i)
            {
                const auto& step = w.steps[w.stepAt[from + i]];
                bodyNow += (step.bodyTarget - bodyNow) * follow;
                if (bodyNow > 0.0001)
                {
                    const double wave = ownBody ? waves[i] : std::sin (juce::MathConstants<double>::twoPi * bodyAt);
                    double body = wave * bodyNow * bodyGain * w.amp[from + i] * loudness;
                    if (own)
                        body *= w.ownFade[from + i];
                    x[v][i][0] += body;
                    x[v][i][1] += body;
                }
                bodyAt += step.bodyStep;
                if (bodyAt >= 1.0 || bodyAt < 0.0) // floor is 0 in between
                    bodyAt -= std::floor (bodyAt);
            }
            voice.bodyLevel = bodyNow;
            voice.bodyPhase = bodyAt;
        }

        {
            PadDrive* drives[lanes];
            double (*io[lanes])[2];
            int driven = 0;
            PadDrive::Run runs[lanes];
            for (int v = 0; v < lanes; ++v)
            {
                const auto& w = *works[v];
                if (voices[v]->driveStage.prepare (x[v], count, runs[driven], [&w, from] (int i) { return w.steps[w.stepAt[from + i]].drive; }))
                {
                    drives[driven] = &voices[v]->driveStage;
                    io[driven++] = x[v];
                }
            }
            PadDrive::process (drives, io, runs, driven);
        }

        {
            double gains[lanes][2], follow[lanes];
            for (int v = 0; v < lanes; ++v)
            {
                std::copy_n (voices[v]->outputGain, 2, gains[v]);
                follow[v] = voices[v]->smoothing;
            }
            for (int i = 0; i < count; ++i)
                for (int v = 0; v < lanes; ++v)
                {
                    const auto& target = works[v]->steps[works[v]->stepAt[from + i]].gain;
                    for (int ch = 0; ch < 2; ++ch)
                    {
                        gains[v][ch] += (target[ch] - gains[v][ch]) * follow[v];
                        x[v][i][ch] *= gains[v][ch];
                    }
                }
            for (int v = 0; v < lanes; ++v)
                std::copy_n (gains[v], 2, voices[v]->outputGain);
        }

        for (int v = 0; v < lanes; ++v)
        {
            auto& w = *works[v];
            const int heard = juce::jmin (count, w.made - from);
            for (int i = 0; i < heard; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    w.out[ch][from + i] = (float) (x[v][i][ch] * w.fade[from + i]);
        }
    }

    for (int v = 0; v < lanes; ++v)
    {
        voices[v]->lastLeft = works[v]->out[0][works[v]->made - 1];
        voices[v]->lastRight = works[v]->out[1][works[v]->made - 1];
    }
}
