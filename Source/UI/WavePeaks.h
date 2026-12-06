#pragma once

#include "../DSP/SampleData.h"
#include <vector>

// The peaks of a stretch of sound, found once and drawn at any size
struct WavePeaks
{
    std::vector<juce::Range<float>> columns;

    void find (const juce::AudioBuffer<float>& buffer, int start, int length, int numColumns)
    {
        columns.clear();
        length = juce::jmin (length, buffer.getNumSamples() - start);
        if (start < 0 || length <= 0 || buffer.getNumChannels() == 0)
            return;

        const float* data = buffer.getReadPointer (0);
        float peak = 0.0001f;
        for (int c = 0; c < numColumns; ++c)
        {
            const int from = start + (int) ((juce::int64) c * length / numColumns);
            const int to = juce::jmax (from + 1, start + (int) ((juce::int64) (c + 1) * length / numColumns));
            float low = 0.0f, high = 0.0f;
            for (int i = from; i < to; ++i)
                if (std::isfinite (data[i]))
                {
                    low = juce::jmin (low, data[i]);
                    high = juce::jmax (high, data[i]);
                }
            columns.push_back ({ low, high });
            peak = juce::jmax (peak, -low, high);
        }
        for (auto& c : columns)
            c = { c.getStart() / peak, c.getEnd() / peak };
    }

    // A rendered hit over a fixed span of time, so that longer hits look longer; silent after it ends
    void findHit (const juce::AudioBuffer<float>& hit, int spanInSamples, int numColumns)
    {
        columns.clear();
        if (hit.getNumChannels() == 0 || hit.getNumSamples() < 2 || spanInSamples <= 0)
            return;
        float peak = 0.0001f;
        for (int c = 0; c < numColumns; ++c)
        {
            const int from = (int) ((juce::int64) c * spanInSamples / numColumns);
            const int to = juce::jmin (hit.getNumSamples(), juce::jmax (from + 1, (int) ((juce::int64) (c + 1) * spanInSamples / numColumns)));
            float low = 0.0f, high = 0.0f;
            for (int ch = 0; ch < hit.getNumChannels(); ++ch)
            {
                const float* data = hit.getReadPointer (ch);
                for (int i = from; i < to; ++i)
                    if (std::isfinite (data[i]))
                    {
                        low = juce::jmin (low, data[i]);
                        high = juce::jmax (high, data[i]);
                    }
            }
            columns.push_back ({ low, high });
            peak = juce::jmax (peak, -low, high);
        }
        for (auto& c : columns)
            c = { c.getStart() / peak, c.getEnd() / peak };
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        if (columns.size() < 2)
            return;
        const float step = area.getWidth() / (float) (columns.size() - 1), half = area.getHeight() * 0.5f;
        const float middle = area.getCentreY();
        juce::Path path;
        for (size_t i = 0; i < columns.size(); ++i)
        {
            const juce::Point<float> p (area.getX() + (float) i * step, middle - juce::jmax (0.5f, columns[i].getEnd() * half));
            if (i == 0) path.startNewSubPath (p); else path.lineTo (p);
        }
        for (size_t i = columns.size(); i-- > 0;)
            path.lineTo (area.getX() + (float) i * step, middle + juce::jmax (0.5f, -columns[i].getStart() * half));
        path.closeSubPath();
        g.fillPath (path);
    }
};
