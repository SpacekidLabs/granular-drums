#include "ModKnobs.h"

// Over the knobs: how far each is moved, and in the Mod tab the chosen source's amount to drag
class ModKnobs::Rings : public juce::Component
{
public:
    explicit Rings (ModKnobs& p) : panel (p) { setTitle ("Modulation amounts"); }

    bool hitTest (int x, int y) override { return held >= 0 || dotAt ({ (float) x, (float) y }) >= 0; }

    void paint (juce::Graphics& g) override
    {
        if (! panel.canModulate())
            return;
        const auto chosen = theme::modSource (juce::jmax (0, panel.modSource));
        for (int t = 0; t < numModTargets; ++t)
        {
            const auto* s = panel.sliderOf ((StepLock) t);
            if (s == nullptr)
                continue;
            const auto c = centreOf (*s);
            const bool large = s->isLarge();
            const float r = s->getKnobRadius() + 3.5f, value = panel.valueOf ((StepLock) t);
            const bool target = t == panel.dropTarget;
            if (target)
            {
                g.setColour (chosen.withAlpha (0.2f));
                g.fillEllipse (juce::Rectangle<float> (2.0f * r + 8.0f, 2.0f * r + 8.0f).withCentre (c));
                g.setColour (chosen);
                g.drawEllipse (juce::Rectangle<float> (2.0f * r + 8.0f, 2.0f * r + 8.0f).withCentre (c), 2.5f);
            }

            if (large)
            {
                drawLarge (g, t, *s);
                continue;
            }

            auto arc = [&] (float start, float end, juce::Colour colour) { drawArc (g, c, r, 3.0f, start, end, colour); };
            const float amount = panel.modSource >= 0 ? panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t) : 0.0f;
            const bool both = panel.modSource >= 0 && modSourceIsBipolar ((ModSource) panel.modSource);

            // The other sources in their own colours, one after the other outwards from the chosen
            // one's: together they reach as far as the knob can be moved
            struct Piece { float from, to; juce::Colour colour; };
            std::vector<Piece> pieces;
            float up = both ? std::abs (amount) : juce::jmax (0.0f, amount), down = both ? std::abs (amount) : juce::jmax (0.0f, -amount);
            for (int source = 0; source < numModSources; ++source)
            {
                const float a = panel.shownModulation.of ((ModSource) source, (StepLock) t);
                if (source == panel.modSource || juce::exactlyEqual (a, 0.0f))
                    continue;
                const bool swings = modSourceIsBipolar ((ModSource) source);
                // Mixed with the panel's colour, not see-through: the round ends lie on each other
                const auto colour = theme::panel.interpolatedWith (theme::modSource (source), panel.modSource >= 0 ? 0.45f : 0.65f);
                if (swings || a > 0.0f)
                {
                    pieces.push_back ({ value + up, value + up + std::abs (a), colour });
                    up += std::abs (a);
                }
                if (swings || a < 0.0f)
                {
                    pieces.push_back ({ value - down - std::abs (a), value - down, colour });
                    down += std::abs (a);
                }
            }
            for (auto piece = pieces.rbegin(); piece != pieces.rend(); ++piece) // the inner ones over the outer
                if (piece->from < 1.0f && piece->to > 0.0f)
                    arc (piece->from, piece->to, piece->colour);

            if (juce::exactlyEqual (amount, 0.0f) && held != t)
                continue;
            arc (both ? value - std::abs (amount) : juce::jmin (value, value + amount), both ? value + std::abs (amount) : juce::jmax (value, value + amount), chosen);
            drawDot (g, t, *s, 8.0f);
        }
    }

    static juce::String amountText (float amount, bool both)
    {
        const int percent = juce::roundToInt (std::abs (amount) * 100.0f);
        return (amount < 0.0f ? juce::String::fromUTF8 ("\xe2\x88\x92") : both ? juce::String::fromUTF8 ("\xc2\xb1") : juce::String ("+")) + juce::String (percent) + "%";
    }

    void mouseMove (const juce::MouseEvent& e) override { setOver (dotAt (e.position)); }
    void mouseExit (const juce::MouseEvent&) override { setOver (-1); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        held = dotAt (e.position);
        if (held < 0)
            return;
        if (e.mods.isPopupMenu())
        {
            panel.showModMenu (std::exchange (held, -1));
            return;
        }
        from = panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) held);
        panel.processor.beginEdit();
        repaint();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (held < 0)
            return;
        const float moved = ((float) e.getDistanceFromDragStartX() - (float) e.getDistanceFromDragStartY()) / (e.mods.isShiftDown() ? 800.0f : 160.0f);
        float amount = juce::jlimit (-1.0f, 1.0f, from + moved);
        if (std::abs (amount) < 0.012f)
            amount = 0.0f;
        panel.changeAmount (panel.modSource, held, std::round (amount * 200.0f) / 200.0f);
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (std::exchange (held, -1) >= 0)
            panel.processor.endEdit();
        repaint();
    }
    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (const int t = dotAt (e.position); t >= 0)
        {
            panel.processor.beginEdit();
            panel.changeAmount (panel.modSource, t, 0.0f);
            panel.processor.endEdit();
        }
    }

