#include "MixerPage.h"

namespace
{
    using Attachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    // A small knob or a fader with its value under it, for one parameter
    class StripSlider : public juce::Slider
    {
    public:
        enum class Kind { knob, fader };

        StripSlider (GranularDrumsProcessor& p, const juce::String& id, const juce::String& title, Kind k, int nameHeight = 0) : kind (k)
        {
            setTitle (title);
            getProperties().set ("small", true);
            getProperties().set ("textSize", 12.0f);
            getProperties().set ("nameHeight", nameHeight);
            if (kind == Kind::knob)
            {
                setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
                setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
            }
            else
            {
                setSliderStyle (juce::Slider::LinearVertical);
                setSliderSnapsToMousePosition (false); // a click beside the cap doesn't make the level jump
            }
            setTextBoxStyle (juce::Slider::TextBoxBelow, false, 48, 14);
            attachment = std::make_unique<Attachment> (p.getAPVTS(), id, *this);
        }

        // +3.2, 0.0, −5.0
        void showDecibels()
        {
            textFromValueFunction = [] (double v)
            {
                const auto text = juce::String (std::abs (v), 1);
                return (text == "0.0" ? juce::String() : v > 0.0 ? juce::String ("+") : juce::String::fromUTF8 ("\xe2\x88\x92")) + text;
            };
            valueFromTextFunction = [] (const juce::String& t) { return t.replace (juce::String::fromUTF8 ("\xe2\x88\x92"), "-").getDoubleValue(); };
            updateText();
        }

        void showPercent (bool zeroIsFaint)
        {
            faintAtZero = zeroIsFaint;
            textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v * 100.0)) + "%"; };
            valueFromTextFunction = [] (const juce::String& t) { return t.getDoubleValue() * 0.01; };
            updateText();
            valueChanged();
        }

        // The fader's own column (the look puts it there); the rest of its width is the meter's
        void setFaderColumn (int x, int width)
        {
            getProperties().set ("faderX", x);
            getProperties().set ("faderWidth", width);
        }

        // Where 0 dB is, in this component
        float zeroDbY() { return (float) getPositionOfValue (0.0); }

        bool hitTest (int x, int y) override
        {
            if (kind == Kind::knob || y >= getHeight() - 14)
                return true;
            const int left = getProperties()["faderX"];
            return x >= left && x < left + (int) getProperties()["faderWidth"];
        }

        // Nothing sent: the 0% steps back
        void valueChanged() override
        {
            for (auto* child : getChildren())
                if (auto* text = dynamic_cast<juce::Label*> (child))
                    text->setColour (juce::Label::textColourId, faintAtZero && getValue() <= 0.0 ? theme::mute.withAlpha (0.55f) : theme::ink);
        }

        void lookAndFeelChanged() override
        {
            juce::Slider::lookAndFeelChanged(); // makes a new text box
            valueChanged();
        }

    private:
        const Kind kind;
        bool faintAtZero = false;
        std::unique_ptr<Attachment> attachment;
    };

    // M or S, as in the sequencer
    class LetterButton : public juce::Button
    {
    public:
        LetterButton (const juce::String& l, juce::Colour f) : juce::Button (l), letter (l), fill (f) {}

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            const bool on = getToggleState();
            theme::drawBox (g, getLocalBounds().toFloat(), on ? fill : highlighted || down ? theme::well : theme::panel, 4.0f, 1.5f);
            g.setColour (on && fill == theme::ink ? theme::panel : theme::ink);
            g.setFont (theme::font (12.0f, theme::Weight::bold));
            g.drawText (letter, getLocalBounds(), juce::Justification::centred, false);
        }

    private:
        const juce::String letter;
        const juce::Colour fill;
    };

    // The DAW channel a strip plays on: black once it isn't Main
    class ChannelButton : public juce::Button
    {
    public:
        ChannelButton() : juce::Button ("Channel") {}

        void show (int c)
        {
            if (std::exchange (channel, c) != c)
                repaint();
        }

        void paintButton (juce::Graphics& g, bool highlighted, bool down) override
        {
            const auto area = getLocalBounds().toFloat();
            theme::drawBox (g, area, channel > 0 ? theme::ink : highlighted || down ? theme::well : theme::panel, 4.0f, 1.5f);
            const auto text = channel > 0 ? "Ch " + juce::String (channel) : juce::String ("Main");
            const auto font = theme::font (11.0f, theme::Weight::bold);
            const float width = juce::GlyphArrangement::getStringWidth (font, text), x = area.getCentreX() - (width + 9.0f) * 0.5f, y = area.getCentreY();
            g.setColour (channel > 0 ? theme::panel : theme::ink);
            g.setFont (font);
            g.drawText (text, area.withX (x).withWidth (width + 2.0f), juce::Justification::centredLeft, false);
            juce::Path arrow;
            arrow.addTriangle (x + width + 3.0f, y - 1.5f, x + width + 9.0f, y - 1.5f, x + width + 6.0f, y + 2.5f);
            g.fillPath (arrow);
        }

    private:
        int channel = 0;
    };

    // Falls back slowly, about 20 dB a second at the editor's 30 frames. True if it moved
    bool fall (float& shown, float peak)
    {
        const float next = juce::jmax (juce::Decibels::gainToDecibels (peak, silentLevelDb), shown - 0.7f, silentLevelDb);
        return std::abs (std::exchange (shown, next) - next) > 0.05f;
    }

    void drawMeter (juce::Graphics& g, juce::Rectangle<float> bar, float share, juce::Colour colour)
    {
        const float corner = juce::jmin (3.0f, bar.getWidth() * 0.5f);
        g.setColour (theme::well);
        g.fillRoundedRectangle (bar, corner);
        if (share > 0.0f)
        {
            g.setColour (colour);
            g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * juce::jmin (1.0f, share)), corner);
        }
    }
}

