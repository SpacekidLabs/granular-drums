#include "TestHelpers.h"

using namespace gdtest;

// 0.4.0: kit switches keep the pattern (#38), the random sound (#36), one undo (#39),
// mute, solo and row tools (#40), a lock for every knob (#41), sounds on disk (#37)
class PerformanceTests : public juce::UnitTest
{
public:
    PerformanceTests() : UnitTest ("Performance") {}

    static bool waitForSound (Rig& rig)
    {
        for (int i = 0; i < 10000 && rig.proc.isAnalyzing(); ++i)
            pumpMessages (2);
        pumpMessages (30);
        return ! rig.proc.isAnalyzing() && rig.proc.getSample() != nullptr;
    }

    static float peakOf (const Buffer& b) { return b.getMagnitude (0, b.getNumSamples()); }

    void runTest() override
    {
        const auto kits = GranularDrumsProcessor::getKits();

        beginTest ("The factory sounds are files, found in the repository in a dev build");
        {
            const auto folder = GranularDrumsProcessor::getFactorySoundFolder();
            expect (folder.isDirectory());
            expectEquals (GranularDrumsProcessor::getFactorySounds().size(), 40);
           #if JUCE_MAC
            expect (GranularDrumsProcessor::getSharedSoundFolder().getFullPathName() == "/Library/Application Support/SpaceKidLabs/Granular Drums/Sounds");
           #endif
        }

        beginTest ("Switching kits keeps the pattern, the mutes and the solos");
        {
            Rig rig (48000.0, 512);
            expect (rig.proc.loadKit (kits[0]).isEmpty());
            Pattern groove;
            for (int pad = 0; pad < numPads; pad += 3)
                groove[(size_t) pad][(size_t) pad].on = true;
            rig.proc.setPattern (groove);
            rig.proc.setPadMuted (3, true);
            rig.proc.setPadSoloed (9, true);
            rig.proc.setSequencerBpm (133.0);

            expect (rig.proc.loadKit (kits[1]).isEmpty());
            expectEquals (rig.proc.getKitName(), kits[1].name);
            expect (rig.proc.getPattern() == groove, "the groove stays");
            expectEquals (rig.proc.getSequencerBpm(), 133.0);
            expect (rig.proc.isPadMuted (3) && rig.proc.isPadSoloed (9));
            expect (! rig.proc.canUndo(), "a kit switch is not a roll");

            expect (rig.proc.loadKit (kits[1], true).isEmpty());
            expect (! (rig.proc.getPattern() == groove), "with its pattern, the kit's own");
            rig.proc.undo();
            expect (rig.proc.getPattern() == groove, "and that can be undone");
        }

        beginTest ("Undo puts back pads, their pitch, rows and patterns, newest first");
        {
            Rig rig (48000.0, 512);
            expect (rig.load (hitLoop (16, 0.25, 48000.0), 48000.0));
            rig.proc.randomizePattern();
            const auto pattern = rig.proc.getPattern();
            std::array<RegionMarker, numPads> regions;
            std::array<float, numPads> pitches;
            for (int i = 0; i < numPads; ++i)
            {
                regions[(size_t) i] = rig.proc.getPadRegion (i);
                pitches[(size_t) i] = rig.get ("pitch" + juce::String (i));
            }
            const auto before = rig.proc.renderPad (2);

            rig.proc.randomizeAllPads();
            rig.proc.randomizePad (2);
            rig.proc.randomizeRow (5);
            rig.proc.clearRow (0);
            for (int step = 0; step < numSteps; ++step)
                expect (! rig.proc.getSequencerStep (0, step).on);
            for (int pad = 1; pad < numPads; ++pad)
                if (pad != 5)
                    expect (rig.proc.getPattern()[(size_t) pad] == pattern[(size_t) pad], "a row tool touches only its row");

            for (int i = 0; i < 4; ++i)
                rig.proc.undo();
            expect (rig.proc.getPattern() == pattern);
            bool same = true;
            for (int i = 0; i < numPads; ++i)
            {
                same = same && rig.proc.getPadRegion (i).sampleIndex == regions[(size_t) i].sampleIndex
                            && rig.proc.getPadRegion (i).lengthInSamples == regions[(size_t) i].lengthInSamples;
                expectWithinAbsoluteError (rig.get ("pitch" + juce::String (i)), pitches[(size_t) i], 0.01f);
            }
            expect (same, "the regions are back");
            const auto after = rig.proc.renderPad (2);
            expectEquals (after.getNumSamples(), before.getNumSamples());
            float worst = 0.0f;
            for (int s = 0; s < juce::jmin (after.getNumSamples(), before.getNumSamples()); ++s)
                worst = juce::jmax (worst, std::abs (after.getSample (0, s) - before.getSample (0, s)));
            expect (worst < 1.0e-6f, "the pad sounds the same again");

            rig.proc.undo(); // the pattern roll
            expect (! rig.proc.canUndo());
        }

        beginTest ("Randomise kit picks another factory sound and new pads; undo brings the old one back");
        {
            Rig rig (48000.0, 512);
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            const auto first = rig.proc.getSample();
            const auto groove = rig.proc.getPattern();
            rig.proc.setSequencerPlaying (true);

            juce::StringArray seen;
            for (int roll = 0; roll < 3; ++roll)
            {
                const auto before = rig.proc.getSample();
                rig.proc.randomizeKitAndSound();
                expect (waitForSound (rig));
                const auto now = rig.proc.getSample();
                expect (now != nullptr && now->name != before->name, "a different sound each time");
                expect (rig.proc.getKitName().startsWith ("Random: "));
                expect (rig.proc.getPattern() == groove, "the groove keeps playing");
                expect (rig.proc.isSequencerPlaying());
                for (int pad = 0; pad < numPads; ++pad)
                    expect (rig.proc.getPadRegion (pad).lengthInSamples > 0);
                seen.add (now->name);
            }

            for (int roll = 0; roll < 3; ++roll)
                rig.proc.undo();
            expect (rig.proc.getSample() == first, "undo goes back to the kit's sound");
            expectEquals (rig.proc.getKitName(), kits[0].name);
        }

        beginTest ("Mute and solo silence MIDI hits too, and are saved with the session");
        {
            Rig rig (48000.0, 512);
            rig.set ("variation", 0.0f);
            expect (rig.load (hitLoop (16, 0.25, 48000.0), 48000.0));
            auto hit = [&rig] (int pad)
            {
                rig.render (4 * 48000); // what played before rings out
                return peakOf (rig.render (9600, { Rig::on (pad) }));
            };

            const float open = hit (0);
            expect (open > 0.01f);
            rig.proc.setPadMuted (0, true);
            expect (hit (0) < 1.0e-6f, "muted");
            rig.proc.setPadMuted (0, false);
            rig.proc.setPadSoloed (4, true);
            expect (hit (0) < 1.0e-6f, "another pad is soloed");
            expect (hit (4) > 0.01f, "the soloed pad plays");
            rig.proc.setPadSoloed (0, true);
            expect (hit (0) > 0.01f, "two solos both play");
            rig.proc.setPadMuted (0, true);
            expect (hit (0) < 1.0e-6f, "mute wins over solo");

            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            Rig other (48000.0, 512);
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (other.proc.isPadMuted (0) && other.proc.isPadSoloed (0) && other.proc.isPadSoloed (4) && ! other.proc.isPadMuted (4));
            expect (! other.proc.isPadAudible (1) && ! other.proc.isPadAudible (0) && other.proc.isPadAudible (4));
        }

        beginTest ("A step can lock every knob; a level lock at -60 dB silences its hit");
        {
            Rig rig (48000.0, 512);
            rig.set ("variation", 0.0f);
            expect (rig.load (hitLoop (16, 0.25, 48000.0), 48000.0));
            for (int l = 0; l < numStepLocks; ++l)
                expect (rig.proc.getAPVTS().getParameter (stepLockParameter ((StepLock) l, 0)) != nullptr, stepLockName ((StepLock) l));

            auto playStep = [&rig] (StepLocks locks)
            {
                Pattern p;
                p[0][0].on = true;
                p[0][0].locks = locks;
                rig.proc.setPattern (p);
                rig.proc.setSequencerPlaying (true);
                const auto out = rig.render (12000);
                rig.proc.setSequencerPlaying (false);
                rig.render (48000); // let it ring out
                return out;
            };
            const float open = peakOf (playStep ({}));
            StepLocks quiet;
            quiet[StepLock::level] = silentLevelDb;
            expect (open > 0.01f);
            expect (peakOf (playStep (quiet)) < open * 0.01f);

            StepLocks left;
            left[StepLock::pan] = -1.0f;
            const auto panned = playStep (left);
            expect (panned.getMagnitude (1, 0, panned.getNumSamples()) < panned.getMagnitude (0, 0, panned.getNumSamples()) * 0.05f, "pan lock hard left");

            // A decay lock holds the pad's decay, and the macro still scales it
            StepLocks shortDecay;
            shortDecay[StepLock::decay] = 0.02f;
            const auto clipped = playStep (shortDecay), full = playStep ({});
            const int late = 6000;
            expect (clipped.getMagnitude (0, late, 4000) < full.getMagnitude (0, late, 4000) * 0.5f, "a short decay lock is shorter");
        }
    }
};

static PerformanceTests performanceTests;
