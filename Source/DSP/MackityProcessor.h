#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <algorithm>
#include <bit>
#include <cstdint>

/**
    Stereo implementation of the Airwindows Mackity DSP algorithm.
    Emulates the crunchy, warm input gain stage of a vintage Mackie 1202 mixer.

    The result is brought back to the loudness of what came in, so that the drive
    and the on/off switch change the character only. The output level applies
    whether it is on or off.
*/
class MackityProcessor
{
public:
    MackityProcessor()
    {
        reset();
    }

    void prepareToPlay (double newSampleRate)
    {
        sampleRate = newSampleRate > 0.0 ? newSampleRate : 44100.0;
        matchDecay = std::exp (-1.0 / (sampleRate * matchSeconds));
        fadeStep = 1.0f / (float) (sampleRate * 0.015);
        gainSmoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.005));

        for (auto& f : weighting)
            f.setCoefficients (sampleRate);
        reset();
    }

    void reset()
    {
        for (int channel = 0; channel < 2; ++channel)
        {
            resetChannel (channel);

            // Initialize fpd deterministically to prevent static initializer load issues
            channels[channel].fpd = (uint32_t) (17 + channel * 1000);
            while (channels[channel].fpd < 16386)
            {
                channels[channel].fpd ^= channels[channel].fpd << 13;
                channels[channel].fpd ^= channels[channel].fpd >> 17;
                channels[channel].fpd ^= channels[channel].fpd << 5;
            }
        }
        for (auto& f : weighting)
            f.reset();
        wetMix = -1.0f;
        lastDrive = -1.0f;
        outputGain = -1.0f;
    }

    void processBlock (juce::AudioBuffer<float>& buffer, float driveParam, float outputParam, bool isEnabled)
    {
        const float target = isEnabled ? 1.0f : 0.0f;
        if (wetMix < 0.0f)
            wetMix = target;

        const int numSamples = buffer.getNumSamples();
        const int numChannels = juce::jmin (2, buffer.getNumChannels());

        if (outputGain < 0.0f)
            outputGain = outputParam;

        if (wetMix <= 0.0f && ! isEnabled)
        {
            buffer.applyGainRamp (0, numSamples, outputGain, outputParam);
            outputGain = outputParam;
            return;
        }

        if (wetMix <= 0.0f)
            for (int channel = 0; channel < 2; ++channel)
                resetChannel (channel); // it has been idle

        const double overallscale = sampleRate / 44100.0;
        const double iirAmountA = 0.001860867 / overallscale;
        const double iirAmountB = 0.000287496 / overallscale;

        // Below -26 dB the drive only makes the sound quieter, and it is matched back anyway
        const double inTrim = std::max (0.05, (double) driveParam * 10.0 * driveParam * 10.0);
        if (! juce::exactlyEqual (driveParam, lastDrive))
        {
            // Where the match starts from, at a usual level; from then on it follows the sound
            lastDrive = driveParam;
            expectedGain = expectedMatch (inTrim);
            if (! matchStarted)
                smoothedGain = expectedGain;
        }

        // Cap to prevent Nyquist limit errors in tangent functions
        const double biquadCutoff = std::min (0.49, 19160.0 / sampleRate);
        const Coefficients a (biquadCutoff, 0.431684981684982);
        const Coefficients b (biquadCutoff, 1.1582298);

        if (numChannels == 2)
            run<2> (buffer, numSamples, inTrim, iirAmountA, iirAmountB, a, b, target, outputParam);
        else if (numChannels == 1)
            run<1> (buffer, numSamples, inTrim, iirAmountA, iirAmountB, a, b, target, outputParam);
    }