// ------------------------------------------------------------------------------------------ a strip

// A pad's (channel 0 to 15) or a return's (16 and 17)
class MixerPage::Strip : public juce::Component
{
public:
    Strip (MixerPage& o, GranularDrumsProcessor& p, int channel)
        : owner (o), processor (p), pad (channel < numPads ? channel : -1), send (channel - numPads),
          name (isPad() ? juce::String() : "Send " + Sends::name (send)),
          title (isPad() ? "Pad " + juce::String (pad + 1) : name),
          colour (theme::ink),
          pan (p, isPad() ? "pan" + juce::String (pad) : Sends::returnParameter ("returnPan", send), title + " Pan", StripSlider::Kind::knob, isPad() ? 0 : 14),
          level (p, isPad() ? "level" + juce::String (pad) : Sends::returnParameter ("returnLevel", send), title + (isPad() ? " Level" : " Return"), StripSlider::Kind::fader)
    {
        setTitle (title);
        if (isPad())
            for (int s = 0; s < fx::numSends; ++s)
            {
                auto* knob = sends.add (new StripSlider (p, Sends::padParameter (s, pad), title + " Send " + Sends::name (s), StripSlider::Kind::knob));
                knob->showPercent (true);
                knob->setTooltip ("How much of this pad goes to send " + Sends::name (s) + ", after its Level");
                addAndMakeVisible (knob);
            }
        showKind();
        pan.setTooltip ("Pan");
        level.setTooltip (isPad() ? "This pad's Level, dB" : "How loud the effects of send " + Sends::name (send) + " come back, dB. They go through Out with the pads");
        level.showDecibels();
        addAndMakeVisible (pan);
        addAndMakeVisible (level);

        mute.setTitle (title + " Mute");
        solo.setTitle (title + " Solo");
        mute.setTooltip ("Mute");
        solo.setTooltip (isPad() ? "Solo: this pad, with what it sends" : "Solo: only what comes back from this send");
        mute.onClick = [this] { isPad() ? processor.setPadMuted (pad, ! processor.isPadMuted (pad)) : processor.setReturnMuted (send, ! processor.isReturnMuted (send)); showState(); };
        solo.onClick = [this] { isPad() ? processor.setPadSoloed (pad, ! processor.isPadSoloed (pad)) : processor.setReturnSoloed (send, ! processor.isReturnSoloed (send)); showState(); };
        addAndMakeVisible (mute);
        addAndMakeVisible (solo);
        channelButton.setTitle (title + " Channel");
        channelButton.onClick = [this, channel]
        {
            owner.makeChannelMenu (channel).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (channelButton));
        };
        addAndMakeVisible (channelButton);
        showState();
    }

    void setSelected (bool s)
    {
        if (std::exchange (selected, s) != s)
            repaint (tile.expanded (4));
    }

    // Its name and colour are its kind's, which moves when pads are swapped
    void showKind()
    {
        if (isPad())
        {
            name = juce::String (pad + 1) + " " + processor.padName (pad);
            colour = processor.padColour (pad);
        }
        for (auto* knob : sends)
            knob->setColour (juce::Slider::rotarySliderFillColourId, colour);
        pan.setColour (juce::Slider::rotarySliderFillColourId, colour);
        repaint();
    }

    void update()
    {
        showState();
        bool moved = false;
        if (isPad())
        {
            moved = fall (meter[0], processor.takePadPeak (pad));
            if (const bool now = processor.isPadPlaying (pad); std::exchange (playing, now) != now)
                repaint (tile.expanded (4));
        }
        else
        {
            for (int ch = 0; ch < 2; ++ch)
                moved = fall (meter[(size_t) ch], processor.takeReturnPeak (send, ch)) || moved;
        }
        if (moved)
            repaint (meterArea);
    }

    void resized() override
    {
        const int w = getWidth(), h = getHeight(), centre = w / 2;
        tile = { 4, 8, w - 8, 22 };
        constexpr int knob = 27, text = 14;
        auto place = [&] (juce::Slider& s, int y, int nameHeight) { s.setBounds (centre - 23, y, 46, knob + nameHeight + text); };
        if (isPad())
        {
            place (*sends[0], 37, 0);
            place (*sends[1], 82, 0);
            place (pan, 127, 0);
        }
        else
        {
            place (pan, 37, 14);
        }

        constexpr int buttonW = 20, buttonH = 19, buttonGap = 3;
        const int buttonX = centre - (2 * buttonW + buttonGap) / 2, buttonY = h - 33 - buttonH;
        channelButton.setBounds (isPad() ? 4 : 10, h - 28, w - (isPad() ? 8 : 20), 20);
        mute.setBounds (buttonX, buttonY, buttonW, buttonH);
        solo.setBounds (buttonX + buttonW + buttonGap, buttonY, buttonW, buttonH);

        // The meter, then the fader; the value under both
        const int top = isPad() ? 176 : 136, bottom = buttonY - 2;
        level.setBounds (1, top, w - 2, bottom - top);
        const int column = isPad() ? 21 : 30;
        level.setFaderColumn (column - 1, 22);
        level.resized(); // the column came after its bounds
        const auto face = level.getBounds().withTrimmedBottom (text);
        meterArea = isPad() ? juce::Rectangle<int> (centre - 16, face.getY() + 5, 6, face.getHeight() - 10)
                            : juce::Rectangle<int> (centre - 20, face.getY() + 5, 14, face.getHeight() - 10);
    }

    void paint (juce::Graphics& g) override
    {
        const auto box = tile.toFloat();
        if (selected)
        {
            g.setColour (theme::ink);
            g.fillRoundedRectangle (box.expanded (2.0f), 7.0f);
        }
        const bool lit = playing || ! isPad();
        theme::drawBox (g, box, lit ? theme::ink : colour, 5.0f);
        g.setColour (lit ? theme::panel : theme::ink);
        g.setFont (theme::font (12.0f, theme::Weight::bold));
        g.drawFittedText (name, tile.reduced (3, 0), juce::Justification::centred, 1, 0.8f);

        const float alpha = audible ? 1.0f : 0.4f;
        if (isPad())
        {
            g.setColour (theme::mute.withAlpha (alpha));
            g.setFont (theme::font (11.0f, theme::Weight::demi));
            for (int s = 0; s < fx::numSends; ++s)
                g.drawText (Sends::name (s), 3, 36 + 45 * s, 10, 13, juce::Justification::centredLeft, false);
            // Pan's ends, at the foot of its arc
            g.drawText ("L", pan.getBounds().getCentreX() - 22, pan.getY() + 17, 8, 12, juce::Justification::centred, false);
            g.drawText ("R", pan.getBounds().getCentreX() + 14, pan.getY() + 17, 8, 12, juce::Justification::centred, false);
        }
        else
        {
            g.setColour (theme::ink.withAlpha (alpha));
            g.setFont (theme::font (12.0f));
            g.drawText ("Pan", pan.getX(), pan.getY() + 27, pan.getWidth(), 14, juce::Justification::centred, false);
            g.drawText ("Return", 0, level.getY() - 16, getWidth(), 14, juce::Justification::centred, false);
        }

        // 0 dB, beside the fader
        g.setColour (theme::mute.withAlpha (0.5f * alpha));
        const float zero = (float) level.getY() + level.zeroDbY(), fader = (float) (level.getX() + (int) level.getProperties()["faderX"]);
        g.fillRect (fader + 1.0f, zero - 0.75f, 20.0f, 1.5f);

        // On the fader's scale, so that 0 dB is the same line
        auto share = [this] (float db) { return db <= silentLevelDb ? 0.0f : (float) level.valueToProportionOfLength (juce::jmin (6.0f, db)); };
        const auto bars = meterArea.toFloat();
        for (int ch = 0; ch < (isPad() ? 1 : 2); ++ch)
            drawMeter (g, bars.withWidth (6.0f).translated (8.0f * (float) ch, 0.0f), share (meter[(size_t) ch]), colour.withMultipliedAlpha (alpha));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isPad())
            return;
        const auto& call = tile.contains (e.getPosition()) ? owner.onPadClicked : owner.onPadSelected;
        if (call)
            call (pad);
    }

