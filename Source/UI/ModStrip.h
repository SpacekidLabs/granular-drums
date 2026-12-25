#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

namespace theme
{
    // Every source has its own, in the Mod tab and around the knobs it moves
    inline juce::Colour modSource (int source)
    {
        constexpr juce::uint32 colours[] = { 0xff1f9d63, 0xff2f6feb, 0xff7a3bd0, 0xffd9651a, 0xffd23a8e };
        static_assert (std::size (colours) == numModSources);
        return juce::Colour (colours[source]);
    }
}

// The Mod tab under the pads (mockup 2, 2026-12-24): five sources side by side, the same ones for
// the whole kit. Drag one by its name onto a knob of the pad panel; the panel shows and edits the
// amounts around its knobs, each pad its own
class ModStrip : public juce::Component
{
public:
    explicit ModStrip (GranularDrumsProcessor&);
    ~ModStrip() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

    // Opened, with All pads on: the sources in a panel of their own, over the bar with the tabs
    void setOpen (bool);
    static constexpr int openedPanel = 112, openedBar = 122; // the panel's height, and the bar's place in here

    void showPad (int pad);
    void update();
    int getSource() const { return source; }
    void setSource (int);

    std::function<void()> onSourceChosen;
    std::function<void (int source, const juce::MouseEvent&, bool dropped)> onDragged;

    juce::Rectangle<int> pillBounds (int source) const;
    // Dots and name, wherever a source is drawn
    static void drawPill (juce::Graphics&, juce::Rectangle<float>, int source, bool chosen);
    static int pillWidth (int source);

private:
    class Knob;
    struct Card
    {
        juce::Rectangle<int> area, pill, menu, picture;
        int shape = -1; // the ModKnob its menu sets, or -1
    };
    void drawPicture (juce::Graphics&, int source, juce::Rectangle<float>) const;
    void showShapes (int source);
    void showClearMenu();
    bool isConnected (int source) const; // on this pad
    void write (ModKnob, float value);
    int pillAt (juce::Point<int>) const;

    GranularDrumsProcessor& processor;
    int pad = 0, source = 0, pressed = -1;
    bool open = false, dragging = false, anywhere = false; // anywhere: something is connected on some pad
    PadModulation shown;
    std::array<Card, numModSources> cards;
    juce::OwnedArray<Knob> knobs;
    juce::TextButton clearButton { "Disconnect" };
    juce::Rectangle<int> hint;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModStrip)
};
