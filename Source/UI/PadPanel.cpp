#include "PadPanel.h"

namespace
{
    juce::String padName (int pad) { return "Pad " + juce::String (pad + 1) + " " + roleName (pad); }

    void drawName (juce::Graphics& g, juce::Rectangle<int> area, int pad, const juce::String& text)
    {
        theme::drawBox (g, area.toFloat(), roleColour (pad), 6.0f);
        g.setColour (theme::ink);
        g.setFont (theme::font (14.0f, theme::Weight::bold));
        g.drawText (text, area, juce::Justification::centred, false);
    }

    void clearLocks (GranularDrumsProcessor& p, int pad, int index, int hit)
    {
        p.beginEdit();
        p.changeLockedSteps (pad, index, hit, [] (StepLocks& locks) { locks = {}; });
        p.endEdit();
    }

    juce::String stepName (const GranularDrumsProcessor& p, int pad, int step, int hit)
    {
        auto name = "Step " + juce::String (step + 1);
        if (const auto s = p.getSequencerStep (pad, step); s.on && s.ratchet > 1)
            name << ", hit " << (hit + 1);
        return name;
    }

    // The lock behind a pad parameter, or -1
    int lockOf (const juce::String& parameter)
    {
        for (int i = 0; i < numStepLocks; ++i)
            if (stepLockName ((StepLock) i) == parameter)
                return i;
        return -1;
    }

    const char* const drawnIds[] = { "attack", "hold", "decay", "cutoff", "resonance", "grainSize", "grainSpray", "grainDensity", "drive", "grainReverse", "pitch", "body" };
}

// The whole file, with what is played of it dark, between two handles; the slope is its fade
class PadPanel::SamplePicture : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit SamplePicture (GranularDrumsProcessor& p) : processor (p)
    {
        setTitle ("Start and end of the file");
        setTooltip ("Drag the two handles: where the file starts and ends");
        setRepaintsOnMouseActivity (true);
    }

    void show (int newPad, const SampleData::Ptr& newSound)
    {
        pad = newPad;
        if (std::exchange (sound, newSound) != newSound)
        {
            peaks.columns.clear();
            if (sound != nullptr)
                peaks.find (sound->buffer, 0, sound->buffer.getNumSamples(), 136);
        }
        repaint();
    }

    void update()
    {
        const std::array<float, 3> now { value ("sampleStart"), value ("sampleEnd"), value ("sampleFade") };
        if (std::exchange (drawn, now) != now)
            repaint();
    }

    void paint (juce::Graphics& g) override
    {
        if (sound == nullptr)
            return;
        juce::Path clip;
        clip.addRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        const auto wave = area();
        const float start = xOf (value ("sampleStart")), end = juce::jmax (start, xOf (value ("sampleEnd")));
        {
            juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (clip);
            g.fillAll (theme::well);
            g.setColour (theme::ink.withAlpha (0.28f));
            peaks.draw (g, wave);
            juce::Graphics::ScopedSaveState inside (g);
            g.reduceClipRegion (juce::Rectangle<float>::leftTopRightBottom (start, 0.0f, end, (float) getHeight()).toNearestInt());
            g.setColour (theme::ink);
            peaks.draw (g, wave);

            const double seconds = sound->buffer.getNumSamples() / sound->sampleRate;
            const float fade = juce::jmin (end - start, wave.getWidth() * (float) (value ("sampleFade") * 0.001 / seconds));
            if (fade > 2.0f)
            {
                juce::Path slope;
                slope.startNewSubPath (end - fade, 2.0f);
                slope.lineTo (end, (float) getHeight() - 2.0f);
                g.setColour (roleColour (pad).darker (0.35f));
                g.strokePath (slope, juce::PathStrokeType (2.0f));
            }
        }
        for (const bool first : { true, false })
        {
            const float x = first ? start : end;
            g.setColour (theme::ink);
            g.fillRect (x - 1.25f, 0.0f, 2.5f, (float) getHeight());
            theme::drawBox (g, juce::Rectangle<float> (10.0f, 20.0f).withCentre ({ x, wave.getCentreY() }), theme::panel, 3.5f);
        }
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        setMouseCursor (nearest (e.position.x) != nullptr ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        dragged = nearest (e.position.x);
        if (dragged != nullptr)
            dragged->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged == nullptr)
            return;
        const auto wave = area();
        const float at = (e.position.x - wave.getX()) / wave.getWidth();
        const bool first = dragged == parameter ("sampleStart");
        dragged->setValueNotifyingHost (first ? juce::jlimit (0.0f, juce::jmax (0.0f, value ("sampleEnd") - 0.01f), at)
                                              : juce::jlimit (juce::jmin (1.0f, value ("sampleStart") + 0.01f), 1.0f, at));
    }
    void mouseUp (const juce::MouseEvent&) override
    {
        if (auto* p = std::exchange (dragged, nullptr))
            p->endChangeGesture();
    }

private:
    juce::RangedAudioParameter* parameter (const char* id) const { return processor.getAPVTS().getParameter (id + juce::String (pad)); }
    float value (const char* id) const { return processor.getAPVTS().getRawParameterValue (id + juce::String (pad))->load(); }
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (8.0f, 6.0f); }
    float xOf (float share) const { return area().getX() + area().getWidth() * share; }
    juce::RangedAudioParameter* nearest (float x) const
    {
        const float a = std::abs (x - xOf (value ("sampleStart"))), b = std::abs (x - xOf (value ("sampleEnd")));
        return juce::jmin (a, b) > 12.0f ? nullptr : parameter (a < b ? "sampleStart" : "sampleEnd");
    }

    GranularDrumsProcessor& processor;
    int pad = 0;
    SampleData::Ptr sound;
    WavePeaks peaks;
    std::array<float, 3> drawn {};
    juce::RangedAudioParameter* dragged = nullptr;
};

