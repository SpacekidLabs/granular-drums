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
        if (button.getConnectedEdgeFlags() != 0)
        {
            // One segment of a joined control: square where it meets its neighbours
            const auto box = area.reduced (theme::outline * 0.5f);
            juce::Path p;
            p.addRoundedRectangle (box.getX(), box.getY(), box.getWidth(), box.getHeight(), 6.0f, 6.0f,
                                   ! button.isConnectedOnLeft(), ! button.isConnectedOnRight(), ! button.isConnectedOnLeft(), ! button.isConnectedOnRight());
            g.setColour (fill.withMultipliedAlpha (alpha));
            g.fillPath (p);
            g.setColour (theme::ink.withAlpha (alpha));
            g.strokePath (p, juce::PathStrokeType (theme::outline));
            return;
        }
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
    const auto colour = (on ? theme::panel : theme::ink).withAlpha (button.isEnabled() ? 1.0f : 0.4f);
    const auto icon = button.getProperties()["icon"].toString();
    auto area = button.getLocalBounds().toFloat();
    g.setColour (colour);

    if (icon == "undo")
    {
        // A hooked arrow back
        const auto c = area.getCentre();
        juce::Path arrow;
        arrow.startNewSubPath (c.x - 5.0f, c.y - 3.0f);
        arrow.lineTo (c.x + 2.0f, c.y - 3.0f);
        arrow.quadraticTo (c.x + 6.0f, c.y - 3.0f, c.x + 6.0f, c.y + 1.0f);
        arrow.quadraticTo (c.x + 6.0f, c.y + 5.0f, c.x + 2.0f, c.y + 5.0f);
        arrow.lineTo (c.x - 2.0f, c.y + 5.0f);
        g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        juce::Path head;
        head.addTriangle (c.x - 8.0f, c.y - 3.0f, c.x - 3.5f, c.y - 7.0f, c.x - 3.5f, c.y + 1.0f);
        g.fillPath (head);
        return;
    }

    g.setFont (theme::font (button.getProperties()["small"] ? 11.0f : 13.0f, theme::Weight::demi));
    const auto text = button.getButtonText();
    const float textW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text);

    if (icon == "play")
    {
        // ▶ Play, ■ Stop
        const float iconW = 9.0f, x = area.getCentreX() - (iconW + 6.0f + textW) * 0.5f, y = area.getCentreY();
        juce::Path mark;
        if (button.getToggleState())
            mark.addRectangle (x, y - 4.0f, 8.0f, 8.0f);
        else
            mark.addTriangle (x, y - 5.0f, x + iconW, y, x, y + 5.0f);
        g.fillPath (mark);
        g.drawText (text, area.withLeft (x + iconW + 6.0f), juce::Justification::centredLeft, false);
        return;
    }

    if (icon == "menu")
    {
        // The name, then a small ▾
        auto caret = area.removeFromRight (20.0f);
        area.removeFromLeft (8.0f);
        juce::Path mark;
        const auto c = caret.getCentre().translated (-3.0f, 0.0f);
        mark.addTriangle (c.x - 4.0f, c.y - 2.0f, c.x + 4.0f, c.y - 2.0f, c.x, c.y + 3.0f);
        g.fillPath (mark);
        g.drawFittedText (text, area.toNearestInt(), juce::Justification::centred, 1, 0.8f);
        return;
    }

    g.drawText (text, area, juce::Justification::centred, false);
}

void GranularDrumsLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float, float,
                                                 juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearBar)
    {
        if (slider.getProperties()["joined"])
        {
            // The middle of a joined control: square on both sides
            g.setColour (theme::panel);
            g.fillRect (slider.getLocalBounds());
            g.setColour (theme::ink.withAlpha (slider.isEnabled() ? 1.0f : 0.4f));
            g.drawRect (slider.getLocalBounds().toFloat().reduced (theme::outline * 0.5f), theme::outline);
            return;
        }
        theme::drawBox (g, slider.getLocalBounds().toFloat(), theme::panel, 6.0f);
        return;
    }

    if (style == juce::Slider::LinearVertical)
    {
        // A fader: a track, filled from the bottom, and a flat cap
        const float centre = (float) x + (float) width * 0.5f;
        const juce::Rectangle<float> track (centre - 2.0f, (float) y, 4.0f, (float) height);
        g.setColour (theme::well);
        g.fillRoundedRectangle (track, 2.0f);
        g.setColour (theme::ink);
        g.fillRoundedRectangle (track.withTop (position), 2.0f);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) width - 2.0f, 10.0f).withCentre ({ centre, position }), 3.0f);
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

// A grey arc, the value's arc in the pad's colour, a white cap with an ink pointer
void GranularDrumsLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                                 float startAngle, float endAngle, juce::Slider& slider)
{
    const float size = juce::jmin ((float) width, (float) height) - 4.0f;
    const auto centre = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).getCentre();
    const float radius = size * 0.5f - 2.0f;
    const float angle = startAngle + position * (endAngle - startAngle);
    const float alpha = slider.isEnabled() ? 1.0f : 0.4f;

    auto arc = [&] (float from, float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (startAngle, endAngle, theme::well);
    // Values around zero fill from the top
    const bool fromCentre = juce::approximatelyEqual (slider.getMinimum(), -slider.getMaximum());
    const float zero = fromCentre ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs (angle - zero) > 0.01f)
        arc (juce::jmin (zero, angle), juce::jmax (zero, angle), slider.findColour (juce::Slider::rotarySliderFillColourId));

    const float cap = radius - 6.0f;
    g.setColour (theme::panel);
    g.fillEllipse (juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre));
    g.setColour (theme::ink.withAlpha (alpha));
    g.drawEllipse (juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre), 2.0f);
    const auto direction = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.drawLine ({ centre + direction * (cap * 0.25f), centre + direction * (cap - 1.0f) }, 2.5f);
}

// A tall slider has its value above the track, at the right; a knob has it below
juce::Slider::SliderLayout GranularDrumsLookAndFeel::getSliderLayout (juce::Slider& slider)
{
    if (slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag)
    {
        juce::Slider::SliderLayout layout;
        auto area = slider.getLocalBounds();
        layout.textBoxBounds = area.removeFromBottom (16);
        area.removeFromBottom (18); // the name
        layout.sliderBounds = area;
        return layout;
    }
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
    const bool bar = slider.getSliderStyle() == juce::Slider::LinearBar || slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag;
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
