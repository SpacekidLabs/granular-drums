#pragma once

#include <JuceHeader.h>
#include <array>

constexpr int numPads = 16;
constexpr int firstPadNote = 36;
constexpr float silentLevelDb = -60.0f;
constexpr int numChokeGroups = 4;

// Everything a voice reads while it plays, copied from the parameters once per block
struct PadSettings
{
    float pitch = 0.0f;
    float attackMs = 1.0f;
    float holdMs = 10.0f;
    float decay = 0.3f;
    bool mono = false;
    float body = 0.0f;
    float level = 1.0f; // gain
    float pan = 0.0f;   // -1 to 1
    int choke = 0;      // 0: none
    float grainSizeMs = 30.0f;
    float grainSprayMs = 10.0f;
    float grainDensity = 150.0f; // grains per second at the start
    float cutoff = 1000.0f; // where the role's filter rests, Hz
    float resonance = 0.707f;
    float drive = 0.0f;
    float reverse = 0.1f;
    float variation = 0.5f;      // 0: every hit the same; 0.5: the amounts below; 1: twice that
    float directToGrains = 0.5f; // 0: only the sample; 1: only grains
    float filterSweepTime = 0.3f;
    float pitchSweepDepth = 18.0f;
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
        std::atomic<float>* attack = nullptr;
        std::atomic<float>* hold = nullptr;
        std::atomic<float>* decay = nullptr;
        std::atomic<float>* mono = nullptr;
        std::atomic<float>* body = nullptr;
        std::atomic<float>* level = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* choke = nullptr;
        std::atomic<float>* grainSize = nullptr;
        std::atomic<float>* grainSpray = nullptr;
        std::atomic<float>* grainDensity = nullptr;
        std::atomic<float>* grainReverse = nullptr;
        std::atomic<float>* cutoff = nullptr;
        std::atomic<float>* resonance = nullptr;
        std::atomic<float>* drive = nullptr;
    };

    std::array<PadParams, numPads> pads;
    std::atomic<float>* globalPitch;
    std::atomic<float>* globalDecay;
    std::atomic<float>* variation;
    std::atomic<float>* directToGrains;
    std::atomic<float>* filterSweepTime;
    std::atomic<float>* pitchSweepDepth;
};
