#include "GranularDrumsLookAndFeel.h"
#include "FileDragButton.h"
#include "Theme.h"
#include "../DSP/PadRole.h"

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
    setColour (juce::PopupMenu::backgroundColourId, theme::panel);
    setColour (juce::PopupMenu::textColourId, theme::ink);
    setColour (juce::PopupMenu::headerTextColourId, theme::mute);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, theme::ink);
    setColour (juce::PopupMenu::highlightedTextColourId, theme::panel);
    setColour (juce::TooltipWindow::backgroundColourId, theme::panel);
    setColour (juce::TooltipWindow::textColourId, theme::ink);
    setColour (juce::TooltipWindow::outlineColourId, theme::ink);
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
            g.setColour (theme::ink); // also of a disabled segment: the line is the whole control's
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

// The buttons' icons, about 13 x 13, in the current colour
static void drawGlyph (juce::Graphics& g, const juce::String& name, juce::Point<float> centre)
{
    const auto at = [centre] (float x, float y) { return centre + juce::Point<float> (x, y); };
    const juce::PathStrokeType pen (1.7f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p;
    if (name == "kit") // a drum
    {
        p.addEllipse (juce::Rectangle<float> (at (-6.5f, -5.5f), at (6.5f, -0.5f)));
        p.startNewSubPath (at (-6.5f, -3.0f));
        p.lineTo (at (-6.5f, 3.0f));
        p.cubicTo (at (-6.5f, 6.4f), at (6.5f, 6.4f), at (6.5f, 3.0f));
        p.lineTo (at (6.5f, -3.0f));
        g.strokePath (p, pen);
    }
    else if (name == "save")
    {
        p.startNewSubPath (at (-6.0f, -4.5f));
        p.quadraticTo (at (-6.0f, -6.0f), at (-4.5f, -6.0f));
        p.lineTo (at (3.0f, -6.0f));
        p.lineTo (at (6.0f, -3.0f));
        p.lineTo (at (6.0f, 4.5f));
        p.quadraticTo (at (6.0f, 6.0f), at (4.5f, 6.0f));
        p.lineTo (at (-4.5f, 6.0f));
        p.quadraticTo (at (-6.0f, 6.0f), at (-6.0f, 4.5f));
        p.closeSubPath();
        p.addRectangle (juce::Rectangle<float> (at (-3.0f, 1.0f), at (3.0f, 6.0f)));
        p.addRectangle (juce::Rectangle<float> (at (-2.5f, -6.0f), at (1.8f, -2.8f)));
        g.strokePath (p, pen);
    }
    else if (name == "random") // a die
    {
        g.drawRoundedRectangle (juce::Rectangle<float> (at (-6.2f, -6.2f), at (6.2f, 6.2f)), 3.0f, 1.7f);
        for (const auto pip : { at (-2.9f, -2.9f), at (2.9f, -2.9f), centre, at (-2.9f, 2.9f), at (2.9f, 2.9f) })
            g.fillEllipse (juce::Rectangle<float> (2.5f, 2.5f).withCentre (pip));
    }
    else if (name == "sound") // a wave
    {
        float x = -6.25f;
        for (const float h : { 4.0f, 10.0f, 6.8f, 12.8f, 8.0f, 3.6f })
        {
            g.fillRoundedRectangle (juce::Rectangle<float> (1.6f, h).withCentre (at (x, 0.0f)), 0.8f);
            x += 2.5f;
        }
    }
    else if (name == "pads")
    {
        for (const float x : { -3.4f, 3.4f })
            for (const float y : { -3.4f, 3.4f })
                g.fillRoundedRectangle (juce::Rectangle<float> (5.4f, 5.4f).withCentre (at (x, y)), 1.4f);
    }
    else if (name == "mixer") // three faders
    {
        float x = -4.8f;
        for (const float y : { 2.5f, -2.5f, 0.8f })
        {
            g.fillRoundedRectangle (juce::Rectangle<float> (4.2f, 3.4f).withCentre (at (x, y)), 1.0f);
            g.fillRoundedRectangle (juce::Rectangle<float> (at (x - 0.8f, -6.5f), at (x + 0.8f, y - 2.7f)), 0.8f);
            g.fillRoundedRectangle (juce::Rectangle<float> (at (x - 0.8f, y + 2.7f), at (x + 0.8f, 6.5f)), 0.8f);
            x += 4.8f;
        }
    }
    else if (name == "steps") // a row of steps, some on
    {
        for (int i = 0; i < 3; ++i)
        {
            const auto r = juce::Rectangle<float> (5.0f, 5.6f).withCentre (at (-6.0f + 6.0f * (float) i, 0.0f));
            if (i == 1)
                g.drawRoundedRectangle (r.reduced (0.6f), 1.0f, 1.2f);
            else
                g.fillRoundedRectangle (r, 1.0f);
        }
    }
    else if (name == "velocity") // bars of different heights
    {
        float x = -5.4f;
        for (const float h : { 12.0f, 5.0f, 9.0f, 3.0f })
        {
            g.fillRoundedRectangle (juce::Rectangle<float> (at (x - 1.2f, 6.0f - h), at (x + 1.2f, 6.0f)), 0.8f);
            x += 3.6f;
        }
    }
    else if (name == "chance")
    {
        p.startNewSubPath (at (4.4f, -5.2f));
        p.lineTo (at (-4.4f, 5.2f));
        g.strokePath (p, pen);
        for (const float s : { -1.0f, 1.0f })
            g.drawEllipse (juce::Rectangle<float> (4.6f, 4.6f).withCentre (at (3.9f * s, 3.7f * s)), 1.7f);
    }
    else if (name == "ratchet") // one step cut in three
    {
        g.drawRoundedRectangle (juce::Rectangle<float> (at (-7.0f, -5.0f), at (7.0f, 5.0f)), 2.0f, 1.6f);
        for (const float x : { -2.4f, 2.4f })
            g.fillRect (juce::Rectangle<float> (1.6f, 10.0f).withCentre (at (x, 0.0f)));
    }
    else if (name == "locks")
    {
        g.fillRoundedRectangle (juce::Rectangle<float> (at (-5.0f, -0.8f), at (5.0f, 6.4f)), 1.6f);
        p.startNewSubPath (at (-3.2f, -0.8f));
        p.lineTo (at (-3.2f, -3.0f));
        p.cubicTo (at (-3.2f, -7.4f), at (3.2f, -7.4f), at (3.2f, -3.0f));
        p.lineTo (at (3.2f, -0.8f));
        g.strokePath (p, pen);
    }
    else if (name == "mod") // a wave
    {
        p.startNewSubPath (at (-7.0f, 0.0f));
        p.cubicTo (at (-4.6f, -8.5f), at (-2.4f, -8.5f), at (0.0f, 0.0f));
        p.cubicTo (at (2.4f, 8.5f), at (4.6f, 8.5f), at (7.0f, 0.0f));
        g.strokePath (p, pen);
    }
    else if (name == "rows") // all the pads' rows
    {
        for (const float y : { -4.6f, 0.0f, 4.6f })
            for (const float x : { -5.0f, 0.0f, 5.0f })
                g.fillRoundedRectangle (juce::Rectangle<float> (3.8f, 3.2f).withCentre (at (x, y)), 0.8f);
    }
    else if (name == "lanes") // three pads' colours
    {
        for (int i = 0; i < 3; ++i)
        {
            g.setColour (roleColour (4 * i));
            g.fillRoundedRectangle (juce::Rectangle<float> (13.0f, 3.6f).withCentre (at (0.0f, -4.6f + 4.6f * (float) i)), 1.0f);
        }
    }
    else if (name == "bin")
    {
        p.startNewSubPath (at (-6.0f, -3.8f));
        p.lineTo (at (6.0f, -3.8f));
        p.startNewSubPath (at (-2.0f, -3.8f));
        p.lineTo (at (-2.0f, -6.2f));
        p.lineTo (at (2.0f, -6.2f));
        p.lineTo (at (2.0f, -3.8f));
        p.startNewSubPath (at (-4.6f, -3.8f));
        p.lineTo (at (-3.9f, 6.4f));
        p.lineTo (at (3.9f, 6.4f));
        p.lineTo (at (4.6f, -3.8f));
        p.startNewSubPath (at (-1.5f, -0.8f));
        p.lineTo (at (-1.5f, 3.4f));
        p.startNewSubPath (at (1.5f, -0.8f));
        p.lineTo (at (1.5f, 3.4f));
        g.strokePath (p, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else if (name == "folder")
    {
        p.startNewSubPath (at (-6.8f, 5.2f));
        p.lineTo (at (-6.8f, -5.2f));
        p.lineTo (at (-1.8f, -5.2f));
        p.lineTo (at (0.0f, -3.0f));
        p.lineTo (at (6.8f, -3.0f));
        p.lineTo (at (6.8f, 5.2f));
        p.closeSubPath();
        g.strokePath (p, pen);
    }
    else if (name == "out") // out of the window
    {
        p.startNewSubPath (at (-1.0f, -5.6f));
        p.lineTo (at (-5.6f, -5.6f));
        p.lineTo (at (-5.6f, 5.6f));
        p.lineTo (at (5.6f, 5.6f));
        p.lineTo (at (5.6f, 1.0f));
        p.startNewSubPath (at (0.0f, 0.0f));
        p.lineTo (at (6.0f, -6.0f));
        p.startNewSubPath (at (2.0f, -6.0f));
        p.lineTo (at (6.0f, -6.0f));
        p.lineTo (at (6.0f, -2.0f));
        g.strokePath (p, pen);
    }
    else if (name == "sync") // two links of a chain
    {
        for (const float side : { -1.0f, 1.0f })
        {
            p.startNewSubPath (side * 1.6f, -3.0f);
            p.lineTo (side * 4.0f, -3.0f);
            p.cubicTo (side * 8.0f, -3.0f, side * 8.0f, 3.0f, side * 4.0f, 3.0f);
            p.lineTo (side * 1.6f, 3.0f);
        }
        p.startNewSubPath (-2.6f, 0.0f);
        p.lineTo (2.6f, 0.0f);
        g.strokePath (p, pen, juce::AffineTransform::rotation (-0.6f).translated (centre));
    }
}

void GranularDrumsLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool, bool down)
{
    const bool on = button.getToggleState() || (down && button.isEnabled());
    const auto colour = (on ? theme::panel : theme::ink).withAlpha (button.isEnabled() ? 1.0f : 0.4f);
    const auto icon = button.getProperties()["icon"].toString();
    auto area = button.getLocalBounds().toFloat();
    g.setColour (colour);

    // "glyph": an icon alone, before a menu's name, or with "words" before the button's own
    const auto glyph = button.getProperties()["glyph"].toString();
    if (glyph.isNotEmpty() && button.getProperties()["words"])
    {
        g.setFont (theme::font (13.0f, theme::Weight::demi));
        const float w = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), button.getButtonText());
        const float x = area.getCentreX() - (w + 20.0f) * 0.5f;
        drawGlyph (g, glyph, { x + 7.0f, area.getCentreY() });
        g.drawText (button.getButtonText(), area.withLeft (x + 20.0f), juce::Justification::centredLeft, false);
        return;
    }
    if (glyph.isNotEmpty() && icon != "menu")
    {
        drawGlyph (g, glyph, area.getCentre());
        return;
    }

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

    if (icon == "previous" || icon == "next")
    {
        const auto c = area.getCentre();
        const float side = icon == "next" ? 1.0f : -1.0f;
        juce::Path chevron;
        chevron.startNewSubPath (c.x - 2.0f * side, c.y - 4.5f);
        chevron.lineTo (c.x + 2.5f * side, c.y);
        chevron.lineTo (c.x - 2.0f * side, c.y + 4.5f);
        g.strokePath (chevron, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    g.setFont (theme::font (button.getProperties()["small"] ? 11.0f : 13.0f, theme::Weight::demi));
    const auto text = button.getProperties().getWithDefault ("shown", button.getButtonText()).toString();
    const float textW = juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), text);

    if (icon == "play")
    {
        // ▶ and ■
        const float iconW = 9.0f, x = area.getCentreX() - iconW * 0.5f, y = area.getCentreY();
        juce::Path mark;
        if (button.getToggleState())
            mark.addRectangle (x, y - 4.5f, 9.0f, 9.0f);
        else
            mark.addTriangle (x, y - 5.0f, x + iconW, y, x, y + 5.0f);
        g.fillPath (mark);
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
        if (glyph.isNotEmpty())
        {
            drawGlyph (g, glyph, { area.getX() + 9.0f, area.getCentreY() });
            area.removeFromLeft (22.0f);
        }
        g.drawFittedText (text, area.toNearestInt(), glyph.isNotEmpty() ? juce::Justification::centredLeft : juce::Justification::centred, 1, 0.8f);
        return;
    }

    // A long name (a kit's, in the top bar) keeps clear of the outline: a little narrower, then cut with …
    constexpr float padding = 7.0f;
    if (textW > area.getWidth() - 2.0f * padding)
    {
        g.drawFittedText (text, area.reduced (padding, 0.0f).toNearestInt(), juce::Justification::centred, 1, 0.85f);
        return;
    }

    g.drawText (text, area, juce::Justification::centred, false);
}

