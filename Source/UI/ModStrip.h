#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

namespace theme { const juce::Colour mod { 0xffd23a8e }; } // everything modulation

// The Mod tab under the pads (mockup 2, 2026-12-24): five sources side by side. Drag one by its
// name onto a knob of the pad panel; the panel shows and edits the amounts around its knobs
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

    void showPad (int pad);
    void update();
    int getSource() const { return source; }
    void setSource (int);
    bool isWholeKit() const { return wholeKit; }
    void setWholeKit (bool);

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
    void write (ModKnob, float value);
    int pillAt (juce::Point<int>) const;

    GranularDrumsProcessor& processor;
    int pad = 0, source = 0, pressed = -1;
    bool wholeKit = false, dragging = false;
    PadModulation shown;
    std::array<Card, numModSources> cards;
    juce::OwnedArray<Knob> knobs;
    juce::TextButton padButton { "Pad 1" }, kitButton { "Whole kit" }, clearButton { "Clear all" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModStrip)
};
