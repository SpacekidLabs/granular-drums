#include "FxSlot.h"

namespace
{
    juce::RangedAudioParameter* param (GranularDrumsProcessor& p, const char* what, int slot)
    {
        return p.getAPVTS().getParameter (fx::paramId (what, slot));
    }
    float read (GranularDrumsProcessor& p, const char* what, int slot)
    {
        return p.getAPVTS().getRawParameterValue (fx::paramId (what, slot))->load();
    }
    void write (GranularDrumsProcessor& p, const char* what, int slot, float value)
    {
        auto* x = param (p, what, slot);
        x->setValueNotifyingHost (x->convertTo0to1 (value));
    }
    const char* const knobIds[fx::numKnobs] = { "fxA", "fxB", "fxC", "fxD" };

    // The little picture on each effect, drawn from its knobs (as the mockup's)
    void drawPicture (juce::Graphics& g, juce::Rectangle<float> r, int type, const std::array<float, fx::numKnobs>& k)
    {
        g.setColour (theme::well);
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (theme::ink);
        const float w = r.getWidth(), h = r.getHeight(), x0 = r.getX(), y0 = r.getY(), m = y0 + h * 0.5f;
        auto line = [&] (auto f)
        {
            juce::Path p;
            for (float x = 4.0f; x <= w - 4.0f; x += 2.0f)
                x == 4.0f ? p.startNewSubPath (x0 + x, f (x)) : p.lineTo (x0 + x, f (x));
            g.strokePath (p, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };
        auto area = [&] (auto f)
        {
            juce::Path p;
            p.startNewSubPath (x0 + 4.0f, y0 + h);
            for (float x = 4.0f; x <= w - 4.0f; x += 2.0f)
                p.lineTo (x0 + x, juce::jlimit (y0 + 2.0f, y0 + h, f (x)));
            p.lineTo (x0 + w - 4.0f, y0 + h);
            p.closeSubPath();
            g.saveState();
            g.reduceClipRegion (juce::Path (p));
            g.fillPath (p);
            g.restoreState();
        };
        const float pi = juce::MathConstants<float>::pi;
        switch (type)
        {
            case fx::diode:
            {
                const float drive = 0.05f + 0.25f * (1.0f - k[0]), bias = (k[2] - 0.5f) * 0.4f;
                line ([&] (float x) { return m - std::tanh ((x / w - 0.5f + bias) / drive) * h * 0.38f; });
                break;
            }
            case fx::chorus:
                for (float phase : { 0.0f, 2.0f, 4.0f })
                    line ([&] (float x) { return m + std::sin (x / w * pi * (2.0f + 8.0f * k[0]) + phase) * h * 0.3f * (0.3f + 0.7f * k[1]); });
                break;
            case fx::delay:
                for (int i = 0; i < 7; ++i)
                {
                    const float bh = (h - 10.0f) * std::pow (0.3f + 0.65f * k[1], (float) i);
                    g.fillRoundedRectangle (x0 + 8.0f + i * (w - 16.0f) / 7.0f, y0 + h - 5.0f - bh, 7.0f, bh, 2.0f);
                }
                break;
            case fx::reverb:
            {
                const float len = 0.08f + 0.6f * k[0];
                area ([&] (float x) { return y0 + h - (h - 8.0f) * std::exp (-(x - 4.0f) / (w * len)) * (0.75f + 0.25f * std::sin (x * 1.7f)); });
                break;
            }
            case fx::phaser:
            {
                // Notches round the centre: deeper with Depth, sharper with Feedback
                const float centre = 0.15f + 0.7f * k[1], width = 0.025f + 0.07f * (1.0f - k[2]);
                line ([&] (float x)
                {
                    const float t = x / w;
                    float notch = 0.0f;
                    for (float spread : { 0.62f, 0.85f, 1.12f, 1.4f })
                    {
                        const float d = (t - centre * spread) / width;
                        notch = juce::jmax (notch, std::exp (-d * d));
                    }
                    return y0 + 6.0f + notch * (h - 12.0f) * (0.3f + 0.7f * k[0]);
                });
                break;
            }
            default: break;
        }
    }
}

FxSlot::FxSlot (GranularDrumsProcessor& p, int index, Style style) : processor (p), slot (index), compact (style == Style::compact)
{
    modeButton.onClick = [this] { showModeMenu(); };
    modeButton.getProperties().set ("small", true);
    addChildComponent (modeButton);
    for (int k = 0; k < fx::numKnobs; ++k)
    {
        auto& s = knobs[(size_t) k];
        s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        if (compact)
        {
            s.getProperties().set ("small", true);
            s.getProperties().set ("nameHeight", 12);
            s.getProperties().set ("textSize", 11.0f);
        }
        s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 16);
        s.setColour (juce::Slider::rotarySliderFillColourId, theme::ink);
        attachments[(size_t) k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.getAPVTS(), fx::paramId (knobIds[k], slot), s);
        s.textFromValueFunction = [this, k] (double v) { return fx::knobText (type, mode, k, (float) v); };
        s.valueFromTextFunction = nullptr;
        addChildComponent (s);
        auto& l = names[(size_t) k];
        l.setFont (theme::font (compact ? 11.0f : k == 0 ? 13.0f : 12.0f));
        l.setJustificationType (juce::Justification::centred);
        l.setBorderSize ({});
        l.setMinimumHorizontalScale (0.8f);
        l.setInterceptsMouseClicks (false, false);
        addChildComponent (l);
    }
    mix.setSliderStyle (juce::Slider::LinearHorizontal);
    mix.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    mix.setColour (juce::Slider::trackColourId, theme::ink);
    mixAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.getAPVTS(), fx::paramId ("fxMix", slot), mix);
    mix.onValueChange = [this] { repaint(); };
    addChildComponent (mix);
    refresh (true);
}

