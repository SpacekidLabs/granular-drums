#include "SequencerGridComponent.h"
#include "Theme.h"

SequencerGridComponent::SequencerGridComponent (GranularDrumsProcessor& proc)
    : processor (proc), modStrip (proc), modPage (proc)
{
    addChildComponent (modStrip); // under the buttons
    addChildComponent (modPage);
    modPage.onPadClicked = [this] (int pad) { if (onPadClicked) onPadClicked (pad); };
    const char* modes[] = { "Steps", "Velocity", "Chance", "Ratchet", "Locks", "Mod" };
    for (int i = 0; i < 6; ++i)
    {
        auto* button = modeButtons.add (new juce::TextButton (modes[i]));
        button->onClick = [this, i] { setEditMode ((EditMode) i); };
        // One joined control (steps area round 1, 2026-12-11)
        button->setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < 5 ? juce::Button::ConnectedOnRight : 0));
        addAndMakeVisible (button);
    }
    allPadsButton.onClick = [this] { setAllPads (! allPads); };
    addAndMakeVisible (allPadsButton);
    lanesButton.onClick = [this]
    {
        setLanes (! lanes);
        if (onLanesChanged)
            onLanesChanged();
    };
    lanesButton.setToggleState (lanes, juce::dontSendNotification);
    lanesButton.setTooltip ("Each pad's colour behind its steps");
    lanesButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    addChildComponent (lanesButton); // with All pads on

    randomizeButton.onClick = [this] { processor.randomizePattern(); };
    randomizeButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    clearButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    addAndMakeVisible (randomizeButton);
    randomizeButton.setTooltip ("A random pattern for every pad, as full as Density says");
    clearButton.setTooltip ("Clear steps");
    clearButton.onClick = [this] { showClearMenu(); };
    addAndMakeVisible (clearButton);

    densityLabel.setText ("Density", juce::dontSendNotification);
    densityLabel.setBorderSize ({});
    densityLabel.setJustificationType (juce::Justification::centredRight);
    densityLabel.setFont (theme::font (13.0f));
    addAndMakeVisible (densityLabel);
    densitySlider.setTitle ("Pattern density");
    densitySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    densitySlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    densitySlider.setRange (0.0, 1.0, 0.01);
    densitySlider.setValue (processor.getPatternDensity(), juce::dontSendNotification);
    densitySlider.onValueChange = [this] { processor.setPatternDensity ((float) densitySlider.getValue()); };
    addAndMakeVisible (densitySlider);

    // A new folder each time: the host may go on using the files of an earlier drag
    auto folder = []
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Granular Drums export")
                   .getNonexistentChildFile (juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H%M%S"), {});
    };
    dragMidiButton.makeFiles = [this, folder]
    {
        const auto file = processor.exportMidi (folder());
        return file == juce::File() ? juce::StringArray() : juce::StringArray (file.getFullPathName());
    };
    // The pattern as one seamless WAV loop; each pad's one-shot drags out of the pad itself
    dragWavsButton.makeFiles = [this, folder]
    {
        const auto file = processor.exportLoop (folder());
        return file == juce::File() ? juce::StringArray() : juce::StringArray (file.getFullPathName());
    };
    // And taken apart: a file for each pad that plays, for a DAW track each
    dragTracksButton.makeFiles = [this, folder]
    {
        juce::StringArray paths;
        for (const auto& file : processor.exportTracks (folder()))
            paths.add (file.getFullPathName());
        return paths;
    };
    dragTracksButton.setTooltip ("Drag the pattern out as 4-bar WAVs, one for each pad that plays, without Drive, Out's Level and the FX page. "
                                 "In Live, hold Cmd (Ctrl on Windows) to get a track for each");
    dragMidiButton.setTooltip ("Drag the pattern out as a MIDI file");
    dragWavsButton.setTooltip ("Drag the pattern out as a 4-bar WAV loop, as you hear it. Drag a pad for its one-shot");
    addAndMakeVisible (dragMidiButton);
    addAndMakeVisible (dragWavsButton);
    addAndMakeVisible (dragTracksButton);

    const char* const glyphs[] = { "steps", "velocity", "chance", "ratchet", "locks", "mod" };
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->getProperties().set ("glyph", glyphs[i]);
    for (auto [button, glyph] : { std::pair<juce::Button*, const char*> { &allPadsButton, "rows" }, { &lanesButton, "lanes" }, { &randomizeButton, "random" }, { &clearButton, "bin" },
                                  { &dragMidiButton, "out" }, { &dragWavsButton, "out" }, { &dragTracksButton, "out" } })
        button->getProperties().set ("glyph", glyph);
    for (auto* button : std::initializer_list<juce::Button*> { &allPadsButton, &dragMidiButton, &dragWavsButton, &dragTracksButton })
        button->getProperties().set ("words", true);
    for (auto* button : modeButtons)
        button->getProperties().set ("words", true);

    setEditMode (EditMode::steps);
}

