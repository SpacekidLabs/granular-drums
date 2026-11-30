#include "TestHelpers.h"

using namespace gdtest;

class HitTests : public juce::UnitTest
{
public:
    HitTests() : UnitTest ("Hits") {}

    void runTest() override
    {
        beginTest ("A hit plays to its end whatever the note length");
        {
            Rig rig (48000.0, 512);
            expect (rig.load (noise (3.0, 48000.0), 48000.0));
            auto cut = rig.render (96000, { Rig::on (5), Rig::off (5, 600) });
            logMessage ("rms 20-120 ms after the note-off: " + juce::String (db (rms (cut, 1560, 4800)), 1) + " dB, step at the cut "
                        + juce::String (maxStep (cut, 598, 604), 3) + ", before it " + juce::String (maxStep (cut, 300, 598), 3));
            expect (db (rms (cut, 1560, 4800)) > -50.0f);
        }

        beginTest ("Retrigger and voice stealing don't click");
        {
            // A tone far below the measured band: whatever is above it is a click
            Rig rig (48000.0, 512);
            expect (rig.load (sine (100.0, 3.0, 48000.0), 48000.0));
            rig.set ("globalPitchSweepDepth", 0.0f);
            rig.set ("globalDecay", 4.0f);
            rig.set ("decay0", 1.0f);

            auto click = [] (const Buffer& b, int at) { return db ((float) std::sqrt (Spectrum (b, at - 512, 10, 48000.0).band (8000.0, 24000.0))); };

            // What a hit cut without a fade measures
            float hardCut = -200.0f;
            for (int at = 3000; at < 4000; at += 100)
            {
                auto cut = rig.render (12000, { Rig::on (0) });
                cut.clear (at, 12000 - at);
                hardCut = juce::jmax (hardCut, click (cut, at));
            }

            // and what hits measure on their own, at their start and while they ring
            float own = -200.0f;
            for (int k = 0; k < 40; ++k)
            {
                auto single = rig.render (12000, { Rig::on (0, 600) });
                for (int at = 600; at < 9000; at += 256)
                    own = juce::jmax (own, click (single, at));
            }

            std::vector<MidiHit> all;
            for (int p = 0; p < 16; ++p)
                all.push_back (Rig::on (p, 600));
            float allPads = -200.0f;
            for (int k = 0; k < 20; ++k)
            {
                auto together = rig.render (12000, all);
                for (int at = 600; at < 9000; at += 256)
                    allPads = juce::jmax (allPads, click (together, at));
            }

            float worst = -200.0f, worstStolen = -200.0f;
            for (int at = 3000; at < 9000; at += 137)
            {
                rig.proc.prepareToPlay (48000.0, 512);
                auto twice = rig.render (12000, { Rig::on (0), Rig::on (0, at) });
                worst = juce::jmax (worst, click (twice, at));

                // More hits within one fade than there are voices
                rig.proc.prepareToPlay (48000.0, 512);
                std::vector<MidiHit> many { Rig::on (0) };
                for (int k = 0; k < 6; ++k)
                    for (int p = 0; p < 16; ++p)
                        many.push_back (Rig::on (p, at + 33 * k));
                worstStolen = juce::jmax (worstStolen, click (rig.render (12000, many), at));
            }
            logMessage ("energy above 8 kHz: hard cut " + juce::String (hardCut, 1) + " dB, single hits " + juce::String (own, 1) + " dB, retrigger " + juce::String (worst, 1)
                        + " dB; all pads " + juce::String (allPads, 1) + " dB, stolen voices " + juce::String (worstStolen, 1) + " dB");
            expect (worst < own + 3.0f);
            expect (worstStolen < allPads + 10.0f && worstStolen < hardCut - 6.0f);
        }

        beginTest ("The tail is declared");
        {
            Rig rig;
            logMessage ("tail " + juce::String (rig.proc.getTailLengthSeconds(), 2) + " s");
            expect (rig.proc.getTailLengthSeconds() > 0.1);
        }
    }
};

static HitTests hitTests;