void FxSlot::refresh (bool force)
{
    const int newType = typeOf (processor, slot);
    const int newMode = juce::roundToInt (read (processor, "fxMode", slot));
    const bool newOn = read (processor, "fxOn", slot) > 0.5f;
    std::array<float, fx::numKnobs> k;
    for (int i = 0; i < fx::numKnobs; ++i)
        k[(size_t) i] = read (processor, knobIds[i], slot);
    if (! force && newType == type && newMode == mode && newOn == on && k == shownKnobs)
        return;
    const bool layoutChanged = force || newType != type || newMode != mode; // the mode button is as wide as its name
    type = newType;
    mode = newMode;
    on = newOn;
    shownKnobs = k;

    const bool filled = type != fx::none;
    const auto& info = fx::info (type);
    modeButton.setVisible (filled);
    mix.setVisible (filled);
    for (int i = 0; i < fx::numKnobs; ++i)
    {
        knobs[(size_t) i].setVisible (filled);
        names[(size_t) i].setVisible (filled);
        if (filled)
            names[(size_t) i].setText (compact ? juce::String (info.knobs[(size_t) i]) : juce::String (info.knobs[(size_t) i]).replace ("Feedbk", "Feedback"), juce::dontSendNotification);
        knobs[(size_t) i].updateText();
    }
    if (filled)
        modeButton.setButtonText (info.modes[juce::jlimit (0, info.modes.size() - 1, mode)] + juce::String::fromUTF8 (" \xe2\x96\xbe"));
    const float alpha = on ? 1.0f : 0.4f;
    for (juce::Component* c : { (juce::Component*) &modeButton, (juce::Component*) &mix })
        c->setAlpha (alpha);
    for (int i = 0; i < fx::numKnobs; ++i)
    {
        knobs[(size_t) i].setAlpha (alpha);
        names[(size_t) i].setAlpha (alpha);
    }
    if (layoutChanged)
        resized();
    repaint();
}

void FxSlot::setNextFree (bool next)
{
    if (next != nextFree)
    {
        nextFree = next;
        repaint();
    }
}

