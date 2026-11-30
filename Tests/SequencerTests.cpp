#include "TestHelpers.h"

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
                    seq.setStepOn (s, s, true);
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
                seq.setStepOn (s, s, true);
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
            rig.proc.setSequencerStep (5, 2, true);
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
                seq.setStepOn (s, s, true);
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
                seq.setStepOn (s, s, true);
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
                        seq.setStepOn (s, s, true);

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
                seq.setStepOn (s, s, true);
            auto hits = run (seq, blocksOf (500, 96000), [] (juce::int64 at) { return linear (at % 12000); });
            expectEquals ((int) hits.size(), 16);
        }

        beginTest ("The internal clock starts on its first step");
        {
            StepSequencer seq;
            for (int s = 0; s < 16; ++s)
                seq.setStepOn (s, s, true);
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
