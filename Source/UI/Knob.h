#pragma once

#include <JuceHeader.h>

// A rotary slider with its label, attached to a parameter
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& stateToUse, const juce::String& parameterID,
          const juce::String& labelText, const juce::String& suffix = {})
        : state (stateToUse)
    {
        slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour::fromString ("#FFA0A0A0"));
        slider.setColour (juce::Slider::rotarySliderFillColourId, juce::Colour::fromString ("#FFC4A673"));
        slider.setTextValueSuffix (suffix);
        addAndMakeVisible (slider);

        label.setText (labelText, juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, juce::Colour::fromString ("#FFA0A0A0"));
        addAndMakeVisible (label);

        attach (parameterID);
    }

    void attach (const juce::String& parameterID)
    {
        attachment.reset();
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, parameterID, slider);
    }

    void setLayout (float newScale, bool labelOnLeft)
    {
        scale = newScale;
        sideLabel = labelOnLeft;
        resized();
    }

    void resized() override
    {
        auto area = getLocalBounds();
        label.setFont (juce::FontOptions ((sideLabel ? 10.0f : 9.0f) * scale).withStyle ("Bold"));
        label.setJustificationType (sideLabel ? juce::Justification::centredRight : juce::Justification::centred);
        label.setBounds (sideLabel ? area.removeFromLeft (juce::roundToInt (75.0f * scale))
                                   : area.removeFromTop (juce::roundToInt (16.0f * scale)));
        slider.setTextBoxStyle (sideLabel ? juce::Slider::TextBoxLeft : juce::Slider::TextBoxBelow, false,
                                juce::roundToInt (juce::jmax (45.0f, (sideLabel ? 45.0f : 70.0f) * scale)), juce::roundToInt (juce::jmax (13.0f, 14.0f * scale)));
        slider.setBounds (area);
    }

private:
    juce::AudioProcessorValueTreeState& state;
    juce::Slider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    float scale = 1.0f;
    bool sideLabel = false;
};
