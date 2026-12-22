#include "FxRack.h"

#include "sig/OddDiode.hpp"
#include "sig/OddDiodeAutogain.hpp"
#include "sig/Chorus.hpp"
#include "sig/Delay.hpp"
#include "sig/Reverb.hpp"
#include "sig/Phaser.hpp"

namespace fx
{
namespace
{
    // The knobs' ranges, as the Rack modules have them (the plugins' own skews)
    float dbToGain (float db) { return std::pow (10.0f, db * 0.05f); }
    float expRange (float lo, float hi, float v) { return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, v)); }

    // DELAY time as a note
    constexpr int numNotes = 14;
    const float noteBeats[numNotes] = { 0.125f, 1.0f / 6.0f, 0.25f, 0.375f, 1.0f / 3.0f, 0.5f, 0.75f, 2.0f / 3.0f, 1.0f, 1.5f, 4.0f / 3.0f, 2.0f, 3.0f, 4.0f };
    const char* const noteNames[numNotes] = { "1/32", "1/16 T", "1/16", "1/16 dot", "1/8 T", "1/8", "1/8 dot", "1/4 T", "1/4", "1/4 dot", "1/2 T", "1/2", "1/2 dot", "1/1" };
    int noteOf (float v) { return juce::jlimit (0, numNotes - 1, juce::roundToInt (v * (numNotes - 1))); }
    float delayTone (float v) { return expRange (800.0f, 16000.0f, v); }

    float chorusRate (float v) { return expRange (0.03f, 8.0f, v); }
    float decayS (float v) { v = juce::jlimit (0.0f, 1.0f, v); return 0.2f + 19.8f * v * v * v * v; }
    float preMs (float v) { v = juce::jlimit (0.0f, 1.0f, v); return 250.0f * v * v; }
    constexpr float toneExp = 2.2973967f;
    float reverbTone (float v) { return 1000.0f + 15000.0f * std::pow (juce::jlimit (0.0f, 1.0f, v), toneExp); }
    float phaserCentre (float v) { return expRange (100.0f, 5000.0f, v); }
    constexpr float phaserMaxFeedback = 0.9f;

    juce::String u8 (const char* text) { return juce::String::fromUTF8 (text); }
    juce::StringArray u8s (std::initializer_list<const char*> texts)
    {
        juce::StringArray a;
        for (auto* t : texts)
            a.add (u8 (t));
        return a;
    }

    juce::String hz (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, f >= 10000.0f ? 1 : 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz"; }
    juce::String ms (float m) { return m >= 1000.0f ? juce::String (m / 1000.0f, 2) + " s" : juce::String (m, m < 10.0f ? 1 : 0) + " ms"; }
    juce::String pct (float v) { return juce::String (juce::roundToInt (v * 100.0f)) + "%"; }

    const std::array<Info, numTypes> infos {
        Info { "", {}, 0, {}, {}, 0.0f },
        Info { "DIODE", u8s ({ "SI \xc2\xb7 SI", "GE \xc2\xb7 LED", "GE \xc2\xb7 GE" }), 1, { "Drive", "Cap", "Bias", "Odd" },
               { 0.5f, std::log (22.0f) / std::log (150.0f), 0.5f, 0.35f }, 1.0f },
        Info { "CHORUS", u8s ({ "Hollow", "Diffuse" }), 0, { "Rate", "Depth", "Width", "Age" },
               { std::log (0.42f / 0.03f) / std::log (8.0f / 0.03f), 0.62f, 0.45f, 0.3f }, 0.5f },
        Info { "DELAY", u8s ({ "Tape", "BBD", "Dub", "Reverse", "Bounce" }), 0, { "Time", "Feedbk", "Tone", "Width" },
               { 6.0f / 13.0f, 0.45f, 1.0f, 0.5f }, 0.35f },
        Info { "REVERB", u8s ({ "Room", "Spring A", "Spring B" }), 0, { "Decay", "Pre", "Tone", "Drive" },
               { std::pow (0.2f / 19.8f, 0.25f), std::sqrt (20.0f / 250.0f), std::pow (5500.0f / 15000.0f, 1.0f / toneExp), 0.0f }, 0.3f },
        // As in ALIAS 0.3.0 and MULTI: Free (0.2 Hz), Sync (one sweep every 2 bars), Hits (the drums push the notches)
        Info { "PHASER", u8s ({ "Free", "Sync", "Hits" }), 1, { "Depth", "Centre", "Feedbk", "Drift" },
               { 0.76f, std::log (725.0f / 100.0f) / std::log (50.0f), 0.6f / phaserMaxFeedback, 0.5f }, 0.5f },
    };
}