// Over the knobs: how far each is moved, and in the Mod tab the chosen source's amount to drag
class PadPanel::Rings : public juce::Component
{
public:
    explicit Rings (PadPanel& p) : panel (p) { setTitle ("Modulation amounts"); }

    bool hitTest (int x, int y) override { return held >= 0 || dotAt ({ (float) x, (float) y }) >= 0; }

    void paint (juce::Graphics& g) override
    {
        if (panel.files || panel.step >= 0)
            return;
        for (int t = 0; t < numModTargets; ++t)
        {
            const auto* s = panel.sliderOf ((StepLock) t);
            if (s == nullptr)
                continue;
            const auto c = centreOf (*s);
            const float r = s->getKnobRadius() + 3.5f, value = panel.norm (stepLockName ((StepLock) t).toRawUTF8());
            const bool target = t == panel.dropTarget;
            if (target)
            {
                g.setColour (theme::mod.withAlpha (0.2f));
                g.fillEllipse (juce::Rectangle<float> (2.0f * r + 8.0f, 2.0f * r + 8.0f).withCentre (c));
                g.setColour (theme::mod);
                g.drawEllipse (juce::Rectangle<float> (2.0f * r + 8.0f, 2.0f * r + 8.0f).withCentre (c), 2.5f);
            }

            auto arc = [&] (float start, float end, float alpha)
            {
                juce::Path p;
                p.addCentredArc (c.x, c.y, r, r, 0.0f, angle (start), angle (end), true);
                g.setColour (theme::mod.withAlpha (alpha));
                g.strokePath (p, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            float up = 0.0f, down = 0.0f;
            for (int source = 0; source < numModSources; ++source)
            {
                const float a = panel.shownModulation.of ((ModSource) source, (StepLock) t);
                if (modSourceIsBipolar ((ModSource) source)) { up += std::abs (a); down += std::abs (a); }
                else (a > 0.0f ? up : down) += std::abs (a);
            }
            if (up > 0.0f || down > 0.0f)
                arc (value - down, value + up, panel.modSource >= 0 ? 0.35f : 0.55f);

            const float amount = panel.modSource >= 0 ? panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t) : 0.0f;
            if (juce::exactlyEqual (amount, 0.0f) && held != t)
                continue;
            const bool both = modSourceIsBipolar ((ModSource) panel.modSource);
            arc (both ? value - std::abs (amount) : juce::jmin (value, value + amount), both ? value + std::abs (amount) : juce::jmax (value, value + amount), 1.0f);
            const auto dot = dotOf (t);
            const bool lit = held == t || over == t;
            g.setColour (lit ? theme::panel : theme::mod);
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (dot));
            g.setColour (theme::mod);
            g.drawEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (dot), 2.0f);

            if (lit) // in place of the knob's own value
            {
                const auto box = s->getBounds().removeFromBottom (18).withSizeKeepingCentre (46, 18).toFloat();
                theme::drawBox (g, box, theme::mod, 6.0f, 0.0f, juce::Colours::transparentBlack);
                g.setColour (theme::panel);
                g.setFont (theme::font (13.0f, theme::Weight::bold));
                g.drawText (amountText (amount, both), box, juce::Justification::centred, false);
            }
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
    static float angle (float position)
    {
        constexpr float pi = juce::MathConstants<float>::pi;
        return pi * 1.25f + juce::jlimit (0.0f, 1.0f, position) * pi * 1.5f;
    }
    static juce::Point<float> centreOf (const ValueSlider& s) { return s.getPosition().toFloat() + s.getKnobCentre(); }
    juce::Point<float> dotOf (int t) const
    {
        const auto* s = panel.sliderOf ((StepLock) t);
        const float a = angle (panel.norm (stepLockName ((StepLock) t).toRawUTF8()) + panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t));
        return centreOf (*s) + juce::Point<float> (std::sin (a), -std::cos (a)) * (s->getKnobRadius() + 3.5f);
    }
    int dotAt (juce::Point<float> p) const
    {
        if (panel.modSource < 0 || panel.files || panel.step >= 0)
            return -1;
        for (int t = 0; t < numModTargets; ++t)
            if (panel.sliderOf ((StepLock) t) != nullptr && ! juce::exactlyEqual (panel.shownModulation.of ((ModSource) panel.modSource, (StepLock) t), 0.0f)
                && dotOf (t).getDistanceFrom (p) < 7.0f)
                return t;
        return -1;
    }
    void setOver (int t)
    {
        if (std::exchange (over, t) != t)
            repaint();
    }

    PadPanel& panel;
    int held = -1, over = -1;
    float from = 0.0f;
};

PadPanel::~PadPanel() = default;

