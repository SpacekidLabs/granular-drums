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

void PadEngine::prepare (double newSampleRate)
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
    residual[0] = residual[1] = 0.0f;
    residualDecay = (float) std::exp (-1.0 / (sampleRate * 0.001));
    hitCount.fill (0);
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

    residual[0] += quietest->getLastLeft();
    residual[1] += quietest->getLastRight();
    quietest->stop();
    return *quietest;
}

void PadEngine::trigger (const PadEvent& e, const KitSettings& kit)
{
    if (e.pad < 0 || e.pad >= numPads)
        return;

    auto& sound = current[(size_t) e.pad];
    if (sound == nullptr || sound->audio.getNumSamples() < 2)
        return;

    const int choke = kit[(size_t) e.pad].choke;
    for (auto& v : voices)
        if (v.isActive() && (v.getPad() == e.pad || (choke > 0 && kit[(size_t) v.getPad()].choke == choke)))
            v.fadeOut();

    const auto hitSeed = (juce::uint32) sound->seed * 2654435761u + (++hitCount[(size_t) e.pad]) * 40503u;
    findFreeVoice().start (sound, e.pad, e.velocity, kit[(size_t) e.pad], e.locks, sampleRate, hitSeed);
}

void PadEngine::renderVoices (float* left, float* right, int numSamples, const KitSettings& kit)
{
    for (auto& v : voices)
        if (v.isActive())
            v.render (left, right, numSamples, kit[(size_t) v.getPad()]);

    if (residual[0] != 0.0f || residual[1] != 0.0f)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            residual[0] *= residualDecay;
            residual[1] *= residualDecay;
            left[i] += residual[0];
            if (right != nullptr)
                right[i] += residual[1];
        }
        if (std::abs (residual[0]) + std::abs (residual[1]) < 1.0e-7f)
            residual[0] = residual[1] = 0.0f;
    }
}

void PadEngine::process (juce::AudioBuffer<float>& output, const PadEventList& events, const KitSettings& kit)
{
    takePendingSounds();

    const int numSamples = output.getNumSamples();
    if (output.getNumChannels() == 0)
        return;

    float* left = output.getWritePointer (0);
    float* right = output.getNumChannels() > 1 ? output.getWritePointer (1) : nullptr;

    const auto triggers = pendingTriggers.exchange (0);
    for (int pad = 0; pad < numPads; ++pad)
        if ((triggers >> pad) & 1u)
            trigger ({ 0, pad, 1.0f, {} }, kit);

    int position = 0;
    for (const auto& e : events)
    {
        const int at = juce::jlimit (position, numSamples, e.sample);
        if (at > position)
            renderVoices (left + position, right != nullptr ? right + position : nullptr, at - position, kit);
        position = at;
        trigger (e, kit);
    }
    if (position < numSamples)
        renderVoices (left + position, right != nullptr ? right + position : nullptr, numSamples - position, kit);

    juce::uint32 playing = 0;
    for (auto& v : voices)
        if (v.isActive() && ! v.isFading())
            playing |= 1u << v.getPad();
    playingPads.store (playing, std::memory_order_relaxed);
}
