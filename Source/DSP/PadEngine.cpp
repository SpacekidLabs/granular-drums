#include "PadEngine.h"

void PadEventList::sort()
{
    // Insertion sort: short, nearly sorted, and it doesn't allocate
    for (int i = 1; i < count; ++i)
    {
        const auto e = events[(size_t) i];
        int j = i - 1;
        for (; j >= 0 && events[(size_t) j].sample > e.sample; --j)
            events[(size_t) j + 1] = events[(size_t) j];
        events[(size_t) j + 1] = e;
    }
}

namespace
{
// A pad that was cleared still has to be handed over, so it gets an empty sound
PadSound::Ptr makeEmptySound()
{
    return new PadSound (juce::AudioBuffer<float>(), 44100.0, 0, 0, 1, 0);
}
}

PadEngine::PadEngine()
{
    for (auto& p : pending)
        p.store (nullptr);
}

PadEngine::~PadEngine()
{
    for (auto& p : pending)
        if (auto* s = p.exchange (nullptr))
            s->decReferenceCountWithoutDeleting();
    for (auto& v : voices)
        v.stop();
}

void PadEngine::setPadSound (int pad, PadSound::Ptr newSound)
{
    if (newSound == nullptr)
        newSound = makeEmptySound();

    const juce::ScopedLock lock (controlLock);
    keepAlive.add (newSound);
    if (newSound->source != nullptr)
        keepAlive.addIfNotAlreadyThere (newSound->source); // a voice may outlive the pad's sound
    assigned[(size_t) pad] = newSound;

    newSound->incReferenceCount();
    if (auto* replaced = pending[(size_t) pad].exchange (newSound.get()))
        replaced->decReferenceCountWithoutDeleting();

    // A count of one means only this list still holds it
    for (int i = keepAlive.size(); --i >= 0;)
        if (keepAlive.getObjectPointerUnchecked (i)->getReferenceCount() == 1)
            keepAlive.remove (i);
}

PadSound::Ptr PadEngine::getPadSound (int pad) const
{
    const juce::ScopedLock lock (controlLock);
    return assigned[(size_t) pad];
}

void PadEngine::swapPads (int a, int b)
{
    const juce::ScopedLock lock (controlLock);
    std::swap (assigned[(size_t) a], assigned[(size_t) b]);
    for (const int pad : { a, b })
    {
        auto sound = assigned[(size_t) pad];
        if (sound == nullptr)
        {
            sound = makeEmptySound();
            keepAlive.add (sound);
        }
        sound->incReferenceCount();
        if (auto* replaced = pending[(size_t) pad].exchange (sound.get()))
            replaced->decReferenceCountWithoutDeleting();
    }

    // After the sounds, so that who sees the move has them too
    auto before = moves.load();
    juce::uint64 after;
    do
    {
        after = 0;
        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto at = (int) ((before >> (4 * pad)) & 15u);
            after |= (juce::uint64) (at == a ? b : at == b ? a : at) << (4 * pad);
        }
    } while (! moves.compare_exchange_weak (before, after));
}

void PadEngine::takeMoves()
{
    const auto went = moves.exchange (noMoves);
    if (went == noMoves)
        return;
    auto placeOf = [went] (size_t pad) { return (size_t) ((went >> (4 * pad)) & 15u); };
    const auto hits = hitCount;
    const auto walks = walk;
    const auto gains = sendGain;
    for (size_t pad = 0; pad < hits.size(); ++pad)
    {
        hitCount[placeOf (pad)] = hits[pad];
        walk[placeOf (pad)] = walks[pad];
        sendGain[placeOf (pad)] = gains[pad];
    }
    for (auto& v : voices)
        if (v.isActive())
            v.setPad ((int) placeOf ((size_t) v.getPad()));
}

void PadEngine::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    std::fill (std::begin (residual), std::end (residual), 0.0f);
    freshSends = true;
    residualDecay = (float) std::exp (-1.0 / (sampleRate * 0.001));
    restartHits();
    for (auto& v : voices)
        v.stop();
    playingPads = 0;
}

void PadEngine::allSoundOff()
{
    for (auto& v : voices)
        v.fadeOut();
}

