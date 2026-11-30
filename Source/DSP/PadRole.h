#pragma once

#include <JuceHeader.h>

// What a pad is for. Pads 1-4 are kicks, 5-8 snares, 9-12 hats, 13-16 toms and percussion.
enum class PadRole { kick, snare, hat, other };

enum class PadFilter { lowPass, highPass };

// How a role shapes whatever sound the pad gets. First values, to be tuned by ear.
struct RoleShape
{
    PadRole role;
    double pitch;             // semitones
    double pitchSweepScale;   // of the global sweep depth
    double pitchSweepSeconds;
    double densitySweepRatio; // of the decay
    PadFilter filter;
    float cutoff;             // where the filter rests, Hz
    float sweepOctaves;       // where it starts, above that
    double filterSweepScale;  // of the global sweep time
    int filterStages;         // 12 dB per octave each
    float decay;              // seconds, before the decay macro
    float attackMs;
    float holdMs;
    float bodyHz;             // the sine under the pad
    float body;               // its level, 0 to 1
};

inline const RoleShape& roleShape (int pad)
{
    using R = PadRole;
    using F = PadFilter;
    static const RoleShape shapes[16] = {
        // role      pitch  sweep  seconds density filter       cutoff    octaves time  stages decay  attack hold   body
        { R::kick,   -12.0, 1.0,   0.050,  0.5,    F::lowPass,   1200.0f, 3.0f,   0.15, 2,     0.20f, 1.0f, 15.0f, 50.0f, 0.7f },
        { R::kick,   -12.0, 1.3,   0.070,  0.5,    F::lowPass,    900.0f, 2.5f,   0.15, 2,     0.28f, 1.0f, 15.0f, 45.0f, 0.8f },
        { R::kick,    -9.0, 1.0,   0.040,  0.5,    F::lowPass,   1800.0f, 3.0f,   0.15, 2,     0.15f, 1.0f, 15.0f, 56.0f, 0.65f },
        { R::kick,    -7.0, 0.8,   0.035,  0.5,    F::lowPass,   2500.0f, 2.5f,   0.15, 2,     0.12f, 1.0f, 15.0f, 62.0f, 0.6f },
        { R::snare,    0.0, 0.5,   0.030,  0.8,    F::highPass,   180.0f, 1.0f,   0.30, 1,     0.14f, 0.5f, 8.0f, 180.0f, 0.0f },
        { R::snare,    2.0, 0.5,   0.025,  0.8,    F::highPass,   220.0f, 1.0f,   0.30, 1,     0.11f, 0.5f, 8.0f, 200.0f, 0.0f },
        { R::snare,   -3.0, 0.6,   0.035,  0.8,    F::highPass,   150.0f, 1.0f,   0.30, 1,     0.18f, 0.5f, 8.0f, 160.0f, 0.0f },
        { R::snare,    5.0, 0.4,   0.020,  0.8,    F::highPass,   350.0f, 1.0f,   0.30, 1,     0.08f, 0.5f, 8.0f, 230.0f, 0.0f },
        { R::hat,     12.0, 0.0,   0.0,    0.9,    F::highPass,  6000.0f, 0.4f,   0.30, 2,     0.04f, 0.3f, 2.0f, 400.0f, 0.0f },
        { R::hat,     14.0, 0.0,   0.0,    0.9,    F::highPass,  7000.0f, 0.4f,   0.30, 2,     0.05f, 0.3f, 2.0f, 400.0f, 0.0f },
        { R::hat,     12.0, 0.0,   0.0,    0.9,    F::highPass,  5500.0f, 0.4f,   0.30, 2,     0.15f, 0.3f, 2.0f, 400.0f, 0.0f },
        { R::hat,     10.0, 0.0,   0.0,    0.9,    F::highPass,  5000.0f, 0.4f,   0.30, 2,     0.22f, 0.3f, 2.0f, 400.0f, 0.0f },
        { R::other,   -7.0, 0.4,   0.080,  0.6,    F::lowPass,   2500.0f, 2.0f,   0.30, 2,     0.22f, 1.0f, 8.0f, 85.0f, 0.5f }, // low tom
        { R::other,   -2.0, 0.4,   0.070,  0.6,    F::lowPass,   3500.0f, 2.0f,   0.30, 2,     0.18f, 1.0f, 8.0f, 125.0f, 0.5f }, // high tom
        { R::other,    3.0, 0.2,   0.030,  0.8,    F::lowPass,   8000.0f, 1.0f,   0.30, 2,     0.12f, 1.0f, 8.0f, 220.0f, 0.0f },
        { R::other,    7.0, 0.2,   0.030,  0.8,    F::lowPass,  12000.0f, 0.5f,   0.30, 2,     0.15f, 1.0f, 8.0f, 300.0f, 0.0f },
    };
    return shapes[juce::jlimit (0, 15, pad)];
}

inline juce::String roleName (int pad)
{
    switch (roleShape (pad).role)
    {
        case PadRole::kick:  return "kick";
        case PadRole::snare: return "snare";
        case PadRole::hat:   return "hat";
        case PadRole::other: break;
    }
    return pad < 14 ? "tom" : "perc";
}

inline juce::Colour roleColour (int pad)
{
    switch (roleShape (pad).role)
    {
        case PadRole::kick:  return juce::Colour (0xfff08a6c);
        case PadRole::snare: return juce::Colour (0xff6fb7c9);
        case PadRole::hat:   return juce::Colour (0xfff6d365);
        case PadRole::other: break;
    }
    return juce::Colour (0xffb9a5e8);
}
