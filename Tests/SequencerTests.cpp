#include "TestHelpers.h"
#include "../Source/UI/SequencerGridComponent.h"

using namespace gdtest;

class SequencerTests : public juce::UnitTest
{
public:
    SequencerTests() : UnitTest ("Sequencer") {}

    static constexpr double sr = 48000.0;
    static constexpr double bps = 120.0 / 60.0 / sr; // beats per sample

    struct Hit
    {
        juce::int64 sample;
        int pad;
        bool operator== (const Hit& o) const { return sample == o.sample && pad == o.pad; }
    };

    // Runs the sequencer as a host would, with the position of each block given by a function
    static std::vector<Hit> run (StepSequencer& seq, const std::vector<int>& blocks, std::function<StepSequencer::HostPosition (juce::int64)> position)
    {
        std::vector<Hit> hits;
        juce::int64 at = 0;
        for (int n : blocks)
        {
            PadEventList list;
            seq.processHost (position (at), n, sr, list);
            for (auto& e : list)
                hits.push_back ({ at + e.sample, e.pad });
            at += n;
        }
        return hits;
    }

    static std::vector<int> blocksOf (int size, int total) { return std::vector<int> ((size_t) (total / size), size); }

    static StepSequencer::HostPosition linear (juce::int64 at, double startPpq = 0.0)
    {
        StepSequencer::HostPosition p;
        p.ppq = startPpq + at * bps;
        p.bpm = 120.0;
        return p;
    }

    static int countHits (int chance)
    {
        StepSequencer seq;
        for (int s = 0; s < 16; ++s)
            seq.setStep (2, s, { true, 127, chance, 2 });
        return (int) run (seq, blocksOf (512, 512 * 7500), [] (juce::int64 at) { return linear (at); }).size();
    }

