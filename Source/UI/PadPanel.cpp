#include "PadPanel.h"
#include "KnobGroups.h"

namespace
{
    juce::String fullName (const GranularDrumsProcessor& p, int pad) { return "Pad " + juce::String (pad + 1) + " " + p.padName (pad); }

    void drawName (juce::Graphics& g, juce::Rectangle<int> area, juce::Colour colour, const juce::String& text)
    {
        theme::drawBox (g, area.toFloat(), colour, 6.0f);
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

    // Of the sound's spectrum, 20 Hz to 20 kHz, and what lies below
    constexpr int bands = 60, bandsBelow = 20;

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
        const float start = startX(), end = endX();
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
                g.setColour (processor.padColour (pad).darker (0.35f));
                g.strokePath (slope, juce::PathStrokeType (2.0f));
            }
        }
        // As the recording's own points: at an end the box covers one half of the handle, and no line
        g.reduceClipRegion (clip);
        for (const float x : { start, end })
        {
            g.setColour (theme::ink.withAlpha (theme::endLineAlpha (juce::jmin (x, (float) getWidth() - x), 13.0f)));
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
        if (dragged == nullptr)
            return;
        grip = e.position.x - (dragged == parameter ("sampleStart") ? startX() : endX()); // it doesn't leap to the mouse
        dragged->beginChangeGesture();
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (dragged == nullptr)
            return;
        const auto wave = area();
        const float at = (e.position.x - grip - wave.getX()) / wave.getWidth();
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
    juce::Rectangle<float> area() const { return getLocalBounds().toFloat().reduced (0.0f, 6.0f); }
    float xOf (float share) const { return area().getX() + area().getWidth() * share; }
    juce::RangedAudioParameter* nearest (float x) const
    {
        const float a = std::abs (x - startX()), b = std::abs (x - endX());
        if (juce::jmin (a, b) > 12.0f)
            return nullptr;
        // On top of each other: the one with more room to go
        const bool first = juce::exactlyEqual (a, b) ? startX() > area().getCentreX() : a < b;
        return parameter (first ? "sampleStart" : "sampleEnd");
    }
    float startX() const { return xOf (value ("sampleStart")); }
    float endX() const { return juce::jmax (startX(), xOf (value ("sampleEnd"))); } // where it is drawn

    GranularDrumsProcessor& processor;
    int pad = 0;
    SampleData::Ptr sound;
    WavePeaks peaks;
    std::array<float, 3> drawn {};
    juce::RangedAudioParameter* dragged = nullptr;
    float grip = 0.0f;
};

PadPanel::~PadPanel() = default;

