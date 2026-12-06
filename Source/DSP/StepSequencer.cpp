#include "StepSequencer.h"
#include <cmath>
#include <limits>

Step StepSequencer::getStep (int pad, int step) const
{
    const auto& s = steps[pad][step];
    Step result { s.on.load (std::memory_order_relaxed), s.velocity.load (std::memory_order_relaxed),
             s.chance.load (std::memory_order_relaxed), s.ratchet.load (std::memory_order_relaxed) };
    for (size_t i = 0; i < numStepLocks; ++i)
        result.locks.values[i] = s.locks[i].load (std::memory_order_relaxed);
    for (size_t h = 0; h < maxRatchet - 1; ++h)
    {
        auto& later = result.later[h];
        later.velocity = s.laterVelocity[h].load (std::memory_order_relaxed);
        later.chance = s.laterChance[h].load (std::memory_order_relaxed);
        for (size_t i = 0; i < numStepLocks; ++i)
            later.locks.values[i] = s.laterLocks[h][i].load (std::memory_order_relaxed);
    }
    return result;
}

void StepSequencer::setStep (int pad, int step, const Step& value)
{
    auto& s = steps[pad][step];
    s.on.store (value.on, std::memory_order_relaxed);
    s.velocity.store (juce::jlimit (1, 127, value.velocity), std::memory_order_relaxed);
    s.chance.store (juce::jlimit (0, 100, value.chance), std::memory_order_relaxed);
    s.ratchet.store (juce::jlimit (1, maxRatchet, value.ratchet), std::memory_order_relaxed);
    for (size_t i = 0; i < numStepLocks; ++i)
        s.locks[i].store (value.locks.values[i], std::memory_order_relaxed);
    for (size_t h = 0; h < maxRatchet - 1; ++h)
    {
        const auto& later = value.later[h];
        s.laterVelocity[h].store (later.velocity == LaterHit::follows ? LaterHit::follows : juce::jlimit (1, 127, later.velocity), std::memory_order_relaxed);
        s.laterChance[h].store (later.chance == LaterHit::follows ? LaterHit::follows : juce::jlimit (0, 100, later.chance), std::memory_order_relaxed);
        for (size_t i = 0; i < numStepLocks; ++i)
            s.laterLocks[h][i].store (later.locks.values[i], std::memory_order_relaxed);
    }
}

Pattern StepSequencer::getPattern() const
{
    Pattern pattern;
    for (int pad = 0; pad < numPads; ++pad)
        for (int step = 0; step < numSteps; ++step)
            pattern[(size_t) pad][(size_t) step] = getStep (pad, step);
    return pattern;
}

void StepSequencer::setPattern (const Pattern& pattern)
{
    for (int pad = 0; pad < numPads; ++pad)
        for (int step = 0; step < numSteps; ++step)
            setStep (pad, step, pattern[(size_t) pad][(size_t) step]);
}

// Rolled once per step: the hits that follow the first share its roll
bool StepSequencer::hitPlays (int pad, juce::int64 step, int roll, int chance)
{
    auto& when = rolledStep[(size_t) pad][(size_t) roll];
    if (when != step)
    {
        when = step;
        rolledResult[(size_t) pad][(size_t) roll] = chance >= 100 || random.next() * 100.0f < (float) chance;
    }
    return rolledResult[(size_t) pad][(size_t) roll];
}

void StepSequencer::forgetRolls()
{
    for (auto& pad : rolledStep)
        pad.fill (std::numeric_limits<juce::int64>::min());
}

void StepSequencer::reset()
{
    stopped();
    random.seed (20251130u);
}

void StepSequencer::stopped()
{
    running = false;
    internalPpq = 0.0;
    forgetRolls();
}

void StepSequencer::processHost (const HostPosition& host, int numSamples, double sampleRate, PadEventList& events)
{
    const double beatsPerSample = host.bpm / (60.0 * sampleRate);
    if (! (beatsPerSample > 0.0) || numSamples <= 0)
        return;

    // Half a sample early on both sides, so an event's nearest sample is always inside its block
    const double half = 0.5 * beatsPerSample;
    const bool continues = running && std::abs (host.ppq - expectedPpq) < 2.0 * beatsPerSample;
    running = true;

    // After a jump the same step may come round again
    if (! continues)
        forgetRolls();

    double from = continues ? expectedPpq : host.ppq;
    double origin = host.ppq;
    int originSample = 0;
    const double loopLength = host.looping ? host.loopEnd - host.loopStart : 0.0;

    while (originSample < numSamples)
    {
        double to = origin + (numSamples - originSample) * beatsPerSample;

        // A host that doesn't split its blocks at the loop's end
        if (loopLength > beatsPerSample && origin < host.loopEnd && to > host.loopEnd + half)
        {
            schedule (from - half, host.loopEnd - half, origin, originSample, numSamples, beatsPerSample, events);
            const int samplesToEnd = juce::jmax (1, juce::roundToInt ((host.loopEnd - origin) / beatsPerSample));
            origin += samplesToEnd * beatsPerSample - loopLength;
            originSample += samplesToEnd;
            from = host.loopStart;
            forgetRolls();
            expectedPpq = origin;
            continue;
        }

        schedule (from - half, to - half, origin, originSample, numSamples, beatsPerSample, events);
        expectedPpq = to;
        break;
    }

    // Exactly at the loop's end, the next block starts at its beginning
    if (loopLength > beatsPerSample && std::abs (expectedPpq - host.loopEnd) < half)
    {
        expectedPpq -= loopLength;
        forgetRolls();
    }
}

void StepSequencer::processInternal (double bpm, int numSamples, double sampleRate, PadEventList& events)
{
    if (! running)
        internalPpq = 0.0;
    HostPosition position;
    position.ppq = internalPpq;
    position.bpm = bpm;
    processHost (position, numSamples, sampleRate, events);
    internalPpq = expectedPpq;
}

void StepSequencer::schedule (double fromPpq, double toPpq, double originPpq, int originSample, int numSamples,
                              double beatsPerSample, PadEventList& events)
{
    // From the step the block starts in: its ratchets may still be to come
    for (auto step = (juce::int64) std::floor (fromPpq / beatsPerStep); step * beatsPerStep < toPpq; ++step)
    {
        const int wrapped = (int) (((step % numSteps) + numSteps) % numSteps);
        if (step * beatsPerStep >= fromPpq)
            currentStep.store (wrapped, std::memory_order_relaxed);

        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto s = getStep (pad, wrapped);
            if (! s.on)
                continue;

            for (int hit = 0; hit < s.ratchet; ++hit)
            {
                const double ppq = (step + (double) hit / s.ratchet) * beatsPerStep;
                if (ppq < fromPpq || ppq >= toPpq || ! hitPlays (pad, step, s.hasOwnChance (hit) ? hit : 0, s.chanceOf (hit)))
                    continue;

                const double offset = (ppq - originPpq) / beatsPerSample;
                const int sample = juce::jlimit (0, numSamples - 1, originSample + (int) std::floor (offset + 0.5));
                events.add ({ sample, pad, (float) s.velocityOf (hit) / 127.0f, s.locksOf (hit) });
            }
        }
    }
}
