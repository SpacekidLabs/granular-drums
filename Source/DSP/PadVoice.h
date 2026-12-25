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

    // Adds to the output. The clock is at the first of the samples
    void render (float* left, float* right, int numSamples, const PadSettings&, const ModClock& = {});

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

    void renderPart (float* left, float* right, int numSamples, PadSettings);
    PadModulation::Values modulationNow (const PadModulation&, int at, double beat) const; // at: samples since the hit
    void findRegion (const PadSettings&);

    // Scaled by the Variation knob, so it's zero when that is
    double vary (double amount) { return amount * variation * random.nextBipolar(); }
    float varied (float fixedValue, float otherValue) const { return fixedValue + (otherValue - fixedValue) * juce::jmin (1.0f, variation); }

    // What the pad says, in its sound's character
    void applyCharacter (PadSettings&) const;
    double sourceBody() const;
    void advanceSourceBody();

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