void FxSlot::resized()
{
    if (compact)
    {
        // Name, mode, on/off and remove in one row; four knobs of one size; Mix at the foot
        titleRow = getLocalBounds().reduced (10, 0).withTop (6).withHeight (18);
        mixRow = getLocalBounds().removeFromBottom (22);
        const auto width = [] (const juce::Font& font, const juce::String& text) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, text)); };
        const int nameW = width (theme::font (14.5f, theme::Weight::bold), fx::info (type).name);
        const int modeX = titleRow.getX() + nameW + 6, modeEnd = titleRow.getRight() - 32;
        modeButton.setBounds (modeX, titleRow.getY() + 1, juce::jmin (modeEnd - modeX, width (theme::font (11.0f, theme::Weight::demi), modeButton.getButtonText()) + 14), 16);
        const float w = (float) (getWidth() - 12) / (float) fx::numKnobs;
        for (int i = 0; i < fx::numKnobs; ++i)
        {
            const auto cell = juce::Rectangle<float> (6.0f + w * (float) i, 30.0f, w, 52.0f).toNearestInt();
            knobs[(size_t) i].setBounds (cell);
            names[(size_t) i].setBounds (cell.getX(), cell.getBottom() - 25, cell.getWidth(), 12);
        }
        mix.setBounds (mixRow.reduced (10, 0).withTrimmedLeft (18).withTrimmedRight (34));
        return;
    }

    auto area = getLocalBounds().reduced (10, 0);
    area.removeFromTop (10);
    titleRow = area.removeFromTop (22);
    // The mode beside the name, as in the Mixer's smaller cards
    const auto width = [] (const juce::Font& font, const juce::String& text) { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, text)); };
    const int modeX = titleRow.getX() + 12 + width (theme::font (17.0f, theme::Weight::bold), fx::info (type).name) + 7, modeEnd = titleRow.getRight() - 46;
    modeButton.setBounds (modeX, titleRow.getY() + 1, juce::jmin (modeEnd - modeX, width (theme::font (11.0f, theme::Weight::demi), modeButton.getButtonText()) + 16), 20);
    area.removeFromTop (10);
    picture = area.removeFromTop (44);
    area.removeFromTop (9);
    mixRow = getLocalBounds().removeFromBottom (36);
    area.setBottom (mixRow.getY() - 8);
    auto small = area.removeFromBottom (68);
    const int w = small.getWidth() / 3;
    for (int i = 1; i < fx::numKnobs; ++i)
    {
        auto cell = small.removeFromLeft (w);
        knobs[(size_t) i].setBounds (cell);
        names[(size_t) i].setBounds (cell.getX(), cell.getBottom() - 34, cell.getWidth(), 16);
    }
    area.removeFromBottom (4);
    auto hero = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 120), area.getHeight());
    knobs[0].setBounds (hero);
    names[0].setBounds (hero.getX(), hero.getBottom() - 34, hero.getWidth(), 16);
    mix.setBounds (mixRow.reduced (10, 0).withTrimmedLeft (30).withTrimmedRight (44));
}

void FxSlot::paintEmpty (juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat();
    // Dashed: a place to put an effect
    juce::Path outline, dashed;
    outline.addRoundedRectangle (box.reduced (1.0f), 10.0f);
    const float dashes[] = { 6.0f, 5.0f };
    juce::PathStrokeType (theme::outline).createDashedStroke (dashed, outline, dashes, 2);
    const auto colour = nextFree || isMouseOver() ? theme::mute : theme::mute.withAlpha (0.45f);
    g.setColour (colour.withAlpha (0.6f));
    g.fillPath (dashed);
    if (compact)
    {
        auto c = getLocalBounds().withSizeKeepingCentre (getWidth(), 42);
        g.setColour (colour);
        g.setFont (theme::font (28.0f));
        g.drawText ("+", c.removeFromTop (24), juce::Justification::centred, false);
        g.setFont (theme::font (13.0f, theme::Weight::demi));
        g.drawText ("Add effect", c, juce::Justification::centred, false);
        return;
    }
    g.setFont (theme::font (11.0f, theme::Weight::demi));
    g.drawText (juce::String (slot + 1), getLocalBounds().reduced (10, 6), juce::Justification::topLeft, false);
    auto c = getLocalBounds().withSizeKeepingCentre (getWidth(), 80);
    g.setColour (colour);
    g.setFont (theme::font (40.0f));
    g.drawText ("+", c.removeFromTop (40), juce::Justification::centred, false);
    g.setFont (theme::font (14.0f, theme::Weight::demi));
    g.drawText ("Add effect", c.removeFromTop (20), juce::Justification::centred, false);
    if (nextFree)
    {
        g.setFont (theme::font (12.0f));
        g.drawText ("click to pick one", c.removeFromTop (16), juce::Justification::centred, false);
    }
}

