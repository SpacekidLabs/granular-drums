#include "GranularDrumsLookAndFeel.h"
#include "FileDragButton.h"
#include "Theme.h"

GranularDrumsLookAndFeel::GranularDrumsLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, theme::ground);
    setColour (juce::Label::textColourId, theme::ink);
    setColour (juce::Label::textWhenEditingColourId, theme::ink);
    setColour (juce::TextEditor::textColourId, theme::ink);
    setColour (juce::TextEditor::backgroundColourId, theme::panel);
    setColour (juce::TextEditor::highlightColourId, theme::well);
    setColour (juce::TextEditor::highlightedTextColourId, theme::ink);
    setColour (juce::TextEditor::focusedOutlineColourId, theme::chosen);
    setColour (juce::CaretComponent::caretColourId, theme::ink);
    setColour (juce::Slider::textBoxTextColourId, theme::ink);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
}

void GranularDrumsLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&, bool highlighted, bool down)
{
    const auto area = button.getLocalBounds().toFloat();
    const bool on = button.getToggleState() || down;
    const float alpha = button.isEnabled() ? 1.0f : 0.4f;
    const auto fill = on ? theme::ink : highlighted && button.isEnabled() ? theme::well : theme::panel;

    if (dynamic_cast<FileDragButton*> (&button) == nullptr)
    {
        theme::drawBox (g, area, fill.withMultipliedAlpha (alpha), 6.0f, theme::outline, theme::ink.withAlpha (alpha));
        return;
    }

    // Dashed: to be dragged, not pressed
    g.setColour (fill);
    g.fillRoundedRectangle (area.reduced (1.0f), 6.0f);
    juce::Path line, dashed;
    line.addRoundedRectangle (area.reduced (1.0f), 6.0f);
    const float dashes[] = { 5.0f, 4.0f };
    juce::PathStrokeType (theme::outline).createDashedStroke (dashed, line, dashes, 2);
    g.setColour (theme::ink);
    g.fillPath (dashed);
}

void GranularDrumsLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    const bool on = button.getToggleState() || (down && button.isEnabled());
    g.setFont (theme::font (13.0f, theme::Weight::demi));
    g.setColour ((on ? theme::panel : theme::ink).withAlpha (button.isEnabled() ? 1.0f : 0.4f));
    g.drawText (button.getButtonText(), button.getLocalBounds(), juce::Justification::centred, false);
}

void GranularDrumsLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float, float,
                                                 juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearBar)
    {
        theme::drawBox (g, slider.getLocalBounds().toFloat(), theme::panel, 6.0f);
        return;
    }

    const float middle = (float) y + (float) height * 0.5f;
    const auto left = (float) x, right = (float) (x + width);
    const juce::Rectangle<float> track (left, middle - 2.0f, right - left, 4.0f);
    g.setColour (theme::well);
    g.fillRoundedRectangle (track, 2.0f);

    // Values around zero fill from the middle
    const bool fromCentre = juce::approximatelyEqual (slider.getMinimum(), -slider.getMaximum());
    const float zero = fromCentre ? track.getCentreX() : left;
    g.setColour (theme::ink);
    g.fillRoundedRectangle (juce::Rectangle<float>::leftTopRightBottom (juce::jmin (zero, position), track.getY(), juce::jmax (zero, position), track.getBottom()), 2.0f);
    if (fromCentre)
        g.fillRect (zero - 1.0f, middle - 5.0f, 2.0f, 10.0f);
    g.fillEllipse (juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ position, middle }));
}

// A tall slider has its value above the track, at the right
juce::Slider::SliderLayout GranularDrumsLookAndFeel::getSliderLayout (juce::Slider& slider)
{
    if (slider.getSliderStyle() != juce::Slider::LinearHorizontal)
        return LookAndFeel_V4::getSliderLayout (slider);

    juce::Slider::SliderLayout layout;
    auto area = slider.getLocalBounds();
    if (slider.getTextBoxPosition() == juce::Slider::TextBoxAbove)
        layout.textBoxBounds = area.removeFromTop (18).removeFromRight (slider.getTextBoxWidth());
    else if (slider.getTextBoxPosition() == juce::Slider::TextBoxRight)
        layout.textBoxBounds = area.removeFromRight (slider.getTextBoxWidth());
    layout.sliderBounds = area.reduced (6, 0);
    return layout;
}

juce::Label* GranularDrumsLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    const bool bar = slider.getSliderStyle() == juce::Slider::LinearBar;
    label->setJustificationType (bar ? juce::Justification::centred : juce::Justification::centredRight);
    label->setBorderSize ({});
    label->setMinimumHorizontalScale (0.8f);
    label->setColour (juce::Label::textColourId, theme::ink);
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour (juce::TextEditor::textColourId, theme::ink);
    label->setColour (juce::TextEditor::backgroundColourId, theme::panel);
    return label;
}

juce::Font GranularDrumsLookAndFeel::getLabelFont (juce::Label& label)
{
    return dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr ? theme::font (13.0f, theme::Weight::demi) : label.getFont();
}
