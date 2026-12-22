#pragma once

#include <JuceHeader.h>
#include <array>
#include <memory>

// The kit effects (mockup "GRANULAR DRUMS · effects page", layout 1 Kit rack, 2026-12-17):
// five slots after Out, on the whole kit. Each slot holds one of the five free signature effects
// (DIODE, CHORUS, DELAY, REVERB, PHASER; MULTI's paid effects stay out of the open plug-ins), each effect
// at most once. A slot has its effect, on/off, a mode, a big knob,
// three small knobs and Mix, all host parameters (fxType0, fxOn0, fxMode0, fxA0..fxD0, fxMix0).
// The engines are the Rack modules' C++ ports (DSP/sig, see FROM.txt).
namespace fx
{
    // Saved by number in sessions and kits: new effects go at the end
    enum Type { none, diode, chorus, delay, reverb, phaser, numTypes };
    // The add menu's order, MULTI's
    constexpr int menuOrder[] = { diode, phaser, chorus, delay, reverb };
    constexpr int numSlots = 5;
    // The mixer's two send channels have racks of their own (DSP/Sends.h), numbered on after the kit's slots
    constexpr int numSends = 2;
    constexpr int numSendSlots = 3;
    constexpr int numAllSlots = numSlots + numSends * numSendSlots;
    constexpr int sendSlot (int send, int slot) { return numSlots + send * numSendSlots + slot; }
    constexpr int numKnobs = 4; // the big one, then three small
    constexpr int maxModes = 8;

    struct Info
    {
        const char* name;
        juce::StringArray modes;
        int defaultMode;
        std::array<const char*, numKnobs> knobs;
        std::array<float, numKnobs> defaults; // 0..1
        float mix;
    };
    const Info& info (int type);
    juce::StringArray typeNames(); // "Empty", then the five

    // What a knob at v (0..1) means, for the window
    juce::String knobText (int type, int mode, int knob, float v);
    // Notes: these jump from step to step, unsmoothed
    bool isStepped (int type, int knob);

    // fxType0..4 for the kit's slots, sendAfxType0..2 and sendBfxType0..2 for the sends'
    juce::String paramId (const char* what, int slot);

    // The level makeup an effect gets at a Mix (0..1), as a gain; the tests can turn it off
    float makeupGain (int type, float mix);
    void setMakeupForTests (bool on);

    // The parameters of the kit's five slots, and of the sends'
    void addParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params);
    void addSendParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params);

    struct Transport
    {
        double bpm = 120.0;
        double beat = 0.0; // where the block starts, in beats
        bool playing = false;
    };

    class Rack
    {
    public:
        // The kit's five slots. A send's rack has three of its own and gives back only what its
        // effects make: with none on it is silent, where the kit's passes the sound as it is
        Rack() : Rack (0, numSlots, false) {}
        Rack (int firstSlot, int slotCount, bool isSend);
        ~Rack();

        void connect (juce::AudioProcessorValueTreeState&); // once, before prepare
        void prepare (double sampleRate);
        void reset();
        void process (juce::AudioBuffer<float>&, const Transport&);

        // Samples of delay the effects that are on add (none of the five look ahead)
        int getLatency() const { return latency.load(); }
        bool isEmpty() const;

    private:
        struct Engines;
        struct Slot
        {
            std::atomic<float>* type = nullptr;
            std::atomic<float>* on = nullptr;
            std::atomic<float>* mode = nullptr;
            std::array<std::atomic<float>*, numKnobs> knob {};
            std::atomic<float>* mix = nullptr;
            int shownType = none;       // what this slot ran last block
            float gain = 0.0f;          // fades in and out over 20 ms
            std::array<float, numKnobs> smooth {};
            float smoothMix = 0.0f;
            bool idle = true;           // silent and not running
            float makeup = 1.0f;
        };
        int first = 0, count = numSlots;
        bool send = false;
        std::array<Slot, numSlots> slots; // the first count of them
        std::unique_ptr<Engines> engines;
        double sampleRate = 0.0;
        std::atomic<int> latency { 0 };
    };
}
