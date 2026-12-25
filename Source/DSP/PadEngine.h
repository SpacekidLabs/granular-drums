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

// Where the DAW channels are in this block, left and right each; null where the host has none
using DawChannels = std::array<std::array<float*, 2>, numDawChannels>;

// Sixteen one-shot pads. Sounds are handed to the audio thread without locks.
class PadEngine
{
public:
    PadEngine();
    ~PadEngine();

    // Any thread but the audio thread
    void setPadSound (int pad, PadSound::Ptr newSound);
    PadSound::Ptr getPadSound (int pad) const;
    // Two pads trade places: their sounds, and the hits that still ring go along
    void swapPads (int a, int b);

    // Any thread
    void triggerPad (int pad) { pendingTriggers.fetch_or (1u << pad); }
    // A pad's peak after its Level since the last call, 0.., for the mixer's meters
    float takePadPeak (int pad) { return padPeaks[(size_t) pad].exchange (0.0f); }
    bool isPadPlaying (int pad) const { return ((playingPads.load (std::memory_order_relaxed) >> pad) & 1u) != 0; }

    // Audio thread, or while no audio runs
    void prepare (double sampleRate);
    // sent, if there are effects to send to, gets what the pads send: channels 0 and 1 to A,
    // 2 and 3 to B, added like the output. A hit on a pad with a DAW channel plays there in place
    // of the output, to its end; where the host has no such channel it plays in the output
    void process (juce::AudioBuffer<float>& output, const PadEventList&, const KitSettings&, juce::AudioBuffer<float>* sent = nullptr,
                  const ModClock& = {}, const DawChannels* channels = nullptr, bool takesChanges = true); // false: the pads are just being moved
    void allSoundOff();
    void restartHits() { hitCount.fill (0); walk.fill (0.0f); } // for a loop whose every pass sounds the same

private:
    void takePendingSounds();
    void takeMoves();
    void trigger (const PadEvent&, const KitSettings&, double beat);
    PadVoice& findFreeVoice();
    void renderVoices (juce::AudioBuffer<float>& output, juce::AudioBuffer<float>* sent, int start, int numSamples, const KitSettings&, const ModClock&, const DawChannels*);

    std::array<PadVoice, 48> voices;
    std::array<int, 48> voiceChannel {}; // each hit stays on the DAW channel it started on; 0: Main
    std::array<PadSound::Ptr, numPads> current;         // audio thread
    std::array<std::atomic<PadSound*>, numPads> pending; // each owns a reference

    // Keeps every sound alive until no voice uses it, so the audio thread never deletes
    juce::CriticalSection controlLock;
    juce::ReferenceCountedArray<PadSound> keepAlive;
    std::array<PadSound::Ptr, numPads> assigned;

    // Where each pad went since the last block, four bits each
    static constexpr juce::uint64 noMoves = 0xfedcba9876543210ull;
    std::atomic<juce::uint64> moves { noMoves };

    std::atomic<juce::uint32> pendingTriggers { 0 };
    std::atomic<juce::uint32> playingPads { 0 };

    double sampleRate = 44100.0;
    std::array<juce::uint32, numPads> hitCount {};
    std::array<float, numPads> walk {}; // the Random source's, a little further with every hit

    // The voices are rendered here first, a few at a time, then added to the output and to the sends
    static constexpr int pieceSize = PadVoice::longestPiece;
    std::array<PadVoice::Work, PadVoice::groupSize> works;
    std::array<std::array<float, 2>, numPads> sendGain {}; // as they are now: a move takes about 5 ms
    bool freshSends = true;
    std::array<std::atomic<float>, numPads> padPeaks {};

    // Takes up the step left by a voice that had to be stolen: left and right, then the same for the sends
    // (a stolen voice of a DAW channel leaves its step there)
    float residual[6 + 2 * numDawChannels] = {};
    float residualDecay = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PadEngine)
};
