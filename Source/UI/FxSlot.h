#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

// A place for one effect: a column on the Effects page, or a small one in a send channel of the
// Mixer (compact). Empty it is dashed and a click picks an effect; each effect is at most once
// in the same rack. Slots are numbered as in FxRack.h: the kit's, then each send's.
class FxSlot : public juce::Component
{
public:
    enum class Style { column, compact };
    FxSlot (GranularDrumsProcessor&, int slot, Style);

    static int typeOf (GranularDrumsProcessor&, int slot);
    static bool isOn (GranularDrumsProcessor&, int slot);
    // An effect starts from its own defaults, on; one undo step
    static void setEffect (GranularDrumsProcessor&, int slot, int type);

    void refresh (bool force = false); // what the host or an undo changed
    void setNextFree (bool next);      // the first free one of its rack stands out
    void showAddMenu();
    std::function<void()> onChanged; // another effect is in it, or none

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void mouseUp (const juce::MouseEvent&) override;

private:
    void showModeMenu();
    void changeEffect (int newType);
    void paintEmpty (juce::Graphics&);

    GranularDrumsProcessor& processor;
    const int slot;
    const bool compact;
    int type = -1, mode = 0;
    bool on = true, nextFree = false;
    std::array<float, fx::numKnobs> shownKnobs {};
    juce::TextButton modeButton;
    std::array<juce::Slider, fx::numKnobs> knobs;
    std::array<juce::Label, fx::numKnobs> names;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, fx::numKnobs> attachments;
    juce::Slider mix;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;
    juce::Rectangle<int> titleRow, picture, mixRow, powerArea, removeArea;
};