void FxSlot::paint (juce::Graphics& g)
{
    const auto box = getLocalBounds().toFloat();
    if (type == fx::none)
    {
        paintEmpty (g);
        return;
    }

    const auto ink = on ? theme::ink : theme::ink.withAlpha (0.4f);
    theme::drawBox (g, box, theme::panel, 10.0f, theme::outline, on ? theme::ink : theme::mute.withAlpha (0.5f));

    // Number, name, on/off, remove
    auto row = titleRow;
    if (! compact)
    {
        g.setColour (theme::mute.withAlpha (on ? 1.0f : 0.4f));
        g.setFont (theme::font (11.0f, theme::Weight::demi));
        g.drawText (juce::String (slot + 1), row.removeFromLeft (12), juce::Justification::centredLeft, false);
    }
    g.setColour (ink);
    g.setFont (theme::font (compact ? 14.5f : 17.0f, theme::Weight::bold));
    g.drawText (fx::info (type).name, row.removeFromLeft (110), juce::Justification::centredLeft, false);
    // Where the row ends, wherever the name did
    removeArea = titleRow.withLeft (titleRow.getRight() - (compact ? 12 : 18));
    powerArea = removeArea.translated (compact ? -17 : -24, 0).withWidth (compact ? 14 : 18);
    g.setColour (theme::mute);
    g.setFont (theme::font (16.0f, theme::Weight::demi));
    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), removeArea, juce::Justification::centred, false);
    const auto dot = powerArea.toFloat().withSizeKeepingCentre (compact ? 12.0f : 15.0f, compact ? 12.0f : 15.0f);
    g.setColour (theme::ink);
    if (on)
        g.fillEllipse (dot);
    else
        g.drawEllipse (dot.reduced (1.0f), 2.0f);

    if (! compact)
    {
        g.setOpacity (on ? 1.0f : 0.4f);
        drawPicture (g, picture.toFloat(), type, shownKnobs);
        g.setOpacity (1.0f);
    }

    // Mix: a line across the box's foot, its name and value beside the slider
    g.setColour (on ? theme::ink : theme::mute.withAlpha (0.5f));
    g.fillRect (0.0f, (float) mixRow.getY(), box.getWidth(), theme::outline);
    g.setColour (ink);
    g.setFont (theme::font (12.0f));
    g.drawText ("Mix", mixRow.reduced (10, 0), juce::Justification::centredLeft, false);
    g.setFont (theme::font (compact ? 12.0f : 13.0f, theme::Weight::bold));
    g.drawText (juce::String (juce::roundToInt (mix.getValue() * 100.0)) + "%", mixRow.reduced (10, 0), juce::Justification::centredRight, false);
}

void FxSlot::mouseUp (const juce::MouseEvent& e)
{
    if (e.mouseWasDraggedSinceMouseDown())
        return;
    if (type == fx::none)
    {
        showAddMenu();
        return;
    }
    if (powerArea.expanded (4).contains (e.getPosition()))
    {
        processor.beginEdit();
        write (processor, "fxOn", slot, on ? 0.0f : 1.0f);
        processor.endEdit();
        refresh();
        if (onChanged)
            onChanged();
    }
    else if (removeArea.expanded (4).contains (e.getPosition()))
    {
        changeEffect (fx::none);
    }
    else if (titleRow.contains (e.getPosition()))
    {
        showAddMenu(); // swap it for another
    }
}