// Level makeup per effect (dB) at Mix 0, 10 .. 100 %, so an effect at its default knobs plays
// near the dry kit's loudness whatever its Mix (DELAY and REVERB mixes take dry away). Measured on the eight factory kits' loops into the rack (about -18 dB RMS):
// GranularDrumsTests --fx-makeup prints these rows. Capped at +-6 dB.
namespace
{
    std::atomic<bool> makeupOn { true };
    const float makeupTable[numTypes][11] = {
        { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }, // none
        { 3.0f, 3.0f, 3.0f, 3.0f, 3.0f, 2.9f, 2.9f, 2.8f, 2.7f, 2.6f, 2.5f }, // DIODE
        { 1.5f, 1.6f, 1.6f, 1.4f, 1.1f, 0.6f, 1.9f, 3.1f, 4.1f, 4.7f, 4.6f }, // CHORUS
        { 0.0f, 0.9f, 1.8f, 2.7f, 3.6f, 4.3f, 4.8f, 4.9f, 4.7f, 4.2f, 3.4f }, // DELAY
        { 0.0f, 1.0f, 2.0f, 3.1f, 4.3f, 5.6f, 6.8f, 7.7f, 8.2f, 7.9f, 7.1f }, // REVERB
        { -0.5f, -0.5f, -0.4f, -0.3f, -0.2f, -0.1f, 0.0f, 0.1f, 0.2f, 0.3f, 0.4f }, // PHASER (MULTI's and ALIAS's)
    };
}

void setMakeupForTests (bool on) { makeupOn = on; }

float makeupGain (int type, float mix)
{
    if (! makeupOn.load())
        return 1.0f;
    const auto& row = makeupTable[juce::jlimit (0, numTypes - 1, type)];
    const float x = juce::jlimit (0.0f, 10.0f, mix * 10.0f);
    const int k = juce::jmin (9, (int) x);
    return dbToGain (juce::jlimit (-6.0f, 6.0f, row[k] + (row[k + 1] - row[k]) * (x - (float) k)));
}

const Info& info (int type) { return infos[(size_t) juce::jlimit (0, numTypes - 1, type)]; }

juce::StringArray typeNames()
{
    juce::StringArray names { "Empty" };
    for (int t = 1; t < numTypes; ++t)
        names.add (infos[(size_t) t].name);
    return names;
}

juce::String paramId (const char* what, int slot)
{
    if (slot < numSlots)
        return juce::String (what) + juce::String (slot);
    const int s = slot - numSlots;
    return juce::String (s < numSendSlots ? "sendA" : "sendB") + what + juce::String (s % numSendSlots);
}

bool isStepped (int type, int knob)
{
    return knob == 0 && type == delay;
}

juce::String knobText (int type, int /*mode*/, int knob, float v)
{
    switch (type)
    {
        case diode:
            if (knob == 0) return juce::String (36.0f * v, 1) + " dB";
            if (knob == 1) { const float nf = std::pow (150.0f, v); return juce::String (nf, nf < 10.0f ? 1 : 0) + " nF"; }
            if (knob == 2) return juce::String (juce::roundToInt (-100.0f + 200.0f * v));
            return pct (v);
        case chorus:
            if (knob == 0) return juce::String (chorusRate (v), 2) + " Hz";
            return pct (v);
        case delay:
            if (knob == 0) return u8 (noteNames[noteOf (v)]);
            if (knob == 2) { const float f = delayTone (v); return f >= 15900.0f ? juce::String ("Open") : hz (f); }
            return pct (v);
        case reverb:
            if (knob == 0) return juce::String (decayS (v), decayS (v) < 10.0f ? 1 : 0) + " s";
            if (knob == 1) return ms (preMs (v));
            if (knob == 2) return hz (reverbTone (v));
            return pct (v);
        case phaser:
            if (knob == 1) return hz (phaserCentre (v));
            if (knob == 2) return pct (v * phaserMaxFeedback);
            return pct (v);
        default: return {};
    }
}

