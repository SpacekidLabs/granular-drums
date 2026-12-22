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

PadPanel::PadPanel (GranularDrumsProcessor& p) : processor (p)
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
    showPad (0);
}

void PadPanel::showPad (int newPad, int lockStep, int lockHit)
{
    pad = newPad;
    step = lockStep;
    hit = lockHit;
    const bool locking = step >= 0;

    auto show = [&] (ValueSlider& s)
    {
        s.setAccent (roleColour (pad));
        const int lock = lockOf (s.getParameter());
        if (locking && lock >= 0)
            s.showLock ((StepLock) lock, pad, step, hit);
        else
            s.showParameter (pad);
        s.setUsable (! locking || lock >= 0);
    };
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

    monoButton.setVisible (! locking);
    randomButton.setVisible (! locking);
    clearRowButton.setVisible (! locking);
    clearLocksButton.setVisible (locking);
    for (auto* b : chokeButtons)
        b->setEnabled (! locking);
    chokeLabel.setAlpha (locking ? 0.4f : 1.0f);
    refreshSound();
    repaint();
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
            drawGrainDots (g, group->picture.toFloat());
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
    auto area = getLocalBounds().reduced (12, 10);
    auto head = area.removeFromTop (28);
    nameBox = head.removeFromLeft (110);

    // Tidy (2026-12-11): Clear steps, Mono, Random sound, the same gap between each
    constexpr int headGap = 10;
    randomButton.setBounds (head.removeFromRight (104));
    clearLocksButton.setBounds (randomButton.getBounds());
    head.removeFromRight (headGap);
    monoButton.setBounds (head.removeFromRight (58));
    head.removeFromRight (headGap);
    clearRowButton.setBounds (head.removeFromRight (96));
    note = getLocalBounds().withTop (nameBox.getY()).withHeight (28).withLeft (nameBox.getRight() + 10).withRight (clearLocksButton.getX() - 8);

    // Mockup 2 "Knobs" (2026-12-11): a row of knobs under each graph, the pad's
    // output knobs and Choke along the bottom
    constexpr int knobRow = 78;
    auto foot = area.removeFromBottom (knobRow);
    dividerY = foot.getY() - 8;
    area.removeFromBottom (12);

    area.removeFromTop (6);
    const int columnW = (area.getWidth() - 36) / 3;
    for (auto* group : groups)
    {
        auto column = group == groups.getLast() ? area : area.removeFromLeft (columnW); // the last ends where the line does
        area.removeFromLeft (18);
        group->title = column.removeFromTop (20);
        auto knobs = column.removeFromBottom (knobRow);
        column.removeFromBottom (6);
        group->picture = column.withHeight (juce::jmax (30, column.getHeight()));
        const int knobW = knobs.getWidth() / group->sliders.size();
        for (auto* s : group->sliders)
            s->setBounds (knobs.removeFromLeft (knobW));
    }

    // Each output knob stands under a knob above it: Pitch, Level, Body under the
    // envelope's, Pan under Cutoff
    const auto& envelope = groups[0]->sliders;
    for (int i = 0; i < 3; ++i)
        outputs[i]->setBounds (foot.withX (envelope[i]->getX()).withWidth (envelope[i]->getWidth()));
    outputs[3]->setBounds (foot.withX (groups[1]->sliders[0]->getX()).withWidth (groups[1]->sliders[0]->getWidth()));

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
