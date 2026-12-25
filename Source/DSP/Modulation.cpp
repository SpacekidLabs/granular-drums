#include "Modulation.h"
#include <cmath>

namespace
{
const ModKnobInfo knobInfos[numModKnobs] = {
    { "envShape", 0.0f, 2 }, { "envLength", 0.6157f, 0 }, { "envCurve", 0.5f, 0 },
    { "lfo1Shape", 0.0f, numLfoShapes }, { "lfo1Rate", 6.0f, numLfoRates }, { "lfo1Fade", 0.0f, 0 },
    { "lfo2Shape", 4.0f, numLfoShapes }, { "lfo2Rate", 8.0f, numLfoRates }, { "lfo2Smooth", 0.0f, 0 },
    { "randomMode", 0.0f, 2 }, { "randomRange", 1.0f, 0 }, { "randomLean", 0.5f, 0 },
    { "velocityCurve", 0.5f, 0 }, { "velocityFloor", 0.0f, 0 },
};

struct Rate { double beats; const char* name; };
const Rate rates[numLfoRates] = { { 16.0, "4 bars" }, { 8.0, "2 bars" }, { 4.0, "1 bar" }, { 2.0, "1/2" }, { 1.0, "1/4" }, { 2.0 / 3.0, "1/4T" },
                                  { 0.5, "1/8" }, { 1.0 / 3.0, "1/8T" }, { 0.25, "1/16" }, { 1.0 / 6.0, "1/16T" }, { 0.125, "1/32" }, { 0.0625, "1/64" } };

// The parameters' ranges (GranularDrumsProcessor::createParameterLayout; a test holds them together).
// A skew of 0 is the cutoff's: the same share of the travel for every octave
struct Range { float low, high, skew; };
const Range ranges[numModTargets] = {
    { -24.0f, 24.0f, 1.0f }, { 5.0f, 100.0f, 0.5f }, { 0.0f, 50.0f, 0.5f }, { 10.0f, 300.0f, 0.6f }, { 0.0f, 1.0f, 1.0f },
    { 0.1f, 200.0f, 0.35f }, { 0.0f, 500.0f, 0.35f }, { 0.01f, 3.0f, 0.4f }, { 0.0f, 1.0f, 1.0f }, { 20.0f, 20000.0f, 0.0f },
    { 0.3f, 6.0f, 0.5f }, { 0.0f, 1.0f, 1.0f }, { silentLevelDb, 6.0f, 3.0f }, { -1.0f, 1.0f, 1.0f },
};

// A curve knob, 0 to 1 with nothing in its middle, as a power from a quarter to four
float curvePower (float knob) { return std::pow (4.0f, 2.0f * knob - 1.0f); }

// The Steps shape's levels: the same every time round
float stepLevel (juce::int64 step, int seed)
{
    const auto wrapped = (juce::uint32) (((step % numLfoSteps) + numLfoSteps) % numLfoSteps);
    auto x = (wrapped + 1u) * 2654435761u + (juce::uint32) seed * 40503u;
    x ^= x >> 15;
    x *= 2246822519u;
    x ^= x >> 13;
    return (float) (x >> 8) / 16777215.0f * 2.0f - 1.0f;
}
}

const ModKnobInfo& modKnobInfo (ModKnob k) { return knobInfos[(size_t) k]; }
double lfoBeats (int rate) { return rates[juce::jlimit (0, numLfoRates - 1, rate)].beats; }
const char* lfoRateName (int rate) { return rates[juce::jlimit (0, numLfoRates - 1, rate)].name; }

const char* lfoShapeName (int shape)
{
    static const char* const names[numLfoShapes] = { "Sine", "Triangle", "Saw", "Square", "Steps" };
    return names[juce::jlimit (0, numLfoShapes - 1, shape)];
}

double modEnvelopeSeconds (float length) { return 0.01 * std::pow (400.0, (double) length); } // 10 ms to 4 s
double modFadeSeconds (float fade) { return 2.0 * fade * fade; }

juce::String modKnobText (ModKnob k, float v)
{
    auto percent = [] (float share) { return juce::String (juce::roundToInt (share * 100.0f)) + "%"; };
    auto seconds = [] (double s) { return s < 0.0995 ? juce::String (juce::roundToInt (s * 1000.0)) + " ms" : juce::String (s, 2) + " s"; };
    switch (k)
    {
        case ModKnob::envShape:   return v > 0.5f ? "Rise" : "Fall";
        case ModKnob::envLength:  return seconds (modEnvelopeSeconds (v));
        case ModKnob::lfo1Shape:
        case ModKnob::lfo2Shape:  return lfoShapeName (juce::roundToInt (v));
        case ModKnob::lfo1Rate:
        case ModKnob::lfo2Rate:   return lfoRateName (juce::roundToInt (v));
        case ModKnob::lfo1Fade:   return seconds (modFadeSeconds (v));
        case ModKnob::randomMode: return v > 0.5f ? "Walk" : "Each hit";
        case ModKnob::envCurve:
        case ModKnob::randomLean:
        case ModKnob::velocityCurve: return percent (2.0f * v - 1.0f);
        case ModKnob::lfo2Smooth:
        case ModKnob::randomRange:
        case ModKnob::velocityFloor: break;
    }
    return percent (v);
}

