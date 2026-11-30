#include "TestHelpers.h"

using namespace gdtest;

class RoleTests : public juce::UnitTest
{
public:
    RoleTests() : UnitTest ("Roles") {}

    static constexpr double sr = 48000.0;

    struct Source
    {
        juce::String name;
        Buffer audio;
    };

    static std::vector<Source> sources()
    {
        std::vector<Source> list;
        list.push_back ({ "hits", hitLoop (24, 0.4, sr) });
        list.push_back ({ "noise", noise (8.0, sr) });

        // A chord with harmonics, like a synth or an organ
        Buffer chord (1, (int) sr * 8);
        chord.clear();
        for (double f : { 110.0, 138.6, 164.8 })
            for (int h = 1; h < 40; ++h)
                for (int i = 0; i < chord.getNumSamples(); ++i)
                    chord.addSample (0, i, (float) (0.1 / h * std::sin (juce::MathConstants<double>::twoPi * f * h * i / sr + h * h)));
        list.push_back ({ "chord", chord });

        // A dull room
        auto room = noise (8.0, sr, 0.3f);
        juce::IIRFilter lp;
        lp.setCoefficients (juce::IIRCoefficients::makeLowPass (sr, 800.0, 0.5));
        lp.processSamples (room.getWritePointer (0), room.getNumSamples());
        list.push_back ({ "dull room", room });

        // Something like a voice: buzz through moving formants, with pauses
        Buffer voice (1, (int) sr * 8);
        for (int i = 0; i < voice.getNumSamples(); ++i)
        {
            const double t = i / sr;
            double v = 0.0;
            for (int h = 1; h < 40; ++h)
            {
                const double f = 140.0 * h;
                const double formant = std::exp (-std::pow ((f - 700.0 - 300.0 * std::sin (t * 4.0)) / 400.0, 2.0)) + 0.4 * std::exp (-std::pow ((f - 2500.0) / 800.0, 2.0));
                v += formant * std::sin (juce::MathConstants<double>::twoPi * f * t);
            }
            voice.setSample (0, i, (float) (0.15 * v * juce::jmax (0.0, std::sin (t * 9.0))));
        }
        list.push_back ({ "voice", voice });
        return list;
    }