PadPanel::PadPanel (GranularDrumsProcessor& p) : processor (p), browser (p)
{
    struct Setting { const char* id; const char* name; const char* unit; };
    auto add = [this] (juce::OwnedArray<ValueSlider>& list, const Setting& s)
    {
        addAndMakeVisible (list.add (new ValueSlider (processor, s.id, s.name, s.unit, ValueSlider::Style::knob)));
    };
    auto addGroup = [&] (Graph graph, std::initializer_list<Setting> settings)
    {
        auto* group = groups.add (new Group { graph, {}, {}, {} });
        for (const auto& s : settings)
            add (group->sliders, s);
    };
    addGroup (Graph::envelope, { { "attack", "Attack", " ms" }, { "hold", "Hold", " ms" }, { "decay", "Decay", " s" } });
    addGroup (Graph::filter, { { "cutoff", "Cutoff", "" }, { "resonance", "Resonance", "" }, { "drive", "Drive", "%" } });
    addGroup (Graph::grains, { { "grainSize", "Size", " ms" }, { "grainSpray", "Spray", " ms" }, { "grainDensity", "Density", " /s" }, { "grainReverse", "Reverse", "%" } });
    for (const auto& s : { Setting { "pitch", "Pitch", " st" }, Setting { "level", "Level", " dB" }, Setting { "body", "Body", "%" }, Setting { "pan", "Pan", "" } })
        add (outputs, s);
    for (const auto& s : { Setting { "sampleStart", "Start", "" }, Setting { "sampleEnd", "End", "" }, Setting { "sampleFade", "Fade", " ms" } })
        add (sound.sliders, s);
    grainsAmount = std::make_unique<ValueSlider> (processor, "sampleGrains", "Grains", "%", ValueSlider::Style::knob);
    grainsAmount->setSpokenName ("Direct to grains");
    grainsAmount->setTooltip ("0%: the file as it is. Higher: more and more made of grains");
    addAndMakeVisible (*grainsAmount);
    samplePicture = std::make_unique<SamplePicture> (processor);
    addAndMakeVisible (*samplePicture);

    shapeButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    filesButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    filesButton.setTooltip ("Your sample folders: a click puts a sound on this pad");
    shapeButton.onClick = [this] { showFiles (false); };
    filesButton.onClick = [this] { showFiles (true); };
    previousButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    fileButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    nextButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    previousButton.getProperties().set ("icon", "previous");
    nextButton.getProperties().set ("icon", "next");
    fileButton.getProperties().set ("icon", "menu");
    previousButton.setTooltip ("Previous file in the folder");
    nextButton.setTooltip ("Next file in the folder");
    auto stepFile = [this] (int by)
    {
        if (const auto error = processor.stepPadSound (pad, by); error.isNotEmpty())
            processor.showError (error);
        else
            processor.triggerPad (pad);
    };
    previousButton.onClick = [stepFile] { stepFile (-1); };
    nextButton.onClick = [stepFile] { stepFile (1); };
    fileButton.onClick = [this] { showFileMenu(); };
    backButton.onClick = [this] { processor.removePadSound (pad); };
    backButton.setTooltip ("Take the file off this pad");
    for (auto* b : { &shapeButton, &filesButton, &previousButton, &fileButton, &nextButton, &backButton })
        addAndMakeVisible (b);
    addChildComponent (browser);

    for (int t = 0; t < numModTargets; ++t)
        if (auto* s = sliderOf ((StepLock) t))
            s->setRightClick ([this, t] { showModMenu (t); });

    monoButton.setClickingTogglesState (true);
    addAndMakeVisible (monoButton);
    randomButton.onClick = [this] { processor.randomizePad (pad); };
    addAndMakeVisible (randomButton);
    // This pad's steps only (#45)
    // This pad's random pattern is the dice by its M and S, beside the steps (2026-12-11)
    clearRowButton.setTooltip ("Clear this pad's steps");
    clearRowButton.onClick = [this] { processor.clearRow (pad); };
    addAndMakeVisible (clearRowButton);
    clearLocksButton.onClick = [this] { clearLocks (processor, pad, step, hit); };
    addChildComponent (clearLocksButton);

    chokeLabel.setText ("Choke", juce::dontSendNotification);
    chokeLabel.setBorderSize ({});
    chokeLabel.setFont (theme::font (12.0f));
    chokeLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (chokeLabel);
    for (int i = 0; i <= numChokeGroups; ++i)
    {
        auto* b = chokeButtons.add (new juce::TextButton (i == 0 ? "Off" : juce::String (i)));
        b->setTitle ("Choke group " + b->getButtonText());
        b->onClick = [this, i] { if (chokeAttachment != nullptr) chokeAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    rings = std::make_unique<Rings> (*this);
    addAndMakeVisible (*rings); // over everything
    showPad (0);
}

void PadPanel::showPad (int newPad, int lockStep, int lockHit)
{
    pad = newPad;
    step = lockStep;
    hit = lockHit;
    const bool locking = step >= 0;
    if (locking)
        files = false;
    own = processor.getOwnSound (pad);
    const double ownSeconds = isOwn() ? own->buffer.getNumSamples() / own->sampleRate : 0.0;
    samplePicture->show (pad, own);
    shownModulation = processor.getModulation (pad);

    auto show = [&] (ValueSlider& s)
    {
        s.setAccent (roleColour (pad));
        const int lock = lockOf (s.getParameter());
        if (locking && lock >= 0)
            s.showLock ((StepLock) lock, pad, step, hit);
        else
            s.showParameter (pad);
        s.setUsable (! locking || lock >= 0);
        s.setOwnSeconds (ownSeconds);
    };
    for (auto* s : sound.sliders)
        show (*s);
    show (*grainsAmount);
    for (auto* group : groups)
        for (auto* s : group->sliders)
            show (*s);
    for (auto* s : outputs)
        show (*s);

    auto& state = processor.getAPVTS();
    monoAttachment.reset();
    monoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (state, "mono" + juce::String (pad), monoButton);
    chokeAttachment = std::make_unique<juce::ParameterAttachment> (*state.getParameter ("choke" + juce::String (pad)), [this] (float v)
    {
        const int group = juce::roundToInt (v);
        for (int i = 0; i < chokeButtons.size(); ++i)
            chokeButtons[i]->setToggleState (i == group, juce::dontSendNotification);
    });
    chokeAttachment->sendInitialUpdate();

    monoButton.setVisible (! locking && ! files);
    randomButton.setVisible (! locking && ! files);
    randomButton.setTooltip (isOwn() ? "Another file from the same folder" : juce::String());
    clearRowButton.setVisible (! locking && ! files);
    clearLocksButton.setVisible (locking);
    shapeButton.setVisible (! locking);
    filesButton.setVisible (! locking);
    shapeButton.setToggleState (! files, juce::dontSendNotification);
    filesButton.setToggleState (files, juce::dontSendNotification);
    for (auto* b : { &previousButton, &fileButton, &nextButton })
        b->setVisible (isOwn() && ! locking && ! files);
    fileButton.setButtonText (processor.getOwnSoundName (pad));
    fileButton.setTooltip (isOwn() ? own->name : juce::String());
    const bool inFolder = isOwn() && juce::File::isAbsolutePath (own->path);
    previousButton.setEnabled (inFolder);
    nextButton.setEnabled (inFolder);
    randomButton.setEnabled (! isOwn() || inFolder);
    const auto recording = processor.getSample();
    backButton.setButtonText (recording != nullptr ? "Back to " + recording->name : juce::String ("Remove the file"));
    backButton.setVisible (isOwn() && files);

    for (auto* group : groups)
        for (auto* s : group->sliders)
            s->setVisible (! files);
    for (auto* s : outputs)
        s->setVisible (! files);
    for (auto* s : sound.sliders)
        s->setVisible (! files && isOwn());
    grainsAmount->setVisible (! files && isOwn());
    samplePicture->setVisible (! files && isOwn());
    for (auto* b : chokeButtons)
        b->setVisible (! files);
    chokeLabel.setVisible (! files);
    browser.showPad (pad);
    browser.setVisible (files);
    for (auto* b : chokeButtons)
        b->setEnabled (! locking);
    chokeLabel.setAlpha (locking ? 0.4f : 1.0f);
    refreshSound();
    fadeUnheard();
    resized();
    repaint();
}

// A file played to its end has no use for Decay, and without grains the grains' knobs do nothing.
// They still turn
void PadPanel::fadeUnheard()
{
    if (step >= 0)
        return;
    auto& state = processor.getAPVTS();
    const bool toTheEnd = isOwn() && state.getRawParameterValue ("hold" + juce::String (pad))->load() >= longestHoldMs;
    const bool noGrains = isOwn() && state.getRawParameterValue ("sampleGrains" + juce::String (pad))->load() <= 0.0f;
    groups[0]->sliders[2]->setAlpha (toTheEnd ? 0.4f : 1.0f);
    if (! juce::exactlyEqual (groups[2]->sliders[0]->getAlpha(), noGrains ? 0.4f : 1.0f))
        repaint();
    for (auto* s : groups[2]->sliders)
        s->setAlpha (noGrains ? 0.4f : 1.0f);
}

void PadPanel::showFiles (bool show)
{
    if (step >= 0 || files == show)
        return;
    files = show;
    showPad (pad);
}

void PadPanel::chooseFile()
{
    const auto now = processor.getOwnSound (pad);
    const auto folder = now != nullptr && juce::File::isAbsolutePath (now->path) ? juce::File (now->path) : juce::File::getSpecialLocation (juce::File::userMusicDirectory);
    chooser = std::make_unique<juce::FileChooser> ("Choose a sound for pad " + juce::String (pad + 1), folder, "*.wav;*.aif;*.aiff;*.mp3;*.flac");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [safe = juce::Component::SafePointer<PadPanel> (this), forPad = pad] (const juce::FileChooser& c)
    {
        const auto file = c.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        if (const auto error = safe->processor.loadPadSound (forPad, file); error.isNotEmpty())
            safe->processor.showError (error);
    });
}

void PadPanel::showFileMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "Choose a file...");
    if (own != nullptr && juce::File::isAbsolutePath (own->path))
    {
        menu.addItem (2, "Its folder, in Files");
        menu.addItem (3, "Show in the file browser");
    }
    menu.addSeparator();
    menu.addItem (4, backButton.getButtonText());
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (fileButton), [safe = juce::Component::SafePointer<PadPanel> (this)] (int id)
    {
        if (safe == nullptr)
            return;
        if (id == 1)
            safe->chooseFile();
        else if (id == 2)
            safe->showFiles (true);
        else if (id == 3 && safe->own != nullptr)
            juce::File (safe->own->path).revealToUser();
        else if (id == 4)
            safe->processor.removePadSound (safe->pad);
    });
}

