#include "TestHelpers.h"

using namespace gdtest;

class MasterTests : public juce::UnitTest
{
public:
    MasterTests() : UnitTest ("Mackity") {}

    static constexpr double sr = 48000.0;

    // Eight seconds of hits, low, tonal and noisy
    static Buffer drums (float level)
    {
        auto b = hitLoop (16, 0.5, sr, 0.05, 2);
        b.applyGain (level / 0.6f);
        return b;
    }

    static Buffer process (const Buffer& in, float drive, float output, bool on)
    {
        MackityProcessor m;
        m.prepareToPlay (sr);
        Buffer out (in);
        for (int pos = 0; pos < out.getNumSamples(); pos += 512)
        {
            const int n = juce::jmin (512, out.getNumSamples() - pos);
            Buffer view (out.getArrayOfWritePointers(), 2, pos, n);
            m.processBlock (view, drive, output, on);
        }
        return out;
    }

    static float weighted (Buffer b)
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
        beginTest ("On and off are as loud, at every drive setting");
        for (float level : { 0.1f, 0.4f, 0.9f })
        {
            const auto in = drums (level);
            const float off = weighted (process (in, 0.2f, 0.8f, false));
            juce::String line;
            for (float drive : { 0.0f, 0.02f, 0.1f, 0.2f, 0.35f, 0.5f, 0.75f, 1.0f })
            {
                const float difference = weighted (process (in, drive, 0.8f, true)) - off;
                line << juce::String (drive, 2) << ": " << juce::String (difference, 2) << " dB  ";
                expect (std::abs (difference) < 1.0f);
            }
            logMessage ("peaks at " + juce::String (level, 1) + ", on against off by drive: " + line);
        }

        beginTest ("The drive still changes the character");
        {
            const auto in = sine (200.0, 1.0, sr, 0.4f, 2);
            auto harmonics = [] (const Buffer& b) { Spectrum s (b, 24000, 13, sr); return s.band (550.0, 2000.0) / s.band (150.0, 250.0); };
            expect (harmonics (process (in, 0.5f, 1.0f, true)) > 100.0 * harmonics (process (in, 0.05f, 1.0f, true)) + 1.0e-4);
        }

        beginTest ("Switching doesn't click");
        {
            const auto in = sine (200.0, 1.0, sr, 0.4f, 2);
            for (bool on : { false, true })
            {
                float own = -200.0f, worst = -200.0f;
                auto click = [] (const Buffer& b, int at) { return db ((float) std::sqrt (Spectrum (b, at - 512, 10, sr).band (10000.0, 24000.0))); };
                const auto steadyOn = process (in, 0.2f, 0.8f, true);
                own = click (steadyOn, 30000);

                for (int at : { 20011, 23001, 26113 })
                {
                    MackityProcessor m;
                    m.prepareToPlay (sr);
                    Buffer out (in);
                    for (int pos = 0; pos < out.getNumSamples();)
                    {
                        const int n = pos < at ? juce::jmin (256, at - pos) : juce::jmin (256, out.getNumSamples() - pos);
                        Buffer view (out.getArrayOfWritePointers(), 2, pos, n);
                        m.processBlock (view, 0.2f, 0.8f, pos < at ? on : ! on);
                        pos += n;
                    }
                    for (int k = at; k < at + 1500; k += 256)
                        worst = juce::jmax (worst, click (out, k));
                }
                logMessage (juce::String (on ? "on to off" : "off to on") + ": " + juce::String (worst, 1) + " dB above 10 kHz, " + juce::String (own, 1) + " dB without switching");
                expect (worst < own + 6.0f || worst < -50.0f);
            }
        }
    }
};

static MasterTests masterTests;
