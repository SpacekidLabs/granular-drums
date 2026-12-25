#include "Sends.h"

Sends::Sends() : returns { Return { fx::Rack (fx::sendSlot (0, 0), fx::numSendSlots, true) },
                           Return { fx::Rack (fx::sendSlot (1, 0), fx::numSendSlots, true) } }
{
    static_assert (fx::numSends == 2);
}

juce::String Sends::padParameter (int send, int pad) { return "send" + name (send) + juce::String (pad); }
juce::String Sends::returnParameter (const char* what, int send) { return juce::String (what) + name (send); }

void Sends::addParameters (std::vector<std::unique_ptr<juce::RangedAudioParameter>>& params)
{
    for (int pad = 0; pad < numPads; ++pad)
        for (int send = 0; send < fx::numSends; ++send)
            params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (padParameter (send, pad), 1),
                                                                           "Pad " + juce::String (pad + 1) + " Send " + name (send),
                                                                           juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.0f));
    for (int send = 0; send < fx::numSends; ++send)
    {
        const auto n = "Send " + name (send) + " ";
        params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (returnParameter ("returnLevel", send), 1), n + "Return",
                                                                       juce::NormalisableRange<float> (silentLevelDb, 6.0f, 0.1f, 3.0f), 0.0f));
        params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (returnParameter ("returnPan", send), 1), n + "Pan",
                                                                       juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f, panAttributes()));
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (returnParameter ("returnMute", send), 1), n + "Mute", false));
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID (returnParameter ("returnSolo", send), 1), n + "Solo", false));
    }
    fx::addSendParameters (params);
}

void Sends::connect (juce::AudioProcessorValueTreeState& state)
{
    for (int send = 0; send < fx::numSends; ++send)
    {
        auto& r = returns[(size_t) send];
        r.rack.connect (state);
        r.level = state.getRawParameterValue (returnParameter ("returnLevel", send));
        r.pan = state.getRawParameterValue (returnParameter ("returnPan", send));
        r.mute = state.getRawParameterValue (returnParameter ("returnMute", send));
        r.solo = state.getRawParameterValue (returnParameter ("returnSolo", send));
        r.channel = state.getRawParameterValue (returnParameter ("returnChannel", send));
    }
}

void Sends::prepare (double rate)
{
    sampleRate = rate > 0.0 ? rate : 44100.0;
    for (auto& r : returns)
        r.rack.prepare (sampleRate);
    fresh = true;
}

bool Sends::isEmpty() const
{
    for (const auto& r : returns)
        if (! r.rack.isEmpty())
            return false;
    return true;
}

void Sends::process (juce::AudioBuffer<float>& out, juce::AudioBuffer<float>& sent, const fx::Transport& transport, bool anyPadSoloed, const DawChannels* dawChannels)
{
    const int numSamples = out.getNumSamples(), channels = juce::jmin (2, out.getNumChannels());
    if (channels == 0 || numSamples == 0 || returns[0].level == nullptr)
        return;

    bool anySolo = false;
    std::array<bool, fx::numSends> has {};
    for (size_t i = 0; i < returns.size(); ++i)
    {
        has[i] = ! returns[i].rack.isEmpty();
        // An empty channel's solo has nothing to be heard: it doesn't silence the pads
        anySolo = anySolo || (solosCount && has[i] && returns[i].solo->load() > 0.5f);
    }

    // Moves of a control are spread over 5 ms, in straight pieces
    constexpr int piece = 32;
    const float smoothing = 1.0f - std::exp (-(float) piece / (float) (sampleRate * 0.005));
    auto step = [smoothing] (float now, float target)
    {
        const float next = now + (target - now) * smoothing;
        return std::abs (next - target) < 1.0e-5f ? target : next;
    };

    const float dryTarget = anySolo && ! anyPadSoloed ? 0.0f : 1.0f;
    if (fresh)
        dryGain = dryTarget;
    if (dryGain < 1.0f || dryTarget < 1.0f) // at 1 the pads pass untouched, bit for bit
        for (int start = 0; start < numSamples; start += piece)
        {
            const int n = juce::jmin (piece, numSamples - start);
            const float next = step (dryGain, dryTarget);
            for (int ch = 0; ch < channels; ++ch)
                out.applyGainRamp (ch, start, n, dryGain, next);
            if (dawChannels != nullptr)
                for (const auto& own : *dawChannels)
                    if (own[0] != nullptr && own[1] != nullptr)
                        juce::AudioBuffer<float> (own.data(), 2, start, n).applyGainRamp (0, n, dryGain, next);
            dryGain = next;
        }

    for (int send = 0; send < fx::numSends; ++send)
    {
        auto& r = returns[(size_t) send];
        juce::AudioBuffer<float> bus (sent.getArrayOfWritePointers() + 2 * send, 2, numSamples);
        r.rack.process (bus, transport);

        const int channelNext = separate ? numDawChannels + 1 + send : juce::roundToInt (r.channel->load());
        if (fresh || (r.gain[0] == 0.0f && r.gain[1] == 0.0f))
            r.channelNow = channelNext;
        const bool heard = r.channelNow == channelNext && r.mute->load() < 0.5f && (! anySolo || r.solo->load() > 0.5f);
        const float level = heard ? juce::Decibels::decibelsToGain (r.level->load(), silentLevelDb) : 0.0f;
        const float angle = (r.pan->load() + 1.0f) * juce::MathConstants<float>::pi * 0.25f; // as the pads'
        const std::array<float, 2> target { level * std::cos (angle) * juce::MathConstants<float>::sqrt2, level * std::sin (angle) * juce::MathConstants<float>::sqrt2 };
        if (fresh)
            r.gain = target;

        for (int start = 0; start < numSamples; start += piece)
        {
            const int n = juce::jmin (piece, numSamples - start);
            for (int ch = 0; ch < 2; ++ch)
            {
                auto& gain = r.gain[(size_t) ch];
                const float next = step (gain, target[(size_t) ch]);
                bus.applyGainRamp (ch, start, n, gain, next);
                gain = next;
            }
        }
        if (! has[(size_t) send])
            continue;

        const std::array<float*, 2> own = r.channelNow > 0 && dawChannels != nullptr ? (*dawChannels)[(size_t) r.channelNow - 1] : std::array<float*, 2> {};
        const bool hasOwn = own[0] != nullptr && own[1] != nullptr;

        // To one output channel, half of each side, as the kit effects do it
        for (int ch = 0; ch < 2; ++ch)
        {
            if (hasOwn)
                juce::FloatVectorOperations::add (own[(size_t) ch], bus.getReadPointer (ch), numSamples);
            else if (channels == 2)
                out.addFrom (ch, 0, bus, ch, 0, numSamples);
            else
                out.addFrom (0, 0, bus, ch, 0, numSamples, 0.5f);
            holdPeak (peaks[(size_t) (send * 2 + ch)], bus.getMagnitude (ch, 0, numSamples));
        }
    }
    fresh = false;
}
