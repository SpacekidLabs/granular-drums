#include "StepSequencer.h"
#include <cmath>

void StepSequencer::clear()
{
    for (auto& pad : on)
        for (auto& step : pad)
            step.store (false, std::memory_order_relaxed);
}

void StepSequencer::reset()
{
    running = false;
    internalPpq = 0.0;
}

void StepSequencer::stopped()
{
    running = false;
    internalPpq = 0.0;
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
            expectedPpq = origin;
            continue;
        }

        schedule (from - half, to - half, origin, originSample, numSamples, beatsPerSample, events);
        expectedPpq = to;
        break;
    }

    // Exactly at the loop's end, the next block starts at its beginning
    if (loopLength > beatsPerSample && std::abs (expectedPpq - host.loopEnd) < half)
        expectedPpq -= loopLength;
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
    const auto first = (juce::int64) std::ceil (fromPpq / beatsPerStep);
    for (auto step = first; step * beatsPerStep < toPpq; ++step)
    {
        const double offset = (step * beatsPerStep - originPpq) / beatsPerSample;
        const int sample = juce::jlimit (0, numSamples - 1, originSample + (int) std::floor (offset + 0.5));
        const int wrapped = (int) (((step % numSteps) + numSteps) % numSteps);
        currentStep.store (wrapped, std::memory_order_relaxed);

        for (int pad = 0; pad < numPads; ++pad)
            if (isStepOn (pad, wrapped))
                events.add ({ sample, pad, 1.0f });
    }
}
