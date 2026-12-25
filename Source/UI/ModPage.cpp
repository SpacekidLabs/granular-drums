#include "ModPage.h"
#include "KnobGroups.h"

namespace
{
    constexpr int perRow = 7, padsH = 26, knobsTop = 36, knobTop = 32; // knobTop: from the top of its row
}

class ModPage::PadButton : public juce::Button
{
public:
    PadButton (const GranularDrumsProcessor& p, int i) : juce::Button ({}), processor (p), pad (i) { showKind(); }

    void showKind()
    {
        setName (juce::String (pad + 1) + " " + processor.padName (pad));
        setTitle ("Pad " + getName());
        repaint();
    }

    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const auto area = getLocalBounds().toFloat();
        const bool on = getToggleState();
        theme::drawBox (g, area, on ? processor.padColour (pad) : over ? theme::well : theme::panel, 6.0f, on ? 3.0f : 1.0f, on ? theme::ink : theme::mute);
        if (! on)
        {
            g.setColour (processor.padColour (pad));
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ area.getX() + 11.0f, area.getCentreY() }));
        }
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, on ? theme::Weight::bold : theme::Weight::medium));
        g.drawText (getName(), on ? area : area.withTrimmedLeft (14.0f), juce::Justification::centred, false);
    }

private:
    const GranularDrumsProcessor& processor;
    const int pad;
};

ModPage::ModPage (GranularDrumsProcessor& p) : ModKnobs (p)
{
    for (int i = 0; i < numPads; ++i)
    {
        auto* b = padButtons.add (new PadButton (p, i));
        b->onClick = [this, i] { if (onPadClicked) onPadClicked (i); };
        addAndMakeVisible (b);
    }
    for (int t = 0; t < numStepLocks; ++t)
        for (const auto& k : groupedKnobs)
            if ((int) k.lock == t)
            {
                auto* s = sliders.add (new ValueSlider (processor, stepLockName (k.lock), k.name, k.unit, ValueSlider::Style::knob));
                s->setLarge();
                addAndMakeVisible (s);
            }
    addRings();
    showPad (0);
}

ModPage::~ModPage() = default;

void ModPage::showPad (int newPad)
{
    pad = newPad;
    for (int i = 0; i < numPads; ++i)
    {
        padButtons[i]->setToggleState (i == pad, juce::dontSendNotification);
        padButtons[i]->showKind();
    }
    own = processor.getOwnSound (pad);
    shownSound = processor.getPlayedSound (pad);
    for (auto* s : sliders)
    {
        s->setAccent (processor.padColour (pad));
        s->showParameter (pad);
        s->setOwnSeconds (own != nullptr ? own->buffer.getNumSamples() / own->sampleRate : 0.0);
    }
    fadeUnheard();
    refreshModulation();
    repaintRings();
}

void ModPage::fadeUnheard()
{
    for (int t = 0; t < sliders.size(); ++t)
        sliders[t]->setAlpha (isUnheard ((StepLock) t) ? 0.4f : 1.0f);
}

void ModPage::update()
{
    if (processor.getOwnSound (pad) != own || processor.getPlayedSound (pad) != shownSound)
        showPad (pad);
    refreshModulation();
    fadeUnheard();

    std::array<float, numStepLocks> now {};
    for (size_t t = 0; t < now.size(); ++t)
        now[t] = processor.getAPVTS().getParameter (stepLockParameter ((StepLock) t, pad))->getValue();
    if (std::exchange (drawn, now) != now)
        repaintRings();
}

void ModPage::paint (juce::Graphics& g)
{
    const int rowH = (getHeight() - knobsTop) / 2, w = getWidth() / perRow;
    for (int i = 0; i < numStepLocks; ++i)
    {
        if (! startsKnobGroup (i))
            continue;
        const int x = i % perRow * w, y = knobsTop + i / perRow * rowH;
        g.setColour (theme::ink);
        g.setFont (theme::font (15.0f, theme::Weight::bold));
        g.drawText (knobGroupNames[groupedKnobs[i].group], x + 6, y, 120, 18, juce::Justification::centredLeft, false);
        if (i % perRow != 0)
        {
            g.setColour (theme::well);
            g.fillRect (x - 4, y + 4, 2, rowH - 20);
        }
    }
}

void ModPage::resized()
{
    for (int i = 0; i < numPads; ++i)
    {
        const int from = i * (getWidth() + 4) / numPads, to = (i + 1) * (getWidth() + 4) / numPads;
        padButtons[i]->setBounds (from, 0, to - from - 4, padsH);
    }
    const int rowH = (getHeight() - knobsTop) / 2, w = getWidth() / perRow;
    for (int i = 0; i < numStepLocks; ++i)
        sliderOf (groupedKnobs[i].lock)->setBounds (i % perRow * w, knobsTop + i / perRow * rowH + knobTop, w, ValueSlider::largeHeight);
    ModKnobs::resized();
}
