#pragma once

#include <JuceHeader.h>
#include <array>

constexpr int numPads = 16;
constexpr int firstPadNote = 36;

// Everything a voice reads while it plays, copied from the parameters once per block
struct PadSettings
{
    float pitch = 0.0f;
    float decay = 0.3f;
    bool mono = false;
    float grainSizeMs = 30.0f;
    float grainSprayMs = 10.0f;
    float filterRes = 0.707f;
    float reverse = 0.1f;
    float drift = 0.75f;
    float grainSizeJitter = 0.2f;
    float grainPitchJitter = 1.0f;
    float panJitter = 0.45f;
    float filterSweepTime = 0.3f;
    float pitchSweepDepth = 18.0f;
    float layerBalance = 0.5f;
    float layerDelayMs = 0.0f;
    float layerDetune = 0.0f;
};

using KitSettings = std::array<PadSettings, numPads>;

// Holds the parameters' atomics, so that the audio thread never looks them up by name
class KitSettingsReader
{
public:
    explicit KitSettingsReader (juce::AudioProcessorValueTreeState& state);
    KitSettings read() const;

private:
    struct PadParams
    {
        std::atomic<float>* pitch = nullptr;
        std::atomic<float>* decay = nullptr;
        std::atomic<float>* mono = nullptr;
    };

    std::array<PadParams, numPads> pads;
    std::atomic<float>* globalPitch;
    std::atomic<float>* globalDecay;
    std::atomic<float>* grainSize;
    std::atomic<float>* grainSpray;
    std::atomic<float>* filterRes;
    std::atomic<float>* reverse;
    std::atomic<float>* drift;
    std::atomic<float>* grainSizeJitter;
    std::atomic<float>* grainPitchJitter;
    std::atomic<float>* panJitter;
    std::atomic<float>* filterSweepTime;
    std::atomic<float>* pitchSweepDepth;
    std::atomic<float>* layerBalance;
    std::atomic<float>* layerDelay;
    std::atomic<float>* layerDetune;
};
