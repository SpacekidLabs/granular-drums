#include "RegionAnalysisEngine.h"

#include <cmath>
#include <limits>

// What one short frame of the file adds up to; every sample is read once
struct RegionAnalysisEngine::Frame
{
    double energy = 0.0;
    double low = 0.0;
    double high = 0.0;
    double side = 0.0;
    int zeroCrossings = 0;
};

namespace
{
constexpr double frameSeconds = 0.005;
constexpr double regionSeconds = 0.5;
constexpr double lowBandHz = 300.0;
constexpr double highBandHz = 3500.0;

struct Biquad
{
    explicit Biquad (const juce::IIRCoefficients& coefficients)
    {
        for (int i = 0; i < 5; ++i)
            c[i] = coefficients.coefficients[i];
    }

    double process (double in)
    {
        const double out = c[0] * in + z1;
        z1 = c[1] * in - c[3] * out + z2;
        z2 = c[2] * in - c[4] * out;
        return out;
    }

    double c[5];
    double z1 = 0.0, z2 = 0.0;
};
}

std::vector<RegionAnalysisEngine::Frame> RegionAnalysisEngine::measureFrames (const juce::AudioBuffer<float>& buffer, double sampleRate, int frameSize)
{
    const int numSamples = buffer.getNumSamples();
    const float* left = buffer.getReadPointer (0);
    const float* right = buffer.getNumChannels() > 1 ? buffer.getReadPointer (1) : left;

    Biquad lowPass (juce::IIRCoefficients::makeLowPass (sampleRate, juce::jmin (lowBandHz, sampleRate * 0.45)));
    Biquad highPass (juce::IIRCoefficients::makeHighPass (sampleRate, juce::jmin (highBandHz, sampleRate * 0.45)));

    std::vector<Frame> frames ((size_t) ((numSamples + frameSize - 1) / frameSize));
    double previous = 0.0;
    for (size_t f = 0; f < frames.size(); ++f)
    {
        auto& frame = frames[f];
        const int end = juce::jmin (numSamples, ((int) f + 1) * frameSize);
        for (int i = (int) f * frameSize; i < end; ++i)
        {
            const double mono = ((double) left[i] + right[i]) * 0.5;
            const double side = ((double) left[i] - right[i]) * 0.5;
            const double low = lowPass.process (mono);
            const double high = highPass.process (mono);
            frame.energy += mono * mono;
            frame.side += side * side;
            frame.low += low * low;
            frame.high += high * high;
            frame.zeroCrossings += (mono >= 0.0) != (previous >= 0.0);
            previous = mono;
        }
    }
    return frames;
}

// The sample where the sound that peaks in this frame sets in
int RegionAnalysisEngine::findOnset (const juce::AudioBuffer<float>& buffer, double sampleRate, int frameSize, int peakFrame)
{
    const int end = juce::jmin (buffer.getNumSamples(), (peakFrame + 1) * frameSize);
    const int begin = juce::jmax (0, (peakFrame - 2) * frameSize);

    auto level = [&buffer] (int i)
    {
        float l = 0.0f;
        for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
            l = juce::jmax (l, std::abs (buffer.getSample (ch, i)));
        return l;
    };

    float peak = 0.0f;
    for (int i = begin; i < end; ++i)
        peak = juce::jmax (peak, level (i));

    int onset = begin;
    while (onset < end - 1 && level (onset) < peak * 0.1f)
        ++onset;

    // Sound all the way: start at the loudest frame itself
    if (onset == begin && begin > 0)
        onset = peakFrame * frameSize;

    return juce::jmax (0, onset - juce::roundToInt (sampleRate * 0.001));
}

