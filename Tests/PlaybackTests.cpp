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
                    engine.setPadSound (p, new PadSound (tone, 48000.0, 0, 24000, 100 + p, 12));
                    kit[(size_t) p].decay = 2.0f;
                    kit[(size_t) p].cutoff = 2500.0f;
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
            expect (worstStolen < allPads + 16.0f && worstStolen < hardCut);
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
        engine.setPadSound (0, new PadSound (file, fileRate, 0, juce::roundToInt (fileRate * 0.5), 1234, 14));
        PadEventList events;
        events.add ({ 0, 0, 0.7f });
        KitSettings kit;
        kit[0].pitchSweepDepth = kit[0].variation = 0.0f;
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
            expect (rig.load (hitLoop (20, 0.4, file), file));
            for (int p = 0; p < 16; ++p)
                if (rig.proc.getPadRegion (p).sampleIndex < 7.5 * file) // the file ends at 8.05 s
                    expectWithinAbsoluteError (rig.proc.getPadEngine().getPadSound (p)->audio().getNumSamples() / file, 0.5, 0.006);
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
            engine.setPadSound (4, new PadSound (file, 48000.0, 0, 24000, 5, 4));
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

class VariationTests : public juce::UnitTest
{
public:
    VariationTests() : UnitTest ("Variation") {}

    static float difference (const Buffer& a, int startA, const Buffer& b, int startB, int num)
    {
        float m = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < num; ++i)
                m = juce::jmax (m, std::abs (a.getSample (ch, startA + i) - b.getSample (ch, startB + i)));
        return m;
    }

    static Buffer twoHits (float variation, int pad)
    {
        Rig rig;
        rig.load (hitLoop (24, 0.4, 48000.0, 0.05, 2), 48000.0);
        rig.set ("grainReverse" + juce::String (pad), 0.5f);
        rig.set ("variation", variation);
        return rig.render (120000, { Rig::on (pad, 700), Rig::on (pad, 60123) });
    }

    void runTest() override
    {
        beginTest ("At 0 a pad repeats the same hit, sample for sample");
        for (int pad = 0; pad < 16; ++pad)
        {
            const auto out = twoHits (0.0f, pad);
            expect (difference (out, 700, out, 60123, 50000) == 0.0f, "pad " + juce::String (pad + 1));
        }

        beginTest ("More of it differs more");
        {
            float last = 0.0f;
            for (float v : { 0.0f, 0.1f, 0.5f, 1.0f })
            {
                float sum = 0.0f;
                for (int pad = 0; pad < 16; ++pad)
                {
                    const auto out = twoHits (v, pad);
                    sum += difference (out, 700, out, 60123, 20000) / (out.getMagnitude (700, 20000) + 1.0e-6f);
                }
                logMessage ("variation " + juce::String (v, 1) + ": largest difference " + juce::String (sum / 16.0f, 2) + " of the peak, on average");
                expect (v == 0.0f || sum > last * 0.9f);
                last = sum;
            }
        }

        beginTest ("Two offline renders from the same state are identical");
        {
            Rig first;
            expect (first.load (hitLoop (24, 0.4, 48000.0, 0.05, 2), 48000.0));
            first.set ("variation", 0.8f);
            first.proc.setMasterBypassForTests (false); // Mackity is always on in the plug-in
            for (int p = 0; p < 16; ++p)
                for (int s = 0; s < 16; ++s)
                    first.proc.setSequencerStep (p, s, { (p * 7 + s * 3) % 5 == 0 });
            first.proc.setSequencerPlaying (true);
            juce::MemoryBlock state;
            first.proc.getStateInformation (state);

            std::vector<Buffer> renders;
            for (int k = 0; k < 2; ++k)
            {
                Rig rig;
                rig.proc.setMasterBypassForTests (false);
                rig.proc.setStateInformation (state.getData(), (int) state.getSize());
                rig.proc.prepareToPlay (48000.0, 512);
                renders.push_back (rig.render (144000));
            }
            expect (renders[0].getMagnitude (0, 144000) > 0.05f);
            expect (difference (renders[0], 0, renders[1], 0, 144000) == 0.0f);

            // And again from the same instance, as a host bounces twice
            Rig rig;
            rig.proc.setMasterBypassForTests (false);
            rig.proc.setStateInformation (state.getData(), (int) state.getSize());
            for (int k = 0; k < 2; ++k)
            {
                rig.proc.prepareToPlay (48000.0, 512);
                expect (difference (renders[0], 0, rig.render (144000), 0, 144000) == 0.0f);
            }
        }

        beginTest ("Direct to Grains goes from the sample alone to grains alone");
        {
            const auto file = sine (1000.0, 0.5, 48000.0);
            auto play = [&file] (float d, float spray)
            {
                PadEngine engine;
                engine.prepare (48000.0);
                engine.setPadSound (4, new PadSound (file, 48000.0, 0, 24000, 5, 4));
                PadEventList events;
                events.add ({ 0, 4, 1.0f });
                KitSettings kit;
                kit[4].variation = 0.0f;
                kit[4].directToGrains = d;
                kit[4].grainSprayMs = spray;
                Buffer out (2, 9600);
                out.clear();
                engine.process (out, events, kit);
                return out;
            };
            expect (difference (play (0.0f, 0.0f), 0, play (0.0f, 40.0f), 0, 9600) == 0.0f, "no grains at 0");
            expect (difference (play (1.0f, 0.0f), 0, play (1.0f, 40.0f), 0, 9600) > 0.001f);
            expect (db (rms (play (0.0f, 0.0f), 0, 480)) > db (rms (play (1.0f, 0.0f), 0, 480)) - 30.0f);
        }
    }
};

