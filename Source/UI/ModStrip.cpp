#include "ModStrip.h"

namespace
{
    struct Shown { ModKnob knob; const char* name; int source; bool middle; }; // middle: nothing at its centre
    const Shown shownKnobs[] = { { ModKnob::envLength, "Length", 0, false }, { ModKnob::envCurve, "Curve", 0, true },
                                 { ModKnob::lfo1Rate, "Rate", 1, false }, { ModKnob::lfo1Fade, "Fade", 1, false },
                                 { ModKnob::lfo2Rate, "Rate", 2, false }, { ModKnob::lfo2Smooth, "Smooth", 2, false },
                                 { ModKnob::randomRange, "Range", 3, false }, { ModKnob::randomLean, "Lean", 3, true },
                                 { ModKnob::velocityCurve, "Curve", 4, true }, { ModKnob::velocityFloor, "Floor", 4, false } };
    constexpr int knobW = 47, knobH = 28 + 13 + 14;
}

class ModStrip::Knob : public juce::Slider
{
public:
    Knob (ModStrip& s, const Shown& what) : strip (s), knob (what.knob)
    {
        setTitle (modSourceName ((ModSource) what.source) + " " + what.name);
        getProperties().set ("small", true);
        getProperties().set ("textSize", 12.0f);
        getProperties().set ("nameHeight", 13);
        setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        setTextBoxStyle (juce::Slider::TextBoxBelow, false, knobW, 14);
        setColour (juce::Slider::rotarySliderFillColourId, theme::modSource (what.source));
        const auto& info = modKnobInfo (knob);
        // Around zero, the arc starts at the top
        offset = what.middle ? 0.5 : 0.0;
        const double top = info.choices > 0 ? info.choices - 1 : 1.0;
        setRange (-offset, top - offset, info.choices > 0 ? 1.0 : 0.0);
        setDoubleClickReturnValue (true, info.defaultValue - offset);
        textFromValueFunction = [this] (double v) { return modKnobText (knob, (float) (v + offset)); };
        valueFromTextFunction = [this] (const juce::String& t) { return fromText (t.trim()); };
        updateText();
    }

    void show (float value) { setValue (value - offset, juce::dontSendNotification); }

    void startedDragging() override { strip.processor.beginEdit(); held = true; }
    void stoppedDragging() override { strip.processor.endEdit(); held = false; }
    void valueChanged() override
    {
        // Typed, wheeled or double-clicked, it is an undo step of its own
        if (! held)
            strip.processor.beginEdit();
        strip.write (knob, (float) (getValue() + offset));
        if (! held)
            strip.processor.endEdit();
    }

private:
    double fromText (const juce::String& t) const
    {
        const auto& info = modKnobInfo (knob);
        if (info.choices > 0)
        {
            for (int i = 0; i < info.choices; ++i)
                if (modKnobText (knob, (float) i).equalsIgnoreCase (t))
                    return i;
            return getValue();
        }
        double wanted = t.getDoubleValue();
        const bool time = knob == ModKnob::envLength || knob == ModKnob::lfo1Fade;
        if (! time)
            return offset > 0.0 ? wanted * 0.005 : wanted * 0.01;
        if (t.containsIgnoreCase ("ms"))
            wanted *= 0.001;
        return knob == ModKnob::envLength ? std::log (juce::jmax (0.01, wanted) / 0.01) / std::log (400.0) : std::sqrt (juce::jmax (0.0, wanted) * 0.5);
    }

    ModStrip& strip;
    const ModKnob knob;
    double offset = 0.0;
    bool held = false;
};

ModStrip::ModStrip (GranularDrumsProcessor& p) : processor (p)
{
    for (const auto& what : shownKnobs)
        addAndMakeVisible (knobs.add (new Knob (*this, what)));
    cards[0].shape = (int) ModKnob::envShape;
    cards[1].shape = (int) ModKnob::lfo1Shape;
    cards[2].shape = (int) ModKnob::lfo2Shape;
    cards[3].shape = (int) ModKnob::randomMode;

    clearButton.getProperties().set ("glyph", "bin");
    clearButton.setTooltip ("Disconnect");
    clearButton.onClick = [this] { showClearMenu(); };
    addAndMakeVisible (clearButton);
    showPad (0);
}

ModStrip::~ModStrip() = default;

