#pragma once

#include <JuceHeader.h>

// Light panels with bold ink outlines. The role colours are in PadRole.h.
namespace theme
{
    const juce::Colour ground { 0xffe3e9ef };
    const juce::Colour panel { 0xfffbfcfd };
    const juce::Colour ink { 0xff17181f };
    const juce::Colour mute { 0xff545a67 };
    const juce::Colour well { 0xffd3dbe4 };
    const juce::Colour stepOn { 0xfff3f5f8 };
    const juce::Colour chosen { 0xff2f6feb };
    const juce::Colour solo { 0xfff2c94c };

    // Sizes are for a window 1100 wide; the whole editor is scaled
    constexpr int width = 1100;
    constexpr int height = 770;
    constexpr float outline = 2.0f;

    enum class Weight { medium, demi, bold };

    inline juce::Font font (float size, Weight weight = Weight::medium)
    {
        const char* styles[] = { "Medium", "Demi Bold", "Bold" };
        return juce::Font (juce::FontOptions().withName ("Avenir Next Condensed").withStyle (styles[(int) weight]).withPointHeight (size));
    }

    inline void drawBox (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour fill, float corner, float line = outline, juce::Colour lineColour = ink)
    {
        area = area.reduced (line * 0.5f);
        g.setColour (fill);
        g.fillRoundedRectangle (area, corner);
        g.setColour (lineColour);
        g.drawRoundedRectangle (area, corner, line);
    }

    // A start or end point close to the end of its box: the line melts into the box's edge, which takes
    // its place. Two lines beside each other looked like a black bar (2026-12-25)
    inline float endLineAlpha (float fromEnd, float whole)
    {
        const float t = juce::jlimit (0.0f, 1.0f, (fromEnd - 2.0f) / (whole - 2.0f));
        return t * t * (3.0f - 2.0f * t);
    }

    inline void drawPanel (juce::Graphics& g, juce::Rectangle<int> area) { drawBox (g, area.toFloat(), panel, 10.0f); }
}
