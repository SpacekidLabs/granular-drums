#pragma once

#include "FxRack.h"
#include "PadEngine.h"

// The Mixer tab's two send channels (mockup "GRANULAR DRUMS · mixer tab", layout 1, 2026-12-22).
// Every pad has a send to A and to B, after its Level and Pan. Each channel is a rack of three
// slots for the five free effects, then its own Pan, Return level, mute and solo; it comes back
// before Out, so Drive, Level and the kit effects act on it like on the pads.
// A channel gives back only what its effects make: with none on it is silent, not a second
// copy of the pads.
class Sends
{
public:
    Sends();

    void connect (juce::AudioProcessorValueTreeState&); // once, before prepare
    void prepare (double sampleRate);

    // No effect in either channel: nothing to send to
    bool isEmpty() const;

    // The dry pads in out, what they sent in sent (channels 0 and 1 to A, 2 and 3 to B; it is
    // used up). A soloed return is heard without the pads, unless a pad is soloed too.
    // A return with a DAW channel comes back there, or in out where the host has no such channel.
    void process (juce::AudioBuffer<float>& out, juce::AudioBuffer<float>& sent, const fx::Transport&, bool anyPadSoloed,
                  const DawChannels* channels = nullptr);

    // A return's peak since the last call, 0..
    float takePeak (int send, int channel) { return peaks[(size_t) (send * 2 + channel)].exchange (0.0f); }

    // For a drag-out of one hit, where the pads' solos don't count either
    void ignoreSolos() { solosCount = false; }

    // For a drag-out of every track: the returns to channels of their own, after the pads'
    void separateReturns() { separate = true; }

    static juce::String padParameter (int send, int pad); // sendA0..15, sendB0..15
    static juce::String returnParameter (const char* what, int send); // returnLevelA, returnPanB...
    static juce::String name (int send) { return send == 0 ? "A" : "B"; }
    static void addParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>&);

private:
    struct Return
    {
        fx::Rack rack;
        std::atomic<float>* level = nullptr;
        std::atomic<float>* pan = nullptr;
        std::atomic<float>* mute = nullptr;
        std::atomic<float>* solo = nullptr;
        std::atomic<float>* channel = nullptr;
        std::array<float, 2> gain {}; // as it is now, left and right
        int channelNow = 0;           // changes when the gain has gone down, so that it doesn't click
    };
    std::array<Return, fx::numSends> returns;
    std::array<std::atomic<float>, 2 * fx::numSends> peaks {};
    float dryGain = 1.0f;
    double sampleRate = 44100.0;
    bool fresh = true; // the gains start where the controls are
    bool solosCount = true, separate = false;
};
