#pragma once

#include "PadSettings.h"
#include <limits>

// Movement for the pads' knobs: five sources, the same ones for the whole kit, each with an amount
// for every knob a step can lock, on every pad.
// An amount is a share of the knob's whole travel, -1 to 1, so the ring around the knob shows
// just where it goes.
enum class ModSource { envelope, lfo1, lfo2, random, velocity };
constexpr int numModSources = 5;
constexpr int numModTargets = numStepLocks; // a target is a StepLock

inline juce::String modSourceName (ModSource s)
{
    const char* names[] = { "Envelope", "LFO 1", "LFO 2", "Random", "Velocity" };
    return names[(int) s];
}

// The LFOs and the random go both ways from the knob, the others only up from it
inline bool modSourceIsBipolar (ModSource s) { return s == ModSource::lfo1 || s == ModSource::lfo2 || s == ModSource::random; }

// The sources' own controls. Saved by name, so new ones go at the end
enum class ModKnob { envShape, envLength, envCurve, lfo1Shape, lfo1Rate, lfo1Fade, lfo2Shape, lfo2Rate, lfo2Smooth,
                     randomMode, randomRange, randomLean, velocityCurve, velocityFloor };
constexpr int numModKnobs = 14;

struct ModKnobInfo
{
    const char* id;
    float defaultValue;
    int choices; // 0: a knob from 0 to 1; otherwise the value is one of 0 .. choices - 1
};
const ModKnobInfo& modKnobInfo (ModKnob);
juce::String modKnobText (ModKnob, float value);

// The LFOs' rates, in beats per cycle
constexpr int numLfoRates = 12;
double lfoBeats (int rate);
const char* lfoRateName (int rate);

enum class LfoShape { sine, triangle, saw, square, steps };
constexpr int numLfoShapes = 5;
const char* lfoShapeName (int shape);
constexpr int numLfoSteps = 16; // the Steps shape repeats after this many

// Of a cycle count that keeps rising; -1 to 1. smooth, 0 to 1, rounds off the jumps
float lfoValue (LfoShape, double cycles, float smooth, int seed);

// What a source gives at a time after the hit's start
float modEnvelope (bool rises, double seconds, float length, float curve);
float modVelocity (float velocity, float curve, float floor);
double modEnvelopeSeconds (float length);
double modFadeSeconds (float fade);

// A target's knob position, 0 to 1, and back: the parameters' own ranges, without their steps
float modToKnob (StepLock target, float value);
float modFromKnob (StepLock target, float position);

struct ModulationMemo;

struct PadModulation
{
    std::array<std::array<float, numModTargets>, numModSources> amount {};
    std::array<float, numModKnobs> knob = defaultKnobs(); // the sources' own: the same on every pad

    static std::array<float, numModKnobs> defaultKnobs();
    float& of (ModSource s, StepLock t) { return amount[(size_t) s][(size_t) t]; }
    float of (ModSource s, StepLock t) const { return amount[(size_t) s][(size_t) t]; }
    float operator[] (ModKnob k) const { return knob[(size_t) k]; }
    bool any() const;
    bool operator== (const PadModulation&) const = default;

    // Moves the settings by what the sources give now
    using Values = std::array<float, numModSources>;
    void apply (PadSettings&, const Values&, ModulationMemo&) const;
    juce::uint32 sources() const; // a bit for each that moves anything

    // The furthest up a knob can be moved, or down, as a value
    float highest (StepLock target, float value) const;
    float lowest (StepLock target, float value) const;
};

// What a hit's last step was worked out from, and what came of it. A knob that didn't move, or a
// source that holds still, needs no working out again. One for every hit, from its start
struct ModulationMemo
{
    static constexpr float unknown = std::numeric_limits<float>::quiet_NaN(); // equal to nothing
    struct Known
    {
        float from = unknown, to = 0.0f;
        template <typename Work> float of (float value, Work&& work)
        {
            if (! juce::exactlyEqual (value, from))
            {
                to = work (value);
                from = value;
            }
            return to;
        }
    };
    std::array<Known, numModTargets> position, value; // a knob's own place, and what it says where it was moved to
    Known levelDb, levelGain;
    Known envelopePower, velocityPower;
    float envelopeLength = unknown;
    double envelopeSeconds = 1.0;

    float moved (StepLock target, float value, float by);
    float envelope (const PadModulation&, double seconds);
    float velocity (const PadModulation&, float hitVelocity);
};

using KitModulation = std::array<PadModulation, numPads>;

// Written by the interface and read by the audio thread. The sources' knobs are kept once: setting
// a pad's sets every pad's
class ModulationStore
{
public:
    ModulationStore() { set ({}); }

    void setPad (int pad, const PadModulation&);
    PadModulation getPad (int pad) const;
    void set (const KitModulation&);
    KitModulation get() const;

    // Copies into kit if anything changed since `version`
    void refresh (KitModulation& kit, juce::uint32& version) const;
    juce::uint32 getVersion() const { return changes.load (std::memory_order_acquire); }

private:
    std::array<std::array<std::atomic<float>, numModSources * numModTargets>, numPads> amounts;
    std::array<std::atomic<float>, numModKnobs> knobs;
    std::atomic<juce::uint32> changes { 1 };
};

// The song's position for the LFOs: at a block's first sample, and how fast it moves
struct ModClock
{
    double beat = 0.0;
    double beatsPerSample = 120.0 / 60.0 / 44100.0;
};