float lfoValue (LfoShape shape, double cycles, float smooth, int seed)
{
    const double whole = std::floor (cycles);
    const auto at = (float) (cycles - whole);
    // How far a jump that came `since` ago has got, eased; all the way without smoothing
    auto eased = [] (float since, float over)
    {
        if (over <= 0.0f || since >= over)
            return 1.0f;
        const float p = since / over;
        return p * p * (3.0f - 2.0f * p);
    };
    switch (shape)
    {
        case LfoShape::sine:     return std::sin (juce::MathConstants<float>::twoPi * at);
        case LfoShape::triangle: return at < 0.25f ? 4.0f * at : at < 0.75f ? 2.0f - 4.0f * at : 4.0f * at - 4.0f;
        case LfoShape::saw:
        {
            const float level = 1.0f - 2.0f * at, over = smooth * 0.5f; // falls, and jumps back up
            return over > 0.0f && at < over ? juce::jmap (eased (at, over), -1.0f, 1.0f - 2.0f * over) : level;
        }
        case LfoShape::square:
        {
            const bool up = at < 0.5f;
            const float e = eased (up ? at : at - 0.5f, smooth * 0.5f) * 2.0f - 1.0f;
            return up ? e : -e;
        }
        case LfoShape::steps:
        {
            const auto step = (juce::int64) whole;
            const float now = stepLevel (step, seed);
            return smooth > 0.0f ? juce::jmap (eased (at, smooth), stepLevel (step - 1, seed), now) : now;
        }
    }
    return 0.0f;
}

float modEnvelope (bool rises, double seconds, float length, float curve)
{
    const auto progress = (float) juce::jlimit (0.0, 1.0, seconds / modEnvelopeSeconds (length));
    const float power = 2.0f * curvePower (curve);
    return rises ? std::pow (progress, power) : std::pow (1.0f - progress, power);
}

float modVelocity (float velocity, float curve, float floor)
{
    return floor + (1.0f - floor) * std::pow (juce::jlimit (0.0f, 1.0f, velocity), curvePower (curve));
}

float modToKnob (StepLock target, float value)
{
    const auto& r = ranges[(size_t) target];
    if (r.skew <= 0.0f)
        return juce::jlimit (0.0f, 1.0f, std::log (juce::jmax (r.low, value) / r.low) / std::log (r.high / r.low));
    const float share = juce::jlimit (0.0f, 1.0f, (value - r.low) / (r.high - r.low));
    return juce::exactlyEqual (r.skew, 1.0f) ? share : std::pow (share, r.skew);
}

float modFromKnob (StepLock target, float position)
{
    const auto& r = ranges[(size_t) target];
    position = juce::jlimit (0.0f, 1.0f, position);
    if (r.skew <= 0.0f)
        return r.low * std::pow (r.high / r.low, position);
    return r.low + (r.high - r.low) * (juce::exactlyEqual (r.skew, 1.0f) ? position : std::pow (position, 1.0f / r.skew));
}

std::array<float, numModKnobs> PadModulation::defaultKnobs()
{
    std::array<float, numModKnobs> k {};
    for (size_t i = 0; i < k.size(); ++i)
        k[i] = knobInfos[i].defaultValue;
    return k;
}

bool PadModulation::any() const { return sources() != 0; }

juce::uint32 PadModulation::sources() const
{
    juce::uint32 bits = 0;
    for (size_t source = 0; source < amount.size(); ++source)
        for (float a : amount[source])
            if (! juce::exactlyEqual (a, 0.0f))
                bits |= 1u << source;
    return bits;
}

float ModulationMemo::moved (StepLock target, float now, float by)
{
    const float at = position[(size_t) target].of (now, [target] (float v) { return modToKnob (target, v); }) + by;
    return value[(size_t) target].of (at, [target] (float p) { return modFromKnob (target, p); });
}

// modEnvelope and modVelocity, with their knobs' powers kept
float ModulationMemo::envelope (const PadModulation& m, double seconds)
{
    const float length = m[ModKnob::envLength];
    if (! juce::exactlyEqual (length, envelopeLength))
    {
        envelopeSeconds = modEnvelopeSeconds (length);
        envelopeLength = length;
    }
    const auto progress = (float) juce::jlimit (0.0, 1.0, seconds / envelopeSeconds);
    const float power = 2.0f * envelopePower.of (m[ModKnob::envCurve], curvePower);
    return m[ModKnob::envShape] > 0.5f ? std::pow (progress, power) : std::pow (1.0f - progress, power);
}

