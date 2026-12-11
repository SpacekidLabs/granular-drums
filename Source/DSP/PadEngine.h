#pragma once

#include "PadVoice.h"
#include <atomic>

struct PadEvent
{
    int sample = 0;
    int pad = 0;
    float velocity = 1.0f;
    StepLocks locks {};
};

// What to play in one block, from MIDI, the sequencer and the interface.
// A fixed size, so the audio thread never allocates.
class PadEventList
{
public:
    void clear() { count = 0; }
    void add (const PadEvent& e)
    {
        if (count < (int) events.size())
            events[(size_t) count++] = e;
    }

    // Keeps the order of events on the same sample
    void sort();

    // Drops the hits of pads that are muted, or not soloed while another is
    void keepAudible (const std::array<bool, numPads>& audible)
    {
        int kept = 0;
        for (int i = 0; i < count; ++i)
            if (! juce::isPositiveAndBelow (events[(size_t) i].pad, numPads) || audible[(size_t) events[(size_t) i].pad])
                events[(size_t) kept++] = events[(size_t) i];
        count = kept;
    }

    const PadEvent* begin() const { return events.data(); }
    const PadEvent* end() const { return events.data() + count; }
    int size() const { return count; }

private:
    std::array<PadEvent, 1024> events;
    int count = 0;
};

// Sixteen one-shot pads. Sounds are handed to the audio thread without locks.
class PadEngine
{
public:
    PadEngine();
    ~PadEngine();

    // Any thread but the audio thread
    void setPadSound (int pad, PadSound::Ptr newSound);
    PadSound::Ptr getPadSound (int pad) const;

    // Any thread
    void triggerPad (int pad) { pendingTriggers.fetch_or (1u << pad); }
    bool isPadPlaying (int pad) const { return ((playingPads.load (std::memory_order_relaxed) >> pad) & 1u) != 0; }

    // Audio thread, or while no audio runs
    void prepare (double sampleRate);
    void process (juce::AudioBuffer<float>& output, const PadEventList&, const KitSettings&);
    void allSoundOff();
    void restartHits() { hitCount.fill (0); } // for a loop whose every pass sounds the same

private:
    void takePendingSounds();
    void trigger (const PadEvent&, const KitSettings&);
    PadVoice& findFreeVoice();
    void renderVoices (float* left, float* right, int numSamples, const KitSettings&);

    std::array<PadVoice, 48> voices;
    std::array<PadSound::Ptr, numPads> current;         // audio thread
    std::array<std::atomic<PadSound*>, numPads> pending; // each owns a reference

    // Keeps every sound alive until no voice uses it, so the audio thread never deletes
    juce::CriticalSection controlLock;
    juce::ReferenceCountedArray<PadSound> keepAlive;
    std::array<PadSound::Ptr, numPads> assigned;

    std::atomic<juce::uint32> pendingTriggers { 0 };
    std::atomic<juce::uint32> playingPads { 0 };

    double sampleRate = 44100.0;
    std::array<juce::uint32, numPads> hitCount {};

    // Takes up the step left by a voice that had to be stolen
    float residual[2] = {};
    float residualDecay = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadEngine)
};
