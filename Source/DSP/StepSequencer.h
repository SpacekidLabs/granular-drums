#pragma once

#include "PadEngine.h"
#include <atomic>

constexpr int numSteps = 16;
constexpr int maxRatchet = 4;

// A ratchet's second, third or fourth hit. What it doesn't set follows the first.
struct LaterHit
{
    static constexpr int follows = -1;
    int velocity = follows;
    int chance = follows;
    StepLocks locks {};

    bool isDefault() const { return velocity == follows && chance == follows && ! locks.any(); }
    bool operator== (const LaterHit& o) const { return velocity == o.velocity && chance == o.chance && locks == o.locks; }
};

// One step of one pad. Velocity is 1 to 127, as in MIDI, so that a pattern dragged
// out as MIDI plays the same. velocity, chance and locks are the first hit's, and the
// whole step's when it has no ratchet.
struct Step
{
    bool on = false;
    int velocity = 127;
    int chance = 100; // percent
    int ratchet = 1;  // hits within the step
    StepLocks locks {};
    std::array<LaterHit, maxRatchet - 1> later {};

    // Of hit 0 (the first) to ratchet - 1
    int velocityOf (int hit) const { return hit <= 0 || later[(size_t) hit - 1].velocity == LaterHit::follows ? velocity : later[(size_t) hit - 1].velocity; }
    int chanceOf (int hit) const { return hit <= 0 || later[(size_t) hit - 1].chance == LaterHit::follows ? chance : later[(size_t) hit - 1].chance; }
    bool hasOwnChance (int hit) const { return hit > 0 && later[(size_t) hit - 1].chance != LaterHit::follows; }
    StepLocks& ownLocks (int hit) { return hit <= 0 ? locks : later[(size_t) hit - 1].locks; }
    const StepLocks& ownLocks (int hit) const { return hit <= 0 ? locks : later[(size_t) hit - 1].locks; }

    // A later hit's own locks over the first's
    StepLocks locksOf (int hit) const
    {
        auto result = locks;
        if (hit > 0)
            for (int i = 0; i < numStepLocks; ++i)
                if (later[(size_t) hit - 1].locks.isLocked ((StepLock) i))
                    result.values[(size_t) i] = later[(size_t) hit - 1].locks.values[(size_t) i];
        return result;
    }

    void setVelocityOf (int hit, int v) { if (hit <= 0) velocity = v; else later[(size_t) hit - 1].velocity = v; }
    void setChanceOf (int hit, int c) { if (hit <= 0) chance = c; else later[(size_t) hit - 1].chance = c; }

    // The whole step as one: the later hits follow the first again
    void unifyHits() { later = {}; }

    bool anyLocks() const
    {
        for (int hit = 0; hit < ratchet; ++hit)
            if (ownLocks (hit).any())
                return true;
        return false;
    }
    bool hitsDiffer() const
    {
        for (int hit = 1; hit < ratchet; ++hit)
            if (velocityOf (hit) != velocity || chanceOf (hit) != chance)
                return true;
        return false;
    }

    bool operator== (const Step& o) const { return on == o.on && velocity == o.velocity && chance == o.chance && ratchet == o.ratchet && locks == o.locks && later == o.later; }
};

using Pattern = std::array<std::array<Step, numSteps>, numPads>;

// The 16-step pattern and its clock. The interface writes steps while the audio
// thread reads them, so every field is atomic.
class StepSequencer
{
public:
    static constexpr double beatsPerStep = 0.25;

    struct HostPosition
    {
        double ppq = 0.0;
        double bpm = 120.0;
        bool looping = false;
        double loopStart = 0.0;
        double loopEnd = 0.0;
    };

    Step getStep (int pad, int step) const;
    void setStep (int pad, int step, const Step&);

    Pattern getPattern() const;
    void setPattern (const Pattern&);

    StepSequencer() { reset(); }

    int getCurrentStep() const { return currentStep.load (std::memory_order_relaxed); }

    // Audio thread
    void reset();
    void processHost (const HostPosition&, int numSamples, double sampleRate, PadEventList&);
    void processInternal (double bpm, int numSamples, double sampleRate, PadEventList&);
    void stopped();
    double getInternalBeat() const { return running ? internalPpq : 0.0; } // where processInternal goes on

private:
    void schedule (double fromPpq, double toPpq, double originPpq, int originSample, int numSamples, double beatsPerSample, PadEventList&);

    struct AtomicStep
    {
        std::atomic<bool> on { false };
        std::atomic<int> velocity { 127 }, chance { 100 }, ratchet { 1 };
        std::atomic<float> locks[numStepLocks];
        std::atomic<int> laterVelocity[maxRatchet - 1], laterChance[maxRatchet - 1];
        std::atomic<float> laterLocks[maxRatchet - 1][numStepLocks];
        AtomicStep()
        {
            for (auto& l : locks) l.store (StepLocks::unlocked, std::memory_order_relaxed);
            for (int h = 0; h < maxRatchet - 1; ++h)
            {
                laterVelocity[h].store (LaterHit::follows, std::memory_order_relaxed);
                laterChance[h].store (LaterHit::follows, std::memory_order_relaxed);
                for (auto& l : laterLocks[h]) l.store (StepLocks::unlocked, std::memory_order_relaxed);
            }
        }
    };
    AtomicStep steps[numPads][numSteps];
    bool hitPlays (int pad, juce::int64 step, int roll, int chance); // roll: 0, or a hit with its own chance

    std::atomic<int> currentStep { 0 };

    bool running = false;
    double expectedPpq = 0.0; // where the next block should start if nothing jumps
    double internalPpq = 0.0;

    // The chance is rolled once per step, and its ratchets follow
    VoiceRandom random;
    std::array<std::array<juce::int64, maxRatchet>, numPads> rolledStep {};
    std::array<std::array<bool, maxRatchet>, numPads> rolledResult {};
    void forgetRolls();
};