float ModulationMemo::velocity (const PadModulation& m, float hitVelocity)
{
    const float floor = m[ModKnob::velocityFloor];
    const float shaped = velocityPower.of (m[ModKnob::velocityCurve], [hitVelocity] (float curve) { return std::pow (juce::jlimit (0.0f, 1.0f, hitVelocity), curvePower (curve)); });
    return floor + (1.0f - floor) * shaped;
}

void PadModulation::apply (PadSettings& s, const Values& now, ModulationMemo& memo) const
{
    std::array<float, numModTargets> moves {};
    for (size_t source = 0; source < numModSources; ++source)
        for (size_t t = 0; t < moves.size(); ++t)
            moves[t] += amount[source][t] * now[source];

    for (int t = 0; t < numModTargets; ++t)
    {
        const float move = moves[(size_t) t];
        if (juce::exactlyEqual (move, 0.0f))
            continue;

        const auto target = (StepLock) t;
        auto moved = [&] (float value) { return memo.moved (target, value, move); };
        switch (target)
        {
            case StepLock::pitch:        s.pitch = moved (s.pitch); break;
            case StepLock::grainSize:    s.grainSizeMs = moved (s.grainSizeMs); break;
            case StepLock::grainSpray:   s.grainSprayMs = moved (s.grainSprayMs); break;
            case StepLock::grainDensity: s.grainDensity = moved (s.grainDensity); break;
            case StepLock::grainReverse: s.reverse = moved (s.reverse); break;
            case StepLock::attack:       s.attackMs = moved (s.attackMs); break;
            case StepLock::hold:         s.holdMs = moved (s.holdMs); break;
            case StepLock::decay:        s.decay = moved (s.decay / juce::jmax (0.01f, s.decayMacro)) * s.decayMacro; break;
            case StepLock::body:         s.body = moved (s.body); break;
            case StepLock::cutoff:       s.cutoff = moved (s.cutoff); break;
            case StepLock::resonance:    s.resonance = moved (s.resonance); break;
            case StepLock::drive:        s.drive = moved (s.drive); break;
            case StepLock::level:
                s.level = memo.levelGain.of (moved (memo.levelDb.of (s.level, [] (float gain) { return juce::Decibels::gainToDecibels (gain, silentLevelDb); })),
                                             [] (float db) { return juce::Decibels::decibelsToGain (db, silentLevelDb); });
                break;
            case StepLock::pan:          s.pan = moved (s.pan); break;
        }
    }
}

float PadModulation::highest (StepLock target, float value) const
{
    float up = 0.0f;
    for (int s = 0; s < numModSources; ++s)
        up += modSourceIsBipolar ((ModSource) s) ? std::abs (of ((ModSource) s, target)) : juce::jmax (0.0f, of ((ModSource) s, target));
    return up > 0.0f ? modFromKnob (target, modToKnob (target, value) + up) : value;
}

float PadModulation::lowest (StepLock target, float value) const
{
    float down = 0.0f;
    for (int s = 0; s < numModSources; ++s)
        down += modSourceIsBipolar ((ModSource) s) ? std::abs (of ((ModSource) s, target)) : juce::jmax (0.0f, -of ((ModSource) s, target));
    return down > 0.0f ? modFromKnob (target, modToKnob (target, value) - down) : value;
}

void ModulationStore::setPad (int pad, const PadModulation& m)
{
    size_t i = 0;
    for (const auto& source : m.amount)
        for (float a : source)
            amounts[(size_t) pad][i++].store (a, std::memory_order_relaxed);
    for (size_t k = 0; k < knobs.size(); ++k)
        knobs[k].store (m.knob[k], std::memory_order_relaxed);
    changes.fetch_add (1, std::memory_order_release);
}

PadModulation ModulationStore::getPad (int pad) const
{
    PadModulation m;
    size_t i = 0;
    for (auto& source : m.amount)
        for (float& a : source)
            a = amounts[(size_t) pad][i++].load (std::memory_order_relaxed);
    for (size_t k = 0; k < knobs.size(); ++k)
        m.knob[k] = knobs[k].load (std::memory_order_relaxed);
    return m;
}

void ModulationStore::set (const KitModulation& kit)
{
    for (int pad = 0; pad < numPads; ++pad)
        setPad (pad, kit[(size_t) pad]);
}

KitModulation ModulationStore::get() const
{
    KitModulation kit;
    for (int pad = 0; pad < numPads; ++pad)
        kit[(size_t) pad] = getPad (pad);
    return kit;
}

void ModulationStore::refresh (KitModulation& kit, juce::uint32& version) const
{
    // The version first: what is written while this copies is copied again next time
    const auto now = getVersion();
    if (now == version)
        return;
    version = now;
    for (int pad = 0; pad < numPads; ++pad)
        kit[(size_t) pad] = getPad (pad);
}
