#include "TestHelpers.h"
#include <set>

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

    // Seconds from the region's start to its strongest 10 ms
    static double strongestWindow (const Buffer& b, const RegionMarker& r, double sr)
    {
        const int window = (int) (sr * 0.01);
        int best = 0;
        float loudest = 0.0f;
        for (int pos = 0; pos + window < r.lengthInSamples; pos += window / 4)
        {
            const float level = rms (b, r.sampleIndex + pos, window);
            if (level > loudest)
            {
                loudest = level;
                best = pos;
            }
        }
        return best / sr;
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

        beginTest ("Regions start on the hits, with their energy up front");
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            const double first = 0.068;
            const auto loop = hitLoop (16, 0.5, sr, first);
            RegionAnalysisEngine engine;
            const auto regions = engine.findRegions (loop, sr);
            expectEquals ((int) regions.size(), 16);
            juce::String offsets;
            std::set<int> starts;
            for (auto& r : regions)
            {
                const double t = r.sampleIndex / sr - first;
                const double ms = (t - 0.5 * std::floor (t / 0.5 + 0.5)) * 1000.0;
                offsets << juce::String (ms, 1) << " ";
                expect (ms > -3.0 && ms < 1.0);
                starts.insert (r.sampleIndex);
                expect (strongestWindow (loop, r, sr) < 0.015);
            }
            expectEquals ((int) starts.size(), 16);
            logMessage (juce::String (sr) + " Hz, ms from the nearest hit: " + offsets);
        }

        beginTest ("On noise, swells and drones too");
        {
            const double sr = 48000.0;
            auto swells = noise (8.0, sr);
            for (int i = 0; i < swells.getNumSamples(); ++i)
                swells.applyGain (i, 1, (float) std::pow (0.5 + 0.5 * std::sin (i / sr * 3.0), 2.0));
            for (auto& file : { noise (8.0, sr), sine (110.0, 8.0, sr), swells })
            {
                RegionAnalysisEngine engine;
                const auto regions = engine.findRegions (file, sr);
                std::set<int> starts;
                for (auto& r : regions)
                {
                    starts.insert (r.sampleIndex);
                    Buffer region (1, r.lengthInSamples);
                    region.copyFrom (0, 0, file, 0, r.sampleIndex, r.lengthInSamples);
                    // Nothing in the region is more than 3 dB louder than its start
                    const float start = rms (region, 0, (int) (sr * 0.015));
                    float loudest = 0.0f;
                    for (int pos = 0; pos + 720 <= region.getNumSamples(); pos += 240)
                        loudest = juce::jmax (loudest, rms (region, pos, 720));
                    expect (db (loudest) - db (start) < 3.5f, juce::String (db (loudest) - db (start), 1) + " dB louder later");
                }
                expectEquals ((int) starts.size(), (int) regions.size());
                logMessage (juce::String ((int) regions.size()) + " regions");
            }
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
