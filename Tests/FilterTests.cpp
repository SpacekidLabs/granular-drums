#include "TestHelpers.h"

using namespace gdtest;

class FilterTests : public juce::UnitTest
{
public:
    FilterTests() : UnitTest ("Filter and drive") {}

    static float weighted (Buffer b, double sr)
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::IIRFilter f;
            f.setCoefficients (juce::IIRCoefficients::makeHighShelf (sr, 1681.97, 0.7072, juce::Decibels::decibelsToGain (4.0f)));
            f.processSamples (b.getWritePointer (ch), b.getNumSamples());
            f.setCoefficients (juce::IIRCoefficients::makeHighPass (sr, 38.13, 0.5003));
            f.reset();
            f.processSamples (b.getWritePointer (ch), b.getNumSamples());
        }
        return db (b.getRMSLevel (0, 0, b.getNumSamples()));
    }

    void runTest() override
    {
        beginTest ("The whole cutoff range is stable at every sample rate");
        for (double sr : { 22050.0, 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
        {
            const auto file = noise (0.5, 48000.0, 0.8f);
            juce::Random r (9);
            PadEngine engine;
            engine.prepare (sr);
            KitSettings kit;
            for (int p = 0; p < 16; ++p)
                engine.setPadSound (p, new PadSound (file, 48000.0, 0, 24000, 5 + p, p));

            float loudest = 0.0f;
            bool finite = true;
            auto run = [&] (int pad, float cutoff, float resonance, bool jump)
            {
                engine.prepare (sr);
                auto& s = kit[(size_t) pad];
                s.decay = 0.3f;
                const int total = (int) (sr * 0.3);
                for (int pos = 0; pos < total; pos += 128)
                {
                    s.cutoff = jump ? 20.0f * std::pow (1000.0f, r.nextFloat()) : cutoff;
                    s.resonance = jump ? 0.3f + 5.7f * r.nextFloat() : resonance;
                    PadEventList events;
                    if (pos == 0)
                        events.add ({ 0, pad, 1.0f });
                    Buffer block (2, 128);
                    block.clear();
                    engine.process (block, events, kit);
                    for (int i = 0; i < 128; ++i)
                    {
                        finite = finite && std::isfinite (block.getSample (0, i));
                        loudest = juce::jmax (loudest, std::abs (block.getSample (0, i)));
                    }
                }
            };
            for (int pad : { 0, 4, 8, 14 })
            {
                for (float cutoff : { 20.0f, 100.0f, 1000.0f, 8000.0f, 15000.0f, 20000.0f })
                    for (float resonance : { 0.3f, 0.71f, 6.0f })
                        run (pad, cutoff, resonance, false);
                run (pad, 0.0f, 0.0f, true);
            }
            logMessage (juce::String (sr) + " Hz: loudest sample " + juce::String (loudest, 2));
            expect (finite && loudest < 60.0f);
        }

        beginTest ("Moving the cutoff doesn't click");
        {
            const double sr = 48000.0;
            const auto file = sine (200.0, 0.5, sr, 0.8f);
            auto play = [&] (bool move)
            {
                PadEngine engine;
                engine.prepare (sr);
                engine.setPadSound (14, new PadSound (file, sr, 0, 24000, 5, 14));
                KitSettings kit;
                auto& s = kit[14];
                s.variation = 0.0f;
                s.directToGrains = 0.0f;
                s.decay = 1.0f;
                s.cutoff = 5000.0f;
                Buffer out (2, 19200);
                out.clear();
                for (int pos = 0; pos < 19200; pos += 64)
                {
                    if (move)
                        s.cutoff = (pos / 64) % 8 < 4 ? 800.0f : 5000.0f;
                    PadEventList events;
                    if (pos == 0)
                        events.add ({ 0, 14, 1.0f });
                    Buffer view (out.getArrayOfWritePointers(), 2, pos, 64);
                    engine.process (view, events, kit);
                }
                float worst = -200.0f;
                for (int at = 2000; at + 1024 < 12000; at += 256)
                    worst = juce::jmax (worst, db ((float) std::sqrt (Spectrum (out, at, 10, sr).band (8000.0, 24000.0))));
                return worst;
            };
            const float still = play (false), moving = play (true);
            logMessage ("above 8 kHz: " + juce::String (still, 1) + " dB still, " + juce::String (moving, 1) + " dB while it jumps");
            expect (moving < -35.0f);
        }

        beginTest ("Drive is level-matched");
        {
            const double sr = 48000.0;
            for (auto& [name, file] : { std::make_pair (juce::String ("noise"), noise (4.0, sr)), std::make_pair (juce::String ("hits"), hitLoop (16, 0.25, sr)),
                                        std::make_pair (juce::String ("tone"), sine (330.0, 4.0, sr)) })
            {
                Rig rig;
                expect (rig.load (file, sr));
                rig.set ("variation", 0.0f);
                for (int pad : { 0, 5, 8, 14 })
                {
                    juce::String line (name + ", " + roleName (pad) + ":");
                    const juce::String id = "drive" + juce::String (pad);
                    // Many sounds, as the region and the grains decide how peaky a hit is
                    constexpr int numSounds = 100;
                    for (float drive : { 0.05f, 0.2f, 0.5f, 0.8f, 1.0f })
                    {
                        std::vector<float> differences;
                        rig.proc.setRandomSeed (100);
                        for (int k = 0; k < numSounds; ++k)
                        {
                            rig.proc.randomizePad (pad);
                            rig.set ("pitch" + juce::String (pad), 0.0f);
                            rig.set (id, 0.0f);
                            rig.proc.prepareToPlay (sr, 512);
                            const float clean = weighted (rig.render (12000, { Rig::on (pad) }), sr);
                            rig.set (id, drive);
                            rig.proc.prepareToPlay (sr, 512);
                            differences.push_back (std::abs (weighted (rig.render (12000, { Rig::on (pad) }), sr) - clean));
                        }
                        std::sort (differences.begin(), differences.end());
                        line << " " << juce::String (differences[numSounds / 2], 1) << "/" << juce::String (differences.back(), 1);
                        expect (differences.back() < 1.5f, name + " " + roleName (pad) + " at " + juce::String (drive) + ": " + juce::String (differences.back(), 2) + " dB");
                    }
                    logMessage (line + " dB at drive 0.05 to 1, typical/worst of 100 sounds");
                }
            }
        }

        beginTest ("Drive adds harmonics, and none at 0");
        {
            PadDrive d;
            auto harmonics = [&d] (float drive)
            {
                Buffer b (1, 16384);
                d.start (drive, 48000.0);
                for (int i = 0; i < b.getNumSamples(); ++i)
                {
                    const double x = 0.4 * std::sin (juce::MathConstants<double>::twoPi * 250.0 * i / 48000.0);
                    double out[2] = { x, x };
                    d.process (&out, 1, drive);
                    b.setSample (0, i, (float) out[0]);
                }
                Spectrum s (b, 8192, 13, 48000.0);
                return s.band (600.0, 5000.0) / s.band (200.0, 300.0);
            };
            expect (harmonics (0.0f) < 1.0e-8);
            expect (harmonics (0.5f) > 0.001);
            expect (harmonics (1.0f) > harmonics (0.5f));
        }
    }
};

static FilterTests filterTests;
