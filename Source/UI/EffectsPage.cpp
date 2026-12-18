#include "EffectsPage.h"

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

// ------------------------------------------------------------------------------------------ a slot

class EffectsPage::Slot : public juce::Component
{
public:
    Slot (EffectsPage& o, int index) : owner (o), processor (o.processor), slot (index)
    {
        modeButton.onClick = [this] { showModeMenu(); };
        modeButton.getProperties().set ("small", true);
        addChildComponent (modeButton);
        for (int k = 0; k < fx::numKnobs; ++k)
        {
            auto& s = knobs[(size_t) k];
            s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
            s.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
            s.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 16);
            s.setColour (juce::Slider::rotarySliderFillColourId, theme::ink);
            attachments[(size_t) k] = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (processor.getAPVTS(), fx::paramId (knobIds[k], slot), s);
            s.textFromValueFunction = [this, k] (double v) { return fx::knobText (type, mode, k, (float) v); };
            s.valueFromTextFunction = nullptr;
            addChildComponent (s);
            auto& l = names[(size_t) k];
            l.setFont (theme::font (k == 0 ? 13.0f : 12.0f));
            l.setJustificationType (juce::Justification::centred);
            l.setBorderSize ({});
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

    void refresh (bool force = false)
    {
        const int newType = owner.typeOf (slot);
        const int newMode = juce::roundToInt (read (processor, "fxMode", slot));
        const bool newOn = read (processor, "fxOn", slot) > 0.5f;
        std::array<float, fx::numKnobs> k;
        for (int i = 0; i < fx::numKnobs; ++i)
            k[(size_t) i] = read (processor, knobIds[i], slot);
        if (! force && newType == type && newMode == mode && newOn == on && k == shownKnobs)
            return;
        const bool layoutChanged = force || newType != type;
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
                names[(size_t) i].setText (info.knobs[(size_t) i], juce::dontSendNotification);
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

    void setNextFree (bool next)
    {
        if (next != nextFree)
        {
            nextFree = next;
            repaint();
        }
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (10, 0);
        area.removeFromTop (8);
        titleRow = area.removeFromTop (22);
        area.removeFromTop (6);
        const int modeW = juce::jmin (area.getWidth(), juce::roundToInt (juce::GlyphArrangement::getStringWidth (theme::font (13.0f, theme::Weight::demi), modeButton.getButtonText())) + 26);
        modeButton.setBounds (area.removeFromTop (22).withWidth (modeW));
        area.removeFromTop (6);
        picture = area.removeFromTop (34);
        area.removeFromTop (2);
        mixRow = getLocalBounds().removeFromBottom (36);
        area.setBottom (mixRow.getY() - 2);
        auto small = area.removeFromBottom (68);
        const int w = small.getWidth() / 3;
        for (int i = 1; i < fx::numKnobs; ++i)
        {
            auto cell = small.removeFromLeft (w);
            knobs[(size_t) i].setBounds (cell);
            names[(size_t) i].setBounds (cell.getX(), cell.getBottom() - 34, cell.getWidth(), 16);
        }
        auto hero = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 120), area.getHeight());
        knobs[0].setBounds (hero);
        names[0].setBounds (hero.getX(), hero.getBottom() - 34, hero.getWidth(), 16);
        mix.setBounds (mixRow.reduced (10, 0).withTrimmedLeft (30).withTrimmedRight (44));
    }