void ModStrip::showPad (int newPad)
{
    pad = newPad;
    shown = processor.getModulation (pad);
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->show (shown[shownKnobs[i].knob]);
    anywhere = processor.isAnythingModulated();
    clearButton.setEnabled (anywhere);
    resized();
    repaint();
}

void ModStrip::setOpen (bool shouldBe)
{
    open = shouldBe;
    resized();
    repaint();
}

void ModStrip::update()
{
    if (! (processor.getModulation (pad) == shown) || processor.isAnythingModulated() != anywhere)
        showPad (pad);
}

void ModStrip::setSource (int newSource)
{
    source = newSource;
    repaint();
    if (onSourceChosen)
        onSourceChosen();
}

void ModStrip::write (ModKnob k, float value)
{
    processor.changeModulation (pad, [&] (PadModulation& m) { m.knob[(size_t) k] = value; });
    shown = processor.getModulation (pad);
    repaint();
}

int ModStrip::pillWidth (int s)
{
    return juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (13.0f, theme::Weight::bold), modSourceName ((ModSource) s))) + 28;
}

void ModStrip::drawPill (juce::Graphics& g, juce::Rectangle<float> area, int s, bool chosen)
{
    theme::drawBox (g, area, chosen ? theme::modSource (s) : theme::panel, area.getHeight() * 0.5f - 1.0f, 2.0f);
    g.setColour (chosen ? theme::panel : theme::modSource (s));
    g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre ({ area.getX() + 12.0f, area.getCentreY() }));
    g.setColour (chosen ? theme::panel : theme::ink);
    g.setFont (theme::font (13.0f, theme::Weight::bold));
    g.drawText (modSourceName ((ModSource) s), area.withTrimmedLeft (20.0f), juce::Justification::centredLeft, false);
}

juce::Rectangle<int> ModStrip::pillBounds (int s) const { return cards[(size_t) s].pill; }

bool ModStrip::isConnected (int s) const
{
    const auto& amounts = shown.amount[(size_t) s];
    return std::any_of (amounts.begin(), amounts.end(), [] (float a) { return ! juce::exactlyEqual (a, 0.0f); });
}

void ModStrip::paint (juce::Graphics& g)
{
    if (open || ! isConnected (source))
    {
        g.setColour (theme::mute);
        g.setFont (theme::font (13.0f));
        g.drawText (open ? juce::String ("Drag a source onto a knob") : "Drag " + modSourceName ((ModSource) source) + " onto a knob of pad " + juce::String (pad + 1), hint, juce::Justification::centredRight, false);
    }
    for (int s = 0; s < numModSources; ++s)
    {
        const auto& card = cards[(size_t) s];
        if (s > 0)
        {
            g.setColour (theme::well);
            g.fillRect (card.area.getX() - 10, card.area.getY() + 2, 2, card.area.getHeight() - 4);
        }
        drawPill (g, card.pill.toFloat(), s, s == source);
        if (card.shape >= 0)
        {
            const auto text = modKnobText ((ModKnob) card.shape, shown[(ModKnob) card.shape]);
            const auto font = theme::font (13.0f, theme::Weight::demi);
            g.setColour (theme::ink);
            g.setFont (font);
            g.drawText (text, card.menu, juce::Justification::centredLeft, false);
            const float x = (float) card.menu.getX() + juce::GlyphArrangement::getStringWidth (font, text) + 11.0f, y = (float) card.menu.getCentreY();
            juce::Path mark;
            mark.addTriangle (x - 4.0f, y - 2.0f, x + 4.0f, y - 2.0f, x, y + 3.0f);
            g.fillPath (mark);
        }

        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (card.picture, 6.0f);
        g.reduceClipRegion (clip);
        g.fillAll (theme::well);
        drawPicture (g, s, card.picture.toFloat().reduced (7.0f, 7.0f));
    }

    g.setColour (theme::ink);
    g.setFont (theme::font (12.0f));
    for (int i = 0; i < knobs.size(); ++i)
        g.drawText (shownKnobs[i].name, knobs[i]->getBounds().withTrimmedTop (28).withHeight (13), juce::Justification::centred, false);
}