// ---- Modulation ----

ValueSlider* PadPanel::sliderOf (StepLock lock) const
{
    const auto id = stepLockName (lock);
    for (auto* group : groups)
        for (auto* s : group->sliders)
            if (s->getParameter() == id)
                return s;
    for (auto* s : outputs)
        if (s->getParameter() == id)
            return s;
    return nullptr;
}

void PadPanel::showModulation (int source, bool forWholeKit)
{
    if (source >= 0 && modSource < 0)
        showFiles (false); // the knobs, to connect to
    modSource = source;
    wholeKit = forWholeKit;
    rings->repaint();
}

int PadPanel::targetAt (juce::Point<int> p) const
{
    if (files || step >= 0 || ! getLocalBounds().contains (p))
        return -1;
    int best = -1;
    float nearest = 40.0f;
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

void PadPanel::setDropTarget (int target)
{
    if (std::exchange (dropTarget, target) != target)
        rings->repaint();
}

void PadPanel::changeAmount (int source, int target, float amount)
{
    processor.changeModulation (pad, wholeKit, [&] (PadModulation& m) { m.of ((ModSource) source, (StepLock) target) = amount; });
    shownModulation = processor.getModulation (pad);
    rings->repaint();
}

void PadPanel::connect (int source, int target)
{
    if (source < 0 || target < 0)
        return;
    if (juce::exactlyEqual (processor.getModulation (pad).of ((ModSource) source, (StepLock) target), 0.0f))
    {
        // A knob that is all the way up can only go down
        const float value = norm (stepLockName ((StepLock) target).toRawUTF8());
        processor.beginEdit();
        changeAmount (source, target, ! modSourceIsBipolar ((ModSource) source) && value > 0.9f ? -0.25f : 0.25f);
        processor.endEdit();
    }
    if (onSourceUsed)
        onSourceUsed (source);
}

void PadPanel::showModMenu (int target)
{
    if (step >= 0)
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
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(), [safe = juce::Component::SafePointer<PadPanel> (this), target] (int id)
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

void PadPanel::refreshSound()
{
    shownSound = processor.getPlayedSound (pad);
    spectrum.clear();
    if (shownSound == nullptr || ! shownSound->isSource)
        return;

    constexpr int order = 13, n = 1 << order, bands = 60;
    std::vector<float> data ((size_t) n * 2, 0.0f);
    const auto& audio = shownSound->audio();
    const int length = juce::jmin (n, audio.getNumSamples());
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        juce::FloatVectorOperations::add (data.data(), audio.getReadPointer (ch), length);
    for (int i = 0; i < length; ++i)
        data[(size_t) i] *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) length);
    juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (data.data());

    // The strongest bin near each band, so that the narrow low bands have one too
    float peak = -200.0f;
    for (int b = 0; b < bands; ++b)
    {
        auto bin = [&] (double place) { return 20.0 * std::pow (1000.0, place / bands) * n / shownSound->sampleRate; };
        float strongest = 0.0f;
        for (int i = juce::jmax (1, (int) std::floor (bin (b))); i <= juce::jmin (n / 2 - 1, (int) std::ceil (bin (b + 1))); ++i)
            strongest = juce::jmax (strongest, data[(size_t) i]);
        spectrum.push_back (juce::Decibels::gainToDecibels (strongest, -200.0f));
        peak = juce::jmax (peak, spectrum.back());
    }
    for (auto& v : spectrum)
        v -= peak;
}