    void paint (juce::Graphics& g) override
    {
        const auto box = getLocalBounds().toFloat();
        if (type == fx::none)
        {
            // Dashed: a place to put an effect
            juce::Path outline, dashed;
            outline.addRoundedRectangle (box.reduced (1.0f), 10.0f);
            const float dashes[] = { 6.0f, 5.0f };
            juce::PathStrokeType (theme::outline).createDashedStroke (dashed, outline, dashes, 2);
            const auto colour = nextFree || isMouseOver() ? theme::mute : theme::mute.withAlpha (0.45f);
            g.setColour (colour.withAlpha (0.6f));
            g.fillPath (dashed);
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
            return;
        }

        const auto ink = on ? theme::ink : theme::ink.withAlpha (0.4f);
        theme::drawBox (g, box, theme::panel, 10.0f, theme::outline, on ? theme::ink : theme::mute.withAlpha (0.5f));

        // Number, name, on/off, remove
        auto row = titleRow;
        g.setColour (theme::mute.withAlpha (on ? 1.0f : 0.4f));
        g.setFont (theme::font (11.0f, theme::Weight::demi));
        g.drawText (juce::String (slot + 1), row.removeFromLeft (12), juce::Justification::centredLeft, false);
        g.setColour (ink);
        g.setFont (theme::font (17.0f, theme::Weight::bold));
        g.drawText (fx::info (type).name, row.removeFromLeft (110), juce::Justification::centredLeft, false);
        removeArea = row.removeFromRight (18);
        row.removeFromRight (6);
        powerArea = row.removeFromRight (18);
        g.setColour (theme::mute);
        g.setFont (theme::font (16.0f, theme::Weight::demi));
        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), removeArea, juce::Justification::centred, false);
        const auto dot = powerArea.toFloat().withSizeKeepingCentre (15.0f, 15.0f);
        g.setColour (theme::ink);
        if (on)
            g.fillEllipse (dot);
        else
            g.drawEllipse (dot.reduced (1.0f), 2.0f);

        g.setOpacity (on ? 1.0f : 0.4f);
        drawPicture (g, picture.toFloat(), type, shownKnobs);
        g.setOpacity (1.0f);

        // Mix: a line across the box's foot, its name and value beside the slider
        g.setColour (on ? theme::ink : theme::mute.withAlpha (0.5f));
        g.fillRect (0.0f, (float) mixRow.getY(), box.getWidth(), theme::outline);
        g.setColour (ink);
        g.setFont (theme::font (12.0f));
        g.drawText ("Mix", mixRow.reduced (10, 0), juce::Justification::centredLeft, false);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (juce::String (juce::roundToInt (mix.getValue() * 100.0)) + "%", mixRow.reduced (10, 0), juce::Justification::centredRight, false);
    }

    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mouseWasDraggedSinceMouseDown())
            return;
        if (type == fx::none)
        {
            owner.showAddMenu (slot);
            return;
        }
        if (powerArea.expanded (4).contains (e.getPosition()))
        {
            processor.beginEdit();
            write (processor, "fxOn", slot, on ? 0.0f : 1.0f);
            processor.endEdit();
            refresh();
        }
        else if (removeArea.expanded (4).contains (e.getPosition()))
        {
            owner.setEffect (slot, fx::none);
        }
        else if (titleRow.contains (e.getPosition()))
        {
            owner.showAddMenu (slot); // swap it for another
        }
    }

    juce::String getTooltip()
    {
        return {};
    }

private:
    void showModeMenu()
    {
        juce::PopupMenu menu;
        const auto& modes = fx::info (type).modes;
        for (int i = 0; i < modes.size(); ++i)
            menu.addItem (i + 1, modes[i], true, i == mode);
        menu.setLookAndFeel (&getLookAndFeel()); // pop-ups in the plug-in's look
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (modeButton), [safe = juce::Component::SafePointer<Slot> (this)] (int id)
        {
            if (safe == nullptr || id <= 0)
                return;
            safe->processor.beginEdit();
            write (safe->processor, "fxMode", safe->slot, (float) (id - 1));
            safe->processor.endEdit();
            safe->refresh (true);
        });
    }

    EffectsPage& owner;
    GranularDrumsProcessor& processor;
    const int slot;
    int type = -1, mode = 0;
    bool on = true, nextFree = false;
    std::array<float, fx::numKnobs> shownKnobs {};
    juce::TextButton modeButton;
    std::array<juce::Slider, fx::numKnobs> knobs;
    std::array<juce::Label, fx::numKnobs> names;
    std::array<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>, fx::numKnobs> attachments;
    juce::Slider mix;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> mixAttachment;
    juce::Rectangle<int> titleRow, picture, mixRow, powerArea, removeArea;
};

// ------------------------------------------------------------------------------------------ the page

EffectsPage::EffectsPage (GranularDrumsProcessor& p) : processor (p)
{
    for (int s = 0; s < fx::numSlots; ++s)
        addAndMakeVisible (slots.add (new Slot (*this, s)));
    update();
}