void PadEngine::takePendingSounds()
{
    for (size_t i = 0; i < pending.size(); ++i)
    {
        if (auto* s = pending[i].exchange (nullptr))
        {
            current[i] = s;                       // keepAlive holds the old one
            s->decReferenceCountWithoutDeleting(); // the slot's reference
        }
    }
}

PadVoice& PadEngine::findFreeVoice()
{
    PadVoice* quietest = &voices.front();
    for (auto& v : voices)
    {
        if (! v.isActive())
            return v;
        if (v.getFadeGain() < quietest->getFadeGain())
            quietest = &v;
    }

    const int channel = voiceChannel[(size_t) (quietest - voices.data())];
    const int own = channel > 0 ? 6 + 2 * (channel - 1) : 0;
    residual[own] += quietest->getLastLeft();
    residual[own + 1] += quietest->getLastRight();
    for (size_t send = 0; send < 2; ++send)
    {
        const float gain = sendGain[(size_t) quietest->getPad()][send];
        residual[2 + 2 * send] += quietest->getLastLeft() * gain;
        residual[3 + 2 * send] += quietest->getLastRight() * gain;
    }
    quietest->stop();
    return *quietest;
}

void PadEngine::trigger (const PadEvent& e, const KitSettings& kit, double beat)
{
    if (e.pad < 0 || e.pad >= numPads)
        return;

    auto* sound = current[(size_t) e.pad].get();
    if (sound != nullptr && kit[(size_t) e.pad].source && sound->source != nullptr)
        sound = sound->source.get();
    if (sound == nullptr || sound->audio().getNumSamples() < 2)
        return;

    const int choke = kit[(size_t) e.pad].choke;
    for (auto& v : voices)
        if (v.isActive() && (v.getPad() == e.pad || (choke > 0 && kit[(size_t) v.getPad()].choke == choke)))
            v.fadeOut();

    const auto hitSeed = (juce::uint32) sound->seed * 2654435761u + (++hitCount[(size_t) e.pad]) * 40503u;

    // Up to a third of the range at a time, turned back at its ends
    auto& walked = walk[(size_t) e.pad];
    VoiceRandom chance;
    chance.seed (hitSeed ^ 0x2545f491u);
    chance.next();
    walked += chance.nextBipolar() * 0.67f;
    if (std::abs (walked) > 1.0f)
        walked = (walked > 0.0f ? 2.0f : -2.0f) - walked;

    auto& voice = findFreeVoice();
    voiceChannel[(size_t) (&voice - voices.data())] = juce::jlimit (0, numDawChannels, kit[(size_t) e.pad].channel);
    voice.start (sound, e.pad, e.velocity, kit[(size_t) e.pad], e.locks, sampleRate, hitSeed, walked, beat);
}

