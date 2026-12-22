#include "SourceCharacter.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr double twoPi = juce::MathConstants<double>::twoPi;

// Every channel summed under a Hann window; true if there was anything to add
void addWindowed (const juce::AudioBuffer<float>& audio, int start, int length, std::vector<float>& into)
{
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
    {
        const auto* data = audio.getReadPointer (ch, start);
        for (int i = 0; i < length; ++i)
            into[(size_t) i] += data[i] * (float) (0.5 - 0.5 * std::cos (twoPi * i / length));
    }
}

// Where a slice's first 40 ms sit in the spectrum, Hz
double brightness (const RegionMarker& region, const juce::AudioBuffer<float>& audio, double sampleRate, juce::dsp::FFT& fft)
{
    const int n = fft.getSize();
    const int length = juce::jmin (region.lengthInSamples, juce::roundToInt (0.04 * sampleRate), n, audio.getNumSamples() - region.sampleIndex);
    if (length < 64 || region.sampleIndex < 0)
        return 0.0;

    std::vector<float> data ((size_t) n * 2, 0.0f);
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        juce::FloatVectorOperations::add (data.data(), audio.getReadPointer (ch, region.sampleIndex), length);
    for (int i = 0; i < n; ++i)
        data[(size_t) i] *= (float) (0.5 - 0.5 * std::cos (twoPi * i / n));
    fft.performFrequencyOnlyForwardTransform (data.data());

    double sum = 0.0, weighted = 0.0;
    for (int i = 1; i < n / 2; ++i)
    {
        const double power = (double) data[(size_t) i] * data[(size_t) i];
        sum += power;
        weighted += power * i * sampleRate / n;
    }
    return sum > 0.0 ? weighted / sum : 0.0;
}
}

SourceProfile::SourceProfile (const juce::AudioBuffer<float>& audio, double sampleRate)
{
    constexpr int order = 12, n = 1 << order;
    if (audio.getNumChannels() == 0 || sampleRate <= 0.0)
        return;

    juce::dsp::FFT fft (order);
    std::array<double, numBands> power {};
    std::vector<float> data ((size_t) n * 2);
    // A quarter of the file is enough to know its colour; short files are read whole
    const int hop = audio.getNumSamples() > n * 16 ? n * 4 : n / 2;
    for (int start = 0; start < audio.getNumSamples(); start += hop)
    {
        const int length = juce::jmin (n, audio.getNumSamples() - start);
        if (length < n && start > 0)
            break;
        std::fill (data.begin(), data.end(), 0.0f);
        addWindowed (audio, start, length, data);
        fft.performFrequencyOnlyForwardTransform (data.data());
        for (int i = 1; i < n / 2; ++i)
        {
            const double f = i * sampleRate / n;
            if (f >= lowest && f < highest)
                power[(size_t) juce::jlimit (0, numBands - 1, (int) (numBands * std::log (f / lowest) / std::log (highest / lowest)))]
                    += (double) data[(size_t) i] * data[(size_t) i];
        }
    }
    for (size_t b = 0; b < power.size(); ++b)
        level[b] = std::sqrt (power[b]);
}

double SourceProfile::frequencyAt (double share) const
{
    double total = 0.0, sum = 0.0;
    for (const double l : level)
        total += l;
    for (int b = 0; b < numBands; ++b)
    {
        sum += level[(size_t) b];
        if (total > 0.0 && sum >= share * total)
            return lowest * std::pow (highest / lowest, (b + 0.5) / numBands);
    }
    return highest;
}

RoleShape SourceCharacter::shapeFor (int pad, const SourceProfile& profile)
{
    auto shape = roleShape (pad);
    shape.pitch = 0.0;
    shape.filterStages = 1;

    // How much of the recording lies below each pad's filter, and how far the role lets it go
    static const double shares[16] = { 0.40, 0.34, 0.46, 0.52, 0.18, 0.22, 0.14, 0.30, 0.62, 0.66, 0.58, 0.54, 0.62, 0.72, 0.88, 0.95 };
    double low = 900.0, high = 16000.0;
    switch (shape.role)
    {
        case PadRole::kick:  low = 250.0;  high = 3500.0; break;
        case PadRole::snare: low = 90.0;   high = 900.0;  break;
        case PadRole::hat:   low = 2800.0; high = 9000.0; break;
        case PadRole::other: break;
    }
    shape.cutoff = (float) juce::jlimit (low, high, profile.frequencyAt (shares[juce::jlimit (0, 15, pad)]));
    return shape;
}

