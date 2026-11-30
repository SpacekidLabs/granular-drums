#pragma once

#include "PadEngine.h"
#include <atomic>

// The 16-step pattern and its clock. The interface writes steps while the audio
// thread reads them, so every field is atomic.
class StepSequencer
{
public:
    static constexpr int numSteps = 16;
    static constexpr double beatsPerStep = 0.25;

    struct HostPosition
    {
        double ppq = 0.0;
        double bpm = 120.0;
        bool looping = false;
        double loopStart = 0.0;
        double loopEnd = 0.0;
    };

    StepSequencer() { clear(); }

    bool isStepOn (int pad, int step) const { return on[(size_t) pad][(size_t) step].load (std::memory_order_relaxed); }
    void setStepOn (int pad, int step, bool state) { on[(size_t) pad][(size_t) step].store (state, std::memory_order_relaxed); }
    void clear();

    int getCurrentStep() const { return currentStep.load (std::memory_order_relaxed); }

    // Audio thread
    void reset();
    void processHost (const HostPosition&, int numSamples, double sampleRate, PadEventList&);
    void processInternal (double bpm, int numSamples, double sampleRate, PadEventList&);
    void stopped();

private:
    void schedule (double fromPpq, double toPpq, double originPpq, int originSample, int numSamples, double beatsPerSample, PadEventList&);

    std::atomic<bool> on[numPads][numSteps];
    std::atomic<int> currentStep { 0 };

    bool running = false;
    double expectedPpq = 0.0; // where the next block should start if nothing jumps
    double internalPpq = 0.0;
};