static VariationTests variationTests;

class EnvelopeTests : public juce::UnitTest
{
public:
    EnvelopeTests() : UnitTest ("Envelope") {}

    static constexpr double sr = 48000.0;

    // Plays a steady tone through one pad, with its settings given block by block
    static Buffer play (std::function<void (PadSettings&, int)> change, int length = 48000, int pad = 14)
    {
        // The sample alone, so the level is the envelope
        static const auto tone = sine (400.0, 1.0, sr, 0.8f);
        PadEngine engine;
        engine.prepare (sr);
        engine.setPadSound (pad, new PadSound (tone, sr, 0, 48000, 5, pad));
        KitSettings kit;
        auto& s = kit[(size_t) pad];
        s.variation = 0.0f;
        s.directToGrains = 0.0f;
        s.pitchSweepDepth = 0.0f;
        Buffer out (2, length);
        out.clear();
        for (int pos = 0; pos < length; pos += 64)
        {
            change (s, pos);
            PadEventList events;
            if (pos == 0)
                events.add ({ 0, pad, 1.0f });
            const int n = juce::jmin (64, length - pos);
            Buffer view (out.getArrayOfWritePointers(), 2, pos, n);
            engine.process (view, events, kit);
        }
        return out;
    }

    void runTest() override
    {
        beginTest ("Short and long hits both keep their punch");
        for (float decay : { 0.05f, 0.2f, 0.8f, 3.0f })
        {
            const auto out = play ([decay] (PadSettings& s, int) { s.holdMs = 5.0f; s.decay = decay; });
            const float start = db (rms (out, 48, 288)), after = db (rms (out, 2640, 480));
            logMessage ("decay " + juce::String (decay, 2) + " s: " + juce::String (start, 1) + " dB in the first 6 ms, " + juce::String (after - start, 1) + " dB after 55 ms");
            expect (after < start - 5.0f);
            expect (std::abs (start - db (rms (play ([] (PadSettings& s, int) { s.holdMs = 5.0f; s.decay = 0.2f; }), 48, 288))) < 1.5f);
        }

        beginTest ("Attack and hold do what they say");
        {
            auto out = play ([] (PadSettings& s, int) { s.attackMs = 50.0f; s.holdMs = 100.0f; s.decay = 0.5f; });
            expect (db (rms (out, 0, 480)) < db (rms (out, 2880, 480)) - 15.0f);
            expect (std::abs (db (rms (out, 2880, 480)) - db (rms (out, 6000, 480))) < 0.2f);
            expect (db (rms (out, 12000, 480)) < db (rms (out, 6000, 480)) - 5.0f);
        }

        beginTest ("Moving the controls while it plays doesn't click");
        {
            auto click = [] (const Buffer& b)
            {
                float worst = -200.0f;
                for (int at = 4000; at + 1024 < 20000; at += 256)
                    worst = juce::jmax (worst, db ((float) std::sqrt (Spectrum (b, at, 10, sr).band (8000.0, 24000.0))));
                return worst;
            };
            const float still = click (play ([] (PadSettings& s, int) { s.attackMs = 120.0f; s.holdMs = 100.0f; s.decay = 0.4f; }));
            juce::Random r (5);
            float worst = -200.0f;
            for (int k = 0; k < 20; ++k)
                worst = juce::jmax (worst, click (play ([&r] (PadSettings& s, int)
                {
                    s.attackMs = r.nextBool() ? 120.0f : 20.0f;
                    s.holdMs = r.nextFloat() * 200.0f;
                    s.decay = 0.2f + r.nextFloat() * 2.0f;
                })));
            logMessage ("above 8 kHz: " + juce::String (still, 1) + " dB with the controls still, " + juce::String (worst, 1) + " dB while they jump every 64 samples");
            expect (worst < still + 12.0f || worst < -45.0f);
        }
    }
};