static void addSlotParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params, int from, int to)
{
    for (int s = from; s < to; ++s)
    {
        const int inSends = s - numSlots;
        const juce::String name = inSends < 0 ? "FX " + juce::String (s + 1) + " "
                                              : juce::String (inSends < numSendSlots ? "Send A FX " : "Send B FX ") + juce::String (inSends % numSendSlots + 1) + " ";
        params.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID (paramId ("fxType", s), 1), name + "Effect", typeNames(), 0));
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (paramId ("fxOn", s), 1), name + "On", true));
        params.push_back (std::make_unique<juce::AudioParameterInt> (juce::ParameterID (paramId ("fxMode", s), 1), name + "Mode", 0, maxModes - 1, 0));
        static const char* const knobIds[numKnobs] = { "fxA", "fxB", "fxC", "fxD" };
        for (int k = 0; k < numKnobs; ++k)
            params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (paramId (knobIds[k], s), 1),
                                                                           name + juce::String::charToString ((juce::juce_wchar) ('A' + k)),
                                                                           juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (paramId ("fxMix", s), 1), name + "Mix",
                                                                       juce::NormalisableRange<float> (0.0f, 1.0f), 0.5f));
    }
}

void addParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params) { addSlotParameters (params, 0, numSlots); }
void addSendParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params) { addSlotParameters (params, numSlots, numAllSlots); }

// Every effect once, made at the sample rate
struct Rack::Engines
{
    explicit Engines (float sr)
        : diodeE (sr), chorusE (sr), delayE (sr), reverbE (sr), phaserE (sr)
    {
        // PHASER's signature, its plugin's defaults (as ALIAS has them): 8 stages, Space and Orbit
        // at 50 %, Iron, Round and Dark Top on, Hits sensitivity -12 dB
        auto& c = phaserC;
        c.rate = 0.2f;
        c.beats = 8.0f;
        c.stages = 8;
        c.dual = false;
        c.cross = 1.0f;
        c.sens = dbToGain (-12.0f);
        c.glide = 0.4f;
        c.output = 1.0f;
        c.space = 0.5f;
        c.orbit = 0.5f;
        c.iron = c.round = c.dark = true;
    }

    odddiode::Engine diodeE;
    chorus::Engine chorusE;
    delay::Engine delayE;
    reverb::Engine reverbE;
    phaser::Engine phaserE;

    odddiode::Controls diodeC;
    chorus::Controls chorusC;
    delay::Controls delayC;
    reverb::Controls reverbC;
    phaser::Controls phaserC;
    phaser::Transport phaserT; // set for every sample: Sync follows the beat

    void reset (int type, int mode, const std::array<float, numKnobs>& k, float mix, double beatSeconds)
    {
        controls (type, mode, k, mix, beatSeconds, true);
        switch (type)
        {
            case diode: diodeE.reset(); break;
            case chorus: chorusE.reset(); chorusE.prepare (chorusC); break;
            case delay: delayE.reset(); delayE.setMode (delayC.mode); delayE.prepare (delayC); break;
            case reverb: reverbE.reset(); reverbE.prepare (reverbC); break;
            case phaser: phaserE.reset(); phaserE.settle (phaserC); break;
            default: break;
        }
    }

    std::array<float, 5> trimFor { -1.0f }; // the pair and knobs trimNow was worked out for
    float trimNow = 1.0f;