private:
    // On the opened Mod page there is room for a ring for each source, one outside the other
    void drawLarge (juce::Graphics& g, int t, const ValueSlider& s) const
    {
        const float value = panel.valueOf ((StepLock) t);
        for (int source = 0; source < numModSources; ++source)
        {
            const float amount = panel.shownModulation.of ((ModSource) source, (StepLock) t);
            const auto [radius, line] = largeRing (t, source);
            if (radius <= 0.0f)
                continue;
            const bool both = modSourceIsBipolar ((ModSource) source);
            drawArc (g, centreOf (s), radius, line, both ? value - std::abs (amount) : juce::jmin (value, value + amount),
                     both ? value + std::abs (amount) : juce::jmax (value, value + amount), theme::modSource (source));
        }
        if (panel.modSource >= 0 && largeRing (t, panel.modSource).first > 0.0f)
            drawDot (g, t, s, 12.0f);
    }

    // The radius and the line of a source's ring, closer together the more there are; 0: it has none
    std::pair<float, float> largeRing (int t, int source) const
    {
        int count = 0, place = -1;
        for (int other = 0; other < numModSources; ++other)
            if (! juce::exactlyEqual (panel.shownModulation.of ((ModSource) other, (StepLock) t), 0.0f) || (held == t && other == panel.modSource))
            {
                if (other == source)
                    place = count;
                ++count;
            }
        if (place < 0)
            return { 0.0f, 0.0f };
        const float space = juce::jmin (6.75f, 20.0f / (float) count);
        return { panel.sliderOf ((StepLock) t)->getKnobRadius() + 1.4f + space * ((float) place + 0.5f), space * 0.74f };
    }

    static void drawArc (juce::Graphics& g, juce::Point<float> c, float r, float line, float start, float end, juce::Colour colour)
    {
        juce::Path p;
        p.addCentredArc (c.x, c.y, r, r, 0.0f, angle (start), angle (end), true);
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (line, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawDot (juce::Graphics& g, int t, const ValueSlider& s, float size) const
    {
        const auto colour = theme::modSource (panel.modSource);
        const auto dot = juce::Rectangle<float> (size, size).withCentre (dotOf (t));
        const bool lit = held == t || over == t;
        g.setColour (lit ? theme::panel : colour);
        g.fillEllipse (dot);
        g.setColour (colour);
        g.drawEllipse (dot, 2.0f);
        if (! lit)
            return;
        // In place of the knob's own value
        const auto box = s.getBounds().removeFromBottom (s.isLarge() ? 20 : 18).withSizeKeepingCentre (s.isLarge() ? 54 : 46, s.isLarge() ? 20 : 18).toFloat();
        theme::drawBox (g, box, colour, 6.0f, 0.0f, juce::Colours::transparentBlack);
        g.setColour (theme::panel);
        g.setFont (theme::font (s.isLarge() ? 14.0f : 13.0f, theme::Weight::bold));
        g.drawText (amountText (panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t), modSourceIsBipolar ((ModSource) panel.modSource)),
                    box, juce::Justification::centred, false);
    }

    static float angle (float position)
    {
        constexpr float pi = juce::MathConstants<float>::pi;
        return pi * 1.25f + juce::jlimit (0.0f, 1.0f, position) * pi * 1.5f;
    }
    static juce::Point<float> centreOf (const ValueSlider& s) { return s.getPosition().toFloat() + s.getKnobCentre(); }
    juce::Point<float> dotOf (int t) const
    {
        const auto* s = panel.sliderOf ((StepLock) t);
        const float a = angle (panel.valueOf ((StepLock) t) + panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t));
        return centreOf (*s) + juce::Point<float> (std::sin (a), -std::cos (a)) * (s->isLarge() ? largeRing (t, panel.modSource).first : s->getKnobRadius() + 3.5f);
    }
    int dotAt (juce::Point<float> p) const
    {
        if (panel.modSource < 0 || ! panel.canModulate())
            return -1;
        for (int t = 0; t < numModTargets; ++t)
            if (const auto* s = panel.sliderOf ((StepLock) t); s != nullptr && ! juce::exactlyEqual (panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t), 0.0f)
                && dotOf (t).getDistanceFrom (p) < (s->isLarge() ? 10.0f : 7.0f))
                return t;
        return -1;
    }
    void setOver (int t)
    {
        if (std::exchange (over, t) != t)
            repaint();
    }

    ModKnobs& panel;
    int held = -1, over = -1;
    float from = 0.0f;
};