void FxSlot::showModeMenu()
{
    juce::PopupMenu menu;
    const auto& modes = fx::info (type).modes;
    for (int i = 0; i < modes.size(); ++i)
        menu.addItem (i + 1, modes[i], true, i == mode);
    menu.setLookAndFeel (&getLookAndFeel()); // pop-ups in the plug-in's look
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (modeButton), [safe = juce::Component::SafePointer<FxSlot> (this)] (int id)
    {
        if (safe == nullptr || id <= 0)
            return;
        safe->processor.beginEdit();
        write (safe->processor, "fxMode", safe->slot, (float) (id - 1));
        safe->processor.endEdit();
        safe->refresh (true);
    });
}

// The rack a slot is in: its first slot, how many there are, and what the menu calls the place
struct RackPlace
{
    int first, count;
    juce::String menuTitle;
};
static RackPlace placeOf (int slot)
{
    if (slot < fx::numSlots)
        return { 0, fx::numSlots, "ADD TO SLOT " + juce::String (slot + 1) };
    const int send = (slot - fx::numSlots) / fx::numSendSlots;
    return { fx::sendSlot (send, 0), fx::numSendSlots, "ADD TO SEND " + Sends::name (send) };
}

void FxSlot::showAddMenu()
{
    const auto place = placeOf (slot);
    juce::PopupMenu menu;
    menu.addSectionHeader (place.menuTitle);
    for (int t : fx::menuOrder)
    {
        int usedIn = -1;
        for (int s = place.first; s < place.first + place.count; ++s)
            if (s != slot && typeOf (processor, s) == t)
                usedIn = s;
        juce::PopupMenu::Item item (fx::info (t).name);
        item.itemID = t;
        item.isEnabled = usedIn < 0;
        item.isTicked = type == t;
        if (usedIn >= 0)
            item.shortcutKeyDescription = "in slot " + juce::String (usedIn - place.first + 1);
        menu.addItem (item);
    }
    menu.setLookAndFeel (&getLookAndFeel()); // pop-ups in the plug-in's look
    // At the click: aimed at the whole slot, which is tall, it opened above it, far from the pointer
    const auto mouse = juce::Desktop::getMousePosition();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withTargetScreenArea ({ mouse, mouse }),
                        [safe = juce::Component::SafePointer<FxSlot> (this)] (int id)
    {
        if (safe != nullptr && id > 0)
            safe->changeEffect (id);
    });
}

void FxSlot::changeEffect (int newType)
{
    setEffect (processor, slot, newType);
    refresh();
    if (onChanged)
        onChanged();
}

int FxSlot::typeOf (GranularDrumsProcessor& p, int slot) { return juce::jlimit (0, fx::numTypes - 1, juce::roundToInt (read (p, "fxType", slot))); }
bool FxSlot::isOn (GranularDrumsProcessor& p, int slot) { return read (p, "fxOn", slot) > 0.5f; }

void FxSlot::setEffect (GranularDrumsProcessor& p, int slot, int type)
{
    p.beginEdit();
    write (p, "fxType", slot, (float) type);
    if (type != fx::none)
    {
        const auto& info = fx::info (type);
        write (p, "fxOn", slot, 1.0f);
        write (p, "fxMode", slot, (float) info.defaultMode);
        for (int k = 0; k < fx::numKnobs; ++k)
            write (p, knobIds[k], slot, info.defaults[(size_t) k]);
        // The pads are heard beside a send, so an echo or a reverb there is all effect
        const bool allWet = slot >= fx::numSlots && (type == fx::delay || type == fx::reverb);
        write (p, "fxMix", slot, allWet ? 1.0f : info.mix);
    }
    p.endEdit();
}