    // The slot's knobs into the effect's controls; prepares the engines that want it
    void controls (int type, int mode, const std::array<float, numKnobs>& k, float mix, double beatSeconds, bool fresh)
    {
        switch (type)
        {
            case diode:
            {
                static const odddiode::Kind pairs[3][2] = { { odddiode::SILICON, odddiode::SILICON }, { odddiode::GERMANIUM, odddiode::LED }, { odddiode::GERMANIUM, odddiode::GERMANIUM } };
                const int pair = juce::jlimit (0, 2, mode);
                const float driveDb = 36.0f * k[0], capNf = std::pow (150.0f, k[1]), biasPct = -100.0f + 200.0f * k[2], odd = 100.0f * k[3];
                auto& c = diodeC;
                c.up = { pairs[pair][0], capNf * 1e-9f };
                c.down = { pairs[pair][1], capNf * 1e-9f };
                c.drive = dbToGain (driveDb);
                c.bias = biasPct / 100.0f * 0.6f;
                c.hDrive = dbToGain (12.0f);
                c.blend = odd / 100.0f;
                c.tone = 8200.0f;
                c.mix = mix;
                c.output = dbToGain (-3.0f);
                diodeE.prepare (c);
                if (const std::array<float, 5> knobs { (float) pair, k[0], k[1], k[2], k[3] }; knobs != trimFor)
                {
                    trimFor = knobs;
                    trimNow = odddiode::autogain::autoGain (pairs[pair][0], pairs[pair][1], driveDb, odd, capNf, capNf, biasPct, 12.0f);
                }
                diodeE.setTrim (trimNow, fresh ? 0 : 32);
                break;
            }
            case chorus:
            {
                auto& c = chorusC;
                c.rate = chorusRate (k[0]);
                c.depth = k[1];
                c.width = k[2];
                c.age = k[3];
                c.diffuse = mode == 1;
                c.mix = mix;
                c.output = dbToGain (-1.5f);
                chorusE.prepare (c);
                break;
            }
            case delay:
            {
                auto& c = delayC;
                c.mode = (delay::Mode) juce::jlimit (0, 4, mode);
                c.time = (float) juce::jmin ((double) delay::MAX_TIME, noteBeats[noteOf (k[0])] * beatSeconds);
                c.feedback = k[1];
                c.tone = delayTone (k[2]);
                c.width = k[3];
                c.chunk = (float) juce::jmin ((double) delay::MAX_CHUNK, beatSeconds); // a quarter note
                c.mix = mix;
                delayE.prepare (c);
                break;
            }
            case reverb:
            {
                auto& c = reverbC;
                // Only Room and the two springs (Hall, Room Hall, Bloom and Moving are left out)
                static constexpr int engineModes[] = { reverb::ROOM, reverb::SPRING_A, reverb::SPRING_B };
                c.mode = engineModes[juce::jlimit (0, 2, mode)];
                c.s.decay = decayS (k[0]);
                c.predelay = preMs (k[1]) / 1000.0f;
                c.s.tone = reverbTone (k[2]);
                c.diode = reverb::DiodeSettings::knob (k[3], 0);
                c.comp = reverb::CompSettings::knob (0.0f, 0);
                c.mix = mix;
                reverbE.prepare (c);
                break;
            }
            case phaser:
            {
                auto& c = phaserC;
                static constexpr phaser::Motion motions[] = { phaser::FREE, phaser::SYNC, phaser::HITS };
                c.motion = motions[juce::jlimit (0, 2, mode)];
                c.depth = k[0];
                c.centre = phaserCentre (k[1]);
                c.feedback = k[2] * phaserMaxFeedback;
                c.drift = k[3];
                c.mix = mix;
                break;
            }
            default: break;
        }
    }