SourceBody SourceCharacter::findBody (const juce::AudioBuffer<float>& slice, double sampleRate, double bodyHz)
{
    constexpr int order = 15, n = 1 << order;
    const int length = juce::jmin (slice.getNumSamples(), n, juce::roundToInt (0.35 * sampleRate));
    SourceBody body;
    if (length < 256)
        return body;

    std::vector<float> data ((size_t) n * 2, 0.0f);
    addWindowed (slice, 0, length, data);
    static const juce::dsp::FFT fft (order); // making its tables takes far longer than using them, and every pad needs it
    fft.performFrequencyOnlyForwardTransform (data.data());

    const double bin = sampleRate / n;
    struct Peak { double hz, amp, weight; };
    std::vector<Peak> peaks;
    for (int i = juce::jmax (2, (int) (50.0 / bin)); i < juce::jmin (n / 2 - 1, (int) (5000.0 / bin)); ++i)
        if (data[(size_t) i] > data[(size_t) i - 1] && data[(size_t) i] >= data[(size_t) i + 1])
            peaks.push_back ({ i * bin, data[(size_t) i], data[(size_t) i] * std::sqrt (i * bin) });
    std::sort (peaks.begin(), peaks.end(), [] (const Peak& a, const Peak& b) { return a.weight > b.weight; });

    // The strongest ones, at least two and a half semitones apart
    std::vector<Peak> kept;
    for (const auto& p : peaks)
    {
        if ((int) kept.size() == SourceBody::maxPartials || p.weight < peaks.front().weight * 0.03)
            break;
        if (std::none_of (kept.begin(), kept.end(), [&] (const Peak& k) { return std::abs (std::log2 (p.hz / k.hz)) < 2.5 / 12.0; }))
            kept.push_back (p);
    }
    if (kept.empty())
        return body;
    std::sort (kept.begin(), kept.end(), [] (const Peak& a, const Peak& b) { return a.hz < b.hz; });

    double energy = 0.0;
    for (const auto& k : kept)
        energy += k.amp * k.amp;

    // The lowest moves by octaves to where the role's body is; the others keep their distance to it
    const double first = kept.front().hz;
    const double folded = first * std::pow (2.0, std::round (std::log2 (bodyHz / first)));
    double sum = 0.0;
    for (const auto& k : kept)
    {
        const double ratio = k.hz / first;
        if (ratio > 14.0)
            break;
        const auto i = (size_t) body.size++;
        body.ratio[i] = ratio * folded / bodyHz;
        body.level[i] = std::sqrt (k.amp / std::sqrt (energy + 1.0e-20)) / (1.0 + 0.35 * (ratio - 1.0));
        sum += body.level[i] * body.level[i];
    }
    for (auto& l : body.level)
        l /= std::sqrt (sum + 1.0e-12);
    return body;
}

std::array<RegionMarker, 16> SourceCharacter::matchSlices (const std::vector<RegionMarker>& regions, const juce::AudioBuffer<float>& audio, double sampleRate)
{
    std::array<RegionMarker, 16> matched;
    if (regions.empty())
        return matched;

    juce::dsp::FFT fft (11);
    std::vector<std::pair<double, const RegionMarker*>> sorted;
    for (const auto& r : regions)
        sorted.push_back ({ brightness (r, audio, sampleRate, fft), &r });
    std::stable_sort (sorted.begin(), sorted.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    const int last = (int) sorted.size() - 1;
    auto at = [&] (double place) { return *sorted[(size_t) juce::jlimit (0, last, juce::roundToInt (place * last))].second; };
    for (int i = 0; i < 4; ++i)
    {
        matched[(size_t) i] = at (0.06 * i);             // kicks
        matched[(size_t) i + 4] = at (0.62 + 0.06 * i);  // snares
        matched[(size_t) i + 8] = at (1.0 - 0.05 * i);   // hats
        matched[(size_t) i + 12] = at (0.22 + 0.1 * i);  // toms and percussion
    }
    return matched;
}
