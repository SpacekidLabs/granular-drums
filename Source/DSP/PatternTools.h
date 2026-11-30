#pragma once

#include "StepSequencer.h"

namespace PatternTools
{
// A pattern that plays each role as that role: density 0 is the bare beat, 1 is busy
Pattern randomPattern (float density, juce::Random&);

// One bar. Steps that play less than half the time are left out; locks have no MIDI.
juce::MidiFile toMidi (const Pattern&, double bpm);

constexpr int midiTicksPerBeat = 960;
}