void SequencerGridComponent::update()
{
    if (editMode == EditMode::mod)
    {
        modStrip.update();
        if (allPads)
            modPage.update();
        return;
    }

    // A ratchet made shorter takes the chosen hit with it
    if (const auto s = processor.getSequencerStep (selectedPad, lockStep); lockHit >= (s.on ? s.ratchet : 1))
    {
        lockHit = 0;
        if (onViewChanged)
            onViewChanged();
    }
    if (! densitySlider.isMouseButtonDown())
        densitySlider.setValue (processor.getPatternDensity(), juce::dontSendNotification);

    // A full repaint of the grid 30 times a second costs, so only when what it shows has moved:
    // the playing step, a pad lighting up, an edit
    Shown next;
    next.now = processor.isSequencerRunning() ? processor.getCurrentActiveStep() : -1;
    for (int pad = 0; pad < numPads; ++pad)
    {
        const auto bit = juce::uint32 (1) << pad;
        next.playing |= processor.isPadPlaying (pad) ? bit : 0u;
        next.muted |= processor.isPadMuted (pad) ? bit : 0u;
        next.soloed |= processor.isPadSoloed (pad) ? bit : 0u;
        next.audible |= processor.isPadAudible (pad) ? bit : 0u;
    }
    next.pattern = processor.getPattern();
    next.selection = processor.stepSelection;
    next.editMode = editMode;
    next.allPads = allPads;
    next.selectedPad = selectedPad;
    next.lockStep = lockStep;
    next.lockHit = lockHit;
    if (next == shown)
        return;
    const auto before = std::exchange (shown, next);
    next.now = before.now;
    next.playing = before.playing;
    if (next != before)
    {
        repaint (gridArea);
        return;
    }
    // While it plays: only the steps it leaves and comes to, and the names that light up or go out
    for (int row = 0; row < numRows(); ++row)
    {
        if (((shown.playing ^ before.playing) >> padOfRow (row) & 1u) != 0)
            repaint (nameBounds (row).expanded (2));
        if (shown.now != before.now)
            for (const int step : { before.now, shown.now })
                if (step >= 0)
                    repaint (getCellBounds (row, step).expanded (2));
    }
}

void SequencerGridComponent::setEditMode (EditMode mode)
{
    editMode = mode;
    const bool mod = mode == EditMode::mod;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &randomizeButton, &clearButton, &densityLabel, &densitySlider, &dragMidiButton, &dragWavsButton, &dragTracksButton })
        c->setVisible (! mod);
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == (int) mode, juce::dontSendNotification);
    showView();
}

void SequencerGridComponent::showView()
{
    const bool wasOpen = modPage.isVisible();
    modStrip.setVisible (editMode == EditMode::mod);
    modPage.setVisible (isModOpen());
    lanesButton.setVisible (allPads && editMode != EditMode::mod);
    allPadsButton.setConnectedEdges (lanesButton.isVisible() ? juce::Button::ConnectedOnRight : 0);
    if (isModOpen() != wasOpen)
    {
        modStrip.setOpen (isModOpen());
        modPage.showPad (selectedPad);
        resized();
    }
    repaint();
    if (onViewChanged)
        onViewChanged();
}

void SequencerGridComponent::showClearMenu()
{
    juce::PopupMenu menu;
    menu.addItem (1, "This pad's steps: " + juce::String (selectedPad + 1) + " " + processor.padName (selectedPad));
    menu.addItem (2, "All pads' steps");
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (clearButton), [safe = juce::Component::SafePointer<SequencerGridComponent> (this), pad = selectedPad] (int id)
    {
        if (safe != nullptr && id == 1)
            safe->processor.clearRow (pad);
        else if (safe != nullptr && id == 2)
            safe->processor.clearPattern();
    });
}

void SequencerGridComponent::setAllPads (bool all)
{
    allPads = all;
    allPadsButton.setToggleState (all, juce::dontSendNotification);
    showView();
}

void SequencerGridComponent::setLanes (bool on)
{
    lanes = on;
    lanesButton.setToggleState (on, juce::dontSendNotification);
    repaint();
}

bool SequencerGridComponent::showsToggles (int row) const
{
    return ! allPads || ! lanes || padOfRow (row) == selectedPad || (row == hoveredRow && ! atRest);
}

void SequencerGridComponent::setHoveredRow (int row)
{
    if (row == hoveredRow)
        return;
    for (const int r : { std::exchange (hoveredRow, row), row })
        if (r >= 0 && r < numRows())
            repaint (nameBounds (r).expanded (2));
}

void SequencerGridComponent::mouseMove (const juce::MouseEvent& e)
{
    const int row = rowAt (e.y);
    setHoveredRow (allPads && editMode != EditMode::mod && nameBounds (row).contains (e.getPosition()) ? row : -1);
}

void SequencerGridComponent::mouseExit (const juce::MouseEvent&) { setHoveredRow (-1); }

void SequencerGridComponent::setSelectedPad (int pad)
{
    selectedPad = pad;
    modStrip.showPad (pad);
    modPage.showPad (pad);
    repaint();
}

void SequencerGridComponent::setPadWaveformData (int pad, SampleData::Ptr sample, int start, int length)
{
    auto& p = peaks[(size_t) pad];
    p.columns.clear();
    shapes[(size_t) pad].columns.clear();
    if (sample != nullptr)
        p.find (sample->buffer, start, length, 120);
    repaint();
}

