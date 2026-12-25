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
        showLook (Look::plain);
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
        showLook (held ? Look::locked : Look::unlocked);
    }

    // Under the slider: what is locked has its value on the pad's colour
    void paint (juce::Graphics& g) override
    {
        if (look != Look::locked || style != Style::knob)
            return;
        const float w = juce::GlyphArrangement::getStringWidth (theme::font (13.0f, theme::Weight::bold), slider.getTextFromValue (slider.getValue())) + 12.0f;
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
        g.fillRoundedRectangle (getLocalBounds().toFloat().removeFromBottom (16.0f).withSizeKeepingCentre (juce::jmin ((float) getWidth(), w), 16.0f), 4.0f);
    }

    // Of a one-shot of the pad's own: Start and End in time, and Hold up to its end. 0: a slice
    void setOwnSeconds (double seconds)
    {
        ownSeconds = seconds;
        slider.updateText();
    }

    // Right-click on the knob
    void setRightClick (std::function<void()> f) { slider.onRightClick = std::move (f); }

    // On the opened Mod page (Style::knob)
    void setLarge()
    {
        foot = 45;
        label.setFont (theme::font (15.0f, theme::Weight::demi));
        slider.getProperties().set ("large", true);
        slider.getProperties().set ("textSize", 14.0f);
        resized();
    }
    bool isLarge() const { return foot > 34; }
    static constexpr int largeHeight = 88 + 45;

    // Where the knob is drawn, for what goes around it (Style::knob)
    juce::Point<float> getKnobCentre() const { return { (float) getWidth() * 0.5f, (float) (getHeight() - foot) * 0.5f }; }
    float getKnobRadius() const { return (float) juce::jmin (getWidth(), getHeight() - foot) * 0.5f - 2.0f; }

    // Call when the pad's sound or the kit's character may have changed: with Character: Source
    // the cutoff follows the recording and a snare's body never goes to nothing, and the knob
    // says what is heard
    void refreshCharacter()
    {
        auto& properties = slider.getProperties();
        const auto sound = shownPad >= 0 && (parameter == "cutoff" || parameter == "body") ? processor.getPlayedSound (shownPad) : nullptr;
        const bool source = sound != nullptr && sound->isSource;
        cutoffRatio = source && parameter == "cutoff" ? sound->cutoffRatio : 1.0f;
        bodyFloor = source && parameter == "body" ? SourceCharacter::bodyLevel (processor.padShape (shownPad).role, 0.0f) : 0.0f;
        properties.set ("shift", std::log (cutoffRatio) / std::log (1000.0f)); // the cutoff's range: 20 Hz to 20 kHz
        properties.set ("floor", bodyFloor);
        slider.updateText();
        slider.repaint();
    }

    void setTooltip (const juce::String& tip) { slider.setTooltip (tip); }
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
            label.setBounds (isLarge() ? area.withTrimmedTop (area.getHeight() - 37).withHeight (18) : area.withTrimmedTop (area.getHeight() - 34).withHeight (16));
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
        std::function<void()> onDoubleClick, onRightClick;
        bool rightClicked = false;
        void mouseDown (const juce::MouseEvent& e) override
        {
            rightClicked = e.mods.isPopupMenu() && onRightClick;
            if (rightClicked)
                onRightClick();
            else
                juce::Slider::mouseDown (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override { if (! rightClicked) juce::Slider::mouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override { if (! rightClicked) juce::Slider::mouseUp (e); }
        void mouseDoubleClick (const juce::MouseEvent& e) override
        {
            if (rightClicked)
                return;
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
        if (pad >= 0) // a double click gives what is right for its kind, wherever the pad was moved
        {
            const auto* p = processor.getAPVTS().getParameter (parameter + juce::String (processor.getPadKind (pad)));
            slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
        }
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
        else if (parameter == "hold")
        {
            // All the way up a one-shot of the pad's own plays to its end
            auto* p = processor.getAPVTS().getParameter (parameter + juce::String (pad));
            slider.textFromValueFunction = [this, p] (double v) { return ownSeconds > 0.0 && v >= longestHoldMs ? juce::String ("Full") : p->getText (p->convertTo0to1 ((float) v), 0) + unit; };
            slider.valueFromTextFunction = [] (const juce::String& t) { return t.trim().equalsIgnoreCase ("full") ? (double) longestHoldMs : t.getDoubleValue(); };
        }
        else if (parameter == "sampleStart" || parameter == "sampleEnd")
        {
            slider.textFromValueFunction = [this] (double v)
            {
                const double seconds = v * ownSeconds;
                return seconds < 0.9995 ? juce::String (juce::roundToInt (seconds * 1000.0)) + " ms" : juce::String (seconds, 2) + " s";
            };
            slider.valueFromTextFunction = [this] (const juce::String& t)
            {
                const double seconds = t.getDoubleValue() * (t.containsIgnoreCase ("s") && ! t.containsIgnoreCase ("ms") ? 1.0 : 0.001);
                return ownSeconds > 0.0 ? seconds / ownSeconds : 0.0;
            };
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
        showLook (step.ownLocks (lockHit).isLocked (lock) ? Look::locked : Look::unlocked);
        repaint(); // the box is as wide as the value
    }

    // A step's knob is filled with the pad's colour once it is locked, and grey until then
    // (mockup "Knobs in groups", 2026-12-25)
    enum class Look { plain, unlocked, locked };
    void showLook (Look newLook)
    {
        if (std::exchange (look, newLook) == newLook)
            return;
        slider.getProperties().set ("look", (int) look);
        for (auto* c : slider.getChildren())
            if (auto* text = dynamic_cast<juce::Label*> (c))
                text->setColour (juce::Label::textColourId, look == Look::unlocked ? theme::mute : theme::ink);
        slider.repaint();
        repaint();
    }

    GranularDrumsProcessor& processor;
    juce::String parameter, name, unit;
    Style style;
    ClickableSlider slider;
    juce::Label label;
    int shownPad = -1, foot = 34; // foot: under the knob, for its name and value
    Look look = Look::plain;
    double ownSeconds = 0.0;
    float cutoffRatio = 1.0f, bodyFloor = 0.0f;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;

    bool locked = false;
    StepLock lock = StepLock::pitch;
    int lockPad = 0, lockStep = 0, lockHit = 0;
};
