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
            const auto tone = sine (100.0, 0.5, 48000.0);
            auto play = [&tone] (const std::vector<MidiHit>& hits)
            {
                PadEngine engine;
                engine.prepare (48000.0);
                KitSettings kit;
                for (int p = 0; p < 16; ++p)
                {
                    engine.setPadSound (p, new PadSound (tone, 48000.0, 0, 24000, 100 + p, "motion"));
                    kit[(size_t) p].decay = 2.0f;
                    kit[(size_t) p].pitchSweepDepth = 0.0f;
                }
                PadEventList events;
                for (auto& h : hits)
                    events.add ({ h.sample, h.message.getNoteNumber() - 36, 1.0f });
                Buffer out (2, 12000);
                out.clear();
                engine.process (out, events, kit);
                return out;
            };

            auto click = [] (const Buffer& b, int at) { return db ((float) std::sqrt (Spectrum (b, at - 512, 10, 48000.0).band (8000.0, 24000.0))); };

            // What a hit cut without a fade measures
            float hardCut = -200.0f;
            for (int at = 3000; at < 4000; at += 100)
            {
                auto cut = play ({ Rig::on (0) });
                cut.clear (at, 12000 - at);
                hardCut = juce::jmax (hardCut, click (cut, at));
            }

            // and what hits measure on their own, at their start and while they ring
            float own = -200.0f;
            for (int k = 0; k < 40; ++k)
            {
                auto single = play ({ Rig::on (0, 600) });
                for (int at = 600; at < 9000; at += 256)
                    own = juce::jmax (own, click (single, at));
            }

            std::vector<MidiHit> all;
            for (int p = 0; p < 16; ++p)
                all.push_back (Rig::on (p, 600));
            float allPads = -200.0f;
            for (int k = 0; k < 20; ++k)
            {
                auto together = play (all);
                for (int at = 600; at < 9000; at += 256)
                    allPads = juce::jmax (allPads, click (together, at));
            }

            float worst = -200.0f, worstStolen = -200.0f;
            for (int at = 3000; at < 9000; at += 137)
            {
                auto twice = play ({ Rig::on (0), Rig::on (0, at) });
                worst = juce::jmax (worst, click (twice, at));

                // More hits within one fade than there are voices
                std::vector<MidiHit> many { Rig::on (0) };
                for (int k = 0; k < 6; ++k)
                    for (int p = 0; p < 16; ++p)
                        many.push_back (Rig::on (p, at + 33 * k));
                worstStolen = juce::jmax (worstStolen, click (play (many), at));
            }
            logMessage ("energy above 8 kHz: hard cut " + juce::String (hardCut, 1) + " dB, single hits " + juce::String (own, 1) + " dB, retrigger " + juce::String (worst, 1)
                        + " dB; all pads " + juce::String (allPads, 1) + " dB, stolen voices " + juce::String (worstStolen, 1) + " dB");
            expect (worst < own + 3.0f);
            expect (worstStolen < allPads + 10.0f && worstStolen < hardCut);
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

class RateTests : public juce::UnitTest
{
public:
    RateTests() : UnitTest ("File and host rate") {}

    static Buffer play (double fileRate, double hostRate, float decay)
    {
        auto file = sine (440.0, 1.0, fileRate);
        Rig rig (hostRate, 512);
        PadEngine engine;
        engine.prepare (hostRate);
        engine.setPadSound (0, new PadSound (file, fileRate, 0, juce::roundToInt (fileRate * 0.5), 1234, "motion"));
        PadEventList events;
        events.add ({ 0, 0, 0.7f });
        KitSettings kit;
        kit[0].pitchSweepDepth = kit[0].drift = kit[0].grainPitchJitter = kit[0].panJitter = 0.0f;
        kit[0].decay = decay;
        Buffer out (2, juce::roundToInt (hostRate));
        out.clear();
        engine.process (out, events, kit);
        return out;
    }

    void runTest() override
    {
        beginTest ("Same pitch and length whatever the file's and the host's rate");
        double reference = 0.0, referenceLength = 0.0;
        for (double host : { 48000.0, 44100.0, 96000.0 })
            for (double file : { 44100.0, 48000.0, 96000.0 })
            {
                auto out = play (file, host, 0.6f);
                const double f = Spectrum (out, juce::roundToInt (host * 0.06), host > 90000.0 ? 14 : 13, host).peakFrequency();
                int last = out.getNumSamples();
                while (last > 0 && std::abs (out.getSample (0, last - 1)) < 1.0e-4f)
                    --last;
                const double length = last / host;
                if (reference == 0.0)
                {
                    reference = f;
                    referenceLength = length;
                }
                const double semitones = std::log2 (f / reference) * 12.0;
                logMessage (juce::String (file) + " Hz file in a " + juce::String (host) + " Hz host: " + juce::String (semitones, 3)
                            + " semitones off, sounds for " + juce::String (length, 3) + " s");
                expect (std::abs (semitones) < 0.1);
                expect (std::abs (length - referenceLength) < 0.03);
            }

        beginTest ("Slices are the same length in seconds");
        for (double file : { 44100.0, 48000.0, 96000.0 })
        {
            Rig rig (48000.0, 512);
            expect (rig.load (noise (3.0, file), file));
            for (int p = 0; p < 16; ++p)
                expectWithinAbsoluteError (rig.proc.getPadEngine().getPadSound (p)->audio.getNumSamples() / file, 0.5, 0.001);
        }
    }
};

static RateTests rateTests;

class VelocityTests : public juce::UnitTest
{
public:
    VelocityTests() : UnitTest ("Velocity") {}

    void runTest() override
    {
        beginTest ("Softer hits are softer");
        const auto file = noise (0.5, 48000.0);
        auto level = [&file] (float velocity)
        {
            PadEngine engine;
            engine.prepare (48000.0);
            engine.setPadSound (4, new PadSound (file, 48000.0, 0, 24000, 5, "grit"));
            PadEventList events;
            events.add ({ 0, 4, velocity });
            Buffer out (2, 4800);
            out.clear();
            engine.process (out, events, {});
            return db (rms (out, 0, 384));
        };
        const float full = level (1.0f);
        for (float v : { 1.0f, 0.75f, 0.5f, 0.25f, 0.1f })
            logMessage ("velocity " + juce::String (v, 2) + ": " + juce::String (level (v) - full, 1) + " dB");
        expect (level (0.5f) < full - 6.0f);
        expect (level (0.1f) < level (0.5f) - 10.0f);
        expect (level (0.75f) < full - 2.0f);
    }
};

static VelocityTests velocityTests;