static EnvelopeTests envelopeTests;

class MixTests : public juce::UnitTest
{
public:
    MixTests() : UnitTest ("Level, pan and choke") {}

    void runTest() override
    {
        beginTest ("Level and pan");
        {
            Rig rig;
            expect (rig.load (noise (3.0, 48000.0), 48000.0));
            rig.set ("variation", 0.0f);
            auto levels = [&rig] (int pad)
            {
                const auto out = rig.render (24000, { Rig::on (pad) });
                return std::pair<float, float> (db (rms (out, 0, 12000, 0)), db (rms (out, 0, 12000, 1)));
            };
            const auto [l, r] = levels (4);
            expectWithinAbsoluteError (l, r, 0.01f);

            rig.set ("level4", -12.0f);
            expectWithinAbsoluteError (levels (4).first, l - 12.0f, 0.05f);
            rig.set ("level4", 0.0f);
            rig.set ("pan4", -1.0f);
            expect (levels (4).second < -100.0f);
            expectWithinAbsoluteError (levels (4).first, l + 3.01f, 0.05f);
            rig.set ("pan4", 0.5f);
            expect (levels (4).second > levels (4).first + 5.0f);
            rig.set ("level4", -60.0f);
            expect (levels (4).second < -100.0f);
        }

        beginTest ("A choked sound fades quickly, without a click");
        {
            Rig rig;
            expect (rig.load (sine (6000.0, 3.0, 48000.0), 48000.0));
            rig.set ("variation", 0.0f);
            rig.set ("level9", -60.0f); // the choking hit is silent, so only the choked one is heard
            rig.set ("decay11", 0.5f);
            rig.set ("pitch11", -10.0f);
            rig.set ("directToGrains", 0.0f);
            const auto open = rig.render (24000, { Rig::on (11) });
            const auto choked = rig.render (24000, { Rig::on (11), Rig::on (9, 3000) });
            const int end = 3000 + juce::roundToInt (48000 * PadVoice::fadeOutSeconds) + 2;
            expect (rms (open, end, 1000) > 0.001f);
            expect (choked.getMagnitude (end, 20000 - end) < 1.0e-6f);
            expect (maxStep (choked, 2990, end) <= maxStep (open, 1000, 3000) * 1.1f);

            rig.set ("choke9", 2.0f);
            expect (rig.render (24000, { Rig::on (11), Rig::on (9, 3000) }).getMagnitude (end, 1000) > 0.001f, "different groups");
            rig.set ("choke9", 0.0f);
            rig.set ("choke11", 0.0f);
            expect (rig.render (24000, { Rig::on (11), Rig::on (9, 3000) }).getMagnitude (end, 1000) > 0.001f, "no group");
        }

        beginTest ("They can be automated and are saved");
        {
            Rig rig;
            expect (rig.load (noise (1.0, 48000.0), 48000.0));
            const std::pair<const char*, float> values[] = { { "level3", -7.5f }, { "pan3", 0.4f }, { "choke3", 3.0f } };
            for (auto& [id, value] : values)
            {
                expect (rig.proc.getAPVTS().getParameter (id)->isAutomatable());
                rig.set (id, value);
            }
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            Rig other;
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            for (auto& [id, value] : values)
                expectWithinAbsoluteError (other.get (id), value, 0.01f);
            expectEquals (other.get ("choke8"), 1.0f);
        }
    }
};