RegionAnalysisEngine::Candidate RegionAnalysisEngine::describe (const Frame* frames, int numFrames, int frameSize, double sampleRate)
{
    double energy = 0.0, low = 0.0, high = 0.0, side = 0.0, crossings = 0.0;
    for (int i = 0; i < numFrames; ++i)
    {
        energy += frames[i].energy;
        low += frames[i].low;
        high += frames[i].high;
        side += frames[i].side;
        crossings += frames[i].zeroCrossings;
    }

    // How much the level moves from one 20 ms stretch to the next
    constexpr int stretch = 4;
    double levelSum = 0.0, levelChange = 0.0, previousLevel = 0.0;
    int stretches = 0;
    for (int i = 0; i + stretch <= numFrames; i += stretch, ++stretches)
    {
        double e = 0.0;
        for (int k = 0; k < stretch; ++k)
            e += frames[i + k].energy;
        const double level = std::sqrt (e);
        levelSum += level;
        if (stretches > 0)
            levelChange += std::abs (level - previousLevel);
        previousLevel = level;
    }

    const double samples = (double) numFrames * frameSize;
    Candidate c;
    c.rms = (float) std::sqrt (energy / samples);
    c.lowRatio = (float) (low / (energy + 1.0e-9));
    c.highRatio = (float) (high / (energy + 1.0e-9));
    c.midRatio = juce::jmax (0.0f, 1.0f - c.lowRatio - c.highRatio);
    c.brightness = c.highRatio;
    c.zeroCrossingHz = (float) (crossings * 0.5 * sampleRate / samples);
    c.stereoWidth = (float) (std::sqrt (side) / (std::sqrt (energy) + std::sqrt (side) + 1.0e-9));
    c.variation = (float) (levelChange / (levelSum + 1.0e-9));
    return c;
}

RegionAnalysisEngine::RegionAnalysisEngine() = default;
RegionAnalysisEngine::~RegionAnalysisEngine() = default;