juce::Rectangle<int> SequencerGridComponent::rowBounds (int row) const
{
    const int n = numRows(), h = gridArea.getHeight() + gap;
    const int top = gridArea.getY() + row * h / n;
    return { gridArea.getX(), top, gridArea.getWidth(), (row + 1) * h / n - row * h / n - gap };
}

juce::Image SequencerGridComponent::rowPicture (int row, int place, float scale)
{
    const juce::ScopedValueSetter<int> number (shownPlace, place);
    const juce::ScopedValueSetter<bool> rest (atRest, true);
    return createComponentSnapshot (rowBounds (row), true, scale);
}

// The row's dice (a random pattern for this pad only), M and S, side by side
juce::Rectangle<int> SequencerGridComponent::toggleBounds (int row, Toggle which) const
{
    auto area = nameBounds (row).reduced (5, 3);
    // Rows can differ by a pixel; the boxes don't, so that they stand in columns
    const int size = juce::jmin (20, (gridArea.getHeight() + gap) / numRows() - gap - 6);
    if (! allPads) // the one-pad view: at the top right, before the divider
        area = nameBounds (row).withTrimmedRight (12).removeFromTop (size + 2).withTrimmedTop (1);
    auto all = area.removeFromRight (3 * size + 6);
    const int index = which == Toggle::random ? 0 : which == Toggle::mute ? 1 : 2;
    return all.withX (all.getX() + index * (size + 3)).withWidth (size).withSizeKeepingCentre (size, size);
}

juce::String SequencerGridComponent::getTooltip()
{
    const auto mouse = getMouseXYRelative();
    if (editMode == EditMode::mod)
        return {};
    for (int row = 0; row < numRows(); ++row)
        if (showsToggles (row) && toggleBounds (row, Toggle::random).expanded (1).contains (mouse))
            return "A random pattern for this pad only";
        else if (allPads && nameBounds (row).contains (mouse) && ! toggleBounds (row, Toggle::mute).getUnion (toggleBounds (row, Toggle::solo)).contains (mouse))
            return "Drag onto another pad to swap them";
    return {};
}

juce::Rectangle<int> SequencerGridComponent::getCellBounds (int row, int step) const
{
    // Four beats, a wider gap between them
    const auto area = rowBounds (row).withTrimmedLeft (nameWidth + gap);
    const int beats = numSteps / 4, w = area.getWidth() - (beats - 1) * beatGap + gap;
    const int x = area.getX() + step * w / numSteps + (step / 4) * beatGap;
    return { x, area.getY(), (step + 1) * w / numSteps - step * w / numSteps - gap, area.getHeight() };
}

// The gap after a step belongs to it
int SequencerGridComponent::stepAt (int x) const
{
    int step = numSteps - 1;
    while (step >= 0 && x < getCellBounds (0, step).getX())
        --step;
    return step;
}

int SequencerGridComponent::rowAt (int y) const
{
    int row = numRows() - 1;
    while (row > 0 && y < rowBounds (row).getY())
        --row;
    return row;
}

// All pads mockup 2 "Coloured lanes" (2026-12-25): a band in the pad's colour, cut by the steps
// and more clearly by the beats, so that only the hits are boxes
void SequencerGridComponent::paintLane (juce::Graphics& g, int row) const
{
    const auto lane = rowBounds (row).toFloat();
    const int pad = padOfRow (row);
    g.setColour (processor.padColour (pad).interpolatedWith (theme::panel, processor.isPadAudible (pad) ? 0.72f : 0.88f));
    g.fillRoundedRectangle (lane, 5.0f);
    for (int step = 1; step < numSteps; ++step)
    {
        const bool beat = step % 4 == 0;
        const float x = (float) (getCellBounds (row, step).getX() + getCellBounds (row, step - 1).getRight()) * 0.5f;
        g.setColour (theme::panel.withAlpha (beat ? 1.0f : 0.8f));
        g.fillRect (juce::Rectangle<float> (beat ? 3.0f : 1.5f, lane.getHeight()).withCentre ({ x, lane.getCentreY() }));
    }
}

// Names mockup 1 "One band" (2026-12-25): the lane's start in the full colour, without an outline,
// so that only the hits and the chosen pad have one
void SequencerGridComponent::paintLaneName (juce::Graphics& g, int row, bool lit) const
{
    const int pad = padOfRow (row);
    const auto name = nameBounds (row);
    const auto band = name.toFloat().withTrimmedRight (-1.0f);
    juce::Path p;
    p.addRoundedRectangle (band.getX(), band.getY(), band.getWidth(), band.getHeight(), 5.0f, 5.0f, true, false, true, false);
    g.setColour (lit ? theme::ink : processor.padColour (pad));
    g.fillPath (p);

    const auto colour = lit ? theme::panel : theme::ink;
    g.setColour (colour);
    g.setFont (theme::font (13.0f, theme::Weight::bold));
    g.drawText (juce::String ((shownPlace >= 0 ? shownPlace : pad) + 1) + " " + processor.padName (pad), name.reduced (8, 0), juce::Justification::centredLeft, false);
    if (! showsToggles (row)) // beside the buttons there is no room for the sound; an M or S that is on leaves some
    {
        const int right = processor.isPadMuted (pad) ? toggleBounds (row, Toggle::mute).getX() - 5
                        : processor.isPadSoloed (pad) ? toggleBounds (row, Toggle::solo).getX() - 5 : name.getRight() - 6;
        g.setColour (colour.withAlpha (0.8f));
        shapes[(size_t) pad].draw (g, name.reduced (0, 3).withLeft (name.getX() + 66).withRight (right).toFloat());
    }
    if (pad == selectedPad)
    {
        g.setColour (theme::ink);
        g.drawRoundedRectangle (name.toFloat().reduced (1.0f), 5.0f, 2.0f);
    }
}