    void runTest() override
    {
        beginTest ("Roles shape the spectrum whatever the source");
        for (auto& source : sources())
        {
            Rig rig;
            expect (rig.load (source.audio, sr));
            rig.set ("variation", 0.0f);
            juce::String line (source.name + ":");
            double centroids[4] = {};
            for (int p = 0; p < 16; ++p)
            {
                const auto out = rig.render (24000, { Rig::on (p) });
                const Spectrum s (out, 0, 13, sr);
                const double all = s.band (20.0, 24000.0);
                const double low = s.band (20.0, 250.0) / all, high = s.band (4000.0, 24000.0) / all;
                centroids[p / 4] += s.centroid() / 4.0;
                const float level = db (out.getMagnitude (0, 24000));
                if (p % 4 == 0)
                    line << "  " << roleName (p) << " low " << juce::String (low * 100.0, 0) << "% high " << juce::String (high * 100.0, 0) << "% peak " << juce::String (level, 0) << " dB";
                if (p >= 8 && p < 12)
                    expect (high > 0.8, source.name + " pad " + juce::String (p + 1) + ": " + juce::String (high, 2) + " above 4 kHz");
                expect (level > -40.0f, source.name + " pad " + juce::String (p + 1) + " peaks at " + juce::String (level, 0) + " dB");
            }
            logMessage (line);
            expect (centroids[0] < centroids[1] && centroids[1] < centroids[2], source.name + ": kicks darkest, hats brightest");
        }

        beginTest ("Kicks have a solid low end from any source");
        for (auto& source : sources())
        {
            Rig rig;
            expect (rig.load (source.audio, sr));
            rig.set ("variation", 0.0f);
            juce::String line (source.name + ", share below 120 Hz (below 250 Hz for toms):");
            for (int p : { 0, 1, 2, 3, 12, 13 })
            {
                const auto out = rig.render (24000, { Rig::on (p) });
                const Spectrum s (out, 0, 13, sr);
                const double low = s.band (20.0, p < 4 ? 120.0 : 250.0) / s.band (20.0, 24000.0);
                line << " " << juce::String (low * 100.0, 0) << "%";
                expect (low > (p < 4 ? 0.3 : 0.15), source.name + " pad " + juce::String (p + 1));
            }
            logMessage (line);
        }

        beginTest ("The body follows pitch and decay, and starts in phase without a click");
        {
            // A sound far quieter than the body
            const auto file = noise (0.5, sr, 0.00001f);
            auto play = [&file] (float pitch, float decay, float body, int hits)
            {
                PadEngine engine;
                engine.prepare (sr);
                engine.setPadSound (0, new PadSound (file, sr, 0, 24000, 5, 0));
                KitSettings kit;
                kit[0].pitch = pitch;
                kit[0].decay = decay;
                kit[0].body = body;
                kit[0].pitchSweepDepth = 0.0f;
                kit[0].variation = 0.5f;
                PadEventList events;
                for (int h = 0; h < hits; ++h)
                    events.add ({ h * 24000 + h * 37, 0, 1.0f });
                Buffer out (2, 24000 * hits + 100);
                out.clear();
                engine.process (out, events, kit);
                return out;
            };

            const double base = Spectrum (play (0.0f, 2.0f, 1.0f, 1), 0, 14, sr).peakFrequency();
            const double octave = Spectrum (play (12.0f, 2.0f, 1.0f, 1), 0, 14, sr).peakFrequency();
            logMessage ("body at " + juce::String (base, 1) + " Hz, an octave up at " + juce::String (octave, 1) + " Hz");
            expect (base > 45.0 && base < 56.0);
            expect (std::abs (std::log2 (octave / base) - 1.0) < 0.12);
            expect (db (rms (play (0.0f, 0.1f, 1.0f, 1), 9600, 4800)) < db (rms (play (0.0f, 1.0f, 1.0f, 1), 9600, 4800)) - 20.0f);
            expect (db (rms (play (0.0f, 0.5f, 0.5f, 1), 0, 4800)) < db (rms (play (0.0f, 0.5f, 1.0f, 1), 0, 4800)) - 5.0f);

            const auto hits = play (0.0f, 0.4f, 1.0f, 4);
            const float start = maxStep (hits, 0, 480), running = maxStep (hits, 480, 4800);
            logMessage ("largest step: in the first 10 ms " + juce::String (start, 4) + ", after " + juce::String (running, 4));
            expect (start < 0.02f); // of a peak of 0.8
            for (int h = 1; h < 4; ++h)
            {
                // Over the first 20 ms every hit correlates with the first
                double ab = 0.0, aa = 0.0, bb = 0.0;
                for (int i = 0; i < 960; ++i)
                {
                    const double a = hits.getSample (0, i), b = hits.getSample (0, h * 24037 + i);
                    ab += a * b;
                    aa += a * a;
                    bb += b * b;
                }
                expect (ab / std::sqrt (aa * bb) > 0.95, "hit " + juce::String (h + 1) + ": " + juce::String (ab / std::sqrt (aa * bb), 3));
            }
        }

        beginTest ("Soft hits are darker on every role");
        for (auto& source : sources())
        {
            juce::String line (source.name + ", centroid at velocity 1.0, 0.5 and 0.2:");
            Rig rig;
            expect (rig.load (source.audio, sr));
            rig.set ("variation", 0.0f);
            rig.set ("body0", 0.0f);
            rig.set ("body12", 0.0f);
            for (int p : { 0, 4, 8, 12, 14 })
            {
                double c[3];
                int k = 0;
                for (float v : { 1.0f, 0.5f, 0.2f })
                    c[k++] = Spectrum (rig.render (24000, { Rig::on (p, 0, v) }), 0, 12, sr).centroid();
                line << "  " << roleName (p) << " " << juce::String (c[0], 0) << " " << juce::String (c[1], 0) << " " << juce::String (c[2], 0);
                // (a pure tone, as under the first kick of the hits, can't get darker)
                const bool pureTone = source.name == "hits" && (p == 0 || p == 8);
                expect (pureTone || (c[1] < c[0] && c[2] < c[1]), source.name + " " + roleName (p));
            }
            logMessage (line);
        }

        beginTest ("The same file and settings give the same pitches every time");
        {
            std::vector<double> first;
            for (int round = 0; round < 3; ++round)
            {
                Rig rig;
                rig.load (sine (440.0, 4.0, sr), sr);
                rig.set ("variation", 0.0f);
                rig.set ("directToGrains", 0.0f);
                std::vector<double> pitches;
                for (int p = 0; p < 16; ++p)
                    pitches.push_back (Spectrum (rig.render (24000, { Rig::on (p) }), 1500, 12, sr).peakFrequency());
                if (round == 0)
                    first = pitches;
                for (size_t p = 0; p < 16; ++p)
                    expect (std::abs (std::log2 (pitches[p] / first[p])) * 12.0 < 0.35, "pad " + juce::String ((int) p + 1) + ": " + juce::String (pitches[p], 1) + " and " + juce::String (first[p], 1));
            }
        }
    }
};

static RoleTests roleTests;