ModKnobs::ModKnobs (GranularDrumsProcessor& p) : processor (p) {}
ModKnobs::~ModKnobs() = default;

void ModKnobs::addRings()
{
    for (int t = 0; t < numModTargets; ++t)
        if (auto* s = sliderOf ((StepLock) t))
            s->setRightClick ([this, t] { showModMenu (t); });
    rings = std::make_unique<Rings> (*this);
    addAndMakeVisible (*rings);
}

void ModKnobs::resized() { rings->setBounds (getLocalBounds()); }
void ModKnobs::repaintRings() { rings->repaint(); }

void ModKnobs::refreshModulation()
{
    if (const auto m = processor.getModulation (pad); ! (m == shownModulation))
    {
        shownModulation = m;
        rings->repaint();
    }
}

float ModKnobs::valueOf (StepLock lock) const { return processor.getAPVTS().getParameter (stepLockParameter (lock, pad))->getValue(); }

bool ModKnobs::isUnheard (StepLock lock) const
{
    if (processor.getOwnSound (pad) == nullptr)
        return false;
    auto value = [this] (const char* id) { return processor.getAPVTS().getRawParameterValue (id + juce::String (pad))->load(); };
    if (lock == StepLock::decay)
        return value ("hold") >= longestHoldMs;
    const bool grains = lock == StepLock::grainSize || lock == StepLock::grainSpray || lock == StepLock::grainDensity || lock == StepLock::grainReverse;
    return grains && value ("sampleGrains") <= 0.0f;
}

void ModKnobs::showModulation (int source)
{
    modSource = source;
    rings->repaint();
}

int ModKnobs::targetAt (juce::Point<int> p) const
{
    if (! canModulate() || ! getLocalBounds().contains (p))
        return -1;
    int best = -1;
    float nearest = 40.0f; // from its centre
    for (int t = 0; t < numModTargets; ++t)
        if (const auto* s = sliderOf ((StepLock) t))
        {
            // Its name and value count as the knob
            const float d = s->getBounds().expanded (4).contains (p) ? 0.0f : (s->getPosition().toFloat() + s->getKnobCentre()).getDistanceFrom (p.toFloat());
            if (d < nearest)
            {
                nearest = d;
                best = t;
            }
        }
    return best;
}

void ModKnobs::setDropTarget (int target)
{
    if (std::exchange (dropTarget, target) != target)
        rings->repaint();
}

void ModKnobs::changeAmount (int source, int target, float amount)
{
    processor.changeModulation (pad, [&] (PadModulation& m) { m.of ((ModSource) source, (StepLock) target) = amount; });
    shownModulation = processor.getModulation (pad);
    rings->repaint();
}

void ModKnobs::connect (int source, int target)
{
    if (source < 0 || target < 0)
        return;
    if (juce::exactlyEqual (processor.getModulation (pad).of ((ModSource) source, (StepLock) target), 0.0f))
    {
        // A knob that is all the way up can only go down
        const float value = valueOf ((StepLock) target);
        processor.beginEdit();
        changeAmount (source, target, ! modSourceIsBipolar ((ModSource) source) && value > 0.9f ? -0.25f : 0.25f);
        processor.endEdit();
    }
    if (onSourceUsed)
        onSourceUsed (source);
}

void ModKnobs::showModMenu (int target)
{
    if (! canModulate())
        return;
    juce::PopupMenu menu;
    menu.addSectionHeader (stepLockName ((StepLock) target) + " is moved by");
    const auto m = processor.getModulation (pad);
    bool any = false;
    for (int s = 0; s < numModSources; ++s)
    {
        const float a = m.of ((ModSource) s, (StepLock) target);
        const bool on = ! juce::exactlyEqual (a, 0.0f);
        any = any || on;
        menu.addItem (s + 1, modSourceName ((ModSource) s) + (on ? "  " + Rings::amountText (a, modSourceIsBipolar ((ModSource) s)) : juce::String()), true, on);
    }
    menu.addSeparator();
    menu.addItem (100, "Nothing", any);
    menu.addItem (101, "Same on all pads", any);
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<ModKnobs> (this), target] (int id)
    {
        if (safe == nullptr || id == 0)
            return;
        auto& p = safe->processor;
        if (id == 100)
        {
            p.beginEdit();
            for (int s = 0; s < numModSources; ++s)
                safe->changeAmount (s, target, 0.0f);
            p.endEdit();
        }
        else if (id == 101)
        {
            p.copyModulation ((StepLock) target, safe->pad);
        }
        else if (juce::exactlyEqual (p.getModulation (safe->pad).of ((ModSource) (id - 1), (StepLock) target), 0.0f))
        {
            safe->connect (id - 1, target);
        }
        else
        {
            p.beginEdit();
            safe->changeAmount (id - 1, target, 0.0f);
            p.endEdit();
        }
    });
}
