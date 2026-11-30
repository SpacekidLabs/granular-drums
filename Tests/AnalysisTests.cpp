#include "TestHelpers.h"

using namespace gdtest;

class AnalysisTests : public juce::UnitTest
{
public:
    AnalysisTests() : UnitTest ("Analysis") {}

    static juce::String classOf (const Buffer& b, double sampleRate)
    {
        RegionAnalysisEngine engine;
        auto regions = engine.findRegions (b, sampleRate);
        auto first = regions.front().category;
        for (auto& r : regions)
            if (r.category != first)
                return "mixed";
        return first;
    }

    static Buffer filtered (Buffer b, const juce::IIRCoefficients& c)
    {
        for (int pass = 0; pass < 3; ++pass)
        {
            juce::IIRFilter f;
            f.setCoefficients (c);
            f.processSamples (b.getWritePointer (0), b.getNumSamples());
        }
        return b;
    }

    void runTest() override
    {
        beginTest ("Sines and filtered noise land in the right class at every rate");
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            using C = juce::IIRCoefficients;
            auto check = [&] (const juce::String& what, const Buffer& b, const juce::String& expected)
            {
                const auto got = classOf (b, sr);
                expect (got == expected, what + " at " + juce::String (sr) + ": " + got + ", not " + expected);
            };
            for (double f : { 50.0, 100.0, 200.0 })
                check (juce::String (f) + " Hz", sine (f, 2.0, sr), "body");
            for (double f : { 500.0, 1000.0, 2000.0 })
                check (juce::String (f) + " Hz", sine (f, 2.0, sr), "grit");
            for (double f : { 5000.0, 10000.0 })
                check (juce::String (f) + " Hz", sine (f, 2.0, sr), "noise");

            check ("low noise", filtered (noise (2.0, sr), C::makeLowPass (sr, 150.0)), "body");
            check ("mid noise", filtered (noise (2.0, sr), C::makeBandPass (sr, 1000.0, 0.7)), "grit");
            check ("high noise", filtered (noise (2.0, sr), C::makeHighPass (sr, 6000.0)), "noise");
            check ("white noise", noise (2.0, sr), "noise");

            auto moving = sine (1000.0, 2.0, sr);
            for (int i = 0; i < moving.getNumSamples(); ++i)
                moving.applyGain (i, 1, (float) (0.5 + 0.5 * std::sin (juce::MathConstants<double>::twoPi * 6.0 * i / sr)));
            check ("tremolo", moving, "motion");

            Buffer wide (2, (int) sr * 2);
            for (int ch = 0; ch < 2; ++ch)
                wide.copyFrom (ch, 0, filtered (noise (2.0, sr, 0.5f, 1, ch + 1), C::makeBandPass (sr, 1000.0, 0.7)), 0, 0, (int) sr * 2);
            check ("wide mid noise", wide, "motion");
        }

        beginTest ("A one-minute file analyses quickly");
        {
            RegionAnalysisEngine engine;
            const auto file = noise (60.0, 96000.0, 0.5f, 2);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            engine.findRegions (file, 96000.0);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
            logMessage ("one minute, 96 kHz stereo: " + juce::String (ms, 0) + " ms");
            expect (ms < 2000.0);
        }
    }
};

static AnalysisTests analysisTests;