private:
    bool isPad() const { return pad >= 0; }

    void showState()
    {
        mute.setToggleState (isPad() ? processor.isPadMuted (pad) : processor.isReturnMuted (send), juce::dontSendNotification);
        solo.setToggleState (isPad() ? processor.isPadSoloed (pad) : processor.isReturnSoloed (send), juce::dontSendNotification);
        const int channel = processor.getChannel (isPad() ? pad : numPads + send);
        const bool open = processor.isChannelOpen (channel);
        channelButton.show (channel);
        if (std::exchange (shownChannel, open ? channel : -channel) != (open ? channel : -channel))
            channelButton.setTooltip (channel == 0 ? "Where it goes in your DAW: Main, or a channel of its own"
                                      : ! open     ? "Your DAW hasn't opened Ch " + juce::String (channel) + ", so it still plays in Main"
                                      : isPad()    ? "On its own channel it skips Drive, Out's Level and the FX page. Pick Ch " + juce::String (channel) + " on a track in your DAW to hear it"
                                                   : "Pick Ch " + juce::String (channel) + " on a track in your DAW to hear it");
        const bool now = isPad() ? processor.isPadAudible (pad) : ! processor.isReturnMuted (send);
        if (std::exchange (audible, now) == now)
            return;
        for (auto* knob : sends)
            knob->setAlpha (now ? 1.0f : 0.4f);
        pan.setAlpha (now ? 1.0f : 0.4f);
        level.setAlpha (now ? 1.0f : 0.4f);
        repaint();
    }

    MixerPage& owner;
    GranularDrumsProcessor& processor;
    const int pad, send;
    juce::String name;
    const juce::String title;
    juce::Colour colour;
    juce::OwnedArray<StripSlider> sends;
    StripSlider pan, level;
    LetterButton mute { "M", theme::ink }, solo { "S", theme::solo };
    ChannelButton channelButton;
    int shownChannel = -100;
    std::array<float, 2> meter { silentLevelDb, silentLevelDb };
    juce::Rectangle<int> tile, meterArea;
    bool selected = false, playing = false, audible = true;
};