double PadPanel::pitchRatio() const
{
    auto& state = processor.getAPVTS();
    return std::pow (2.0, (state.getParameter ("pitch" + juce::String (pad))->convertFrom0to1 (norm ("pitch"))
                           + state.getRawParameterValue ("globalPitch")->load()) / 12.0);
}

juce::Path PadPanel::makeSpectrum (juce::Rectangle<float> a) const
{
    juce::Path p;
    const float shift = (float) (std::log (pitchRatio()) / std::log (1000.0));
    for (size_t b = 0; b < spectrum.size(); ++b)
    {
        const juce::Point<float> at (a.getX() + a.getWidth() * ((float) b / (float) (spectrum.size() - 1) + shift),
                                     a.getBottom() - a.getHeight() * 0.85f * juce::jmax (0.0f, 1.0f + spectrum[b] / 48.0f));
        if (b == 0)
            p.startNewSubPath (at);
        else
            p.lineTo (at);
    }
    return p;
}

// One bar per partial of the body, low to high
void PadPanel::drawBodyNotes (juce::Graphics& g) const
{
    const auto& body = shownSound->body;
    const float level = SourceCharacter::bodyLevel (roleShape (pad).role, norm ("body"));
    const float alpha = level > 0.0f ? 1.0f : 0.4f; // silent with Body at 0

    auto area = notes;
    const auto value = area.removeFromBottom (16), name = area.withTop (area.getBottom() - 18).withHeight (16);
    const auto face = notes.withBottom (name.getY() - 4).toFloat();
    g.setColour (theme::well);
    g.fillRoundedRectangle (face, 6.0f);

    const double base = roleShape (pad).bodyHz * pitchRatio();
    const double strongest = body.size > 0 ? *std::max_element (body.level.begin(), body.level.begin() + body.size) : 1.0;
    const double low = roleShape (pad).bodyHz * 0.6, high = low * 24.0;
    for (size_t k = 0; k < (size_t) body.size; ++k)
    {
        const float x = face.getX() + 6.0f + (face.getWidth() - 12.0f) * (float) juce::jlimit (0.0, 1.0, std::log (base * body.ratio[k] / low) / std::log (high / low));
        const float h = (face.getHeight() - 5.0f) * (float) (body.level[k] / strongest);
        const juce::Rectangle<float> bar (x - 3.0f, face.getBottom() - h, 6.0f, h);
        g.setColour (roleColour (pad).withMultipliedAlpha (alpha));
        g.fillRect (bar);
        g.setColour (theme::ink.withMultipliedAlpha (alpha));
        g.drawRect (bar, 1.5f);
    }

    g.setColour (theme::ink.withMultipliedAlpha (alpha));
    g.setFont (theme::font (12.0f));
    g.drawText ("Body notes", name, juce::Justification::centred, false);
    g.setFont (theme::font (13.0f, theme::Weight::demi));
    const int from = body.size > 0 ? juce::roundToInt (base * body.ratio[0]) : 0, to = body.size > 0 ? juce::roundToInt (base * body.ratio[(size_t) body.size - 1]) : 0;
    g.drawText (body.size == 0 ? juce::String ("None") : from == to ? juce::String (from) + " Hz" : juce::String (from) + juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (to) + " Hz",
                value, juce::Justification::centred, false);
}

