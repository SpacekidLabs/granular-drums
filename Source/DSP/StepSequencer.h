#pragma once

#include "PadEngine.h"
#include <atomic>

// One step of one pad. Velocity is 1 to 127, as in MIDI, so that a pattern dragged
// out as MIDI plays the same.
struct Step
{
    bool on = false;
    int velocity = 127;
    int chance = 100; // percent
    int ratchet = 1;  // hits within the step
    StepLocks locks {};

    bool operator== (const Step& o) const { return on == o.on && velocity == o.velocity && chance == o.chance && ratchet == o.ratchet && locks == o.locks; }
};

constexpr int numSteps = 16;
constexpr int maxRatchet = 4;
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

private:
    void schedule (double fromPpq, double toPpq, double originPpq, int originSample, int numSamples, double beatsPerSample, PadEventList&);

    struct AtomicStep
    {
        std::atomic<bool> on { false };
        std::atomic<int> velocity { 127 }, chance { 100 }, ratchet { 1 };
        std::atomic<float> locks[numStepLocks] { StepLocks::unlocked, StepLocks::unlocked, StepLocks::unlocked, StepLocks::unlocked, StepLocks::unlocked };
    };
    AtomicStep steps[numPads][numSteps];
    bool stepPlays (int pad, juce::int64 step, int chance);

    std::atomic<int> currentStep { 0 };

    bool running = false;
    double expectedPpq = 0.0; // where the next block should start if nothing jumps
    double internalPpq = 0.0;

    // The chance is rolled once per step, and its ratchets follow
    VoiceRandom random;
    std::array<juce::int64, numPads> rolledStep {};
    std::array<bool, numPads> rolledResult {};
};
