#pragma once

#include <JuceHeader.h>
#include <array>

constexpr int numPads = 16;
constexpr int firstPadNote = 36;
constexpr float silentLevelDb = -60.0f;
constexpr int numChokeGroups = 4;
constexpr int numDawChannels = numPads + 2; // stereo outputs beside Main: one for every pad and both returns

// A pan as text: C, L20, R15
inline juce::AudioParameterFloatAttributes panAttributes()
{
    return juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
    {
        const int percent = juce::roundToInt (std::abs (v) * 100.0f);
        return percent == 0 ? juce::String ("C") : (v < 0.0f ? "L" : "R") + juce::String (percent);
    }).withValueFromStringFunction ([] (const juce::String& text)
    {
        const float v = text.retainCharacters ("0123456789.").getFloatValue() * 0.01f;
        return text.trim().startsWithIgnoreCase ("L") || text.trim().startsWith ("-") ? -v : v;
    });
}

// Keeps the loudest peak until a meter takes it
inline void holdPeak (std::atomic<float>& held, float peak)
{
    float was = held.load (std::memory_order_relaxed);
    while (peak > was && ! held.compare_exchange_weak (was, peak, std::memory_order_relaxed)) {}
}

struct PadModulation;

// A one-shot of the pad's own, with Hold all the way up, plays until its end
constexpr float longestHoldMs = 500.0f;

// Everything a voice reads while it plays, copied from the parameters once per block
struct PadSettings
{
    float pitch = 0.0f;      // the pad's own
    float pitchMacro = 0.0f; // added to it
    float attackMs = 1.0f;
    float holdMs = 10.0f;
    float decay = 0.3f;      // seconds, with the decay macro in it
    float decayMacro = 1.0f; // already in decay; a locked decay is multiplied by it
    bool mono = false;
    float body = 0.0f;
    float level = 1.0f; // gain
    float pan = 0.0f;   // -1 to 1
    int choke = 0;      // 0: none
    std::array<float, 2> send {}; // to the mixer's A and B, a gain after level and pan
    int channel = 0;              // the DAW channel its next hits play on; 0: Main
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
    bool source = false;         // Character: Source rather than Classic, for the hits that start now

    // Of a one-shot of the pad's own (PadSound::isOwn)
    float sampleStart = 0.0f; // shares of the file
    float sampleEnd = 1.0f;
    float sampleFadeMs = 5.0f;
    float sampleGrains = 0.0f; // in place of directToGrains

    const PadModulation* modulation = nullptr; // null: nothing moves
    juce::uint32 modulationSources = 31;       // which of its sources move anything: a bit for each
};

// What one sequencer step can set for its hit, in place of the pad's own setting.
// Saved by name, so new ones go at the end. Choke and Mono stay with the pad.
enum class StepLock { pitch, grainSize, grainSpray, grainDensity, grainReverse,
                      attack, hold, decay, body, cutoff, resonance, drive, level, pan };
constexpr int numStepLocks = 14;

struct StepLocks
{
    static constexpr float unlocked = -1.0e9f;

    std::array<float, numStepLocks> values = [] { std::array<float, numStepLocks> v {}; v.fill (unlocked); return v; }();

    float& operator[] (StepLock lock) { return values[(size_t) lock]; }
    float operator[] (StepLock lock) const { return values[(size_t) lock]; }
    bool isLocked (StepLock lock) const { return (*this)[lock] > unlocked * 0.5f; }
    bool any() const
    {
        for (int i = 0; i < numStepLocks; ++i)
            if (isLocked ((StepLock) i))
                return true;
        return false;
    }
    bool operator== (const StepLocks& o) const
    {
        for (int i = 0; i < numStepLocks; ++i)
            if (! juce::exactlyEqual (values[(size_t) i], o.values[(size_t) i]))
                return false;
        return true;
    }

    // A lock holds the parameter's own value: the level in dB, the decay before the macro
    void apply (PadSettings& s) const
    {
        if (! any())
            return;
        if (isLocked (StepLock::pitch))        s.pitch = (*this)[StepLock::pitch];
        if (isLocked (StepLock::grainSize))    s.grainSizeMs = (*this)[StepLock::grainSize];
        if (isLocked (StepLock::grainSpray))   s.grainSprayMs = (*this)[StepLock::grainSpray];
        if (isLocked (StepLock::grainDensity)) s.grainDensity = (*this)[StepLock::grainDensity];
        if (isLocked (StepLock::grainReverse)) s.reverse = (*this)[StepLock::grainReverse];
        if (isLocked (StepLock::attack))       s.attackMs = (*this)[StepLock::attack];
        if (isLocked (StepLock::hold))         s.holdMs = (*this)[StepLock::hold];
        if (isLocked (StepLock::decay))        s.decay = (*this)[StepLock::decay] * s.decayMacro;
        if (isLocked (StepLock::body))         s.body = (*this)[StepLock::body];
        if (isLocked (StepLock::cutoff))       s.cutoff = (*this)[StepLock::cutoff];
        if (isLocked (StepLock::resonance))    s.resonance = (*this)[StepLock::resonance];
        if (isLocked (StepLock::drive))        s.drive = (*this)[StepLock::drive];
        if (isLocked (StepLock::level))        s.level = juce::Decibels::decibelsToGain ((*this)[StepLock::level], silentLevelDb);
        if (isLocked (StepLock::pan))          s.pan = (*this)[StepLock::pan];
    }
};

// The parameter behind a lock
inline juce::String stepLockName (StepLock lock)
{
    const char* ids[] = { "pitch", "grainSize", "grainSpray", "grainDensity", "grainReverse",
                          "attack", "hold", "decay", "body", "cutoff", "resonance", "drive", "level", "pan" };
    static_assert (std::size (ids) == numStepLocks);
    return ids[(int) lock];
}

inline juce::String stepLockParameter (StepLock lock, int pad) { return stepLockName (lock) + juce::String (pad); }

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
        std::array<std::atomic<float>*, 2> send {};
        std::atomic<float>* channel = nullptr;
        std::atomic<float>* grainSize = nullptr;
        std::atomic<float>* grainSpray = nullptr;
        std::atomic<float>* grainDensity = nullptr;
        std::atomic<float>* grainReverse = nullptr;
        std::atomic<float>* cutoff = nullptr;
        std::atomic<float>* resonance = nullptr;
        std::atomic<float>* drive = nullptr;
        std::atomic<float>* sampleStart = nullptr;
        std::atomic<float>* sampleEnd = nullptr;
        std::atomic<float>* sampleFade = nullptr;
        std::atomic<float>* sampleGrains = nullptr;
    };

    std::array<PadParams, numPads> pads;
    std::atomic<float>* globalPitch;
    std::atomic<float>* globalDecay;
    std::atomic<float>* variation;
    std::atomic<float>* directToGrains;
    std::atomic<float>* filterSweepTime;
    std::atomic<float>* pitchSweepDepth;
    std::atomic<float>* character;
};