private:
    static constexpr double matchSeconds = 1.0;

    struct Coefficients
    {
        Coefficients (double cutoff, double resonance)
        {
            const double K = std::tan (juce::MathConstants<double>::pi * cutoff);
            const double norm = 1.0 / (1.0 + K / resonance + K * K);
            a0 = K * K * norm;
            a1 = 2.0 * a0;
            a2 = a0;
            b1 = 2.0 * (K * K - 1.0) * norm;
            b2 = (1.0 - K / resonance + K * K) * norm;
        }
        double a0, a1, a2, b1, b2;
    };

    struct BiquadState
    {
        double process (double in, const Coefficients& c)
        {
            const double out = c.a0 * in + c.a1 * x1 + c.a2 * x2 - c.b1 * y1 - c.b2 * y2;
            x2 = x1;
            x1 = in;
            y2 = y1;
            y1 = out;
            return out;
        }
        double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    };

    // K-weighting (ITU-R BS.1770): a high shelf and a low cut
    struct Weighting
    {
        void setCoefficients (double sr)
        {
            auto shelf = juce::IIRCoefficients::makeHighShelf (sr, juce::jmin (1681.97, sr * 0.4), 0.7072, juce::Decibels::decibelsToGain (4.0f));
            auto cut = juce::IIRCoefficients::makeHighPass (sr, 38.13, 0.5003);
            for (int i = 0; i < 5; ++i)
            {
                c[0][i] = shelf.coefficients[i];
                c[1][i] = cut.coefficients[i];
            }
        }
        void reset() { z[0][0] = z[0][1] = z[1][0] = z[1][1] = 0.0; }
        double process (double in)
        {
            for (int s = 0; s < 2; ++s)
            {
                const double out = c[s][0] * in + z[s][0];
                z[s][0] = c[s][1] * in - c[s][3] * out + z[s][1];
                z[s][1] = c[s][2] * in - c[s][4] * out;
                in = out;
            }
            return in;
        }
        double c[2][5] = {};
        double z[2][2] = {};
    };

    static double shape (double x)
    {
        x = std::clamp (x, -1.0, 1.0);
        const double x2 = x * x;
        return x - x2 * x2 * x * 0.1768;
    }

    // The match for a Gaussian signal at -18 dB RMS
    static double expectedMatch (double trim)
    {
        constexpr double sigma = 0.126;
        double in = 0.0, out = 0.0;
        for (int i = -24; i <= 24; ++i)
        {
            const double x = i * sigma / 6.0;
            const double p = std::exp (-0.5 * (i / 6.0) * (i / 6.0));
            in += p * x * x;
            const double y = shape (x * trim);
            out += p * y * y;
        }
        return std::sqrt (in / std::max (out, 1.0e-12));
    }

    // What one channel carries from sample to sample
    struct Channel
    {
        double iirSampleA = 0.0, iirSampleB = 0.0;
        BiquadState biquadA, biquadB;
        uint32_t fpd = 1;

        double process (double inputSample, double inTrim, double iirAmountA, double iirAmountB, const Coefficients& a, const Coefficients& b)
        {
            if (std::abs (inputSample) < 1.18e-23)
                inputSample = fpd * 1.18e-17;

            // IIR filter stage A (Low Frequency Roll-off)
            if (std::abs (iirSampleA) < 1.18e-37)
                iirSampleA = 0.0;
            iirSampleA = iirSampleA * (1.0 - iirAmountA) + inputSample * iirAmountA;
            inputSample = (inputSample - iirSampleA) * inTrim;

            // Saturation (Mackie Mixer overdrive model) between two biquads
            inputSample = biquadA.process (inputSample, a);
            inputSample = shape (inputSample);
            inputSample = biquadB.process (inputSample, b);

            if (std::abs (iirSampleB) < 1.18e-37)
                iirSampleB = 0.0;
            iirSampleB = iirSampleB * (1.0 - iirAmountB) + inputSample * iirAmountB;
            inputSample -= iirSampleB;

            // 32-bit floating point dither
            fpd ^= fpd << 13;
            fpd ^= fpd >> 17;
            fpd ^= fpd << 5;
            return inputSample + (double (fpd) - 2147483647.0) * 5.5e-36 * powerOfTwo (std::clamp (exponentOf (inputSample) + 62, -1000, 1000));
        }
    };

    // What std::frexp gives, read off the number itself
    static int exponentOf (double x)
    {
        const int bits = (int) (std::bit_cast<uint64_t> (x) >> 52) & 0x7ff;
        if (bits != 0 && bits != 0x7ff)
            return bits - 1022;
        int exponent = 0; // zero and the odd ones
        std::frexp (x, &exponent);
        return exponent;
    }

    // std::ldexp (1.0, n), for n from -1022 to 1023
    static double powerOfTwo (int n) { return std::bit_cast<double> ((uint64_t) (n + 1023) << 52); }

    // The whole block with everything that is carried over in locals
    template <int numChannels>
    void run (juce::AudioBuffer<float>& buffer, int numSamples, double inTrim, double iirAmountA, double iirAmountB,
              const Coefficients a, const Coefficients b, float target, float outputParam)
    {
        float* data[numChannels];
        Channel state[numChannels];
        Weighting dryWeight[numChannels], wetWeight[numChannels];
        for (int channel = 0; channel < numChannels; ++channel)
        {
            data[channel] = buffer.getWritePointer (channel);
            state[channel] = channels[channel];
            dryWeight[channel] = weighting[channel];
            wetWeight[channel] = weighting[channel + 2];
        }
        double dryNow = dryLevel, wetNow = wetLevel, gainNow = smoothedGain;
        const double fall = matchDecay, follow = gainSmoothing;
        float mixNow = wetMix, outNow = outputGain;
        const float fade = fadeStep;

        // A little of the expected ratio steadies the first samples of a hit out of silence
        const double prior = 1.0e-3;
        const double expected = prior / (expectedGain * expectedGain);

        for (int i = 0; i < numSamples; ++i)
        {
            double dry[numChannels], wet[numChannels];
            for (int channel = 0; channel < numChannels; ++channel)
            {
                dry[channel] = data[channel][i];
                wet[channel] = state[channel].process (dry[channel], inTrim, iirAmountA, iirAmountB, a, b);
            }

            // Energies as the ear weighs them, over the last moments
            double dryEnergy = 0.0, wetEnergy = 0.0;
            for (int channel = 0; channel < numChannels; ++channel)
            {
                const double d = dryWeight[channel].process (dry[channel]);
                const double w = wetWeight[channel].process (wet[channel]);
                dryEnergy += d * d;
                wetEnergy += w * w;
            }
            dryNow = dryNow * fall + dryEnergy;
            wetNow = wetNow * fall + wetEnergy;

            const double gain = std::sqrt ((dryNow + prior) / (wetNow + expected));
            gainNow += (gain - gainNow) * follow;

            mixNow = juce::jlimit (0.0f, 1.0f, mixNow + (target > mixNow ? fade : -fade));
            if (std::abs (target - mixNow) < fade)
                mixNow = target;
            outNow += (outputParam - outNow) * (float) follow;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                const double mixed = dry[channel] + (wet[channel] * gainNow - dry[channel]) * mixNow;
                data[channel][i] = (float) (mixed * outNow);
            }
        }

        for (int channel = 0; channel < numChannels; ++channel)
        {
            channels[channel] = state[channel];
            weighting[channel] = dryWeight[channel];
            weighting[channel + 2] = wetWeight[channel];
        }
        dryLevel = dryNow;
        wetLevel = wetNow;
        smoothedGain = gainNow;
        wetMix = mixNow;
        outputGain = outNow;
        matchStarted = matchStarted || numSamples > 0;
    }

    void resetChannel (int channel)
    {
        const auto fpd = channels[channel].fpd; // the dither goes on
        channels[channel] = {};
        channels[channel].fpd = fpd;
        dryLevel = wetLevel = 0.0;
        matchStarted = false;
    }

    double sampleRate = 44100.0;
    Channel channels[2];

    Weighting weighting[4]; // dry left and right, wet left and right
    double matchDecay = 0.0;
    double gainSmoothing = 1.0;
    double dryLevel = 0.0, wetLevel = 0.0;
    double expectedGain = 1.0, smoothedGain = 1.0;
    bool matchStarted = false;
    float lastDrive = -1.0f;
    float wetMix = -1.0f;
    float fadeStep = 0.001f;
    float outputGain = -1.0f;
};