std::vector<RegionMarker> RegionAnalysisEngine::findRegions (const juce::AudioBuffer<float>& buffer, double sampleRate)
{
    std::vector<RegionMarker> selectedRegions;
    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numSamples <= 0 || numChannels <= 0)
        return selectedRegions;

    if (sampleRate <= 0.0)
        sampleRate = 44100.0;

    const int frameSize = juce::jmax (1, juce::roundToInt (sampleRate * frameSeconds));
    const auto frames = measureFrames (buffer, sampleRate, frameSize);
    const int numFrames = (int) frames.size();
    const int regionFrames = juce::jlimit (1, numFrames, juce::roundToInt (regionSeconds / frameSeconds));
    const int minFrames = juce::jmin (regionFrames, juce::roundToInt (0.1 / frameSeconds));
    const int cellFrames = juce::jmax (1, juce::roundToInt (0.125 / frameSeconds));
    const double quietest = 0.002 * 0.002 * frameSize;

    auto energyAt = [&] (int f) { return f >= 0 && f < numFrames ? frames[(size_t) f].energy : 0.0; };

    std::vector<Candidate> candidates;
    candidates.reserve ((size_t) (numFrames / cellFrames + 1));

    for (int cell = 0; cell < numFrames; cell += cellFrames)
    {
        int peak = cell;
        for (int f = cell; f < juce::jmin (numFrames, cell + cellFrames); ++f)
            if (energyAt (f) > energyAt (peak))
                peak = f;

        // Not the tail of something louder just before
        double before = 0.0;
        for (int f = peak - 4; f < peak; ++f)
            before = juce::jmax (before, energyAt (f));
        if (energyAt (peak) < quietest || before > energyAt (peak) * 1.5)
            continue;

        const int start = findOnset (buffer, sampleRate, frameSize, peak);
        const int startFrame = start / frameSize;

        // Ends before anything louder than its own start
        int endFrame = juce::jmin (numFrames, startFrame + regionFrames);
        for (int f = peak + 1; f < endFrame; ++f)
            if (energyAt (f) > energyAt (peak) * 2.0)
                endFrame = f - 2;
        if (endFrame - startFrame < minFrames)
            continue;

        auto candidate = describe (frames.data() + startFrame, endFrame - startFrame, frameSize, sampleRate);
        candidate.timePosition = (float) startFrame / (float) numFrames;
        candidate.marker.sampleIndex = start;
        candidate.marker.lengthInSamples = juce::jmin (numSamples - start, endFrame * frameSize - start + (endFrame == startFrame + regionFrames ? start % frameSize : 0));
        candidate.marker.confidence = candidate.rms + candidate.variation * 0.5f + candidate.stereoWidth * 0.25f;
        candidate.marker.category = classifyRegion (candidate);

        // The same hit found from two cells
        if (! candidates.empty() && start - candidates.back().marker.sampleIndex < juce::roundToInt (sampleRate * 0.06))
        {
            if (candidate.marker.confidence > candidates.back().marker.confidence)
                candidates.back() = candidate;
            continue;
        }
        candidates.push_back (candidate);
    }

    if (candidates.empty())
    {
        selectedRegions.push_back ({ 0, juce::jmin (numSamples, regionFrames * frameSize), 1.0f, "texture" });
        return selectedRegions;
    }

    std::sort (candidates.begin(), candidates.end(), [] (const Candidate& a, const Candidate& b)
    {
        return a.marker.confidence > b.marker.confidence;
    });

    std::vector<Candidate> selected;
    selected.reserve (16);
    selected.push_back (candidates.front());

    while (selected.size() < 16 && selected.size() < candidates.size())
    {
        int bestIndex = -1;
        float bestScore = -1.0f;

        for (size_t i = 0; i < candidates.size(); ++i)
        {
            const auto& candidate = candidates[i];
            bool alreadySelected = false;
            float minDistance = std::numeric_limits<float>::max();

            for (const auto& chosen : selected)
            {
                if (candidate.marker.sampleIndex == chosen.marker.sampleIndex)
                {
                    alreadySelected = true;
                    break;
                }

                minDistance = juce::jmin (minDistance, featureDistance (candidate, chosen));
            }

            if (alreadySelected)
                continue;

            const float score = minDistance * 0.72f + candidate.marker.confidence * 0.28f;
            if (score > bestScore)
            {
                bestScore = score;
                bestIndex = (int) i;
            }
        }

        if (bestIndex < 0)
            break;

        selected.push_back (candidates[(size_t) bestIndex]);
    }

    std::sort (selected.begin(), selected.end(), [] (const Candidate& a, const Candidate& b)
    {
        return a.marker.sampleIndex < b.marker.sampleIndex;
    });

    selectedRegions.reserve (selected.size());
    for (const auto& candidate : selected)
        selectedRegions.push_back (candidate.marker);

    return selectedRegions;
}

float RegionAnalysisEngine::featureDistance (const Candidate& a, const Candidate& b)
{
    const float loudness = std::abs (a.rms - b.rms) * 3.0f;
    const float brightness = std::abs (a.brightness - b.brightness);
    const float low = std::abs (a.lowRatio - b.lowRatio);
    const float mid = std::abs (a.midRatio - b.midRatio);
    const float high = std::abs (a.highRatio - b.highRatio);
    const float noise = std::abs (a.zeroCrossingHz - b.zeroCrossingHz) / 11025.0f;
    const float width = std::abs (a.stereoWidth - b.stereoWidth);
    const float variation = std::abs (a.variation - b.variation);
    const float time = std::abs (a.timePosition - b.timePosition) * 0.35f;

    return loudness + brightness + low + mid + high + noise + width + variation + time;
}

juce::String RegionAnalysisEngine::classifyRegion (const Candidate& candidate)
{
    if (candidate.lowRatio > 0.50f && candidate.lowRatio > candidate.highRatio * 1.4f)
        return "body";
    if (candidate.highRatio > 0.48f || candidate.zeroCrossingHz > 5500.0f)
        return "noise";
    if (candidate.variation > 0.2f || candidate.stereoWidth > 0.28f)
        return "motion";
    return "grit";
}
