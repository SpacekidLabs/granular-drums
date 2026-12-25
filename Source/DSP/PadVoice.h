#pragma once

#include "PadSettings.h"
#include "Modulation.h"
#include "PadSound.h"
#include "PadDrive.h"

// Small generator of its own: the audio thread must not touch the shared one
class VoiceRandom
{
public:
    void seed (juce::uint32 s) { state = s != 0 ? s : 0x9e3779b9u; }

    float next() // 0..1
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float) (state >> 8) * (1.0f / 16777216.0f);
    }

    float nextBipolar() { return next() * 2.0f - 1.0f; }

private:
    juce::uint32 state = 0x9e3779b9u;
};

// One hit of one pad
class PadVoice
{
public:
    void start (PadSound::Ptr soundToPlay, int padIndex, float velocity, const PadSettings&, const StepLocks&, double sampleRate, juce::uint32 hitSeed,
                float randomWalk = 0.0f, double beat = 0.0);
    void fadeOut();
    void stop();

    // Up to this many voices go through their filters side by side: each sample of a filter waits for
    // the one before it, and in that time the processor can do the others'
    static constexpr int groupSize = 4;
    static constexpr int longestPiece = 512;

    // One voice's share of a block, between its two halves
    struct Work
    {
        // The settings from a sample on, to the next one's
        struct Step
        {
            double g = 0.0, dampingPlusG[2] = {}, a1[2] = {}; // the filter's, by stage
            double bodyStep = 0.0, bodyTarget = 0.0, drive = 0.0, gain[2] = {};
        };
        float in[2][longestPiece];     // the sample and its grains
        double amp[longestPiece];
        float fade[longestPiece];      // of a voice that has to go, else 1
        float ownFade[longestPiece];   // at the end of a one-shot
        juce::uint16 stepAt[longestPiece];
        Step steps[longestPiece];
        int numSteps = 0, made = 0;    // samples; fewer than asked for if the hit ended
        bool ended = false;
        float out[2][longestPiece];    // what it plays
    };

    // The next samples of up to groupSize voices into their Work's out. The clock is at the first of
    // them; settings are the kit's, by pad
    static void render (PadVoice* const* voices, Work* works, int count, int numSamples, const KitSettings&, const ModClock& = {});

    // How long a hit can last at most, with its modulation; ownSeconds is the length of a one-shot
    // of the pad's own, or 0
    static double longestSeconds (const PadSettings&, double ownSeconds);

    bool isActive() const { return active; }
    bool isFading() const { return fading; }
    int getPad() const { return pad; }
    void setPad (int p) { pad = p; } // the pad it belongs to was moved
    float getFadeGain() const { return fadeGain; }
    float getLastLeft() const { return lastLeft; }
    float getLastRight() const { return lastRight; }

    static constexpr double fadeOutSeconds = 0.004;

private:
    struct Grain
    {
        double position = 0.0;
        double rate = 1.0;
        double windowPhase = 0.0;
        double windowInc = 0.0;
        float amp = 1.0f;
        float panL = 1.0f;
        float panR = 1.0f;
    };

    void collect (Work&, int numSamples, const PadSettings&, const ModClock&); // the first half: envelopes, sample and grains
    void collectPart (Work&, int numSamples, PadSettings);
    template <int lanes> static void finish (PadVoice* const*, Work* const*, int numSamples); // the second: from the filter on
    PadModulation::Values modulationNow (const PadModulation&, juce::uint32 sources, int at, double beat); // at: samples since the hit
    const double* gainsFor (const PadSettings&);
    void findRegion (const PadSettings&);

    // Scaled by the Variation knob, so it's zero when that is
    double vary (double amount) { return amount * variation * random.nextBipolar(); }
    float varied (float fixedValue, float otherValue) const { return fixedValue + (otherValue - fixedValue) * juce::jmin (1.0f, variation); }

    // What the pad says, in its sound's character
    void applyCharacter (PadSettings&) const;
    void sourceBody (const Work&, int from, int count, double* sum);

    void spawnGrain (double startPos, double rate, const PadSettings&);

    std::array<Grain, 64> grains;
    juce::uint64 activeGrains = 0; // bit i: grains[i] plays. Walked low to high, as the array is
    PadSound::Ptr sound;
    StepLocks locks;
    VoiceRandom character; // the same for every hit of a sound
    VoiceRandom random;    // differs from hit to hit
    float variation = 0.0f; // 1 at the knob's middle
    int pad = 0;
    bool active = false;
    bool fading = false;
    float fadeGain = 1.0f;
    float fadeStep = 0.0f;
    float lastLeft = 0.0f, lastRight = 0.0f;

    double sampleRate = 44100.0;
    double sourceStep = 1.0; // source samples per output sample, unpitched
    int phase = 0;

    // A one-shot of the pad's own plays this stretch of its file
    int regionStart = 0, regionLength = 0;
    double ownPlayhead = 0.0; // how far the hit is through it, at the file's own speed

    // What the modulation needs of the hit
    float hitVelocity = 1.0f, hitRandom = 0.0f, walkRandom = 0.0f;

    // Progress through each stage, 0 to 1. Advanced by what the controls say now, so
    // moving them changes the speed and never the level.
    double attackPhase = 0.0;
    double holdPhase = 0.0;
    double decayPhase = 0.0;
    double densityPhase = 0.0;
    double filterPhase = 0.0;
    double punch = 1.0;

    double bodyPhase = 0.0; // starts at 0 with every hit
    double bodyLevel = 0.0;
    std::array<double, SourceBody::maxPartials> partialPhase {}; // the body of a Source sound
    double outputGain[2] = { 1.0, 1.0 };
    double direct = 0.5;
    double cutoffNow = 1000.0;
    double resonanceNow = 0.707;
    PadDrive driveStage;

    // Worked out every few samples
    double pitch = 1.0;
    double bodyStep = 0.0;
    double filterG = 0.0;
    // From filterG and the resonance, by filter stage: the damping plus g, and 1 / (1 + g (g + damping))
    double filterDampingPlusG[2] = {};
    double filterA1[2] = {};

    // The same for the whole hit
    double smoothing = 1.0, controlSmoothing = 1.0; // of levels while they are moved
    double punchCoeff = 1.0;
    double shapePitchRatio = 1.0;

    // What the last step was worked out from: the same again needs no working out
    double knownSemitones = 0.0, knownRatio = 0.0; // a ratio is never 0
    double knownOctaves = 0.0, knownCutoff = -1.0, knownResonance = 0.0;
    float knownLevel = -1.0f, knownPan = 0.0f;
    double knownGain[2] = {};
    ModulationMemo modulationMemo;

    float velocityGain = 1.0f;
    double velocityDarkening = 0.0;
    double toneCoeff = 1.0;
    double tone[2] = {};
    double startPitch = 0.0;
    double hitPitchJitter = 0.0;
    double hitDecayJitter = 1.0;
    double hitFilterSweepScale = 1.0;
    double hitPitchSweepLength = 0.0;
    double hitDensitySweepJitter = 1.0;

    double filterS1[2][2] = {}; // by stage and channel
    double filterS2[2][2] = {};
    double samplesUntilNextGrain = 0.0;
    double mainPlayhead = 0.0;
    double directPlayhead = 0.0;
};