// What each source gives, as it is computed for the sound
void ModStrip::drawPicture (juce::Graphics& g, int s, juce::Rectangle<float> a) const
{
    auto y = [&] (float up) { return a.getBottom() - a.getHeight() * up; }; // up: 0 to 1
    auto curve = [&] (auto&& valueAt, bool filled)
    {
        juce::Path p;
        const int points = juce::roundToInt (a.getWidth() * 2.0f);
        for (int i = 0; i <= points; ++i)
        {
            const float t = (float) i / (float) points;
            const juce::Point<float> at (a.getX() + t * a.getWidth(), y (valueAt (t)));
            if (i == 0) p.startNewSubPath (at); else p.lineTo (at);
        }
        if (filled)
        {
            auto under = p;
            under.lineTo (a.getBottomRight());
            under.lineTo (a.getBottomLeft());
            under.closeSubPath();
            g.setColour (theme::modSource (s).withAlpha (0.16f));
            g.fillPath (under);
        }
        g.setColour (theme::modSource (s));
        g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };

    switch ((ModSource) s)
    {
        case ModSource::envelope:
        {
            // Its length fills more of the picture as it grows, from 10 ms to 4 s
            const float share = 0.12f + 0.85f * shown[ModKnob::envLength];
            curve ([&] (float t) { return modEnvelope (shown[ModKnob::envShape] > 0.5f, t / share * modEnvelopeSeconds (shown[ModKnob::envLength]),
                                                       shown[ModKnob::envLength], shown[ModKnob::envCurve]); }, true);
            break;
        }
        case ModSource::lfo1:
        case ModSource::lfo2:
        {
            const bool first = (ModSource) s == ModSource::lfo1;
            const auto shape = (LfoShape) juce::roundToInt (shown[first ? ModKnob::lfo1Shape : ModKnob::lfo2Shape]);
            const int rate = juce::roundToInt (shown[first ? ModKnob::lfo1Rate : ModKnob::lfo2Rate]);
            const float smooth = first ? 0.0f : shown[ModKnob::lfo2Smooth], fade = first ? shown[ModKnob::lfo1Fade] : 0.0f;
            if (shape == LfoShape::steps && smooth <= 0.0f)
            {
                const float w = a.getWidth() / (float) numLfoSteps;
                g.setColour (theme::modSource (s));
                for (int i = 0; i < numLfoSteps; ++i)
                {
                    const float up = juce::jmax (0.04f, 0.5f + 0.5f * lfoValue (shape, i + 0.5, 0.0f, first ? 1 : 2) * (fade > 0.0f ? juce::jmin (1.0f, (float) i / 16.0f / fade) : 1.0f));
                    g.fillRoundedRectangle (a.getX() + (float) i * w, y (up), w - 2.0f, a.getBottom() - y (up), 1.0f);
                }
                break;
            }
            // More of them the faster it goes: one at four bars, up to six
            const double cycles = shape == LfoShape::steps ? numLfoSteps : 1.0 + rate * 5.0 / (numLfoRates - 1);
            curve ([&] (float t) { return 0.5f + 0.5f * lfoValue (shape, t * cycles, smooth, first ? 1 : 2) * (fade > 0.0f ? juce::jmin (1.0f, t / fade) : 1.0f); }, true);
            break;
        }
        case ModSource::random:
        {
            const bool walks = shown[ModKnob::randomMode] > 0.5f;
            const float lean = 2.0f * shown[ModKnob::randomLean] - 1.0f;
            g.setColour (theme::ink.withAlpha (0.25f));
            g.fillRect (a.getX() - 3.0f, a.getCentreY() - 0.5f, a.getWidth() + 6.0f, 1.0f);
            juce::Random r (531);
            juce::Path line;
            float walked = 0.0f;
            constexpr int hits = 16;
            for (int i = 0; i < hits; ++i)
            {
                float thrown = r.nextFloat() * 2.0f - 1.0f;
                if (walks)
                {
                    walked += thrown * 0.67f;
                    if (std::abs (walked) > 1.0f)
                        walked = (walked > 0.0f ? 2.0f : -2.0f) - walked;
                    thrown = walked;
                }
                const float v = shown[ModKnob::randomRange] * (thrown * (1.0f - std::abs (lean)) + lean * std::abs (thrown));
                const juce::Point<float> at (a.getX() + a.getWidth() * ((float) i + 0.5f) / (float) hits, y (0.5f + 0.5f * v));
                if (i == 0) line.startNewSubPath (at); else line.lineTo (at);
                g.setColour (theme::modSource (s));
                g.fillEllipse (juce::Rectangle<float> (5.4f, 5.4f).withCentre (at));
            }
            if (walks)
            {
                g.setColour (theme::modSource (s).withAlpha (0.5f));
                g.strokePath (line, juce::PathStrokeType (1.4f));
            }
            break;
        }
        case ModSource::velocity:
            curve ([&] (float t) { return modVelocity (t, shown[ModKnob::velocityCurve], shown[ModKnob::velocityFloor]); }, true);
            break;
    }
}