    void runTest() override
    {
        beginTest ("A step lands on its sample at any block size");
        {
            std::vector<Hit> expected;
            for (int k = 0; k < 32; ++k)
                expected.push_back ({ k * 6000, k % 16 });

            for (int size : { 1, 64, 127, 512, 2048, 6000 })
            {
                StepSequencer seq;
                for (int s = 0; s < 16; ++s)
                    seq.setStep (s, s, { true });
                expect (run (seq, blocksOf (size, 192000), [] (juce::int64 at) { return linear (at); }) == expected, "block size " + juce::String (size));
            }

            juce::Random r (3);
            std::vector<int> mixed;
            for (int total = 0; total < 189000;)
            {
                mixed.push_back (1 + r.nextInt (3000));
                total += mixed.back();
            }
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStep (s, s, { true });
            auto hits = run (seq, mixed, [] (juce::int64 at) { return linear (at); });
            hits.resize (juce::jmin (hits.size(), expected.size()));
            expect (hits == std::vector<Hit> (expected.begin(), expected.begin() + (int) hits.size()) && hits.size() >= 31, "changing block sizes");
        }

        beginTest ("In the audio, at any block size");
        for (int block : { 64, 512, 2048 })
        {
            Rig rig (sr, block);
            expect (rig.load (noise (3.0, sr), sr));
            PlayHead head;
            rig.proc.setPlayHead (&head);
            rig.proc.setSequencerPlaying (true);
            rig.proc.setSequencerStep (5, 2, { true });
            rig.beforeBlock = [&] (int pos, int)
            {
                head.info.setBpm (120.0);
                head.info.setIsPlaying (true);
                head.info.setPpqPosition (pos * bps);
            };
            auto out = rig.render (24000);
            int first = 0;
            while (first < 24000 && std::abs (out.getSample (0, first)) < 1.0e-6f)
                ++first;
            logMessage ("block " + juce::String (block) + ": step 3 (sample 12000) starts at " + juce::String (first));
            expect (first >= 12000 && first <= 12003);
            rig.proc.setPlayHead (nullptr);
        }

        beginTest ("Negative positions wrap to the pattern");
        {
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStep (s, s, { true });
            // Two beats of pre-roll
            auto hits = run (seq, blocksOf (512, 96000), [] (juce::int64 at) { return linear (at, -2.0); });
            std::vector<Hit> expected;
            for (int k = 0; k < 16; ++k)
                expected.push_back ({ k * 6000, (k + 8) % 16 });
            hits.resize (juce::jmin (hits.size(), expected.size()));
            expect (hits == expected);
        }

        beginTest ("A jump plays from where it lands, once");
        {
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStep (s, s, { true });
            // At sample 10240 the host goes to beat 8, a step on a block's first sample
            auto hits = run (seq, blocksOf (512, 20480), [] (juce::int64 at) { return at < 10240 ? linear (at) : linear (at - 10240, 8.0); });
            const std::vector<Hit> expected { { 0, 0 }, { 6000, 1 }, { 10240, 0 }, { 16240, 1 } };
            expect (hits == expected);
        }

        beginTest ("Loops, also shorter than a beat and than a block");
        for (double loopBeats : { 4.0, 0.75, 0.5, 0.25 })
            for (bool hostSplits : { true, false })
                for (int size : { 64, 512, 2048, 16384 })
                {
                    if (hostSplits && size > 6000)
                        continue;
                    StepSequencer seq;
                    for (int s = 0; s < 16; ++s)
                        seq.setStep (s, s, { true });

                    const int loopSamples = juce::roundToInt (loopBeats / bps);
                    std::vector<int> blocks;
                    const int total = 96000;
                    for (int at = 0; at < total;)
                    {
                        int n = juce::jmin (size, total - at);
                        if (hostSplits)
                            n = juce::jmin (n, loopSamples - at % loopSamples);
                        blocks.push_back (n);
                        at += n;
                    }
                    auto hits = run (seq, blocks, [&] (juce::int64 at)
                    {
                        auto p = linear (at % loopSamples);
                        p.looping = true;
                        p.loopEnd = loopBeats;
                        return p;
                    });
                    std::vector<Hit> expected;
                    for (int k = 0; k < 16; ++k)
                        expected.push_back ({ k * 6000, (k % juce::roundToInt (loopBeats * 4.0)) });
                    expect (hits == expected, juce::String (loopBeats) + " beats, block " + juce::String (size) + (hostSplits ? ", split" : ", not split")
                                                  + ": " + juce::String ((int) hits.size()) + " hits");
                }

        beginTest ("A loop that isn't reported still plays every step");
        {
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStep (s, s, { true });
            auto hits = run (seq, blocksOf (500, 96000), [] (juce::int64 at) { return linear (at % 12000); });
            expectEquals ((int) hits.size(), 16);
        }

        beginTest ("Ratchets stay in time at any block size");
        for (int ratchet = 1; ratchet <= 4; ++ratchet)
            for (int size : { 1, 64, 127, 512, 2048, 20000 })
            {
                StepSequencer seq;
                for (int s = 0; s < 16; s += 2)
                    seq.setStep (3, s, { true, 100, 100, ratchet });
                auto hits = run (seq, blocksOf (size, 80000), [] (juce::int64 at) { return linear (at, 0.0); });
                std::vector<Hit> expected;
                for (int s = 0; s < 16; s += 2)
                    for (int k = 0; k < ratchet; ++k)
                        expected.push_back ({ s * 6000 + k * 6000 / ratchet, 3 });
                const auto end = (80000 / size) * size;
                expected.erase (std::remove_if (expected.begin(), expected.end(), [end] (const Hit& h) { return h.sample >= end; }), expected.end());
                expect (hits == expected, "x" + juce::String (ratchet) + ", block " + juce::String (size));
            }

        beginTest ("Chance plays its share, the same at any block size");
        {
            std::vector<Hit> first;
            for (int size : { 64, 500, 2048 })
            {
                StepSequencer seq;
                for (int s = 0; s < 16; ++s)
                    seq.setStep (2, s, { true, 127, 30, 2 });
                auto hits = run (seq, blocksOf (size, 6000 * 16 * 40), [] (juce::int64 at) { return linear (at); });
                hits.resize (juce::jmin (hits.size(), (size_t) 380));
                if (first.empty())
                    first = hits;
                expect (hits.size() > 300 && hits == first, juce::String ((int) hits.size()));
                // Both hits of a ratchet or neither
                for (size_t i = 0; i + 1 < hits.size(); i += 2)
                    expect (hits[i + 1].sample - hits[i].sample == 3000);
            }
            logMessage ("30% of 640 steps: 192 expected, " + juce::String (countHits (30) / 2) + " played");
            expectWithinAbsoluteError (countHits (30) / 2, 192, 40);
            expectEquals (countHits (0), 0);
            expectEquals (countHits (100), 1280);
        }

        beginTest ("With Play off, only incoming MIDI plays");
        {
            Rig rig;
            expect (rig.load (noise (3.0, sr), sr));
            for (int s = 0; s < 16; ++s)
                rig.proc.setSequencerStep (5, s, { true });
            PlayHead head;
            head.info.setIsPlaying (true);
            head.info.setBpm (120.0);
            rig.proc.setPlayHead (&head);
            rig.beforeBlock = [&head] (int pos, int) { head.info.setPpqPosition (pos * bps); };
            expect (! rig.proc.isSequencerPlaying(), "a new instance doesn't play by itself");
            expect (rig.render (24000).getMagnitude (0, 24000) == 0.0f);
            expect (rig.render (24000, { Rig::on (5, 100) }).getMagnitude (0, 24000) > 0.01f);
            rig.render (96000);

            rig.proc.setSequencerPlaying (true);
            expect (rig.render (24000).getMagnitude (0, 24000) > 0.01f);

            // Play on, but the host is stopped
            head.info.setIsPlaying (false);
            rig.render (96000);
            expect (rig.render (24000).getMagnitude (0, 24000) < 1.0e-5f);

            // No host clock: its own
            rig.proc.setPlayHead (nullptr);
            expect (rig.render (24000).getMagnitude (0, 24000) > 0.01f);
        }

        beginTest ("Step velocities change level and brightness");
        {
            Rig rig;
            expect (rig.load (noise (3.0, sr), sr));
            rig.set ("variation", 0.0f);
            rig.proc.setSequencerPlaying (true);
            float levels[2];
            double centroids[2];
            for (int k = 0; k < 2; ++k)
            {
                rig.proc.prepareToPlay (sr, 512);
                rig.proc.setSequencerStep (5, 0, { true, k == 0 ? 127 : 50 });
                const auto out = rig.render (5000);
                levels[k] = db (rms (out, 0, 4096));
                centroids[k] = Spectrum (out, 0, 12, sr).centroid();
            }
            expect (levels[1] < levels[0] - 6.0f);
            expect (centroids[1] < centroids[0] * 0.8);
        }

        beginTest ("The pattern is saved whole");
        {
            Rig rig;
            juce::Random r (8);
            Pattern pattern;
            for (auto& row : pattern)
                for (auto& step : row)
                    step = { r.nextBool(), 1 + r.nextInt (127), r.nextInt (101), 1 + r.nextInt (4) };
            rig.proc.setPattern (pattern);
            rig.proc.setSequencerPlaying (true);
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            Rig other;
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (other.proc.getPattern() == pattern);
            expect (other.proc.isSequencerPlaying());
        }

        beginTest ("The mouse edits steps, velocities, chances and ratchets");
        {
            Rig rig;
            SequencerGridComponent grid (rig.proc);
            grid.setSize (960, 620);
            auto cell = [&grid] (int pad, int step)
            {
                const auto r = grid.getCellBounds (pad, step);
                return r.getCentre().toFloat();
            };
            auto drag = [&grid] (juce::Point<float> from, juce::Point<float> to, juce::ModifierKeys mods = juce::ModifierKeys::leftButtonModifier)
            {
                const auto now = juce::Time::getCurrentTime();
                auto source = juce::Desktop::getInstance().getMainMouseSource();
                auto event = [&] (juce::Point<float> p, bool moved)
                {
                    return juce::MouseEvent (source, p, mods, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &grid, &grid, now, from, now, 1, moved);
                };
                grid.mouseDown (event (from, false));
                if (from != to)
                    grid.mouseDrag (event (to, true));
            };
            drag (cell (2, 3), cell (2, 3));
            expect (rig.proc.getSequencerStep (2, 3).on);
            drag (cell (4, 0), cell (4, 0));
            drag (cell (4, 1), cell (4, 2));
            expect (rig.proc.getSequencerStep (4, 1).on && rig.proc.getSequencerStep (4, 2).on);

            grid.setEditMode (SequencerGridComponent::EditMode::velocity);
            drag (cell (2, 3), cell (2, 3).translated (0.0f, 50.0f));
            expectEquals (rig.proc.getSequencerStep (2, 3).velocity, 64);
            drag (cell (4, 0), cell (4, 2).translated (0.0f, 30.0f));
            expectEquals (rig.proc.getSequencerStep (4, 1).velocity, rig.proc.getSequencerStep (4, 0).velocity);
            expect (rig.proc.getSequencerStep (4, 0).velocity < 127);

            grid.setEditMode (SequencerGridComponent::EditMode::chance);
            drag (cell (2, 3), cell (2, 3).translated (0.0f, 25.0f));
            expectEquals (rig.proc.getSequencerStep (2, 3).chance, 75);

            grid.setEditMode (SequencerGridComponent::EditMode::ratchet);
            drag (cell (2, 3), cell (2, 3));
            drag (cell (2, 3), cell (2, 3));
            expectEquals (rig.proc.getSequencerStep (2, 3).ratchet, 3);

            grid.setEditMode (SequencerGridComponent::EditMode::steps);
            drag (cell (2, 3), cell (2, 3));
            expect (! rig.proc.getSequencerStep (2, 3).on);
        }

        beginTest ("The internal clock starts on its first step");
        {
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStep (s, s, { true });
            std::vector<Hit> hits;
            for (juce::int64 at = 0; at < 96000; at += 333)
            {
                PadEventList list;
                seq.processInternal (133.0, 333, sr, list);
                for (auto& e : list)
                    hits.push_back ({ at + e.sample, e.pad });
            }
            for (size_t k = 0; k < hits.size(); ++k)
                expect (hits[k] == Hit { juce::roundToInt ((double) k * 0.25 * 60.0 / 133.0 * sr), (int) k % 16 });
        }
    }
};

static SequencerTests sequencerTests;
