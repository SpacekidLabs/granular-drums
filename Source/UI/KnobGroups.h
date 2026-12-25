#pragma once

#include "../PluginProcessor.h"

// A pad's knobs that a step can lock and a source can move, in the order and the groups in which
// the Locks strip and the opened Mod page show them
struct GroupedKnob { StepLock lock; const char* name; const char* unit; int group; };

inline constexpr GroupedKnob groupedKnobs[] = {
    { StepLock::pitch, "Pitch", " st", 0 }, { StepLock::level, "Level", " dB", 0 }, { StepLock::pan, "Pan", "", 0 }, { StepLock::body, "Body", "%", 0 },
    { StepLock::attack, "Attack", " ms", 1 }, { StepLock::hold, "Hold", " ms", 1 }, { StepLock::decay, "Decay", " s", 1 },
    { StepLock::cutoff, "Cutoff", "", 2 }, { StepLock::resonance, "Resonance", "", 2 }, { StepLock::drive, "Drive", "%", 2 },
    { StepLock::grainSize, "Size", " ms", 3 }, { StepLock::grainSpray, "Spray", " ms", 3 }, { StepLock::grainDensity, "Density", " /s", 3 }, { StepLock::grainReverse, "Reverse", "%", 3 } };
static_assert (std::size (groupedKnobs) == numStepLocks && numStepLocks == numModTargets);

inline constexpr const char* knobGroupNames[] = { "Pad", "Envelope", "Filter", "Grains" };

inline bool startsKnobGroup (int i) { return i == 0 || groupedKnobs[i].group != groupedKnobs[i - 1].group; }
