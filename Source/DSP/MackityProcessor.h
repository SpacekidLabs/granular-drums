#pragma once

#include <JuceHeader.h>
#include <cmath>
#include <algorithm>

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
            fpd[channel] = (uint32_t) (17 + channel * 1000);
            while (fpd[channel] < 16386)
            {
                fpd[channel] ^= fpd[channel] << 13;
                fpd[channel] ^= fpd[channel] >> 17;
                fpd[channel] ^= fpd[channel] << 5;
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

        for (int i = 0; i < numSamples; ++i)
        {
            double dry[2] = {}, wet[2] = {};
            for (int channel = 0; channel < numChannels; ++channel)
            {
                dry[channel] = buffer.getSample (channel, i);
                wet[channel] = processSample (channel, dry[channel], inTrim, iirAmountA, iirAmountB, a, b);
            }

            // Energies as the ear weighs them, over the last moments
            double dryEnergy = 0.0, wetEnergy = 0.0;
            for (int channel = 0; channel < numChannels; ++channel)
            {
                const double d = weighting[channel].process (dry[channel]);
                const double w = weighting[channel + 2].process (wet[channel]);
                dryEnergy += d * d;
                wetEnergy += w * w;
            }
            dryLevel = dryLevel * matchDecay + dryEnergy;
            wetLevel = wetLevel * matchDecay + wetEnergy;
            matchStarted = true;

            // A little of the expected ratio steadies the first samples of a hit out of silence
            const double prior = 1.0e-3;
            const double gain = std::sqrt ((dryLevel + prior) / (wetLevel + prior / (expectedGain * expectedGain)));
            smoothedGain += (gain - smoothedGain) * gainSmoothing;

            wetMix = juce::jlimit (0.0f, 1.0f, wetMix + (target > wetMix ? fadeStep : -fadeStep));
            if (std::abs (target - wetMix) < fadeStep)
                wetMix = target;
            outputGain += (outputParam - outputGain) * (float) gainSmoothing;

            for (int channel = 0; channel < numChannels; ++channel)
            {
                const double mixed = dry[channel] + (wet[channel] * smoothedGain - dry[channel]) * wetMix;
                buffer.setSample (channel, i, (float) (mixed * outputGain));
            }
        }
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

    double processSample (int channel, double inputSample, double inTrim, double iirAmountA, double iirAmountB,
                          const Coefficients& a, const Coefficients& b)
    {
        if (std::abs (inputSample) < 1.18e-23)
            inputSample = fpd[channel] * 1.18e-17;

        // IIR filter stage A (Low Frequency Roll-off)
        double& iirA = iirSampleA[channel];
        if (std::abs (iirA) < 1.18e-37)
            iirA = 0.0;
        iirA = iirA * (1.0 - iirAmountA) + inputSample * iirAmountA;
        inputSample = (inputSample - iirA) * inTrim;

        // Saturation (Mackie Mixer overdrive model) between two biquads
        inputSample = biquadA[channel].process (inputSample, a);
        inputSample = shape (inputSample);
        inputSample = biquadB[channel].process (inputSample, b);

        double& iirB = iirSampleB[channel];
        if (std::abs (iirB) < 1.18e-37)
            iirB = 0.0;
        iirB = iirB * (1.0 - iirAmountB) + inputSample * iirAmountB;
        inputSample -= iirB;

        // 32-bit floating point dither
        int expon;
        std::frexp (inputSample, &expon);
        uint32_t& f = fpd[channel];
        f ^= f << 13;
        f ^= f >> 17;
        f ^= f << 5;
        return inputSample + (double (f) - 2147483647.0) * 5.5e-36 * std::ldexp (1.0, std::clamp (expon + 62, -1000, 1000));
    }

    void resetChannel (int channel)
    {
        iirSampleA[channel] = 0.0;
        iirSampleB[channel] = 0.0;
        biquadA[channel] = {};
        biquadB[channel] = {};
        dryLevel = wetLevel = 0.0;
        matchStarted = false;
    }

    double sampleRate = 44100.0;
    double iirSampleA[2] = {};
    double iirSampleB[2] = {};
    BiquadState biquadA[2];
    BiquadState biquadB[2];
    uint32_t fpd[2] = { 1, 1 };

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