// ------------------------------------------------------------------------------------------ Out

// The kit row's Out block as a strip: Mackity's Drive, the meter and Level
class MixerPage::OutStrip : public juce::Component
{
public:
    explicit OutStrip (GranularDrumsProcessor& p)
        : drive (p, "distortionDrive", "Drive", StripSlider::Kind::knob, 14), level (p, "distortionOutput", "Level", StripSlider::Kind::fader)
    {
        drive.showPercent (false);
        level.showPercent (false);
        addAndMakeVisible (drive);
        addAndMakeVisible (level);
    }

    void update (const std::array<float, 2>& db)
    {
        if (std::exchange (meter, db) != db)
            repaint (meterArea);
    }

    void resized() override
    {
        const int centre = getWidth() / 2;
        tile = { 6, 8, getWidth() - 12, 22 };
        drive.setBounds (centre - 30, 36, 60, 38 + 14 + 14);
        level.setBounds (4, 140, getWidth() - 8, getHeight() - 9 - 140);
        level.setFaderColumn (centre - 4 + 2, 28);
        level.getProperties().set ("nameHeight", 14);
        level.resized();
        const auto face = level.getBounds().withTrimmedBottom (28);
        meterArea = { centre - 25, face.getY() + 5, 18, face.getHeight() - 10 };
    }

