#include "PatternTools.h"
#include "PadRole.h"

namespace PatternTools
{
Pattern randomPattern (float density, juce::Random& r)
{
    density = juce::jlimit (0.0f, 1.0f, density);
    Pattern pattern;

    auto chance = [&r] (float p) { return r.nextFloat() < p; };
    auto velocity = [&r] (int around, int spread) { return juce::jlimit (1, 127, around + r.nextInt (2 * spread + 1) - spread); };
    auto hit = [&] (int pad, int step, int v, int ratchet = 1)
    {
        auto& s = pattern[(size_t) pad][(size_t) step];
        s = {};
        s.on = true;
        s.velocity = v;
        s.ratchet = ratchet;
    };

    // Kicks: the one, usually the third beat, then syncopation
    const int kick = r.nextInt (2);
    const int secondKick = 2 + r.nextInt (2);
    hit (kick, 0, velocity (120, 6));
    if (chance (0.75f))
        hit (kick, 8, velocity (114, 8));
    for (int step : { 3, 6, 7, 10, 11, 14 })
        if (chance (0.05f + 0.35f * density))
            hit (chance (0.25f) ? secondKick : kick, step, velocity (96, 14));
    if (density > 0.6f && chance (density - 0.5f))
        for (int step : { 4, 12 })
            hit (kick, step, velocity (110, 8));

    // Snares: the backbeat, ghost notes, and a push into the next bar
    const int snare = 4 + r.nextInt (2);
    const int otherSnare = 6 + r.nextInt (2);
    hit (snare, 4, velocity (118, 8));
    hit (snare, 12, velocity (118, 8));
    for (int step : { 1, 2, 7, 9, 10, 15 })
        if (chance (0.25f * density))
            hit (chance (0.5f) ? snare : otherSnare, step, velocity (45, 12));
    if (chance (0.2f + 0.3f * density))
        hit (otherSnare, 14 + r.nextInt (2), velocity (80, 14), chance (density * 0.5f) ? 2 : 1);

    // Hats: one steady figure, and now and then an open one that replaces it
    const int closed = 8 + r.nextInt (2);
    const int open = 10 + r.nextInt (2);
    const int figure = r.nextInt (3);
    for (int step = 0; step < numSteps; ++step)
    {
        const bool onBeat = step % 4 == 0, offBeat = step % 4 == 2;
        bool plays = figure == 0 ? offBeat || (onBeat && density > 0.25f)
                                 : step % 2 == 0;
        if (! plays && step % 2 == 1)
            plays = chance (figure == 2 ? 0.2f + 0.7f * density : 0.25f * density);
        if (plays && density < 0.2f && ! offBeat && ! onBeat)
            plays = false;
        if (plays)
            hit (closed, step, velocity (step % 2 == 1 ? 60 : (offBeat ? 102 : 86), 10), chance (0.08f * density) ? 2 + r.nextInt (2) : 1);
    }
    for (int step : { 2, 6, 10, 14 })
        if (chance (step == 14 ? 0.35f : 0.12f + 0.1f * density))
        {
            pattern[(size_t) closed][(size_t) step].on = false;
            hit (open, step, velocity (100, 10));
        }

    // Toms only as a fill, percussion as a sparse figure of its own
    if (chance (0.15f + 0.4f * density))
    {
        const int start = 12 + r.nextInt (2);
        for (int step = start; step < numSteps; ++step)
            if (chance (0.7f))
                hit (step < 14 ? 13 : 12, step, velocity (94, 14));
    }
    if (chance (0.3f + 0.6f * density))
    {
        const int perc = 14 + r.nextInt (2);
        const int every = chance (0.5f) ? 3 : 5;
        for (int step = 1 + r.nextInt (3); step < numSteps; step += every)
            if (chance (0.35f + 0.5f * density))
                hit (perc, step, velocity (78, 16));
    }

    return pattern;
}

juce::MidiFile toMidi (const Pattern& pattern, double bpm)
{
    constexpr int ticksPerStep = midiTicksPerBeat / 4;

    juce::MidiMessageSequence track;
    track.addEvent (juce::MidiMessage::textMetaEvent (3, "Granular Drums"));
    track.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60.0e6 / bpm)));
    track.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4));

    for (int pad = 0; pad < numPads; ++pad)
        for (int i = 0; i < numSteps; ++i)
        {
            const auto& step = pattern[(size_t) pad][(size_t) i];
            if (! step.on)
                continue;

            for (int k = 0; k < step.ratchet; ++k)
            {
                if (step.chanceOf (k) < 50)
                    continue;
                const double start = (i + (double) k / step.ratchet) * ticksPerStep;
                const double end = start + ticksPerStep * 0.5 / step.ratchet;
                track.addEvent (juce::MidiMessage::noteOn (1, firstPadNote + pad, (juce::uint8) step.velocityOf (k)), start);
                track.addEvent (juce::MidiMessage::noteOff (1, firstPadNote + pad), end);
            }
        }

    track.addEvent (juce::MidiMessage::endOfTrack(), numSteps * ticksPerStep);
    track.sort();

    juce::MidiFile file;
    file.setTicksPerQuarterNote (midiTicksPerBeat);
    file.addTrack (track);
    return file;
}
}