PadPanel::PadPanel (GranularDrumsProcessor& p) : ModKnobs (p), browser (p)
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
    for (const auto& s : { Setting { "pitch", "Pitch", " st" }, Setting { "level", "Level", " dB" }, Setting { "pan", "Pan", "" }, Setting { "body", "Body", "%" } })
        add (outputs, s);
    for (const auto& s : { Setting { "sampleStart", "Start", "" }, Setting { "sampleEnd", "End", "" }, Setting { "sampleFade", "Fade", " ms" } })
        add (sound.sliders, s);
    grainsAmount = std::make_unique<ValueSlider> (processor, "sampleGrains", "Grains", "%", ValueSlider::Style::knob);
    grainsAmount->setSpokenName ("Direct to grains");
    grainsAmount->setTooltip ("0%: the file as it is. Higher: more and more made of grains");
    addAndMakeVisible (*grainsAmount);
    samplePicture = std::make_unique<SamplePicture> (processor);
    addAndMakeVisible (*samplePicture);

    // All of the pad's sound in one box: ‹ name › die Files (round 2 of the icons, 2026-12-24, 1 + 3)
    filesButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    filesButton.getProperties().set ("glyph", "folder");
    filesButton.getProperties().set ("words", true);
    filesButton.onClick = [this] { showFiles (! files); };
    randomButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    randomButton.getProperties().set ("glyph", "random");
    fileButton.getProperties().set ("glyph", "sound");
    previousButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    fileButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    nextButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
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
    for (auto* b : { &filesButton, &previousButton, &fileButton, &nextButton, &backButton })
        addAndMakeVisible (b);
    addChildComponent (browser);

    monoButton.setClickingTogglesState (true);
    addAndMakeVisible (monoButton);
    randomButton.onClick = [this] { processor.randomizePad (pad); };
    addAndMakeVisible (randomButton);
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
    addRings();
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
    refreshModulation();

    auto show = [&] (ValueSlider& s)
    {
        s.setAccent (processor.padColour (pad));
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
    randomButton.setTooltip (isOwn() ? "A random file from the same folder" : "A random sound for this pad");
    clearLocksButton.setVisible (locking);
    filesButton.setTooltip (files ? "Back to the pad's knobs" : "Your sample folders: a click puts a sound on this pad");
    filesButton.setToggleState (files, juce::dontSendNotification);
    for (auto* b : { &previousButton, &fileButton, &nextButton, &randomButton, &filesButton })
        b->setVisible (! locking);
    fileButton.setButtonText (isOwn() ? processor.getOwnSoundName (pad) : juce::String ("From the recording"));
    fileButton.setTooltip (isOwn() ? own->name : juce::String ("This pad plays a slice of the recording"));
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

// What the pad has no use for now is pale, but still turns
void PadPanel::fadeUnheard()
{
    if (step >= 0)
        return;
    const bool noGrains = isUnheard (StepLock::grainSize);
    groups[0]->sliders[2]->setAlpha (isUnheard (StepLock::decay) ? 0.4f : 1.0f);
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
    if (own != nullptr)
    {
        menu.addSeparator();
        menu.addItem (4, backButton.getButtonText());
    }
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

void PadPanel::showModulation (int source)
{
    if (source >= 0 && modSource < 0)
        showFiles (false); // the knobs, to connect to
    ModKnobs::showModulation (source);
}

void PadPanel::refreshSound()
{
    shownSound = processor.getPlayedSound (pad);
    spectrum.clear();
    if (shownSound == nullptr || ! shownSound->isSource)
        return;

    constexpr int order = 13, n = 1 << order;
    std::vector<float> data ((size_t) n * 2, 0.0f);
    const auto& audio = shownSound->audio();
    const int length = juce::jmin (n, audio.getNumSamples());
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        juce::FloatVectorOperations::add (data.data(), audio.getReadPointer (ch), length);
    for (int i = 0; i < length; ++i)
        data[(size_t) i] *= 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) length);
    juce::dsp::FFT (order).performFrequencyOnlyForwardTransform (data.data());

    // The strongest bin near each band, so that the narrow low bands have one too. Those below
    // 20 Hz come into the picture when the pad is pitched up
    float peak = -200.0f;
    for (int b = -bandsBelow; b < bands; ++b)
    {
        auto bin = [&] (double place) { return 20.0 * std::pow (1000.0, place / bands) * n / shownSound->sampleRate; };
        float strongest = 0.0f;
        for (int i = juce::jmax (1, (int) std::floor (bin (b))); i <= juce::jmin (n / 2 - 1, (int) std::ceil (bin (b + 1))); ++i)
            strongest = juce::jmax (strongest, data[(size_t) i]);
        spectrum.push_back (juce::Decibels::gainToDecibels (strongest, -200.0f));
        if (b >= 0)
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
    // From edge to edge, however far the pitch moves it: what it leaves at the left is the lower
    // bands' or as the lowest one, and above the highest band there is nothing
    juce::Path p;
    const float shift = (float) (std::log (pitchRatio()) / std::log (1000.0));
    const auto heightOf = [&] (float db) { return a.getBottom() + 2.0f - (a.getHeight() * 0.85f + 2.0f) * juce::jlimit (0.0f, 1.1f, 1.0f + db / 48.0f); };
    p.startNewSubPath (a.getX() - a.getWidth(), heightOf (spectrum.front()));
    for (size_t i = 0; i < spectrum.size(); ++i)
        p.lineTo (a.getX() + a.getWidth() * ((float) ((int) i - bandsBelow) / (float) (bands - 1) + shift), heightOf (spectrum[i]));
    p.lineTo (p.getCurrentPosition().x, a.getBottom() + 2.0f);
    p.lineTo (juce::jmax (p.getCurrentPosition().x, a.getRight() + 2.0f), a.getBottom() + 2.0f);
    return p;
}

// One bar per partial of the body, low to high
void PadPanel::drawBodyNotes (juce::Graphics& g) const
{
    const auto& body = shownSound->body;
    const float level = SourceCharacter::bodyLevel (processor.padShape (pad).role, norm ("body"));
    const float alpha = level > 0.0f ? 1.0f : 0.4f; // silent with Body at 0

    auto area = notes;
    const auto value = area.removeFromBottom (16), name = area.withTop (area.getBottom() - 18).withHeight (16);
    const auto face = notes.withBottom (name.getY() - 4).toFloat();
    g.setColour (theme::well);
    g.fillRoundedRectangle (face, 6.0f);

    const double base = processor.padShape (pad).bodyHz * pitchRatio();
    const double strongest = body.size > 0 ? *std::max_element (body.level.begin(), body.level.begin() + body.size) : 1.0;
    const double low = processor.padShape (pad).bodyHz * 0.6, high = low * 24.0;
    for (size_t k = 0; k < (size_t) body.size; ++k)
    {
        const float x = face.getX() + 6.0f + (face.getWidth() - 12.0f) * (float) juce::jlimit (0.0, 1.0, std::log (base * body.ratio[k] / low) / std::log (high / low));
        const float h = (face.getHeight() - 5.0f) * (float) (body.level[k] / strongest);
        const juce::Rectangle<float> bar (x - 3.0f, face.getBottom() - h, 6.0f, h);
        g.setColour (processor.padColour (pad).withMultipliedAlpha (alpha));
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

    refreshModulation();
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
        resized(); // the body's notes come or go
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
        repaintRings();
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
        const bool high = processor.padShape (pad).filter == PadFilter::highPass;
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
    const auto fill = processor.padColour (pad);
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
    drawName (g, nameBox, processor.padColour (pad), fullName (processor, pad));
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
        const bool high = processor.padShape (pad).filter == PadFilter::highPass;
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
            filled.lineTo (filled.getCurrentPosition().withY ((float) group->picture.getBottom() + 2.0f));
            filled.lineTo (behind.getBounds().getX(), (float) group->picture.getBottom() + 2.0f);
            filled.closeSubPath();
            g.setColour (juce::Colour (0xffa9b2be));
            g.fillPath (filled);
        }
        const auto path = makeGraph (group->graph, group->picture.toFloat());
        g.setColour (processor.padColour (pad));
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
    ModKnobs::resized();
    auto area = getLocalBounds().reduced (12, 10);
    auto head = area.removeFromTop (28);
    nameBox = head.removeFromLeft (110);
    browser.setBounds (area.withTrimmedTop (10));
    backButton.setBounds (head.withLeft (head.getRight() - 172));
    clearLocksButton.setBounds (head.withLeft (head.getRight() - 104));
    monoButton.setBounds (head.withLeft (head.getRight() - 50));
    // One joined box, as wide in Files, where Back stands beside it
    auto box = head.withTrimmedLeft (12);
    for (auto [button, w] : { std::pair<juce::Button*, int> { &previousButton, 24 }, { &fileButton, 188 }, { &nextButton, 24 }, { &randomButton, 32 }, { &filesButton, 74 } })
    {
        button->setBounds (box.removeFromLeft (w));
        box.setLeft (box.getX() - 2); // the outlines overlap
    }
    note = getLocalBounds().withTop (nameBox.getY()).withHeight (28).withLeft (nameBox.getRight() + 10).withRight (clearLocksButton.getX() - 8);

    // What a pad is set to first, along the top: its output knobs, larger, and Choke. Under the
    // line its parts, each a picture over its knobs (pad panel mockup 2, 2026-12-25)
    area.removeFromTop (8);
    auto top = area.removeFromTop (88);
    dividerY = top.getBottom() + 6;
    area.removeFromTop (14);

    // A file of the pad's own has a fourth column, and four knobs need more room than three
    std::vector<Group*> columns;
    if (isOwn())
        columns.push_back (&sound);
    for (auto* group : groups)
        columns.push_back (group);
    const int third = (area.getWidth() - 2 * 18) / 3;
    for (auto* group : columns)
    {
        const int columnW = ! isOwn() ? third : group == &sound ? 152 : 126;
        auto column = group == columns.back() ? area : area.removeFromLeft (columnW); // the last ends where the line does
        area.removeFromLeft (18);
        group->title = column.removeFromTop (20);
        auto knobs = column.removeFromBottom (78);
        column.removeFromBottom (6);
        group->picture = column.withHeight (juce::jmax (30, column.getHeight()));
        const int knobW = knobs.getWidth() / group->sliders.size();
        for (auto* s : group->sliders)
            s->setBounds (knobs.removeFromLeft (knobW));
    }
    if (isOwn())
        samplePicture->setBounds (sound.picture);

    // Pitch, Level, Pan, Body, then what only some pads have: how much of a file is grains, or
    // the notes that a Source sound's body is made of
    const auto grains = groups[2]->picture;
    const auto place = top.withRight (grains.getX() - 18);
    const bool hasNotes = shownSound != nullptr && shownSound->isSource;
    const int places = outputs.size() + (isOwn() ? 1 : 0) + (hasNotes ? 1 : 0);
    auto placeAt = [&] (int i)
    {
        const int from = place.getX() + place.getWidth() * i / places;
        return place.withX (from).withRight (place.getX() + place.getWidth() * (i + 1) / places);
    };
    for (int i = 0; i < outputs.size(); ++i)
        outputs[i]->setBounds (placeAt (i));
    if (isOwn())
        grainsAmount->setBounds (placeAt (outputs.size()));
    notes = hasNotes ? placeAt (places - 1).reduced (2, 0) : juce::Rectangle<int>();

    // Choke: one joined control across the Grains column, its edges on the graph's, level with
    // the knobs, with its name on their line
    const auto face = top.withX (grains.getX()).withWidth (grains.getWidth()).withTrimmedBottom (34);
    const int n = chokeButtons.size(), overlap = 2;
    const int segment = (grains.getWidth() + overlap * (n - 1) + n - 1) / n;
    const int controlW = segment * n - overlap * (n - 1);
    const int left = grains.getRight() - controlW, chokeY = face.getCentreY() - 14;
    for (int i = 0; i < n; ++i)
    {
        chokeButtons[i]->setBounds (left + i * (segment - overlap), chokeY, segment, 28);
        chokeButtons[i]->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i + 1 < n ? juce::Button::ConnectedOnRight : 0));
    }
    chokeLabel.setBounds (left, top.getBottom() - 34, controlW, 16);
}