float PadPanel::norm (const char* id) const
{
    auto* p = processor.getAPVTS().getParameter (id + juce::String (pad));
    if (step >= 0)
        if (const int lock = lockOf (id); lock >= 0)
            if (const auto locks = processor.getSequencerStep (pad, step).locksOf (hit); locks.isLocked ((StepLock) lock))
                return p->convertTo0to1 (locks[(StepLock) lock]);
    return p->getValue();
}

void PadPanel::update()
{
    if (step >= 0)
    {
        for (auto* group : groups)
            for (auto* s : group->sliders)
                s->refreshLock();
        for (auto* s : outputs)
            s->refreshLock();
        clearLocksButton.setEnabled (processor.getSequencerStep (pad, step).ownLocks (hit).any());
    }

    if (const auto m = processor.getModulation (pad); ! (m == shownModulation))
    {
        shownModulation = m;
        rings->repaint();
    }
    if (isOwn())
    {
        samplePicture->update();
        fadeUnheard();
    }

    // A file of the pad's own came, went or changed
    if (processor.getOwnSound (pad) != own)
        showPad (pad, step, hit);

    // Another sound, or the kit's character switched
    if (processor.getPlayedSound (pad) != shownSound)
    {
        refreshSound();
        for (auto* group : groups)
            for (auto* s : group->sliders)
                s->refreshCharacter();
        for (auto* s : outputs)
            s->refreshCharacter();
        repaint();
    }

    std::array<float, 13> now {};
    for (size_t i = 0; i < std::size (drawnIds); ++i)
        now[i] = norm (drawnIds[i]);
    now.back() = processor.getAPVTS().getRawParameterValue ("globalPitch")->load();
    if (now != drawn)
    {
        drawn = now;
        for (auto* group : groups)
            repaint (group->picture);
        repaint (notes);
        rings->repaint();
    }
}

// A picture of the settings, not a measurement
juce::Path PadPanel::makeGraph (Graph graph, juce::Rectangle<float> a) const
{
    juce::Path p;
    auto at = [&] (float x, float y) { return juce::Point<float> (a.getX() + x * a.getWidth(), a.getY() + y * a.getHeight()); };

    if (graph == Graph::envelope)
    {
        const float attack = 0.01f + 0.22f * norm ("attack"), hold = attack + 0.25f * norm ("hold"), end = hold + 0.03f + 0.5f * norm ("decay");
        p.startNewSubPath (at (0.0f, 1.1f));
        p.lineTo (at (attack, 0.12f));
        if (isOwn() && norm ("hold") >= 1.0f) // to the end of the file
        {
            p.lineTo (at (1.1f, 0.12f));
            p.lineTo (at (1.1f, 1.1f));
            p.closeSubPath();
            return p;
        }
        p.lineTo (at (hold, 0.12f));
        p.quadraticTo (at (hold + (end - hold) * 0.25f, 0.85f), at (end, 1.1f));
        p.closeSubPath();
    }
    else if (graph == Graph::filter)
    {
        const bool high = roleShape (pad).filter == PadFilter::highPass;
        const bool source = shownSound != nullptr && shownSound->isSource;
        const float cutoff = juce::jlimit (0.0f, 1.0f, norm ("cutoff") + (source ? std::log (shownSound->cutoffRatio) / std::log (1000.0f) : 0.0f)), peak = 0.42f - 0.36f * norm ("resonance");
        auto x = [&] (float offset) { return cutoff + (high ? -offset : offset); };
        const float far = high ? 1.1f : -0.1f;
        p.startNewSubPath (at (far, 1.2f));
        p.lineTo (at (far, 0.42f));
        p.lineTo (at (high ? juce::jmax (far, x (-0.12f)) : juce::jmin (far, x (-0.12f)), 0.42f));
        p.lineTo (at (x (-0.12f), 0.42f));
        p.quadraticTo (at (x (-0.01f), peak), at (x (0.04f), juce::jmin (0.5f, peak + 0.1f)));
        p.lineTo (at (x (source ? 0.48f : 0.26f), 1.2f)); // one stage in Source, so half as steep
        p.closeSubPath();
    }
    return p;
}

// Mockup G5 "Dots" (2026-12-11): one dot per grain, dot size = grain size,
// spray = how far they scatter off the line, reversed grains are hollow (white),
// later grains fade
void PadPanel::drawGrainDots (juce::Graphics& g, juce::Rectangle<float> a) const
{
    const float midY = a.getCentreY();
    g.setColour (theme::ink.withAlpha (0.35f));
    g.fillRect (a.getX(), midY - 0.5f, a.getWidth(), 1.0f);

    const int count = 5 + juce::roundToInt (12.0f * norm ("grainDensity"));
    const float radius = juce::jmin (a.getHeight() * 0.3f, 3.0f + 11.0f * norm ("grainSize"));
    const float spread = (a.getHeight() * 0.5f - radius - 2.0f) * (0.1f + 0.9f * norm ("grainSpray"));
    const int reversed = juce::roundToInt (norm ("grainReverse") * (float) count);
    const auto fill = roleColour (pad);
    juce::Random r (pad + 1);
    for (int i = 0; i < count; ++i)
    {
        const float t = (float) i / (float) juce::jmax (1, count - 1);
        const float x = a.getX() + radius + 8.0f + t * (a.getWidth() - 2.0f * radius - 16.0f);
        const float y = midY + (r.nextFloat() * 2.0f - 1.0f) * spread;
        const bool back = (i * 7) % count < reversed;
        const float alpha = 1.0f - 0.55f * t;
        auto dot = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ x, y });
        g.setColour ((back ? juce::Colours::white : fill).withAlpha (alpha));
        g.fillEllipse (dot);
        g.setColour (theme::ink.withAlpha (alpha));
        g.drawEllipse (dot, 2.0f);
    }
}