    // n frames, 32 at most, in blocks that start where controls() was called
    void process (int type, float* const* x, int n, float (&y)[2][32], const Transport& transport, int start, double bpm, double rate)
    {
        switch (type)
        {
            case diode: diodeE.process (x, n, diodeC, y); return;
            case reverb: reverbE.process (x, n, reverbC, y); return;
            case phaser:
                phaserT.tempo = (float) bpm;
                phaserT.playing = transport.playing;
                break;
            default: break;
        }
        for (int i = 0; i < n; ++i)
        {
            const float in[2] = { x[0][i], x[1][i] };
            float out[2];
            switch (type)
            {
                case chorus: chorusE.process (in, 2, chorusC, out); break;
                case delay: delayE.process (in, 2, delayC, out); break;
                case phaser:
                    phaserT.beat = transport.beat + (double) (start + i) * bpm / 60.0 / rate;
                    phaserE.process (in, 2, phaserC, phaserT, out);
                    break;
                default: out[0] = in[0]; out[1] = in[1]; break;
            }
            y[0][i] = out[0];
            y[1][i] = out[1];
        }
    }

    int latencyOf (int) const { return 0; }
};

Rack::Rack (int firstSlot, int slotCount, bool isSend) : first (firstSlot), count (slotCount), send (isSend) { jassert (count <= (int) slots.size()); }
Rack::~Rack() = default;

void Rack::connect (juce::AudioProcessorValueTreeState& state)
{
    for (int s = 0; s < count; ++s)
    {
        auto& slot = slots[(size_t) s];
        slot.type = state.getRawParameterValue (paramId ("fxType", first + s));
        slot.on = state.getRawParameterValue (paramId ("fxOn", first + s));
        slot.mode = state.getRawParameterValue (paramId ("fxMode", first + s));
        const char* ids[] = { "fxA", "fxB", "fxC", "fxD" };
        for (int k = 0; k < numKnobs; ++k)
            slot.knob[(size_t) k] = state.getRawParameterValue (paramId (ids[k], first + s));
        slot.mix = state.getRawParameterValue (paramId ("fxMix", first + s));
    }
}

void Rack::prepare (double rate)
{
    if (engines == nullptr || ! juce::approximatelyEqual (rate, sampleRate))
        engines = std::make_unique<Engines> ((float) rate);
    sampleRate = rate;
    reset();
}

void Rack::reset()
{
    for (auto& slot : slots)
    {
        slot.shownType = none;
        slot.gain = 0.0f;
        slot.idle = true;
    }
}

bool Rack::isEmpty() const
{
    for (const auto& slot : slots)
        if (slot.type != nullptr && juce::roundToInt (slot.type->load()) != none)
            return false;
    return true;
}

