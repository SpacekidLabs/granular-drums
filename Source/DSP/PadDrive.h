#pragma once

#include <cmath>
#include <algorithm>

// Saturation that comes out as loud as it went in, so that it can be judged by its
// sound. The level is compared with the highs raised a little, as the ear hears them.
class PadDrive
{
public:
    void start (float newDrive, double sampleRate)
    {
        decay = std::exp (-1.0 / (sampleRate * 0.2));
        gainSmoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.0008));
        amountSmoothing = 1.0 - std::exp (-1.0 / (sampleRate * 0.005));
        emphasis = 1.0 - std::exp (-2.0 * 3.14159265358979 * std::min (1500.0, sampleRate * 0.2) / sampleRate);
        bassCut = 1.0 - std::exp (-2.0 * 3.14159265358979 * 38.0 / sampleRate);
        drive = amount = newDrive;
        for (int ch = 0; ch < 2; ++ch)
            dryEar[ch] = wetEar[ch] = outEar[ch] = {};
        dryLevel = wetLevel = outLevel = 0.0;
        gain = 1.0 / (1.0 + 30.0 * amount * amount);
    }

    void setDrive (float newDrive) { drive = newDrive; }

    // False: process() would leave the sound as it is
    bool isOn()
    {
        if (drive <= 0.0 && amount < 0.0001)
            amount = 0.0;
        return drive > 0.0 || amount > 0.0;
    }

    void process (double* out)
    {
        if (! isOn())
            return;

        amount += (drive - amount) * amountSmoothing;
        const double k = 1.0 + 30.0 * amount * amount;
        const double mix = std::min (1.0, amount * 8.0);

        double wet[2];
        double dryEnergy = 0.0, wetEnergy = 0.0;
        for (int ch = 0; ch < 2; ++ch)
        {
            wet[ch] = std::tanh (out[ch] * k);
            const double d = raised (out[ch], dryEar[ch]);
            const double w = raised (wet[ch], wetEar[ch]);
            dryEnergy += d * d;
            wetEnergy += w * w;
        }

        outLevel *= decay;
        dryLevel = dryLevel * decay + dryEnergy;
        wetLevel = wetLevel * decay + wetEnergy;

        // The ratio alone runs late on a decaying hit and leaves it too loud, so what
        // came out is compared too
        const double error = (dryLevel + 1.0e-5) / (outLevel + 1.0e-5);
        const double target = std::sqrt ((dryLevel + 1.0e-5) / (wetLevel + 1.0e-5 * k * k)) * std::min (2.0, error * error * error * error);
        gain += (target - gain) * gainSmoothing;

        for (int ch = 0; ch < 2; ++ch)
        {
            out[ch] += (wet[ch] * gain - out[ch]) * mix;
            const double o = raised (out[ch], outEar[ch]);
            outLevel += o * o;
        }
    }

private:
    struct EarState
    {
        double low[3] = {};
    };

    double raised (double x, EarState& s) const
    {
        // Less of the lowest bass, a little more of the highs
        for (int i = 1; i < 3; ++i)
        {
            s.low[i] += (x - s.low[i]) * bassCut;
            x -= s.low[i];
        }
        s.low[0] += (x - s.low[0]) * emphasis;
        return x + 0.6 * (x - s.low[0]);
    }

    double decay = 0.0, gainSmoothing = 1.0, amountSmoothing = 1.0, emphasis = 1.0, bassCut = 0.0;
    double drive = 0.0, amount = 0.0, gain = 1.0;
    EarState dryEar[2], wetEar[2], outEar[2];
    double dryLevel = 0.0, wetLevel = 0.0, outLevel = 0.0;
};
