#include "EffectsPage.h"

EffectsPage::EffectsPage (GranularDrumsProcessor& p) : processor (p)
{
    for (int s = 0; s < fx::numSlots; ++s)
    {
        auto* slot = slots.add (new FxSlot (processor, s, FxSlot::Style::column));
        slot->onChanged = [this] { update(); };
        addAndMakeVisible (slot);
    }
    update();
}

EffectsPage::~EffectsPage() = default;

void EffectsPage::update()
{
    for (auto* s : slots)
        s->refresh();
    int firstFree = -1;
    juce::StringArray chain;
    int count = 0;
    for (int s = 0; s < fx::numSlots; ++s)
    {
        const int t = FxSlot::typeOf (processor, s);
        if (t == fx::none)
        {
            if (firstFree < 0)
                firstFree = s;
            continue;
        }
        ++count;
        chain.add (juce::String (fx::info (t).name) + (FxSlot::isOn (processor, s) ? "" : " off"));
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
