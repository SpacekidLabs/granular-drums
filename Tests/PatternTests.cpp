#include "TestHelpers.h"

using namespace gdtest;

class PatternTests : public juce::UnitTest
{
public:
    PatternTests() : UnitTest ("Patterns") {}

    static int count (const Pattern& p, int firstPad, int lastPad)
    {
        int n = 0;
        for (int pad = firstPad; pad <= lastPad; ++pad)
            for (auto& s : p[(size_t) pad])
                n += s.on;
        return n;
    }

    void runTest() override
    {
        beginTest ("Random patterns play each role as that role");
        {
            juce::Random r (21);
            double hits[3] = {};
            int d = 0;
            for (float density : { 0.0f, 0.5f, 1.0f })
            {
                for (int k = 0; k < 400; ++k)
                {
                    const auto p = PatternTools::randomPattern (density, r);
                    bool kickOnOne = false, backbeat = true;
                    for (int pad = 0; pad < 4; ++pad)
                        kickOnOne = kickOnOne || p[(size_t) pad][0].on;
                    for (int step : { 4, 12 })
                    {
                        bool snare = false;
                        for (int pad = 4; pad < 8; ++pad)
                            snare = snare || (p[(size_t) pad][(size_t) step].on && p[(size_t) pad][(size_t) step].velocity > 90);
                        backbeat = backbeat && snare;
                    }
                    expect (kickOnOne && backbeat);
                    const int hats = count (p, 8, 11), kicks = count (p, 0, 3), snares = count (p, 4, 7);
                    expect (hats >= 3 && hats <= 18 && kicks >= 1 && kicks <= 11 && snares >= 2 && snares <= 9,
                            juce::String (kicks) + " kicks, " + juce::String (snares) + " snares, " + juce::String (hats) + " hats");
                    hits[d] += count (p, 0, 15) / 400.0;
                }
                logMessage ("density " + juce::String (density, 1) + ": " + juce::String (hits[d], 1) + " hits in a bar on average");
                ++d;
            }
            expect (hits[0] + 4.0 < hits[1] && hits[1] + 4.0 < hits[2]);
        }

        beginTest ("Undo returns the earlier pattern exactly");
        {
            Rig rig;
            Pattern mine;
            juce::Random r (3);
            for (auto& row : mine)
                for (auto& step : row)
                {
                    step = { r.nextBool(), 1 + r.nextInt (127), r.nextInt (101), 1 + r.nextInt (4) };
                    if (r.nextInt (3) == 0)
                        step.locks[StepLock::pitch] = r.nextFloat();
                }
            rig.proc.setPattern (mine);
            expect (! rig.proc.canUndo());
            rig.proc.randomizePattern();
            const auto first = rig.proc.getPattern();
            expect (! (first == mine));
            rig.proc.randomizePattern();
            rig.proc.clearPattern();
            rig.proc.undo();
            rig.proc.undo();
            expect (rig.proc.getPattern() == first);
            rig.proc.undo();
            expect (rig.proc.getPattern() == mine);
            expect (! rig.proc.canUndo());
        }

        beginTest ("The MIDI plays the same, velocities included");
        {
            const double sr = 48000.0;
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, sr, 0.05, 2), sr));
            rig.set ("variation", 0.0f);
            rig.proc.setSequencerBpm (125.0);
            juce::Random r (5);
            auto pattern = PatternTools::randomPattern (1.0f, r);
            pattern[14][5] = { true, 37, 100, 4 };
            rig.proc.setPattern (pattern);
            rig.proc.setSequencerPlaying (true);

            const int bar = juce::roundToInt (4.0 * 60.0 / 125.0 * sr);
            rig.proc.prepareToPlay (sr, 512);
            const auto fromSequencer = rig.render (bar - 64);

            const auto file = rig.proc.exportMidi (tempDir());
            expect (file.existsAsFile());
            juce::FileInputStream stream (file);
            juce::MidiFile midi;
            expect (midi.readFrom (stream));
            expectEquals (midi.getNumTracks(), 1);
            midi.convertTimestampTicksToSeconds();

            std::vector<MidiHit> events;
            for (auto* e : *midi.getTrack (0))
                if (e->message.isNoteOnOrOff())
                    events.push_back ({ juce::roundToInt (e->message.getTimeStamp() * sr), e->message });

            rig.proc.setSequencerPlaying (false);
            rig.proc.prepareToPlay (sr, 512);
            const auto fromMidi = rig.render (bar - 64, events);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bar - 64; ++i)
                    worst = juce::jmax (worst, std::abs (fromMidi.getSample (ch, i) - fromSequencer.getSample (ch, i)));
            logMessage ("largest difference between the MIDI and the sequencer: " + juce::String (worst, 6));
            expect (worst < 1.0e-6f && fromMidi.getMagnitude (0, bar - 64) > 0.1f);

            Pattern chances;
            chances[0][0] = { true, 100, 20, 1 };
            chances[0][4] = { true, 101, 70, 1 };
            const auto sparse = PatternTools::toMidi (chances, 120.0);
            int notes = 0;
            for (auto* e : *sparse.getTrack (0))
                notes += e->message.isNoteOn();
            expectEquals (notes, 1);
        }

        beginTest ("The WAVs carry each pad's sound with its whole tail, through Drive and Level, named by role");
        {
            const double sr = 48000.0;
            Rig rig (sr, 512);
            rig.proc.setMasterBypassForTests (false); // as the plug-in plays: Mackity is always on
            expect (rig.load (hitLoop (24, 0.4, sr, 0.05, 2), sr));
            rig.set ("decay2", 1.5f);
            rig.set ("distortionDrive", 0.6f);
            rig.set ("distortionOutput", 0.7f);
            auto folder = tempDir().getChildFile ("kit");
            folder.deleteRecursively();
            const auto files = rig.proc.exportWavs (folder);
            expectEquals (files.size(), 16);
            expectEquals (files[0].getFileName(), juce::String ("01 kick.wav"));
            expectEquals (files[4].getFileName(), juce::String ("05 snare.wav"));
            expectEquals (files[11].getFileName(), juce::String ("12 hat.wav"));
            expectEquals (files[12].getFileName(), juce::String ("13 tom.wav"));

            juce::WavAudioFormat wav;
            for (int pad = 0; pad < files.size(); ++pad)
            {
                std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (files[pad]), true));
                expect (reader != nullptr && reader->usesFloatingPointData && reader->numChannels == 2 && juce::exactlyEqual (reader->sampleRate, sr));
                Buffer audio (2, (int) reader->lengthInSamples);
                reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);

                // What the plugin plays, and nothing after the file's end
                rig.proc.prepareToPlay (sr, 512);
                const auto played = rig.render (audio.getNumSamples() + 24000, { Rig::on (pad) });
                float worst = 0.0f;
                for (int i = 0; i < audio.getNumSamples(); ++i)
                    worst = juce::jmax (worst, std::abs (audio.getSample (0, i) - played.getSample (0, i)));
                // Mackity's loudness match lifts the voice's last whisper a little: within -80 dB
                expect (worst < 1.0e-4f, "pad " + juce::String (pad + 1) + ": " + juce::String (worst));
                const float rest = played.getMagnitude (audio.getNumSamples(), 24000);
                expect (rest < 1.0e-4f, "pad " + juce::String (pad + 1) + " has more tail: " + juce::String (rest));
            }
        }

        beginTest ("The Loop is four bars that loop without a seam, as the plug-in plays the pattern");
        {
            const double sr = 48000.0;
            Rig rig (sr, 512);
            rig.proc.setMasterBypassForTests (false); // as the plug-in plays: Mackity is always on
            expect (rig.load (hitLoop (24, 0.4, sr, 0.05, 2), sr));
            rig.set ("variation", 0.0f); // so the plug-in plays every bar the same, to compare
            rig.set ("distortionDrive", 0.6f);
            rig.set ("distortionOutput", 0.7f);
            rig.set ("decay3", 1.8f); // a tail longer than the bar, to wrap round
            rig.proc.setSequencerBpm (120.0);
            for (int pad = 0; pad < 6; ++pad)
                for (int step = pad % 3; step < numSteps; step += 3 + pad % 2)
                {
                    Step s;
                    s.on = true;
                    s.velocity = 60 + 10 * pad;
                    s.ratchet = step == 6 ? 3 : 1;
                    rig.proc.setSequencerStep (pad, step, s);
                }

            const auto started = juce::Time::getMillisecondCounterHiRes();
            const auto loop = rig.proc.renderLoop();
            logMessage ("loop render took " + juce::String (juce::Time::getMillisecondCounterHiRes() - started, 0) + " ms");
            const int bar = 4 * 96000; // four bars of 16 steps at 120 BPM, 48 kHz
            expectEquals (loop.getNumSamples(), bar);
            expect (loop.getMagnitude (0, bar) > 0.05f);

            // One more pass sounds the same: played round and round, it has no seam
            const auto again = rig.proc.renderLoop (1);
            float seam = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bar; ++i)
                    seam = juce::jmax (seam, std::abs (loop.getSample (ch, i) - again.getSample (ch, i)));
            expect (seam < 1.0e-4f, "next pass differs by " + juce::String (seam));

            // And it is what the plug-in plays, four bars after four bars, once the tails have come round
            rig.proc.prepareToPlay (sr, 512);
            rig.proc.setSequencerPlaying (true);
            const auto played = rig.render (bar * 3);
            float worst = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bar; ++i)
                    worst = juce::jmax (worst, std::abs (loop.getSample (ch, i) - played.getSample (ch, bar * 2 + i)));
            expect (worst < 1.0e-3f, "bars 9-12 differ from the loop by " + juce::String (worst));

            // With Variation, each hit differs from the last, but every pass of the loop is the same
            rig.set ("variation", 0.9f);
            const auto varied = rig.proc.renderLoop(), variedAgain = rig.proc.renderLoop (1);
            float variedSeam = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bar; ++i)
                    variedSeam = juce::jmax (variedSeam, std::abs (varied.getSample (ch, i) - variedAgain.getSample (ch, i)));
            expect (variedSeam < 1.0e-4f, "with Variation the next pass differs by " + juce::String (variedSeam));

            // A step with a chance is rolled for each of the four bars, so the bars can differ;
            // every pass of the loop still plays the same
            rig.set ("variation", 0.0f);
            for (int step = 0; step < numSteps; step += 2)
            {
                Step s;
                s.on = true;
                s.chance = 50;
                rig.proc.setSequencerStep (7, step, s);
            }
            const auto chancy = rig.proc.renderLoop(), chancyAgain = rig.proc.renderLoop (1);
            float chancySeam = 0.0f, barsDiffer = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < bar; ++i)
                    chancySeam = juce::jmax (chancySeam, std::abs (chancy.getSample (ch, i) - chancyAgain.getSample (ch, i)));
            for (int i = 0; i < bar / 4; ++i)
                for (int b = 1; b < 4; ++b)
                    barsDiffer = juce::jmax (barsDiffer, std::abs (chancy.getSample (0, i) - chancy.getSample (0, b * bar / 4 + i)));
            expect (chancySeam < 1.0e-4f, "with chances the next pass differs by " + juce::String (chancySeam));
            expect (barsDiffer > 0.01f, "the four bars roll their chances apart");

            const auto file = rig.proc.exportLoop (tempDir().getChildFile ("loop"));
            expectEquals (file.getFileName(), juce::String ("Granular Drums loop 120 BPM 4 bars.wav"));
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (file), true));
            expect (reader != nullptr && reader->usesFloatingPointData && reader->numChannels == 2 && reader->lengthInSamples == bar);
        }

        beginTest ("The Loop of a random kit, sound and pattern is not silent");
        {
            const double sr = 48000.0;
            Rig rig (sr, 512);
            rig.proc.setMasterBypassForTests (false);
            rig.proc.randomizeKitAndSound();
            pumpMessages (4000);
            rig.proc.randomizePattern();
            int hits = 0;
            for (int pad = 0; pad < numPads; ++pad)
                for (int step = 0; step < numSteps; ++step)
                    hits += rig.proc.getSequencerStep (pad, step).on ? 1 : 0;
            for (auto [drive, level] : { std::pair { 0.2f, 0.8f }, { 0.0f, 0.8f }, { 1.0f, 1.0f } })
            {
                rig.set ("distortionDrive", drive);
                rig.set ("distortionOutput", level);
                PlayHead head;
                head.info.setBpm (120.0);
                head.info.setIsPlaying (false);
                rig.proc.setPlayHead (&head);
                rig.proc.setSequencerPlaying (true);
                rig.render (48000);
                const auto l = rig.proc.renderLoop();
                logMessage ("drive " + juce::String (drive) + " synced " + juce::String ((int) rig.proc.isSyncedToHost()) + ": peak " + juce::String (l.getMagnitude (0, l.getNumSamples())));
                rig.proc.setPlayHead (nullptr);
            }
            const auto loop = rig.proc.renderLoop();
            logMessage ("hits " + juce::String (hits) + ", loop peak " + juce::String (loop.getMagnitude (0, loop.getNumSamples())));
            expect (hits > 0);
            expect (loop.getMagnitude (0, loop.getNumSamples()) > 0.05f, "the loop is silent");
        }

        beginTest ("Random with the pattern: they change together when the sound arrives, and one Undo brings all back");
        {
            for (bool too : { true, false })
            {
                Rig rig (48000.0, 512);
                rig.proc.randomizePattern();
                rig.render (512);
                const auto pattern = rig.proc.getPattern();
                const auto sound = rig.proc.getSample();
                const auto region = rig.proc.getPadRegion (3).sampleIndex;
                std::array<float, 2> knobs { rig.get ("pitch3"), rig.get ("decay3") };
                rig.proc.randomizeKitAndSound (too);
                expect (rig.proc.getPattern() == pattern, "not before the sound is there");
                for (int i = 0; i < 100 && rig.proc.getSample() == sound; ++i)
                    pumpMessages (50);
                expect (rig.proc.getSample() != sound);
                expect ((rig.proc.getPattern() == pattern) != too);
                int hits = 0;
                for (const auto& row : rig.proc.getPattern())
                    for (const auto& step : row)
                        hits += step.on ? 1 : 0;
                expect (hits > 0);
                rig.proc.undo();
                expect (rig.proc.getPattern() == pattern && rig.proc.getSample() == sound);
                expectEquals (rig.proc.getPadRegion (3).sampleIndex, region);
                expectWithinAbsoluteError (rig.get ("pitch3"), knobs[0], 0.001f);
                expectWithinAbsoluteError (rig.get ("decay3"), knobs[1], 0.001f);

                // Undone while it still loads: nothing changes any more
                rig.proc.randomizeKitAndSound (too);
                rig.proc.undo();
                pumpMessages (1500);
                expect (rig.proc.getPattern() == pattern && rig.proc.getSample() == sound);
            }
        }

        beginTest ("A row's dice always gives that pad hits, and new ones");
        {
            Rig rig (48000.0, 512);
            for (float density : { 0.0f, 0.5f, 1.0f })
            {
                rig.proc.setPatternDensity (density);
                int empty = 0, unchanged = 0;
                for (int pad = 0; pad < numPads; ++pad)
                    for (int roll = 0; roll < 20; ++roll)
                    {
                        juce::String before, after;
                        for (int step = 0; step < numSteps; ++step)
                            before << (rig.proc.getSequencerStep (pad, step).on ? "x" : ".");
                        rig.proc.randomizeRow (pad);
                        for (int step = 0; step < numSteps; ++step)
                            after << (rig.proc.getSequencerStep (pad, step).on ? "x" : ".");
                        empty += after.containsChar ('x') ? 0 : 1;
                        unchanged += before == after ? 1 : 0;
                    }
                logMessage ("density " + juce::String (density, 1) + ": " + juce::String (empty) + " empty, " + juce::String (unchanged) + " unchanged of 320");
                expectEquals (empty, 0);
                expectEquals (unchanged, 0);
            }
        }
    }
};

static PatternTests patternTests;
