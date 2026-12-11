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
    }
};

static PatternTests patternTests;