// With Character: Source a control can stand elsewhere than its parameter (ValueSlider), 0..1
static float shownPosition (const juce::Slider& slider, float position)
{
    const auto& properties = slider.getProperties();
    return juce::jlimit ((float) properties.getWithDefault ("floor", 0.0f), 1.0f, position + (float) properties.getWithDefault ("shift", 0.0f));
}

void GranularDrumsLookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height, float position, float, float,
                                                 juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style == juce::Slider::LinearBar)
    {
        if (slider.getProperties()["joined"])
        {
            // The middle of a joined control: square on both sides. A readout of the DAW's
            // tempo sits in the grey well, its outline whole like its neighbours'
            g.setColour (slider.getProperties()["follows"] ? theme::well : theme::panel);
            g.fillRect (slider.getLocalBounds());
            g.setColour (theme::ink.withAlpha (slider.isEnabled() ? 1.0f : 0.4f));
            // Stroked on the same line as the buttons beside it (drawRect would put it inside that), so the edges meet
            juce::Path box;
            box.addRectangle (slider.getLocalBounds().toFloat().reduced (theme::outline * 0.5f));
            g.strokePath (box, juce::PathStrokeType (theme::outline));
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

    if (width > 0)
        position = (float) x + (float) width * shownPosition (slider, (position - (float) x) / (float) width);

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
    position = shownPosition (slider, position);

    const float size = juce::jmin ((float) width, (float) height) - 4.0f;
    const auto centre = juce::Rectangle<float> ((float) x, (float) y, (float) width, (float) height).getCentre();
    // The Mixer's knobs are half the size: thinner lines, and the cap closer to the arc
    const bool small = slider.getProperties()["small"], large = slider.getProperties()["large"];
    const int look = slider.getProperties()["look"]; // of a step's knob, see ValueSlider: 1 unlocked, 2 locked
    const float arcW = small ? 3.0f : large ? 5.0f : 4.0f, capLine = small ? 1.75f : 2.0f;
    const float radius = small ? size * 0.5f + 0.5f : size * 0.5f - 2.0f;
    const float angle = startAngle + position * (endAngle - startAngle);
    const float alpha = slider.isEnabled() ? 1.0f : 0.4f;

    auto arc = [&] (float from, float to, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, from, to, true);
        g.setColour (colour.withMultipliedAlpha (alpha));
        g.strokePath (p, juce::PathStrokeType (arcW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    arc (startAngle, endAngle, theme::well);
    // Values around zero fill from the top
    const bool fromCentre = juce::approximatelyEqual (slider.getMinimum(), -slider.getMaximum());
    const float zero = fromCentre ? (startAngle + endAngle) * 0.5f : startAngle;
    if (std::abs (angle - zero) > 0.01f)
        arc (juce::jmin (zero, angle), juce::jmax (zero, angle), look == 1 ? theme::well.interpolatedWith (theme::mute, 0.45f) : slider.findColour (juce::Slider::rotarySliderFillColourId));

    const float cap = radius - (small ? 3.75f : large ? 7.25f : 6.0f);
    // Under the mouse it greys, as the buttons do
    g.setColour (slider.isEnabled() && (slider.isMouseOverOrDragging() || slider.getProperties()["hover"]) ? theme::well : theme::panel);
    if (look == 2)
        g.setColour (slider.findColour (juce::Slider::rotarySliderFillColourId));
    g.fillEllipse (juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre));
    g.setColour ((look == 1 ? theme::mute : theme::ink).withAlpha (alpha));
    g.drawEllipse (juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (centre), capLine);
    const auto direction = juce::Point<float> (std::sin (angle), -std::cos (angle));
    g.drawLine ({ centre + direction * (cap * 0.25f), centre + direction * (cap - 1.0f) }, small ? 2.0f : 2.5f);
}

// A tall slider has its value above the track, at the right; a knob has it below
juce::Slider::SliderLayout GranularDrumsLookAndFeel::getSliderLayout (juce::Slider& slider)
{
    if (slider.getProperties()["small"])
    {
        // The Mixer's: the value at the foot, over it room for a name if it has one, and a
        // fader in its own column, beside a meter
        juce::Slider::SliderLayout layout;
        auto area = slider.getLocalBounds();
        layout.textBoxBounds = area.removeFromBottom (14);
        area.removeFromBottom ((int) slider.getProperties()["nameHeight"]);
        if (slider.isVertical())
            area = area.reduced (0, 5).withX (area.getX() + (int) slider.getProperties()["faderX"]).withWidth ((int) slider.getProperties()["faderWidth"]);
        layout.sliderBounds = area;
        return layout;
    }
    if (slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag)
    {
        juce::Slider::SliderLayout layout;
        auto area = slider.getLocalBounds();
        const bool large = slider.getProperties()["large"];
        layout.textBoxBounds = area.removeFromBottom (large ? 18 : 16);
        area.removeFromBottom (large ? 27 : 18); // the name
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
    slider.setRepaintsOnMouseActivity (true);
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    const bool bar = slider.getProperties()["small"] || slider.getSliderStyle() == juce::Slider::LinearBar || slider.getSliderStyle() == juce::Slider::RotaryHorizontalVerticalDrag;
    label->setJustificationType (bar ? juce::Justification::centred : juce::Justification::centredRight);
    label->setBorderSize ({});
    label->setMinimumHorizontalScale (0.8f);
    label->setColour (juce::Label::textColourId, (int) slider.getProperties()["look"] == 1 ? theme::mute : theme::ink);
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour (juce::TextEditor::textColourId, theme::ink);
    label->setColour (juce::TextEditor::backgroundColourId, theme::panel);
    return label;
}

juce::Font GranularDrumsLookAndFeel::getLabelFont (juce::Label& label)
{
    if (auto* slider = dynamic_cast<juce::Slider*> (label.getParentComponent()))
        return theme::font ((float) slider->getProperties().getWithDefault ("textSize", 13.0f), slider->getProperties()["large"] || (int) slider->getProperties()["look"] == 2 ? theme::Weight::bold : theme::Weight::demi);
    return label.getFont();
}

// ---- Menus and tooltips ----

void GranularDrumsLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (theme::panel);
    g.setColour (theme::ink);
    g.drawRect (0, 0, width, height, (int) theme::outline);
}

juce::Font GranularDrumsLookAndFeel::getPopupMenuFont() { return theme::font (16.0f, theme::Weight::demi); }

void GranularDrumsLookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int, int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 11;
        return;
    }
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText (getPopupMenuFont(), text, 0.0f, 0.0f);
    idealWidth = juce::roundToInt (glyphs.getBoundingBox (0, -1, true).getWidth()) + 64;
    idealHeight = 28;
}