void ModStrip::resized()
{
    auto area = getLocalBounds();
    auto bar = open ? area.withTop (openedBar).withHeight (28) : area.removeFromTop (28);
    clearButton.setBounds (bar.removeFromRight (34));
    bar.removeFromRight (12);
    hint = bar.removeFromRight (300);

    if (open)
        area = area.withTrimmedTop (9).withHeight (83); // as high as under the bar
    else
        area.removeFromTop (5);
    const float step = (float) area.getWidth() / (float) numModSources;
    for (int s = 0; s < numModSources; ++s)
    {
        auto& card = cards[(size_t) s];
        card.area = area.withX (area.getX() + juce::roundToInt ((float) s * step)).withWidth (juce::roundToInt (step) - 18);
        auto top = card.area.withHeight (22);
        card.pill = top.removeFromLeft (pillWidth (s));
        card.menu = top.withTrimmedLeft (9);
        card.picture = card.area.withTrimmedTop (27).withWidth (96);
        for (int i = 0, n = 0; i < knobs.size(); ++i)
            if (shownKnobs[i].source == s)
                knobs[i]->setBounds (card.picture.getRight() + 3 + knobW * n++, card.area.getY() + 25, knobW, knobH);
    }
}

int ModStrip::pillAt (juce::Point<int> p) const
{
    for (int s = 0; s < numModSources; ++s)
        if (cards[(size_t) s].pill.expanded (2).contains (p))
            return s;
    return -1;
}

void ModStrip::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (pillAt (e.getPosition()) >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
}

void ModStrip::mouseDown (const juce::MouseEvent& e)
{
    dragging = false;
    pressed = pillAt (e.getPosition());
    if (pressed >= 0)
    {
        setSource (pressed);
        return;
    }
    for (int s = 0; s < numModSources; ++s)
    {
        const auto& card = cards[(size_t) s];
        if (card.shape >= 0 && card.menu.contains (e.getPosition()))
        {
            setSource (s);
            showShapes (s);
        }
        else if (card.picture.contains (e.getPosition()))
        {
            setSource (s);
        }
    }
}

void ModStrip::mouseDrag (const juce::MouseEvent& e)
{
    if (pressed < 0 || (! dragging && e.getDistanceFromDragStart() < 4))
        return;
    dragging = true;
    if (onDragged)
        onDragged (pressed, e, false);
}

void ModStrip::mouseUp (const juce::MouseEvent& e)
{
    if (dragging && pressed >= 0 && onDragged)
        onDragged (pressed, e, true);
    dragging = false;
    pressed = -1;
}

void ModStrip::showShapes (int s)
{
    const auto knob = (ModKnob) cards[(size_t) s].shape;
    juce::PopupMenu menu;
    for (int i = 0; i < modKnobInfo (knob).choices; ++i)
        menu.addItem (i + 1, modKnobText (knob, (float) i), true, i == juce::roundToInt (shown[knob]));
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea (localAreaToGlobal (cards[(size_t) s].menu)),
                        [safe = juce::Component::SafePointer<ModStrip> (this), knob] (int id)
    {
        if (safe == nullptr || id == 0)
            return;
        safe->processor.beginEdit();
        safe->write (knob, (float) (id - 1));
        safe->processor.endEdit();
    });
}

void ModStrip::showClearMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "This pad's: " + juce::String (pad + 1) + " " + processor.padName (pad), shown.any());
    menu.addItem (2, "All pads'", anywhere);
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clearButton), [safe = juce::Component::SafePointer<ModStrip> (this), chosen = pad] (int id)
    {
        if (safe != nullptr && id > 0)
            safe->processor.disconnectModulation (id == 1 ? chosen : -1);
    });
}
