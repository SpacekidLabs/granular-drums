#pragma once

#include "../PluginProcessor.h"
#include "Theme.h"

// A parameter as a name, a track and a value. It can also edit that parameter's lock
// on one sequencer step.
class ValueSlider : public juce::Component
{
public:
    enum class Style { row, stacked, knob };

    ValueSlider (GranularDrumsProcessor& p, const juce::String& id, const juce::String& nameToShow, const juce::String& unitToShow, Style styleToUse)
        : processor (p), parameter (id), name (nameToShow), unit (unitToShow), style (styleToUse)
    {
        slider.setTitle (name);
        if (style == Style::knob)
        {
            // Up/down or left/right drags turn it (pad panel, 2026-12-11)
            slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
            slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
        }
        else
        {
            slider.setSliderStyle (juce::Slider::LinearHorizontal);
            slider.setTextBoxStyle (style == Style::row ? juce::Slider::TextBoxRight : juce::Slider::TextBoxAbove, false, style == Style::row ? 58 : 50, 18);
        }
        addAndMakeVisible (slider);
        label.setFont (theme::font (13.0f));
        label.setBorderSize ({});
        label.setMinimumHorizontalScale (0.8f);
        label.setText (name, juce::dontSendNotification);
        label.setInterceptsMouseClicks (false, false);
        if (style == Style::knob)
        {
            label.setFont (theme::font (12.0f));
            label.setJustificationType (juce::Justification::centred);
        }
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

    // hit: which hit of a ratchet; 0 is the first, and the whole step without one
    void showLock (StepLock lockToShow, int pad, int step, int hit = 0)
    {
        lockHit = hit;
        bind (pad);
        attachment.reset(); // the range and the text stay
        lock = lockToShow;
        lockPad = pad;
        lockStep = step;
        locked = true;
        slider.setDoubleClickReturnValue (false, 0.0);
        slider.onValueChange = [this] { write ((float) slider.getValue()); };
        slider.onDoubleClick = [this] { write (StepLocks::unlocked); };
        // A drag is one undo step (#48)
        slider.onDragStart = [this] { processor.beginEdit(); };
        slider.onDragEnd = [this] { processor.endEdit(); };
        refreshLock();
    }

    // Call while showing a lock: the step or the pad's own setting may change elsewhere
    void refreshLock()
    {
        if (! locked || slider.isMouseButtonDown())
            return;
        const auto step = processor.getSequencerStep (lockPad, lockStep);
        auto* p = processor.getAPVTS().getParameter (stepLockParameter (lock, lockPad));
        const bool held = step.ownLocks (lockHit).isLocked (lock);
        const auto inForce = step.locksOf (lockHit); // a later hit follows the first's lock
        slider.setValue (inForce.isLocked (lock) ? inForce[lock] : p->convertFrom0to1 (p->getValue()), juce::dontSendNotification);
        label.setText (held ? name + " *" : name, juce::dontSendNotification);
    }

    // Call when the pad's sound or the kit's character may have changed: with Character: Source
    // the cutoff follows the recording and a snare's body never goes to nothing, and the knob
    // says what is heard
    void refreshCharacter()
    {
        auto& properties = slider.getProperties();
        const auto sound = shownPad >= 0 && (parameter == "cutoff" || parameter == "body") ? processor.getPlayedSound (shownPad) : nullptr;
        const bool source = sound != nullptr && sound->isSource;
        cutoffRatio = source && parameter == "cutoff" ? sound->cutoffRatio : 1.0f;
        bodyFloor = source && parameter == "body" ? SourceCharacter::bodyLevel (roleShape (shownPad).role, 0.0f) : 0.0f;
        properties.set ("shift", std::log (cutoffRatio) / std::log (1000.0f)); // the cutoff's range: 20 Hz to 20 kHz
        properties.set ("floor", bodyFloor);
        slider.updateText();
        slider.repaint();
    }

    void setSpokenName (const juce::String& full) { slider.setTitle (full); }

    // The knob's arc
    void setAccent (juce::Colour colour) { slider.setColour (juce::Slider::rotarySliderFillColourId, colour); }

    void setUsable (bool usable)
    {
        slider.setEnabled (usable);
        setAlpha (usable ? 1.0f : 0.4f);
    }

    void resized() override
    {
        auto area = getLocalBounds();
        if (style == Style::knob)
        {
            // knob, then its name, then its value
            slider.setBounds (area);
            label.setBounds (area.getX(), area.getBottom() - 34, area.getWidth(), 16);
        }
        else if (style == Style::row)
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
        slider.onDragStart = nullptr;
        slider.onDragEnd = nullptr;
        attachment.reset();
        attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            processor.getAPVTS(), pad < 0 ? parameter : parameter + juce::String (pad), slider);
        if (unit == "%")
        {
            slider.textFromValueFunction = [this] (double v) { return juce::String (juce::roundToInt (juce::jmax ((double) bodyFloor, v) * 100.0)) + "%"; };
            slider.valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() * 0.01; };
        }
        else if (parameter == "cutoff")
        {
            auto* p = processor.getAPVTS().getParameter (parameter + juce::String (pad));
            slider.textFromValueFunction = [this, p] (double v) { return p->getText (p->convertTo0to1 (juce::jlimit (20.0f, 20000.0f, (float) v * cutoffRatio)), 0); };
            slider.valueFromTextFunction = [this, p] (const juce::String& t) { return p->convertFrom0to1 (p->getValueForText (t)) / cutoffRatio; };
        }
        else
        {
            slider.setTextValueSuffix (unit);
        }
        shownPad = pad;
        refreshCharacter();
    }

    void write (float value)
    {
        // Typed or double-clicked, it is an undo step of its own
        const bool alone = ! slider.isMouseButtonDown();
        if (alone)
            processor.beginEdit();
        processor.changeLockedSteps (lockPad, lockStep, lockHit, [&] (StepLocks& locks) { locks[lock] = value; });
        if (alone)
            processor.endEdit();
        const auto step = processor.getSequencerStep (lockPad, lockStep);
        label.setText (step.ownLocks (lockHit).isLocked (lock) ? name + " *" : name, juce::dontSendNotification);
    }

    GranularDrumsProcessor& processor;
    juce::String parameter, name, unit;
    Style style;
    ClickableSlider slider;
    juce::Label label;
    int shownPad = -1;
    float cutoffRatio = 1.0f, bodyFloor = 0.0f;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    bool locked = false;
    StepLock lock = StepLock::pitch;
    int lockPad = 0, lockStep = 0, lockHit = 0;
};