// As it is drawn below; JUCE would measure it in the items' larger font and add a quarter
void GranularDrumsLookAndFeel::getIdealPopupMenuSectionHeaderSizeWithOptions (const juce::String& text, int, int& idealWidth, int& idealHeight, const juce::PopupMenu::Options&)
{
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText (theme::font (12.0f, theme::Weight::demi), text.toUpperCase(), 0.0f, 0.0f);
    idealWidth = juce::roundToInt (std::ceil (glyphs.getBoundingBox (0, -1, true).getWidth())) + 28;
    idealHeight = 28;
}

void GranularDrumsLookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area, bool isSeparator, bool isActive,
                                                  bool isHighlighted, bool isTicked, bool hasSubMenu, const juce::String& text,
                                                  const juce::String& shortcutKeyText, const juce::Drawable*, const juce::Colour*)
{
    if (isSeparator)
    {
        g.setColour (theme::ink.withAlpha (0.2f));
        g.fillRect (area.reduced (10, 0).withSizeKeepingCentre (area.getWidth() - 20, 2));
        return;
    }

    auto box = area.reduced (4, 1).toFloat();
    const bool lit = isHighlighted && isActive;
    if (lit)
    {
        g.setColour (theme::ink);
        g.fillRoundedRectangle (box, 6.0f);
    }
    const auto colour = ! isActive ? theme::mute.withAlpha (0.7f) : lit ? theme::panel : theme::ink;
    g.setColour (colour);

    auto inside = box.reduced (10.0f, 0.0f);
    auto tick = inside.removeFromLeft (16.0f);
    if (isTicked)
    {
        // A small check mark, drawn so it is the same everywhere
        const auto c = tick.getCentre();
        juce::Path p;
        p.startNewSubPath (c.x - 5.0f, c.y);
        p.lineTo (c.x - 1.5f, c.y + 4.0f);
        p.lineTo (c.x + 5.0f, c.y - 4.5f);
        g.strokePath (p, juce::PathStrokeType (2.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    inside.removeFromLeft (6.0f);

    if (hasSubMenu)
    {
        const auto arrow = inside.removeFromRight (12.0f);
        const auto c = arrow.getCentre();
        juce::Path p;
        p.startNewSubPath (c.x - 2.5f, c.y - 5.0f);
        p.lineTo (c.x + 2.5f, c.y);
        p.lineTo (c.x - 2.5f, c.y + 5.0f);
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    g.setFont (getPopupMenuFont());
    if (shortcutKeyText.isNotEmpty())
    {
        g.setColour (lit ? theme::panel.withAlpha (0.7f) : theme::mute);
        // What a DAW channel holds is a list, in a column beside its name
        if (text.startsWith ("Ch "))
            g.drawText (shortcutKeyText, inside.withTrimmedLeft (52.0f), juce::Justification::centredLeft, true);
        else
            g.drawText (shortcutKeyText, inside, juce::Justification::centredRight, false);
        g.setColour (colour);
    }
    g.drawFittedText (text, inside.toNearestInt(), juce::Justification::centredLeft, 1);
}

void GranularDrumsLookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& sectionName)
{
    g.setColour (theme::mute);
    g.setFont (theme::font (12.0f, theme::Weight::demi));
    g.drawText (sectionName.toUpperCase(), area.withTrimmedLeft (14).withTrimmedTop (6), juce::Justification::centredLeft, false);
}

juce::Rectangle<int> GranularDrumsLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    juce::AttributedString text;
    text.append (tipText, theme::font (14.0f, theme::Weight::demi));
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (text, 320.0f);
    const int w = (int) layout.getWidth() + 22, h = (int) layout.getHeight() + 14;
    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6, w, h)
        .constrainedWithin (parentArea);
}

void GranularDrumsLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& tipText, int width, int height)
{
    const auto area = juce::Rectangle<int> (width, height).toFloat();
    theme::drawBox (g, area, theme::panel, 6.0f);
    juce::AttributedString text;
    text.append (tipText, theme::font (14.0f, theme::Weight::demi), theme::ink);
    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (text, 320.0f);
    layout.draw (g, area.reduced (11.0f, 7.0f));
}
