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