void PadPanel::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    drawName (g, nameBox, pad, padName (pad));
    if (step >= 0)
    {
        g.setColour (theme::mute);
        g.setFont (theme::font (13.0f));
        g.drawText (stepName (processor, pad, step, hit) + ": a value you move is locked for it", note, juce::Justification::centredLeft, true);
    }

    if (files)
        return;
    if (isOwn())
    {
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText ("Sound", sound.title, juce::Justification::centredLeft, false);
    }

    for (auto* group : groups)
    {
        const bool high = roleShape (pad).filter == PadFilter::highPass;
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (group->graph == Graph::envelope ? "Envelope" : group->graph == Graph::grains ? "Grains" : high ? "High-pass filter" : "Low-pass filter",
                    group->title, juce::Justification::centredLeft, false);

        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (group->picture, 6.0f);
        g.reduceClipRegion (clip);
        g.fillAll (theme::well);
        if (group->graph == Graph::grains)
        {
            const bool faded = group->sliders[0]->getAlpha() < 0.9f && step < 0;
            if (faded)
                g.beginTransparencyLayer (0.4f);
            drawGrainDots (g, group->picture.toFloat());
            if (faded)
                g.endTransparencyLayer();
            continue;
        }
        juce::Path behind;
        if (group->graph == Graph::filter && ! spectrum.empty())
        {
            behind = makeSpectrum (group->picture.toFloat());
            auto filled = behind;
            filled.lineTo (filled.getCurrentPosition().withY ((float) group->picture.getBottom()));
            filled.lineTo (behind.getBounds().getX(), (float) group->picture.getBottom());
            filled.closeSubPath();
            g.setColour (juce::Colour (0xffa9b2be));
            g.fillPath (filled);
        }
        const auto path = makeGraph (group->graph, group->picture.toFloat());
        g.setColour (roleColour (pad));
        g.fillPath (path);
        if (! behind.isEmpty())
        {
            g.setColour (theme::ink.withAlpha (0.45f));
            g.strokePath (behind, juce::PathStrokeType (1.2f));
        }
        g.setColour (theme::ink);
        g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved));
    }

    g.setColour (theme::ink);
    g.fillRect (12, dividerY, getWidth() - 24, 2);
    if (shownSound != nullptr && shownSound->isSource)
        drawBodyNotes (g);
}

void PadPanel::resized()
{
    rings->setBounds (getLocalBounds());
    auto area = getLocalBounds().reduced (12, 10);
    auto head = area.removeFromTop (28);
    nameBox = head.removeFromLeft (110);
    browser.setBounds (area.withTrimmedTop (10));
    backButton.setBounds (head.withLeft (head.getRight() - 172));
    auto beside = head.withTrimmedLeft (10);
    shapeButton.setBounds (beside.removeFromLeft (52));
    beside.removeFromLeft (-2);
    filesButton.setBounds (beside.removeFromLeft (48));

    // Tidy (2026-12-11): Clear steps, Mono, Random sound, the same gap between each
    constexpr int headGap = 8;
    randomButton.setBounds (head.removeFromRight (104));
    clearLocksButton.setBounds (randomButton.getBounds());
    head.removeFromRight (headGap);
    monoButton.setBounds (head.removeFromRight (50));
    head.removeFromRight (headGap);
    clearRowButton.setBounds (head.removeFromRight (82));
    // The file's name between ‹ and ›, in what is left
    auto file = beside.withTrimmedLeft (headGap).withRight (clearRowButton.getX() - headGap);
    previousButton.setBounds (file.removeFromLeft (24));
    nextButton.setBounds (file.removeFromRight (24));
    fileButton.setBounds (file.expanded (2, 0));
    note = getLocalBounds().withTop (nameBox.getY()).withHeight (28).withLeft (nameBox.getRight() + 10).withRight (clearLocksButton.getX() - 8);

    // Mockup 2 "Knobs" (2026-12-11): a row of knobs under each graph, the pad's
    // output knobs and Choke along the bottom
    constexpr int knobRow = 78;
    auto foot = area.removeFromBottom (knobRow);
    dividerY = foot.getY() - 8;
    area.removeFromBottom (12);

    area.removeFromTop (6);
    // A file of the pad's own has a fourth column, and four knobs need more room than three
    std::vector<Group*> columns;
    if (isOwn())
        columns.push_back (&sound);
    for (auto* group : groups)
        columns.push_back (group);
    for (auto* group : columns)
    {
        const int columnW = ! isOwn() ? (getLocalBounds().reduced (12, 10).getWidth() - 36) / 3 : group == &sound ? 152 : 126;
        auto column = group == columns.back() ? area : area.removeFromLeft (columnW); // the last ends where the line does
        area.removeFromLeft (18);
        group->title = column.removeFromTop (20);
        auto knobs = column.removeFromBottom (knobRow);
        column.removeFromBottom (6);
        group->picture = column.withHeight (juce::jmax (30, column.getHeight()));
        const int knobW = knobs.getWidth() / group->sliders.size();
        for (auto* s : group->sliders)
            s->setBounds (knobs.removeFromLeft (knobW));
    }

    if (isOwn())
    {
        // Pitch, Level, Body under the file's knobs; Pan and Grains under the envelope's
        samplePicture->setBounds (sound.picture);
        for (int i = 0; i < 3; ++i)
            outputs[i]->setBounds (foot.withX (sound.sliders[i]->getX()).withWidth (sound.sliders[i]->getWidth()));
        outputs[3]->setBounds (foot.withX (groups[0]->sliders[0]->getX()).withWidth (groups[0]->sliders[0]->getWidth()));
        grainsAmount->setBounds (foot.withX (groups[0]->sliders[2]->getX()).withWidth (groups[0]->sliders[2]->getWidth()));
    }
    else
    {
        // Each output knob stands under a knob above it: Pitch, Level, Body under the
        // envelope's, Pan under Cutoff
        const auto& envelope = groups[0]->sliders;
        for (int i = 0; i < 3; ++i)
            outputs[i]->setBounds (foot.withX (envelope[i]->getX()).withWidth (envelope[i]->getWidth()));
        outputs[3]->setBounds (foot.withX (groups[1]->sliders[0]->getX()).withWidth (groups[1]->sliders[0]->getWidth()));
    }

    // The body's notes under Resonance and Drive
    notes = foot.withX (groups[1]->sliders[1]->getX()).withRight (groups[1]->sliders[2]->getRight()).reduced (12, 0);

    // Choke: one joined control across the Grains column, its edges on the graph's,
    // with a name and a value on the knobs' lines
    const auto grains = groups[2]->picture;
    const auto face = foot.withX (grains.getX()).withWidth (grains.getWidth()).withTrimmedBottom (34);
    const int n = chokeButtons.size(), overlap = 2;
    const int segment = (grains.getWidth() + overlap * (n - 1) + n - 1) / n;
    const int controlW = segment * n - overlap * (n - 1);
    const int left = grains.getRight() - controlW, top = face.getCentreY() - 14;
    for (int i = 0; i < n; ++i)
    {
        chokeButtons[i]->setBounds (left + i * (segment - overlap), top, segment, 28);
        chokeButtons[i]->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i + 1 < n ? juce::Button::ConnectedOnRight : 0));
    }
    chokeLabel.setBounds (left, foot.getBottom() - 34, controlW, 16);
}