void SequencerGridComponent::paint (juce::Graphics& g)
{
    if (isModOpen())
        theme::drawPanel (g, getLocalBounds().withHeight (ModStrip::openedPanel));
    theme::drawPanel (g, getLocalBounds().withTrimmedTop (isModOpen() ? ModStrip::openedBar : 0));
    if (editMode == EditMode::mod)
        return;
    // Random, Density and Clear are one box: this is its middle
    theme::drawBox (g, densityBox.toFloat(), theme::panel, 0.0f);
    const int now = processor.isSequencerRunning() ? processor.getCurrentActiveStep() : -1;

    // Step numbers, the first of each beat in ink
    g.setFont (theme::font (11.0f, theme::Weight::demi));
    for (int step = 0; step < numSteps; ++step)
    {
        const auto cell = getCellBounds (0, step);
        g.setColour (step % 4 == 0 ? theme::ink : theme::mute);
        g.drawText (juce::String (step + 1), cell.getX(), numbersArea.getY(), cell.getWidth(), numbersArea.getHeight(), juce::Justification::centred, false);
    }
    g.setColour (theme::ink);
    g.fillRect (dragDivider, 12, 2, 24);

    for (int row = 0; row < numRows(); ++row)
    {
        const int pad = padOfRow (row);
        const bool lit = ! atRest && processor.isPadPlaying (pad);
        const auto name = nameBounds (row);
        const auto diceBox = toggleBounds (row, Toggle::random), muteBox = toggleBounds (row, Toggle::mute), soloBox = toggleBounds (row, Toggle::solo);
        const bool inLanes = allPads && lanes, toggles = showsToggles (row);
        const bool muted = processor.isPadMuted (pad), soloed = processor.isPadSoloed (pad);
        if (inLanes)
        {
            paintLane (g, row);
            paintLaneName (g, row, lit);
        }
        else if (allPads)
        {
            theme::drawBox (g, name.toFloat(), lit ? theme::ink : processor.padColour (pad), 5.0f, pad == selectedPad ? 4.0f : 2.0f);
            const auto colour = lit ? theme::panel : theme::ink;
            g.setColour (colour.withAlpha (0.7f));
            peaks[(size_t) pad].draw (g, name.reduced (5, 4).withRight (diceBox.getX() - 4).removeFromRight (24).toFloat());
            g.setColour (colour);
            g.setFont (theme::font (13.0f, theme::Weight::bold));
            g.drawText (juce::String ((shownPlace >= 0 ? shownPlace : pad) + 1) + " " + processor.padName (pad), name.reduced (8, 0), juce::Justification::centredLeft, false);
        }
        else
        {
            // Pad box P2 "Open label" (2026-12-11): no box, so it doesn't read as a step.
            // A dot in the pad's colour (ink while it plays), the name, the dice, M and S,
            // the sound in the pad's colour under them (mockup 1 "Coloured sound", 2026-12-25),
            // and a line before the steps
            const auto dot = juce::Rectangle<float> (14.0f, 14.0f).withCentre ({ (float) name.getX() + 8.0f, (float) muteBox.getCentreY() });
            g.setColour (lit ? theme::ink : processor.padColour (pad));
            g.fillEllipse (dot);
            g.setColour (theme::ink);
            g.drawEllipse (dot.reduced (1.0f), 2.0f);
            g.setFont (theme::font (15.0f, theme::Weight::bold));
            g.drawText (juce::String (pad + 1) + " " + processor.padName (pad), name.withLeft ((int) dot.getRight() + 6).withRight (diceBox.getX() - 4).withY (muteBox.getY()).withHeight (muteBox.getHeight()),
                        juce::Justification::centredLeft, true);
            peaks[(size_t) pad].drawOutlined (g, name.withTrimmedRight (14).withTop (muteBox.getBottom() + 6).toFloat(), processor.padColour (pad), theme::ink, 1.5f);
            g.setColour (theme::ink);
            g.fillRect (name.getRight() - 4, name.getY() - 2, 2, name.getHeight() + 4);
        }

        // The dice: three pips across it
        if (toggles)
        {
            theme::drawBox (g, diceBox.toFloat(), theme::panel, 4.0f, 1.5f);
            g.setColour (theme::ink);
            for (int i = 0; i < 3; ++i)
            {
                const float t = 0.28f + 0.22f * (float) i;
                const auto c = diceBox.toFloat().getRelativePoint (t, t);
                g.fillEllipse (juce::Rectangle<float> (3.4f, 3.4f).withCentre (c));
            }
        }

        // Mute and solo
        const auto font = theme::font (juce::jmin (12.0f, (float) muteBox.getHeight() * 0.7f), theme::Weight::bold);
        for (auto [box, on, fill, letter] : { std::tuple { muteBox, muted, theme::ink, "M" },
                                              std::tuple { soloBox, soloed, theme::solo, "S" } })
        {
            if (! toggles && ! on)
                continue;
            theme::drawBox (g, box.toFloat(), on ? fill : theme::panel, 4.0f, 1.5f);
            g.setColour (on && fill == theme::ink ? theme::panel : theme::ink);
            g.setFont (font);
            g.drawText (letter, box, juce::Justification::centred, false);
        }

        // A pad that won't sound shows its steps faded
        const bool audible = processor.isPadAudible (pad);
        for (int step = 0; step < numSteps; ++step)
        {
            const auto cell = getCellBounds (row, step).toFloat();
            if (! g.clipRegionIntersects (getCellBounds (row, step).expanded (2)))
                continue;
            if (inLanes && ! processor.getSequencerStep (pad, step).on)
            {
                if (step == now)
                {
                    g.setColour (theme::ink.withAlpha (0.25f));
                    g.fillRoundedRectangle (cell, 5.0f);
                }
                if (editMode == EditMode::locks)
                    paintOffLocks (g, cell, processor.getSequencerStep (pad, step));
            }
            else
            {
                juce::Graphics::ScopedSaveState faded (g);
                if (! audible)
                    g.beginTransparencyLayer (0.35f);
                paintStep (g, cell, processor.getSequencerStep (pad, step), processor.padColour (pad), step, step == now);
                if (! audible)
                    g.endTransparencyLayer();
            }
            if (processor.isStepSelected (pad, step))
            {
                g.setColour (theme::chosen.withAlpha (0.75f));
                g.drawRoundedRectangle (cell.reduced (3.5f), 4.0f, 2.0f);
            }
            if (editMode == EditMode::locks && pad == selectedPad && step == lockStep)
            {
                const auto picked = processor.getSequencerStep (pad, step);
                const int ratchet = picked.on ? picked.ratchet : 1; // an off step is locked whole
                auto chosen = cell;
                if (ratchet > 1)
                    chosen = cell.withWidth (cell.getWidth() / (float) ratchet).withX (cell.getX() + cell.getWidth() * (float) lockHit / (float) ratchet);
                g.setColour (theme::chosen);
                g.drawRoundedRectangle (chosen.reduced (1.5f), 5.0f, 3.0f);
            }
        }
    }
}