    void paint (juce::Graphics& g) override
    {
        theme::drawPanel (g, getLocalBounds());
        theme::drawBox (g, tile.toFloat(), theme::panel, 5.0f);
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText ("Out", tile, juce::Justification::centred, false);
        g.setFont (theme::font (12.0f));
        g.drawText ("Drive", drive.getX(), drive.getBottom() - 28, drive.getWidth(), 14, juce::Justification::centred, false);
        g.drawText ("Level", level.getX(), level.getBottom() - 28, level.getWidth(), 14, juce::Justification::centred, false);
        for (int ch = 0; ch < 2; ++ch) // -60 to 0 dB, as in the kit row
            drawMeter (g, meterArea.toFloat().withWidth (8.0f).translated (10.0f * (float) ch, 0.0f), (meter[(size_t) ch] + 60.0f) / 60.0f,
                       meter[(size_t) ch] > -0.5f ? juce::Colour (0xffe0533d) : theme::ink);
    }

private:
    StripSlider drive, level;
    std::array<float, 2> meter { silentLevelDb, silentLevelDb };
    juce::Rectangle<int> tile, meterArea;
};

// ------------------------------------------------------------------------------------------ the page

MixerPage::MixerPage (GranularDrumsProcessor& p) : processor (p)
{
    for (int s = fx::numSlots; s < fx::numAllSlots; ++s)
    {
        auto* slot = slots.add (new FxSlot (processor, s, FxSlot::Style::compact));
        slot->onChanged = [this] { updateSlots(); };
        addAndMakeVisible (slot);
    }
    for (int channel = 0; channel < numPads + fx::numSends; ++channel)
        addAndMakeVisible (strips.add (new Strip (*this, processor, channel)));
    out = std::make_unique<OutStrip> (processor);
    addAndMakeVisible (*out);
    updateSlots();
}

MixerPage::~MixerPage() = default;

void MixerPage::setSelectedPad (int pad)
{
    for (int i = 0; i < numPads; ++i)
        strips[i]->setSelected (i == pad);
}

void MixerPage::showKinds()
{
    for (auto* strip : strips)
        strip->showKind();
}

juce::PopupMenu MixerPage::makeChannelMenu (int strip)
{
    std::array<juce::StringArray, numDawChannels + 1> holds;
    for (int s = 0; s < numPads + fx::numSends; ++s)
        holds[(size_t) processor.getChannel (s)].add (s < numPads ? juce::String (s + 1) + " " + processor.padName (s) : "Send " + Sends::name (s - numPads));

    const int now = processor.getChannel (strip);
    auto pick = [&p = processor, strip] (int channel) { return [&p, strip, channel] { p.setChannel (strip, channel); }; };
    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addItem ("Main", true, now == 0, pick (0));
    // One free channel is enough: the strip's own, which the DAW has named after it, or the first
    int free = strip + 1;
    if (! holds[(size_t) free].isEmpty())
        for (free = 1; free <= numDawChannels && ! holds[(size_t) free].isEmpty();)
            ++free;
    for (int channel = 1; channel <= numDawChannels; ++channel)
    {
        const auto& names = holds[(size_t) channel];
        if (names.isEmpty() && channel != free)
            continue;
        juce::PopupMenu::Item item ("Ch " + juce::String (channel));
        item.shortcutKeyDescription = names.isEmpty()   ? juce::String ("new")
                                      : names.size() < 6 ? names.joinIntoString (", ")
                                                         : names.joinIntoString (", ", 0, 4) + " and " + juce::String (names.size() - 4) + " more";
        menu.addItem (item.setTicked (now == channel).setAction (pick (channel)));
    }
    auto all = [&p = processor] (std::function<int (int)> channelOf) { return [&p, channelOf] { p.setAllChannels (channelOf); }; };
    menu.addSeparator();
    menu.addItem ("All: Main", all ([] (int) { return 0; }));
    // Kicks, snares, hats, toms and percussion, each on its first pad's channel; the returns in Main
    menu.addItem ("All: 4 groups", all ([] (int s) { return s < numPads ? 1 + s / 4 * 4 : 0; }));
    menu.addItem ("All: a channel each", all ([] (int s) { return 1 + s; }));
    return menu;
}

