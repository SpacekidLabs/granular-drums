#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

// A parameter as a name, a track and a value. It can also edit that parameter's lock
// on one sequencer step.
class ValueSlider : public juce::Component
{
public:
    enum class Style { row, stacked };

    ValueSlider (GranularDrumsProcessor& p, const juce::String& id, const juce::String& nameToShow, const juce::String& unitToShow, Style styleToUse)
        : processor (p), parameter (id), name (nameToShow), unit (unitToShow), style (styleToUse)
    {
        slider.setTitle (name);
        slider.setSliderStyle (juce::Slider::LinearHorizontal);
        slider.setTextBoxStyle (style == Style::row ? juce::Slider::TextBoxRight : juce::Slider::TextBoxAbove, false, style == Style::row ? 58 : 50, 18);
        addAndMakeVisible (slider);
        label.setFont (theme::font (13.0f));
        label.setBorderSize ({});
        label.setMinimumHorizontalScale (0.8f);
        label.setText (name, juce::dontSendNotification);
        label.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (label);
    }

    const juce::String& getParameter() const { return parameter; }

    // Pad parameters end in the pad's number; the others have pad -1
    void showParameter (int pad = -1)
    {
        locked = false;
        bind (pad);
        label.setText (name, juce::dontSendNotification);
    }

    void showLock (StepLock lockToShow, int pad, int step)
    {
        bind (pad);
        attachment.reset(); // the range and the text stay
        lock = lockToShow;
        lockPad = pad;
        lockStep = step;
        locked = true;
        slider.setDoubleClickReturnValue (false, 0.0);
        slider.onValueChange = [this] { write ((float) slider.getValue()); };
        slider.onDoubleClick = [this] { write (StepLocks::unlocked); };
        refreshLock();
    }

    // Call while showing a lock: the step or the pad's own setting may change elsewhere
    void refreshLock()
    {
        if (! locked || slider.isMouseButtonDown())
            return;
        const auto step = processor.getSequencerStep (lockPad, lockStep);
        auto* p = processor.getAPVTS().getParameter (stepLockParameter (lock, lockPad));
        const bool held = step.locks.isLocked (lock);
        slider.setValue (held ? step.locks[lock] : p->convertFrom0to1 (p->getValue()), juce::dontSendNotification);
        label.setText (held ? name + " *" : name, juce::dontSendNotification);
    }

    void setUsable (bool usable)
    {
        slider.setEnabled (usable);
        setAlpha (usable ? 1.0f : 0.4f);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        if (style == Style::row)
        {
            label.setBounds (area.removeFromLeft (64));
            slider.setBounds (area);
        }
        else
        {
            slider.setBounds (area);
            label.setBounds (area.removeFromTop (18).withTrimmedRight (50));
        }
    }

private:
    struct ClickableSlider : juce::Slider
    {
        std::function<void()> onDoubleClick;
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (onDoubleClick)
                onDoubleClick();
            else
                juce::Slider::mouseDoubleClick (e);
        }
    };

    void bind (int pad)
    {
        slider.onValueChange = nullptr;
        slider.onDoubleClick = nullptr;
        attachment.reset();
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.getAPVTS(), pad < 0 ? parameter : parameter + juce::String (pad), slider);
        if (unit == "%")
        {
            slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
            slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() * 0.01; };
        }
        else
        {
            slider.setTextValueSuffix (unit);
        }
        slider.updateText();
    }

    void write (float value)
    {
        auto step = processor.getSequencerStep (lockPad, lockStep);
        step.locks[lock] = value;
        processor.setSequencerStep (lockPad, lockStep, step);
        label.setText (step.locks.isLocked (lock) ? name + " *" : name, juce::dontSendNotification);
    }

    GranularDrumsProcessor& processor;
    juce::String parameter, name, unit;
    Style style;
    ClickableSlider slider;
    juce::Label label;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    bool locked = false;
    StepLock lock = StepLock::pitch;
    int lockPad = 0, lockStep = 0;
};