// Both on they'd be one black box: a line between them, as they are two buttons
void SequencerGridComponent::paintOverChildren (juce::Graphics& g)
{
    if (! lanesButton.isVisible() || ! lanes)
        return;
    g.setColour (theme::panel.withAlpha (0.45f));
    g.fillRect (lanesButton.getX(), lanesButton.getY() + 7, 2, lanesButton.getHeight() - 14);
}

void SequencerGridComponent::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    if (isModOpen())
    {
        modStrip.setBounds (area.withHeight (ModStrip::openedBar + 28));
        area.removeFromTop (ModStrip::openedBar);
        modPage.setBounds (getLocalBounds().reduced (12, 10).withTop (area.getY() + 38));
    }
    else
    {
        modStrip.setBounds (area);
    }
    auto bar = area.removeFromTop (28);
    area.removeFromTop (4);
    numbersArea = area.removeFromTop (14);
    area.removeFromTop (2);
    gridArea = area;

    const int modeWidths[] = { 78, 80, 76, 80, 70, 64 };
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setBounds (bar.removeFromLeft (modeWidths[i]).withTrimmedRight (-2)); // the outlines overlap
    bar.removeFromLeft (10);
    allPadsButton.setBounds (bar.removeFromLeft (88));
    lanesButton.setBounds (bar.removeFromLeft (30).withTrimmedLeft (-2)); // its place stays empty without All pads

    // From the right: drag out, a divider, then what makes and clears the pattern
    dragTracksButton.setBounds (bar.removeFromRight (74));
    bar.removeFromRight (6);
    dragWavsButton.setBounds (bar.removeFromRight (66));
    bar.removeFromRight (6);
    dragMidiButton.setBounds (bar.removeFromRight (66));
    bar.removeFromRight (16);
    dragDivider = bar.getRight();
    bar.removeFromRight (16);
    clearButton.setBounds (bar.removeFromRight (34));
    densityBox = bar.removeFromRight (136).expanded (2, 0);
    randomizeButton.setBounds (bar.removeFromRight (34));
    auto density = densityBox.reduced (12, 0);
    densityLabel.setBounds (density.removeFromLeft (46));
    densitySlider.setBounds (density.withTrimmedLeft (2));
}

// An off step can hold locks for when it is turned on (#44)
void SequencerGridComponent::paintOffLocks (juce::Graphics& g, juce::Rectangle<float> cell, const Step& step) const
{
    if (! step.ownLocks (0).any())
        return;
    g.setColour (theme::ink);
    g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withPosition (cell.getX() + 4.0f, cell.getY() + 4.0f));
}