void Rack::process (juce::AudioBuffer<float>& buffer, const Transport& transport)
{
    if (engines == nullptr || slots[0].type == nullptr)
        return;
    const int n = buffer.getNumSamples();
    const int channels = juce::jmin (2, buffer.getNumChannels());
    if (channels == 0)
        return;
    auto* left = buffer.getWritePointer (0);
    auto* right = channels > 1 ? buffer.getWritePointer (1) : nullptr;

    const float sr = (float) sampleRate;
    const double bpm = juce::jlimit (20.0, 999.0, transport.bpm);
    const double beatSeconds = 60.0 / bpm;
    const float fadeStep = 1.0f / (0.02f * sr);
    constexpr int block = 32;
    const float smoothK = 1.0f - std::exp (-(float) block / (0.02f * sr));

    // Which slot runs which effect: each effect once, the first slot that has it
    std::array<int, numSlots> run {};
    std::array<bool, numSlots> wanted {};
    std::array<bool, numTypes> taken {};
    int newLatency = 0;
    for (int s = 0; s < count; ++s)
    {
        auto& slot = slots[(size_t) s];
        int type = juce::jlimit (0, numTypes - 1, juce::roundToInt (slot.type->load()));
        if (taken[(size_t) type])
            type = none;
        taken[(size_t) type] = type != none;
        const int mode = juce::roundToInt (slot.mode->load());
        std::array<float, numKnobs> k;
        for (int i = 0; i < numKnobs; ++i)
            k[(size_t) i] = slot.knob[(size_t) i]->load();
        const float mix = slot.mix->load();

        // A new effect starts from silence, from where its knobs are
        if (type != slot.shownType)
        {
            slot.gain = 0.0f;
            slot.shownType = type;
            slot.smooth = k;
            slot.smoothMix = mix;
            if (type != none)
                engines->reset (type, mode, k, mix, beatSeconds);
            slot.idle = false;
        }
        run[(size_t) s] = type;
        wanted[(size_t) s] = type != none && slot.on->load() > 0.5f;
        // Back on after being silent: its old tail is gone
        if (wanted[(size_t) s] && slot.idle && type != none)
            engines->reset (type, mode, k, mix, beatSeconds);
        slot.idle = ! wanted[(size_t) s] && slot.gain <= 0.0f;
        if (wanted[(size_t) s])
            newLatency += engines->latencyOf (type);
    }
    latency.store (newLatency);

    // Nothing to do: the kit's rack leaves the sound as it is, a send's has nothing to give back
    if (std::all_of (slots.begin(), slots.end(), [] (const Slot& slot) { return slot.shownType == none || slot.idle; }))
    {
        if (send)
            buffer.clear();
        return;
    }

    for (int start = 0; start < n; start += block)
    {
        const int len = juce::jmin (block, n - start);

        for (int s = 0; s < count; ++s)
        {
            auto& slot = slots[(size_t) s];
            const int type = run[(size_t) s];
            if (type == none || (! wanted[(size_t) s] && slot.gain <= 0.0f))
                continue;
            for (int i = 0; i < numKnobs; ++i)
            {
                const float target = slot.knob[(size_t) i]->load();
                slot.smooth[(size_t) i] = isStepped (type, i) ? target : slot.smooth[(size_t) i] + (target - slot.smooth[(size_t) i]) * smoothK;
            }
            slot.smoothMix += (slot.mix->load() - slot.smoothMix) * smoothK;
            slot.makeup = makeupGain (type, slot.smoothMix);
            engines->controls (type, juce::roundToInt (slot.mode->load()), slot.smooth, slot.smoothMix, beatSeconds, false);
        }

        // One slot after the other, each for the whole piece: they don't feed back into each other
        float x[2][block], y[2][block], through[block] = {};
        float* const io[2] = { x[0], x[1] };
        std::copy_n (left + start, len, x[0]);
        std::copy_n ((right != nullptr ? right : left) + start, len, x[1]);
        for (int s = 0; s < count; ++s)
        {
            auto& slot = slots[(size_t) s];
            const int type = run[(size_t) s];
            const bool want = wanted[(size_t) s];
            if (type == none || (! want && slot.gain <= 0.0f))
                continue;
            // Switched off, it runs to the very frame its fade ends on; from there the sound passes it by
            int frames = len;
            if (! want)
            {
                float gain = slot.gain;
                for (frames = 0; frames < len && gain > 0.0f; ++frames)
                    gain = juce::jmax (0.0f, gain - fadeStep);
            }
            engines->process (type, io, frames, y, transport, start, bpm, sampleRate);
            for (int i = 0; i < frames; ++i)
            {
                slot.gain = want ? juce::jmin (1.0f, slot.gain + fadeStep) : juce::jmax (0.0f, slot.gain - fadeStep);
                for (int ch = 0; ch < 2; ++ch)
                {
                    const float wet = y[ch][i] * slot.makeup; // on its own line: one rounding more, and the sound is the old one's exactly
                    x[ch][i] += (wet - x[ch][i]) * slot.gain;
                }
                through[i] = juce::jmax (through[i], slot.gain);
            }
        }
        for (int i = 0; i < len; ++i)
        {
            if (send)
            {
                // Nothing of the pads comes back by itself: no effect on, no sound
                x[0][i] *= through[i];
                x[1][i] *= through[i];
            }
            left[start + i] = right != nullptr ? x[0][i] : 0.5f * (x[0][i] + x[1][i]);
            if (right != nullptr)
                right[start + i] = x[1][i];
        }
    }
}
}