void PadEngine::renderVoices (juce::AudioBuffer<float>& output, juce::AudioBuffer<float>* sent, int start, int numSamples, const KitSettings& kit, const ModClock& clock, const DawChannels* dawChannels)
{
    using Math = juce::FloatVectorOperations;
    const int channels = juce::jmin (2, output.getNumChannels());
    const float sendSmoothing = 1.0f - (float) std::exp (-numSamples / (sampleRate * 0.005));
    decltype (sendGain) sendNext;
    for (size_t pad = 0; pad < sendGain.size(); ++pad)
        for (size_t send = 0; send < 2; ++send)
        {
            auto& now = sendGain[pad][send];
            const float target = kit[pad].send[send];
            if (freshSends)
                now = target;
            const float next = now + (target - now) * sendSmoothing;
            sendNext[pad][send] = std::abs (next - target) < 1.0e-5f ? target : next;
        }
    freshSends = false;

    // A DAW channel's side, or Main's where the host has no such channel
    auto destination = [&] (int channel, int side) -> float*
    {
        if (channel > 0 && dawChannels != nullptr)
            if (const auto& own = (*dawChannels)[(size_t) channel - 1]; own[0] != nullptr && own[1] != nullptr)
                return own[(size_t) side] + start;
        return side < channels ? output.getWritePointer (side, start) : nullptr;
    };

    std::array<PadVoice*, std::tuple_size_v<decltype (voices)>> playing;
    int count = 0;
    for (auto& v : voices)
        if (v.isActive())
            playing[(size_t) count++] = &v;

    // The voices stay in their order, and so do the sums
    for (int first = 0; first < count; first += PadVoice::groupSize)
    {
        const int group = juce::jmin (PadVoice::groupSize, count - first);
        PadVoice::render (playing.data() + first, works.data(), group, numSamples, kit, { clock.beat + start * clock.beatsPerSample, clock.beatsPerSample });
        for (int k = 0; k < group; ++k)
        {
            const auto& v = *playing[(size_t) (first + k)];
            const auto pad = (size_t) v.getPad();
            const float* const voiceL = works[(size_t) k].out[0];
            const float* const voiceR = works[(size_t) k].out[1];

            const int channel = voiceChannel[(size_t) (&v - voices.data())];
            Math::add (destination (channel, 0), voiceL, numSamples);
            if (auto* right = destination (channel, 1))
                Math::add (right, voiceR, numSamples);

            const auto l = Math::findMinAndMax (voiceL, numSamples), r = Math::findMinAndMax (voiceR, numSamples);
            holdPeak (padPeaks[pad], juce::jmax (-l.getStart(), l.getEnd(), -r.getStart(), r.getEnd()));

            if (sent != nullptr)
                for (int send = 0; send < 2; ++send)
                {
                    const float from = sendGain[pad][(size_t) send], to = sendNext[pad][(size_t) send];
                    if (from > 0.0f || to > 0.0f)
                        for (int ch = 0; ch < 2; ++ch)
                            sent->addFromWithRamp (2 * send + ch, start, ch == 0 ? voiceL : voiceR, numSamples, from, to);
                }
        }
    }
    sendGain = sendNext;

    if (std::any_of (std::begin (residual), std::end (residual), [] (float r) { return r != 0.0f; }))
    {
        std::array<float*, std::extent_v<decltype (residual)>> to { destination (0, 0), destination (0, 1) };
        for (int k = 0; k < 2 * numDawChannels; ++k)
            to[(size_t) (6 + k)] = destination (1 + k / 2, k % 2);
        for (int ch = 0; ch < 4 && sent != nullptr; ++ch)
            to[(size_t) (2 + ch)] = sent->getWritePointer (ch, start);
        float left = 0.0f;
        for (size_t k = 0; k < std::size (residual); ++k)
        {
            if (residual[k] == 0.0f)
                continue;
            for (int i = 0; i < numSamples; ++i)
            {
                residual[k] *= residualDecay;
                if (to[k] != nullptr)
                    to[k][i] += residual[k];
            }
            left += std::abs (residual[k]);
        }
        if (left < 1.0e-7f)
            std::fill (std::begin (residual), std::end (residual), 0.0f);
    }
}

void PadEngine::process (juce::AudioBuffer<float>& output, const PadEventList& events, const KitSettings& kit, juce::AudioBuffer<float>* sent, const ModClock& clock, const DawChannels* channels, bool takesChanges)
{
    if (takesChanges)
    {
        takeMoves();
        takePendingSounds();
    }

    const int numSamples = output.getNumSamples();
    if (output.getNumChannels() == 0)
        return;

    jassert (sent == nullptr || (sent->getNumChannels() >= 4 && sent->getNumSamples() >= numSamples));
    auto renderUpTo = [&] (int from, int to)
    {
        for (; from < to; from += pieceSize)
            renderVoices (output, sent, from, juce::jmin (pieceSize, to - from), kit, clock, channels);
    };

    const auto triggers = pendingTriggers.exchange (0);
    for (int pad = 0; pad < numPads; ++pad)
        if ((triggers >> pad) & 1u)
            trigger ({ 0, pad, 1.0f, {} }, kit, clock.beat);

    int position = 0;
    for (const auto& e : events)
    {
        const int at = juce::jlimit (position, numSamples, e.sample);
        renderUpTo (position, at);
        position = at;
        trigger (e, kit, clock.beat + at * clock.beatsPerSample);
    }
    renderUpTo (position, numSamples);

    juce::uint32 playing = 0;
    for (auto& v : voices)
        if (v.isActive() && ! v.isFading())
            playing |= 1u << v.getPad();
    playingPads.store (playing, std::memory_order_relaxed);
}