void SequencerGridComponent::paintStep (juce::Graphics& g, juce::Rectangle<float> cell, const Step& step, juce::Colour colour, int stepIndex, bool now) const
{
    const float corner = 5.0f;
    if (! step.on)
    {
        theme::drawBox (g, cell, now ? theme::mute : theme::well, corner, stepIndex % 4 == 0 ? 2.0f : 1.0f, now ? theme::ink : theme::mute);
        if (editMode == EditMode::locks)
            paintOffLocks (g, cell, step);
        return;
    }

    // Each hit of a ratchet has its own bar, and its own number where there is room
    auto amountOf = [&] (int hit)
    {
        if (editMode == EditMode::chance)
            return (float) step.chanceOf (hit) / 100.0f;
        if (editMode == EditMode::ratchet)
            return (float) step.ratchet / (float) maxRatchet;
        if (editMode == EditMode::locks) // on and off as plain as can be (#44)
            return 1.0f;
        return (float) step.velocityOf (hit) / 127.0f;
    };
    auto textOf = [&] (int hit)
    {
        if (editMode == EditMode::velocity)
            return juce::String (step.velocityOf (hit));
        if (editMode == EditMode::chance)
            return juce::String (step.chanceOf (hit)) + "%";
        if (editMode == EditMode::ratchet)
            return juce::String::fromUTF8 ("\xc3\x97") + juce::String (step.ratchet);
        return juce::String();
    };
    const bool perHit = step.ratchet > 1 && step.hitsDiffer() && (editMode == EditMode::velocity || editMode == EditMode::chance);
    const float sliceW = cell.getWidth() / (float) step.ratchet;
    auto slice = [&] (int hit) { return cell.withX (cell.getX() + sliceW * (float) hit).withWidth (sliceW); };
    const juce::String text = perHit ? juce::String() : textOf (0);
    bool anyChance = false;
    for (int hit = 0; hit < step.ratchet; ++hit)
        anyChance = anyChance || step.chanceOf (hit) < 100;

    {
        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (cell.reduced (1.0f), corner);
        g.reduceClipRegion (clip);
        g.fillAll (now ? theme::panel : theme::stepOn);
        g.setColour (colour);
        for (int hit = 0; hit < step.ratchet; ++hit)
        {
            const auto s = step.ratchet > 1 ? slice (hit) : cell;
            g.fillRect (s.withTop (s.getBottom() - s.getHeight() * amountOf (hit)));
        }

        // Ratchets as divisions, a chance as an open corner
        g.setColour (theme::ink);
        for (int i = 1; i < step.ratchet; ++i)
            g.fillRect (cell.getX() + cell.getWidth() * (float) i / (float) step.ratchet - 0.75f, cell.getY(), 1.5f, cell.getHeight());
        if (anyChance && editMode == EditMode::steps)
        {
            const float size = juce::jmin (14.0f, cell.getHeight() * 0.5f);
            juce::Path open;
            open.addTriangle (cell.getRight() - size, cell.getY(), cell.getRight(), cell.getY(), cell.getRight(), cell.getY() + size);
            g.fillPath (open);
        }
    }
    g.setColour (theme::ink);
    g.drawRoundedRectangle (cell.reduced (1.0f), corner, now ? 4.0f : 2.0f);

    // A dot for each hit with locks of its own
    for (int hit = 0; hit < step.ratchet; ++hit)
        if (step.ownLocks (hit).any())
            g.fillEllipse (juce::Rectangle<float> (6.0f, 6.0f).withPosition ((step.ratchet > 1 ? slice (hit) : cell).getX() + 4.0f, cell.getY() + 4.0f));

    if (perHit && sliceW >= 22.0f)
    {
        g.setFont (theme::font (juce::jmin (11.0f, cell.getHeight() * 0.5f), theme::Weight::bold));
        for (int hit = 0; hit < step.ratchet; ++hit)
        {
            const auto s = slice (hit);
            const auto t = textOf (hit);
            g.setColour (theme::stepOn);
            g.fillRoundedRectangle (s.withSizeKeepingCentre (juce::jmin (s.getWidth() - 4.0f, juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), t) + 4.0f), juce::jmin (13.0f, cell.getHeight() - 4.0f)), 3.0f);
            g.setColour (theme::ink);
            g.drawText (t, s, juce::Justification::centred, false);
        }
    }

    if (text.isNotEmpty())
    {
        const auto font = theme::font (juce::jmin (12.0f, cell.getHeight() * 0.6f), theme::Weight::bold);
        if (step.ratchet > 1) // the divisions would cross it
        {
            g.setColour (theme::stepOn);
            g.fillRoundedRectangle (cell.withSizeKeepingCentre (juce::GlyphArrangement::getStringWidth (font, text) + 4.0f, juce::jmin (14.0f, cell.getHeight() - 4.0f)), 3.0f);
        }
        g.setColour (theme::ink);
        g.setFont (font);
        g.drawText (text, cell, juce::Justification::centred, false);
    }
}

int SequencerGridComponent::hitAt (juce::Point<int> pos, int row, int step, int ratchet) const
{
    if (ratchet <= 1)
        return 0;
    const auto cell = getCellBounds (row, step);
    return juce::jlimit (0, ratchet - 1, (pos.x - cell.getX()) * ratchet / juce::jmax (1, cell.getWidth()));
}

