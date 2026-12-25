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

    // How far a hit can be seen: to its last sample over 3 % of the loudest
    static int soundingLength (const juce::AudioBuffer<float>& hit)
    {
        const int length = hit.getNumSamples();
        const float least = 0.03f * hit.getMagnitude (0, length);
        for (int i = length; --i > 0;)
            for (int ch = 0; ch < hit.getNumChannels(); ++ch)
                if (std::abs (hit.getSample (ch, i)) > least)
                    return i + 1;
        return length;
    }

    void draw (juce::Graphics& g, juce::Rectangle<float> area) const
    {
        g.fillPath (outline (area, 0.5f));
    }

    // In a colour, with a line around it that is all that's left where the sound is quiet
    void drawOutlined (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, juce::Colour line, float thickness) const
    {
        const auto path = outline (area.reduced (thickness * 0.5f), 0.2f);
        g.setColour (fill);
        g.fillPath (path);
        g.setColour (line);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved));
    }

private:
    juce::Path outline (juce::Rectangle<float> area, float least) const
    {
        juce::Path path;
        if (columns.size() < 2)
            return path;
        const float step = area.getWidth() / (float) (columns.size() - 1), half = area.getHeight() * 0.5f;
        const float middle = area.getCentreY();
        for (size_t i = 0; i < columns.size(); ++i)
        {
            const juce::Point<float> p (area.getX() + (float) i * step, middle - juce::jmax (least, columns[i].getEnd() * half));
            if (i == 0) path.startNewSubPath (p); else path.lineTo (p);
        }
        for (size_t i = columns.size(); i-- > 0;)
            path.lineTo (area.getX() + (float) i * step, middle + juce::jmax (least, -columns[i].getStart() * half));
        path.closeSubPath();
        return path;
    }
};