static MixTests mixTests;

class GrainTests : public juce::UnitTest
{
public:
    GrainTests() : UnitTest ("Grains") {}

    void runTest() override
    {
        beginTest ("Two pads with the same sound can be made clearly different");
        {
            const double sr = 48000.0;
            const auto file = hitLoop (3, 0.16, sr, 0.001);
            auto play = [&] (float size, float spray, float density, float reverse)
            {
                PadEngine engine;
                engine.prepare (sr);
                engine.setPadSound (14, new PadSound (file, sr, 0, 23000, 5, 14));
                KitSettings kit;
                auto& s = kit[14];
                s.variation = 0.0f;
                s.decay = 0.6f;
                s.grainSizeMs = size;
                s.grainSprayMs = spray;
                s.grainDensity = density;
                s.reverse = reverse;
                PadEventList events;
                events.add ({ 0, 14, 1.0f });
                Buffer out (2, 24000);
                out.clear();
                engine.process (out, events, kit);
                return out;
            };
            auto features = [&] (const Buffer& b)
            {
                // Level every 10 ms, in dB, after the sample's own start
                std::vector<float> f;
                for (int pos = 960; pos + 480 < 14400; pos += 480)
                    f.push_back (juce::jmax (-60.0f, db (rms (b, pos, 480))));
                return f;
            };
            const auto base = features (play (30.0f, 10.0f, 150.0f, 0.1f));
            auto compare = [&] (const juce::String& name, const Buffer& b)
            {
                const auto f = features (b);
                float sum = 0.0f;
                for (size_t i = 0; i < f.size(); ++i)
                    sum += std::abs (f[i] - base[i]);
                logMessage (name + ": level differs by " + juce::String (sum / (float) f.size(), 1) + " dB on average");
                expect (sum / (float) f.size() > 1.0f);
            };
            compare ("size 8 ms", play (8.0f, 10.0f, 150.0f, 0.1f));
            compare ("size 100 ms", play (100.0f, 10.0f, 150.0f, 0.1f));
            compare ("spray 50 ms", play (30.0f, 50.0f, 150.0f, 0.1f));
            compare ("density 20", play (30.0f, 10.0f, 20.0f, 0.1f));
            compare ("density 300", play (30.0f, 10.0f, 300.0f, 0.1f));
            compare ("reverse", play (30.0f, 10.0f, 150.0f, 1.0f));
            compare ("all", play (100.0f, 50.0f, 300.0f, 1.0f));
        }

        beginTest ("Changing one pad's grains leaves the others alone");
        {
            Rig rig;
            expect (rig.load (hitLoop (24, 0.4, 48000.0), 48000.0));
            rig.set ("variation", 0.0f);
            const auto before = rig.render (24000, { Rig::on (5) });
            rig.set ("grainSize4", 90.0f);
            rig.set ("grainDensity4", 20.0f);
            expect (VariationTests::difference (before, 0, rig.render (24000, { Rig::on (5) }), 0, 24000) == 0.0f);
        }
    }
};

static GrainTests grainTests;