LockStrip::LockStrip (GranularDrumsProcessor& p) : processor (p)
{
    for (const auto& k : groupedKnobs)
    {
        auto* s = sliders.add (new ValueSlider (processor, stepLockName (k.lock), k.name, k.unit, ValueSlider::Style::knob));
        s->setTooltip ("Turned, it is locked for this step. Double-click: back to the pad's own");
        addAndMakeVisible (s);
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
    shownSound = processor.getPlayedSound (pad);
    const auto own = processor.getOwnSound (pad);
    for (int i = 0; i < sliders.size(); ++i)
    {
        sliders[i]->setAccent (processor.padColour (pad));
        sliders[i]->showLock (groupedKnobs[i].lock, pad, step, hit);
        sliders[i]->setOwnSeconds (own != nullptr ? own->buffer.getNumSamples() / own->sampleRate : 0.0);
    }
    update();
    repaint();
}

void LockStrip::update()
{
    if (const auto sound = processor.getPlayedSound (pad); sound != shownSound)
        showStep (pad, step, hit);
    for (auto* s : sliders)
        s->refreshLock();

    const auto locks = processor.getSequencerStep (pad, step).ownLocks (hit);
    int now = 0;
    for (const auto& k : groupedKnobs)
        now += locks.isLocked (k.lock) ? 1 : 0;
    clearButton.setEnabled (now > 0);
    if (std::exchange (count, now) != now)
        repaint();
}

// The step on the left; every value of it that can be locked as a knob, in groups
void LockStrip::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    drawName (g, { 12, 10, columnWidth, 26 }, processor.padColour (pad), fullName (processor, pad));

    const juce::Rectangle<int> line (12, 42, columnWidth, 26);
    const auto name = stepName (processor, pad, step, hit);
    g.setColour (theme::ink);
    g.setFont (theme::font (name.contains (",") ? 15.0f : 18.0f, theme::Weight::bold)); // a hit of a ratchet has a longer name
    g.drawText (name, line, juce::Justification::centredLeft, false);
    g.setColour (theme::mute);
    g.setFont (theme::font (13.0f));
    g.drawText (juce::String (count) + " locked", line, juce::Justification::centredRight, false);

    g.setColour (theme::ink);
    g.fillRect (12 + columnWidth + 12, 12, 2, getHeight() - 24);
    for (int i = 0; i < sliders.size(); ++i)
    {
        if (! startsKnobGroup (i))
            continue;
        const int x = sliders[i]->getX();
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (knobGroupNames[groupedKnobs[i].group], x + 4, 7, 100, 16, juce::Justification::centredLeft, false);
        if (i > 0)
        {
            g.setColour (theme::well);
            g.fillRect (x - groupGap / 2 - 1, 12, 2, getHeight() - 24);
        }
    }
}

void LockStrip::resized()
{
    clearButton.setBounds (12, getHeight() - 36, columnWidth, 26);
    const int left = 12 + columnWidth + 26, n = sliders.size(), room = getWidth() - 12 - left - 3 * groupGap;
    for (int i = 0; i < n; ++i)
    {
        const int from = room * i / n;
        sliders[i]->setBounds (left + from + groupGap * groupedKnobs[i].group, 23, room * (i + 1) / n - from, 80);
    }
}
