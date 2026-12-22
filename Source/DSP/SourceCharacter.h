#pragma once

#include "PadRole.h"
#include "RegionAnalysisEngine.h"
#include <array>
#include <vector>

// Character: Source (ear tests of 2026-12-22). Classic pads force their role's transpose, filter
// and sine on every sound; Source pads take all three from the recording:
//   - no fixed transpose
//   - filters that rest where the recording's own low, middle and high ends are, one stage each
//   - a body made of the slice's own partials, moved by octaves to where the role's sine is
// Envelopes, sweeps and grains stay the role's.

// How the level of a whole recording is spread over the spectrum. Made once, with the sample.
class SourceProfile
{
public:
    SourceProfile() = default;
    SourceProfile (const juce::AudioBuffer<float>& audio, double sampleRate);

    // The frequency with this share of the recording's sound (0 to 1) below it
    double frequencyAt (double share) const;

private:
    static constexpr int numBands = 64;
    static constexpr double lowest = 40.0, highest = 16000.0;
    std::array<double, numBands> level {};
};

// The slice's strongest partials, as the body plays them
struct SourceBody
{
    static constexpr int maxPartials = 6;
    int size = 0;
    std::array<double, maxPartials> ratio {}; // to the role's bodyHz, lowest first
    std::array<double, maxPartials> level {}; // squares add up to 1
};

namespace SourceCharacter
{
// The role's shape with its transpose and filter from the recording
RoleShape shapeFor (int pad, const SourceProfile&);

SourceBody findBody (const juce::AudioBuffer<float>& slice, double sampleRate, double bodyHz);

// Snares have no sine of their own, but in Source their shell is heard even with Body at 0
constexpr float snareBody = 0.18f;
inline float bodyLevel (PadRole role, float knob) { return role == PadRole::snare ? juce::jmax (snareBody, knob) : knob; }

// The slices sorted by how bright they start: the darkest for the kicks, the brightest for the
// hats, the next brightest for the snares, the rest for the toms and percussion
std::array<RegionMarker, 16> matchSlices (const std::vector<RegionMarker>&, const juce::AudioBuffer<float>&, double sampleRate);
}