bool SequencerGridComponent::findCell (juce::Point<int> pos, int& pad, int& step) const
{
    if (! gridArea.contains (pos))
        return false;
    step = stepAt (pos.x);
    if (step < 0 || step >= numSteps)
        return false;
    pad = padOfRow (rowAt (pos.y));
    return true;
}

// From mouse down to mouse up is one undo step (#48)
void SequencerGridComponent::mouseUp (const juce::MouseEvent& e)
{
    if (editMode == EditMode::mod)
        return;
    if (std::exchange (editOpen, false))
        processor.endEdit();
    const int pad = std::exchange (carriedPad, -1);
    if (std::exchange (carrying, false) && pad >= 0 && onPadDragged)
        onPadDragged (pad, e, true);
}

void SequencerGridComponent::mouseDown (const juce::MouseEvent& e)
{
    if (editMode == EditMode::mod)
        return;
    if (! std::exchange (editOpen, true))
        processor.beginEdit();
    pressedPad = carriedPad = -1;
    carrying = false;
    if (! findCell (e.getPosition(), pressedPad, pressedStep))
    {
        pressedPad = -1;
        for (int row = 0; row < numRows(); ++row)
        {
            if (! nameBounds (row).contains (e.getPosition()))
                continue;
            const int pad = padOfRow (row);
            const bool buttons = showsToggles (row); // never one that can't be seen
            if (buttons && toggleBounds (row, Toggle::random).expanded (1).contains (e.getPosition()))
                processor.randomizeRow (pad);
            else if (buttons && toggleBounds (row, Toggle::mute).expanded (1).contains (e.getPosition()))
                processor.setPadMuted (pad, ! processor.isPadMuted (pad));
            else if (buttons && toggleBounds (row, Toggle::solo).expanded (1).contains (e.getPosition()))
                processor.setPadSoloed (pad, ! processor.isPadSoloed (pad));
            else if (e.mods.isPopupMenu())
                showRowMenu (pad);
            else
            {
                if (allPads)
                    carriedPad = pad;
                if (onPadClicked)
                    onPadClicked (pad);
            }
            repaint();
        }
        return;
    }
    auto step = processor.getSequencerStep (pressedPad, pressedStep);
    pressedHit = hitAt (e.getPosition(), rowAt (e.y), pressedStep, step.on ? step.ratchet : 1);
    patternAtPress = processor.getPattern();

    // Shift-click picks steps to edit together, and turns nothing on or off (#46)
    selecting = e.mods.isShiftDown();
    if (selecting)
    {
        if (! shiftClick (pressedPad, pressedStep))
        {
            pressedPad = -1;
            repaint();
            return;
        }
    }
    else if (editMode == EditMode::steps || ! processor.isStepSelected (pressedPad, pressedStep))
    {
        processor.stepSelection.clear();
    }
    lastPad = pressedPad;
    lastStep = pressedStep;

    if (editMode == EditMode::locks)
    {
        lockStep = pressedStep;
        lockHit = pressedHit;
    }
    if (onStepPressed)
        onStepPressed (pressedPad);

    // In Locks a click only picks the step: an off one can hold locks too (#44)
    if (editMode == EditMode::locks || selecting)
    {
        repaint();
        return;
    }

    // A click on an empty step turns it on in every mode
    if (editMode == EditMode::steps || ! step.on)
    {
        paintOn = ! step.on;
        step.on = paintOn;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        patternAtPress = processor.getPattern();
    }
    else if (editMode == EditMode::ratchet && ! e.mods.isCommandDown() && processor.stepSelection.empty())
    {
        step.ratchet = step.ratchet % maxRatchet + 1;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        patternAtPress = processor.getPattern();
    }
    repaint();
}

// Adds the step to the selection, or takes it out. The first Shift-click takes the step
// pressed before it along.
bool SequencerGridComponent::shiftClick (int pad, int step)
{
    auto& selection = processor.stepSelection;
    if (selection.empty() && lastPad >= 0 && ! (lastPad == pad && lastStep == step))
        selection.push_back ({ lastPad, lastStep });

    const GranularDrumsProcessor::StepRef ref { pad, step };
    if (const auto found = std::find (selection.begin(), selection.end(), ref); found != selection.end())
    {
        selection.erase (found);
        // What is being locked moves to a step still picked
        if (! selection.empty() && editMode == EditMode::locks && pad == selectedPad && step == lockStep)
        {
            lastPad = selection.back().pad;
            lastStep = selection.back().step;
            lockStep = lastStep;
            lockHit = 0;
            if (onStepPressed)
                onStepPressed (lastPad);
        }
        return false;
    }
    selection.push_back (ref);
    return true;
}

void SequencerGridComponent::showRowMenu (int pad)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Pad " + juce::String (pad + 1) + " " + processor.padName (pad));
    menu.addItem ("Randomise this row", [this, pad] { processor.randomizeRow (pad); repaint(); });
    menu.addItem ("Clear this row", [this, pad] { processor.clearRow (pad); repaint(); });
    menu.addSeparator();
    menu.addItem ("Mute", true, processor.isPadMuted (pad), [this, pad] { processor.setPadMuted (pad, ! processor.isPadMuted (pad)); repaint(); });
    menu.addItem ("Solo", true, processor.isPadSoloed (pad), [this, pad] { processor.setPadSoloed (pad, ! processor.isPadSoloed (pad)); repaint(); });
    menu.setLookAndFeel (&getLookAndFeel());
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                            .withTargetScreenArea ({ juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition() }));
}

void SequencerGridComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (editMode == EditMode::mod)
        return;
    if (carriedPad >= 0 && (carrying || e.getDistanceFromDragStart() >= 6))
    {
        carrying = true;
        if (onPadDragged)
            onPadDragged (carriedPad, e, false);
        return;
    }
    if (pressedPad < 0 || editMode == EditMode::locks || (selecting && editMode == EditMode::steps))
        return;

    if (editMode != EditMode::steps)
    {
        dragValue (e);
        return;
    }

    int pad, cell;
    if (findCell (e.getPosition(), pad, cell))
    {
        auto step = processor.getSequencerStep (pad, cell);
        step.on = paintOn;
        processor.setSequencerStep (pad, cell, step);
        repaint();
    }
}

// Up and down changes the value, and sideways takes the other steps along; with
// Cmd the whole row moves
void SequencerGridComponent::dragValue (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown())
        return;

    const float change = (float) -e.getDistanceFromDragStartY() / 100.0f;
    const auto row = (size_t) pressedPad;

    if (processor.isStepSelected (pressedPad, pressedStep))
    {
        dragSelection (change);
        return;
    }

    // One hit of a ratchet on its own; with Alt the whole step, its hits together again
    const auto& pressed = patternAtPress[row][(size_t) pressedStep];
    if (pressed.ratchet > 1 && editMode != EditMode::ratchet && ! e.mods.isCommandDown())
    {
        auto step = pressed;
        const int hit = e.mods.isAltDown() ? 0 : pressedHit;
        // Every hit keeps its own value, so only the one under the mouse moves (#47)
        if (! e.mods.isAltDown())
            for (int h = 1; h < step.ratchet; ++h)
            {
                if (editMode == EditMode::velocity)
                    step.setVelocityOf (h, pressed.velocityOf (h));
                else
                    step.setChanceOf (h, pressed.chanceOf (h));
            }
        if (editMode == EditMode::velocity)
            step.setVelocityOf (hit, juce::jlimit (1, 127, juce::roundToInt ((float) pressed.velocityOf (hit) + change * 127.0f)));
        else
            step.setChanceOf (hit, juce::jlimit (0, 100, juce::roundToInt ((float) pressed.chanceOf (hit) + change * 100.0f)));
        if (e.mods.isAltDown())
            for (auto& later : step.later)
                (editMode == EditMode::velocity ? later.velocity : later.chance) = LaterHit::follows;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        repaint (gridArea);
        return;
    }
    int first = pressedStep, last = pressedStep;
    if (e.mods.isCommandDown())
    {
        first = 0;
        last = numSteps - 1;
    }
    else
    {
        const int over = juce::jlimit (0, numSteps - 1, stepAt (e.x));
        first = juce::jmin (first, over);
        last = juce::jmax (last, over);
    }

    for (int i = first; i <= last; ++i)
    {
        auto step = patternAtPress[row][(size_t) i];
        if (! step.on)
            continue;
        // Steps swept over take the value of the one that was pressed
        const auto& from = e.mods.isCommandDown() ? step : patternAtPress[row][(size_t) pressedStep];
        if (editMode == EditMode::velocity)
            step.velocity = juce::jlimit (1, 127, juce::roundToInt ((float) from.velocity + change * 127.0f));
        else if (editMode == EditMode::chance)
            step.chance = juce::jlimit (0, 100, juce::roundToInt ((float) from.chance + change * 100.0f));
        else if (editMode == EditMode::ratchet)
            step.ratchet = juce::jlimit (1, maxRatchet, juce::roundToInt ((float) from.ratchet + change * 4.0f));
        processor.setSequencerStep (pressedPad, i, step);
    }
    repaint (gridArea);
}

// Every picked step that is on moves by the same amount, each hit of a ratchet with it
void SequencerGridComponent::dragSelection (float change)
{
    const int by = juce::roundToInt (change * (editMode == EditMode::velocity ? 127.0f : editMode == EditMode::chance ? 100.0f : 4.0f));
    for (const auto& ref : processor.stepSelection)
    {
        auto step = patternAtPress[(size_t) ref.pad][(size_t) ref.step];
        if (! step.on)
            continue;
        if (editMode == EditMode::velocity)
        {
            step.velocity = juce::jlimit (1, 127, step.velocity + by);
            for (auto& later : step.later)
                if (later.velocity != LaterHit::follows)
                    later.velocity = juce::jlimit (1, 127, later.velocity + by);
        }
        else if (editMode == EditMode::chance)
        {
            step.chance = juce::jlimit (0, 100, step.chance + by);
            for (auto& later : step.later)
                if (later.chance != LaterHit::follows)
                    later.chance = juce::jlimit (0, 100, later.chance + by);
        }
        else if (editMode == EditMode::ratchet)
        {
            step.ratchet = juce::jlimit (1, maxRatchet, step.ratchet + by);
        }
        processor.setSequencerStep (ref.pad, ref.step, step);
    }
    repaint (gridArea);
}
