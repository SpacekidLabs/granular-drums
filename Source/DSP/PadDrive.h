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
        amount = newDrive;
        state = {};
        state.gain = 1.0 / (1.0 + 30.0 * amount * amount);
    }

    // Of the samples to come, those it does something to: what doesn't wait for the ones before
    static constexpr int longest = 64;
    struct Run
    {
        int count = 0;
        unsigned char at[longest];
        double k[longest], mix[longest], wet[longest][2];
    };

    // driveAt gives the knob at each sample. False: process() would leave the sound as it is
    template <typename DriveAt>
    bool prepare (double (*out)[2], int count, Run& run, DriveAt&& driveAt)
    {
        run.count = 0;
        for (int i = 0; i < count; ++i)
        {
            const double drive = driveAt (i);
            if (drive <= 0.0 && amount < 0.0001)
                amount = 0.0;
            if (! (drive > 0.0 || amount > 0.0))
                continue;
            amount += (drive - amount) * amountSmoothing;
            const double k = 1.0 + 30.0 * amount * amount;
            const auto n = run.count++;
            run.at[n] = (unsigned char) i;
            run.k[n] = k;
            run.mix[n] = std::min (1.0, amount * 8.0);
            for (int ch = 0; ch < 2; ++ch)
                run.wet[n][ch] = std::tanh (out[i][ch] * k);
        }
        return run.count > 0;
    }

    // Up to four sounds side by side: each sample waits for the one before it, and in that time the
    // processor can do the others'
    static void process (PadDrive* const* drives, double (*const* io)[2], const Run* runs, int count)
    {
        int together = longest;
        for (int v = 0; v < count; ++v)
            together = std::min (together, runs[v].count);
        switch (count)
        {
            case 1: side<1> (drives, io, runs, 0, together); break;
            case 2: side<2> (drives, io, runs, 0, together); break;
            case 3: side<3> (drives, io, runs, 0, together); break;
            case 4: side<4> (drives, io, runs, 0, together); break;
            default: return;
        }
        for (int v = 0; v < count; ++v)
            side<1> (drives + v, io + v, runs + v, together, runs[v].count);
    }

    // One sound on its own, 64 samples at most
    void process (double (*out)[2], int count, double drive)
    {
        Run run;
        auto* self = this;
        if (prepare (out, count, run, [drive] (int) { return drive; }))
            process (&self, &out, &run, 1);
    }

private:
    struct Ears
    {
        double low[3][2] = {}; // by filter and channel
    };
    struct State
    {
        Ears dryEar, wetEar, outEar;
        double dryLevel = 0.0, wetLevel = 0.0, outLevel = 0.0, gain = 1.0;
    };

    template <int lanes>
    static void side (PadDrive* const* drives, double (*const* io)[2], const Run* runs, int from, int to)
    {
        if (from >= to)
            return;
        State states[lanes];
        for (int v = 0; v < lanes; ++v)
            states[v] = drives[v]->state;

        for (int n = from; n < to; ++n)
            for (int v = 0; v < lanes; ++v)
            {
                const auto& c = *drives[v];
                auto& s = states[v];
                const auto& run = runs[v];
                double* out = io[v][run.at[n]];
                const double* wet = run.wet[n];
                const double k = run.k[n], mix = run.mix[n];

                double d[2], w[2], o[2];
                c.raised (out, s.dryEar, d);
                c.raised (wet, s.wetEar, w);
                double dryEnergy = 0.0, wetEnergy = 0.0;
                for (int ch = 0; ch < 2; ++ch)
                {
                    dryEnergy += d[ch] * d[ch];
                    wetEnergy += w[ch] * w[ch];
                }

                s.outLevel *= c.decay;
                s.dryLevel = s.dryLevel * c.decay + dryEnergy;
                s.wetLevel = s.wetLevel * c.decay + wetEnergy;

                // The ratio alone runs late on a decaying hit and leaves it too loud, so what
                // came out is compared too
                const double error = (s.dryLevel + 1.0e-5) / (s.outLevel + 1.0e-5);
                const double target = std::sqrt ((s.dryLevel + 1.0e-5) / (s.wetLevel + 1.0e-5 * k * k)) * std::min (2.0, error * error * error * error);
                s.gain += (target - s.gain) * c.gainSmoothing;

                for (int ch = 0; ch < 2; ++ch)
                    out[ch] += (wet[ch] * s.gain - out[ch]) * mix;
                c.raised (out, s.outEar, o);
                for (int ch = 0; ch < 2; ++ch)
                    s.outLevel += o[ch] * o[ch];
            }

        for (int v = 0; v < lanes; ++v)
            drives[v]->state = states[v];
    }

    // Both channels as the ear hears them
    void raised (const double* in, Ears& s, double (&result)[2]) const
    {
        for (int ch = 0; ch < 2; ++ch)
        {
            double x = in[ch];
            // Less of the lowest bass, a little more of the highs
            for (int i = 1; i < 3; ++i)
            {
                s.low[i][ch] += (x - s.low[i][ch]) * bassCut;
                x -= s.low[i][ch];
            }
            s.low[0][ch] += (x - s.low[0][ch]) * emphasis;
            result[ch] = x + 0.6 * (x - s.low[0][ch]);
        }
    }

    double decay = 0.0, gainSmoothing = 1.0, amountSmoothing = 1.0, emphasis = 1.0, bassCut = 0.0;
    double amount = 0.0;
    State state;
};