LockStrip::LockStrip (GranularDrumsProcessor& p) : processor (p)
{
    struct Shown { StepLock lock; const char* name; const char* unit; };
    for (const auto& s : { Shown { StepLock::pitch, "Pitch", " st" }, { StepLock::attack, "Attack", " ms" }, { StepLock::hold, "Hold", " ms" },
                           { StepLock::decay, "Decay", " s" }, { StepLock::body, "Body", "%" }, { StepLock::cutoff, "Cutoff", "" },
                           { StepLock::resonance, "Resonance", "" }, { StepLock::drive, "Drive", "%" }, { StepLock::grainSize, "Size", " ms" },
                           { StepLock::grainSpray, "Spray", " ms" }, { StepLock::grainDensity, "Density", " /s" }, { StepLock::grainReverse, "Reverse", "%" },
                           { StepLock::level, "Level", " dB" }, { StepLock::pan, "Pan", "" } })
    {
        locks.push_back (s.lock);
        addAndMakeVisible (sliders.add (new ValueSlider (processor, stepLockName (s.lock), s.name, s.unit, ValueSlider::Style::stacked)));
    }
    clearButton.onClick = [this] { clearLocks (processor, pad, step, hit); };
    addAndMakeVisible (clearButton);
    showStep (0, 0);
}

void LockStrip::showStep (int newPad, int newStep, int newHit)
{
    pad = newPad;
    step = newStep;
    hit = newHit;
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->showLock (locks[(size_t) i], pad, step, hit);
    repaint();
}

void LockStrip::update()
{
    if (const auto sound = processor.getPlayedSound (pad); sound != shownSound)
    {
        shownSound = sound;
        for (auto* s : sliders)
            s->refreshCharacter();
    }
    for (auto* s : sliders)
        s->refreshLock();
    clearButton.setEnabled (processor.getSequencerStep (pad, step).ownLocks (hit).any());
}

// The step on the left; its locks in two rows of seven
void LockStrip::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    auto column = getLocalBounds().reduced (12, 8).removeFromLeft (columnWidth);
    drawName (g, column.removeFromTop (28), pad, padName (pad));
    column.removeFromTop (4);
    g.setColour (theme::mute);
    g.setFont (theme::font (13.0f));
    g.drawFittedText (stepName (processor, pad, step, hit) + ": a value you move is locked for it", column.removeFromTop (34), juce::Justification::centredLeft, 2);
}

void LockStrip::resized()
{
    auto area = getLocalBounds().reduced (12, 8);
    auto column = area.removeFromLeft (columnWidth);
    clearButton.setBounds (column.removeFromBottom (26).removeFromLeft (100));
    area.removeFromLeft (20);
    constexpr int gap = 14, perRow = 7;
    const int w = (area.getWidth() - (perRow - 1) * gap) / perRow, h = (area.getHeight() - 4) / 2;
    for (int i = 0; i < sliders.size(); ++i)
        sliders[i]->setBounds (area.getX() + (i % perRow) * (w + gap), area.getY() + (i / perRow) * (h + 4), w, h);
}