EffectsPage::~EffectsPage() = default;

int EffectsPage::typeOf (int slot) const
{
    return juce::jlimit (0, fx::numTypes - 1, juce::roundToInt (read (processor, "fxType", slot)));
}

void EffectsPage::update()
{
    for (auto* s : slots)
        s->refresh();
    int firstFree = -1;
    juce::StringArray chain;
    int count = 0;
    for (int s = 0; s < fx::numSlots; ++s)
    {
        const int t = typeOf (s);
        if (t == fx::none)
        {
            if (firstFree < 0)
                firstFree = s;
            continue;
        }
        ++count;
        chain.add (juce::String (fx::info (t).name) + (read (processor, "fxOn", s) > 0.5f ? "" : " off"));
    }
    for (int s = 0; s < fx::numSlots; ++s)
        slots[s]->setNextFree (s == firstFree);
    const auto text = count == 0 ? juce::String ("no effects yet, add up to 5")
                                 : chain.joinIntoString (juce::String::fromUTF8 (" \xe2\x80\xba ")) + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (count) + " of 5";
    if (text != captionText)
    {
        captionText = text;
        repaint (caption);
    }
}

void EffectsPage::paint (juce::Graphics& g)
{
    auto row = caption;
    g.setColour (theme::ink);
    g.setFont (theme::font (13.0f, theme::Weight::bold));
    const juce::String title ("KIT EFFECTS");
    g.drawText (title, row.removeFromLeft (78), juce::Justification::centredLeft, false);
    g.setColour (theme::mute);
    g.setFont (theme::font (12.0f, theme::Weight::demi));
    g.drawText (juce::String ("all pads, after Out") + juce::String::fromUTF8 ("  \xc2\xb7  ") + captionText, row, juce::Justification::centredLeft, false);
}

void EffectsPage::resized()
{
    auto area = getLocalBounds();
    caption = area.removeFromTop (16).withTrimmedLeft (2);
    area.removeFromTop (4);
    constexpr int gap = 10;
    const int w = (area.getWidth() - (fx::numSlots - 1) * gap) / fx::numSlots;
    for (auto* s : slots)
    {
        s->setBounds (area.removeFromLeft (w));
        area.removeFromLeft (gap);
    }
}

void EffectsPage::showAddMenu (int slot)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("ADD TO SLOT " + juce::String (slot + 1));
    for (int t : fx::menuOrder)
    {
        int usedIn = -1;
        for (int s = 0; s < fx::numSlots; ++s)
            if (s != slot && typeOf (s) == t)
                usedIn = s;
        juce::PopupMenu::Item item (fx::info (t).name);
        item.itemID = t;
        item.isEnabled = usedIn < 0;
        item.isTicked = typeOf (slot) == t;
        if (usedIn >= 0)
            item.shortcutKeyDescription = "in slot " + juce::String (usedIn + 1);
        menu.addItem (item);
    }
    menu.setLookAndFeel (&getLookAndFeel()); // pop-ups in the plug-in's look
    // At the click: aimed at the whole slot, which is tall, it opened above it, far from the pointer
    const auto mouse = juce::Desktop::getMousePosition();
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (slots[slot]).withTargetScreenArea ({ mouse, mouse }),
                        [safe = juce::Component::SafePointer<EffectsPage> (this), slot] (int id)
    {
        if (safe != nullptr && id > 0)
            safe->setEffect (slot, id);
    });
}

// An effect starts from its own defaults, on; one undo step
void EffectsPage::setEffect (int slot, int type)
{
    processor.beginEdit();
    write (processor, "fxType", slot, (float) type);
    if (type != fx::none)
    {
        const auto& info = fx::info (type);
        write (processor, "fxOn", slot, 1.0f);
        write (processor, "fxMode", slot, (float) info.defaultMode);
        for (int k = 0; k < fx::numKnobs; ++k)
            write (processor, knobIds[k], slot, info.defaults[(size_t) k]);
        write (processor, "fxMix", slot, info.mix);
    }
    processor.endEdit();
    update();
}