void MixerPage::updateSlots()
{
    for (int send = 0; send < fx::numSends; ++send)
    {
        bool found = false;
        for (int i = 0; i < fx::numSendSlots; ++i)
        {
            auto* slot = slots[send * fx::numSendSlots + i];
            slot->refresh();
            const bool free = FxSlot::typeOf (processor, fx::sendSlot (send, i)) == fx::none;
            slot->setNextFree (free && ! found);
            found = found || free;
        }
    }
}

void MixerPage::update (const std::array<float, 2>& outMeter)
{
    updateSlots();
    for (auto* strip : strips)
        strip->update();
    out->update (outMeter);
}

void MixerPage::resized()
{
    constexpr int gap = 10, sendsH = 122, outW = 100, returnsW = 136, line = 2;
    auto area = getLocalBounds();
    auto top = area.removeFromTop (sendsH);
    area.removeFromTop (gap);
    const int sendW = (top.getWidth() - gap) / 2;
    for (int send = 0; send < fx::numSends; ++send)
    {
        const auto box = juce::Rectangle<int> (top.getX() + send * (sendW + gap), top.getY(), sendW, sendsH);
        sendBoxes[(size_t) send] = box;
        constexpr int slotGap = 7;
        const auto inside = box.reduced (0, 6).withTrimmedLeft (56).withTrimmedRight (8);
        const float w = (float) (inside.getWidth() - (fx::numSendSlots - 1) * slotGap) / (float) fx::numSendSlots;
        for (int i = 0; i < fx::numSendSlots; ++i)
            slots[send * fx::numSendSlots + i]->setBounds (inside.getX() + juce::roundToInt ((w + slotGap) * (float) i), inside.getY(), juce::roundToInt (w), inside.getHeight());
    }

    out->setBounds (area.removeFromRight (outW));
    area.removeFromRight (gap);
    returnsBox = area.removeFromRight (returnsW);
    area.removeFromRight (gap);
    padsBox = area;
    auto share = [&] (juce::Rectangle<int> box, int first, int count)
    {
        const auto inside = box.reduced (line, 0);
        for (int i = 0; i < count; ++i)
        {
            const int from = inside.getX() + inside.getWidth() * i / count, to = inside.getX() + inside.getWidth() * (i + 1) / count;
            strips[first + i]->setBounds (from, inside.getY(), to - from, inside.getHeight());
        }
    };
    share (padsBox, 0, numPads);
    share (returnsBox, numPads, fx::numSends);
}

void MixerPage::paint (juce::Graphics& g)
{
    for (int send = 0; send < fx::numSends; ++send)
    {
        const auto box = sendBoxes[(size_t) send];
        theme::drawPanel (g, box);
        g.setColour (theme::ink);
        g.setFont (theme::font (15.0f, theme::Weight::bold));
        g.drawText ("Send", box.getX() + 13, box.getY() + 10, 42, 18, juce::Justification::centredLeft, false);
        g.setFont (theme::font (40.0f, theme::Weight::bold));
        g.drawText (Sends::name (send), box.getX() + 13, box.getY() + 26, 42, 44, juce::Justification::centredLeft, false);
    }
    for (const auto& [box, first, count] : { std::tuple { padsBox, 0, numPads }, std::tuple { returnsBox, numPads, fx::numSends } })
    {
        theme::drawPanel (g, box);
        g.setColour (theme::well);
        for (int i = 1; i < count; ++i)
            g.fillRect (strips[first + i]->getX() - 1, box.getY() + 2, 1, box.getHeight() - 4);
    }
}
