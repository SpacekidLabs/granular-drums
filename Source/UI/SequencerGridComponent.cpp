#include "SequencerGridComponent.h"

SequencerGridComponent::SequencerGridComponent (GranularDrumsProcessor& proc)
    : processor (proc)
{
    // Play Button setup
    playButton.setButtonText ("PLAY");
    playButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    playButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFC4A673"));
    playButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFEFEBE0"));
    playButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF121212"));
    addAndMakeVisible (playButton);
    playButton.onClick = [this] {
        bool isPlaying = !processor.isSequencerPlaying();
        processor.setSequencerPlaying (isPlaying);
        playButton.setToggleState (isPlaying, juce::dontSendNotification);
    };

    // BPM Slider setup
    bpmSlider.setSliderStyle (juce::Slider::LinearBar);
    bpmSlider.setRange (60.0, 240.0, 1.0);
    bpmSlider.setValue (processor.getSequencerBpm(), juce::dontSendNotification);
    bpmSlider.setColour (juce::Slider::trackColourId, juce::Colour::fromString ("#FFC4A673"));
    bpmSlider.setColour (juce::Slider::thumbColourId, juce::Colour::fromString ("#FFEFEBE0"));
    bpmSlider.setColour (juce::Slider::textBoxTextColourId, juce::Colour::fromString ("#FFEFEBE0"));
    addAndMakeVisible (bpmSlider);
    bpmSlider.onValueChange = [this] {
        processor.setSequencerBpm (bpmSlider.getValue());
    };

    bpmLabel.setText ("BPM:", juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, juce::Colour::fromString ("#FFA0A0A0"));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);

    // Randomize Pattern Button setup
    randomizeButton.setButtonText ("RANDOMIZE PATTERN");
    randomizeButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    randomizeButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFEFEBE0"));
    addAndMakeVisible (randomizeButton);
    randomizeButton.onClick = [this] {
        processor.randomizePattern();
        repaint();
    };

    densitySlider.setSliderStyle (juce::Slider::LinearBar);
    densitySlider.setRange (0.0, 1.0, 0.01);
    densitySlider.setTextValueSuffix ({});
    densitySlider.textFromValueFunction = [] (double v) { return "DENSITY " + juce::String (juce::roundToInt (v * 100.0)) + "%"; };
    densitySlider.setValue (processor.getPatternDensity(), juce::dontSendNotification);
    densitySlider.updateText();
    densitySlider.setColour (juce::Slider::trackColourId, juce::Colour::fromString ("#FF6A5A3C"));
    densitySlider.setColour (juce::Slider::textBoxTextColourId, juce::Colour::fromString ("#FFEFEBE0"));
    densitySlider.onValueChange = [this] { processor.setPatternDensity ((float) densitySlider.getValue()); };
    addAndMakeVisible (densitySlider);

    backButton.onClick = [this] { processor.previousPattern(); updateLockControls(); };
    addAndMakeVisible (backButton);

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
    dragWavsButton.makeFiles = [this, folder]
    {
        juce::StringArray paths;
        for (const auto& file : processor.exportWavs (folder()))
            paths.add (file.getFullPathName());
        return paths;
    };
    addAndMakeVisible (dragMidiButton);
    addAndMakeVisible (dragWavsButton);

    // Clear Pattern Button setup
    clearButton.setButtonText ("CLEAR");
    clearButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    clearButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFEFEBE0"));
    addAndMakeVisible (clearButton);
    clearButton.onClick = [this] {
        processor.clearPattern();
        repaint();
    };

    const char* modes[] = { "STEPS", "VELOCITY", "CHANCE", "RATCHET", "LOCKS" };
    for (int i = 0; i < 5; ++i)
    {
        auto* button = modeButtons.add (new juce::TextButton (modes[i]));
        button->setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
        button->setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFC4A673"));
        button->setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF121212"));
        button->onClick = [this, i] { setEditMode ((EditMode) i); };
        addAndMakeVisible (button);
    }
    const char* lockTitles[] = { "PITCH", "GRAIN SIZE", "SPRAY", "DENSITY", "REVERSE" };
    for (int i = 0; i < numStepLocks; ++i)
    {
        const auto lock = (StepLock) i;
        auto* c = lockControls.add (new LockControl());
        c->label.setText (lockTitles[i], juce::dontSendNotification);
        c->label.setColour (juce::Label::textColourId, juce::Colour::fromString ("#FFA0A0A0"));
        c->slider.setSliderStyle (juce::Slider::LinearBar);
        c->slider.setColour (juce::Slider::textBoxTextColourId, juce::Colour::fromString ("#FFEFEBE0"));
        c->slider.onValueChange = [this, c, lock]
        {
            auto step = processor.getSequencerStep (lockPad, lockStep);
            step.locks[lock] = (float) c->slider.getValue();
            processor.setSequencerStep (lockPad, lockStep, step);
            updateLockControls();
        };
        c->clear.onClick = [this, lock]
        {
            auto step = processor.getSequencerStep (lockPad, lockStep);
            step.locks[lock] = StepLocks::unlocked;
            processor.setSequencerStep (lockPad, lockStep, step);
            updateLockControls();
        };
        addChildComponent (c->label);
        addChildComponent (c->slider);
        addChildComponent (c->clear);
    }
    clearLocksButton.onClick = [this]
    {
        auto step = processor.getSequencerStep (lockPad, lockStep);
        step.locks = {};
        processor.setSequencerStep (lockPad, lockStep, step);
        updateLockControls();
    };
    addChildComponent (clearLocksButton);

    setEditMode (EditMode::steps);

    // Sync status setup
    syncLabel.setText ("INTERNAL CLOCK", juce::dontSendNotification);
    syncLabel.setColour (juce::Label::textColourId, juce::Colour::fromString ("#FFA0A0A0"));
    syncLabel.setColour (juce::Label::backgroundColourId, juce::Colour::fromString ("#FF1A1A1A"));
    syncLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (syncLabel);

    startTimerHz (30);
}

SequencerGridComponent::~SequencerGridComponent()
{
    stopTimer();
}

void SequencerGridComponent::timerCallback()
{
    bool isSynced = processor.isSyncedToHost();
    if (isSynced)
    {
        double bpm = processor.getHostBpm();
        bpmSlider.setValue (bpm, juce::dontSendNotification);
    }

    syncLabel.setText (isSynced ? "FOLLOWS THE DAW" : "INTERNAL CLOCK", juce::dontSendNotification);
    syncLabel.setColour (juce::Label::textColourId, juce::Colour::fromString (isSynced ? "#FF7C9482" : "#FFA0A0A0"));
    bpmSlider.setEnabled (! isSynced);
    playButton.setToggleState (processor.isSequencerPlaying(), juce::dontSendNotification);
    backButton.setEnabled (processor.canGoBack());
    backButton.setAlpha (processor.canGoBack() ? 1.0f : 0.4f);
    if (! densitySlider.isMouseButtonDown())
        densitySlider.setValue (processor.getPatternDensity(), juce::dontSendNotification);

    repaint();
}

void SequencerGridComponent::paint (juce::Graphics& g)
{
    float scale = (float) getWidth() / 960.0f;
    if (scale < 0.5f) scale = 0.5f;

    // Draw grid background shading
    g.setColour (juce::Colour::fromString ("#FF121212"));
    g.fillRoundedRectangle ((float)gridX - 5.0f, (float)gridY - 5.0f, (float)gridW + 10.0f, (float)gridH + 10.0f, 6.0f * scale);
    g.setColour (juce::Colour::fromString ("#FF222222"));
    g.drawRoundedRectangle ((float)gridX - 5.0f, (float)gridY - 5.0f, (float)gridW + 10.0f, (float)gridH + 10.0f, 6.0f * scale, 1.0f);

    for (int pad = 0; pad < 16; ++pad)
    {
        int y = gridY + pad * (cellH + gapY);

        const auto padColour = roleColour (pad);

        // Row label
        g.setColour (padColour.withAlpha (0.75f));
        g.setFont (juce::FontOptions (11.0f * scale).withStyle ("Bold"));
        juce::String padNum = juce::String (pad + 1);
        if (padNum.length() == 1) padNum = "0" + padNum;
        juce::String trackLabel = padNum + " " + roleName (pad).toUpperCase();
        g.drawText (trackLabel, 5, y, gridX - 15, cellH, juce::Justification::centredLeft, true);

        // Grid Cells
        for (int step = 0; step < 16; ++step)
        {
            int x = gridX + step * (cellW + gapX);
            auto cellBounds = juce::Rectangle<int> (x, y, cellW, cellH).toFloat();

            paintStep (g, cellBounds, processor.getSequencerStep (pad, step), padColour, step, scale);
        }
    }

    if (editMode == EditMode::locks)
    {
        g.setColour (juce::Colour::fromString ("#FFEFEBE0"));
        g.drawRoundedRectangle (getCellBounds (lockPad, lockStep).toFloat(), 3.0f * scale, 2.0f);
    }

    // Playhead highlight
    const bool isPlaying = processor.isSequencerRunning();
    int activeStep = processor.getCurrentActiveStep();
    if (isPlaying && activeStep >= 0 && activeStep < 16)
    {
        int activeX = gridX + activeStep * (cellW + gapX);
        auto playheadBounds = juce::Rectangle<int> (activeX, gridY - 2, cellW, gridH + 4).toFloat();

        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillRoundedRectangle (playheadBounds, 3.5f * scale);
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.drawRoundedRectangle (playheadBounds, 3.5f * scale, 1.2f);
    }
}

void SequencerGridComponent::resized()
{
    float scale = (float) getWidth() / 960.0f;
    if (scale < 0.5f) scale = 0.5f;

    int barH = juce::roundToInt (35.0f * scale);

    auto bounds = getLocalBounds();
    auto topBar = bounds.removeFromTop (barH);

    int btnW = juce::roundToInt (75.0f * scale);
    int gap = juce::roundToInt (10.0f * scale);

    bpmLabel.setFont (juce::FontOptions (13.0f * scale));
    syncLabel.setFont (juce::FontOptions (12.0f * scale));

    playButton.setBounds (topBar.removeFromLeft (btnW).reduced (0, juce::roundToInt (2.0f * scale)));
    topBar.removeFromLeft (gap);

    bpmLabel.setBounds (topBar.removeFromLeft (juce::roundToInt (35.0f * scale)));
    bpmSlider.setBounds (topBar.removeFromLeft (juce::roundToInt (90.0f * scale)).reduced (0, juce::roundToInt (4.0f * scale)));
    topBar.removeFromLeft (gap);

    randomizeButton.setBounds (topBar.removeFromLeft (juce::roundToInt (140.0f * scale)).reduced (0, juce::roundToInt (2.0f * scale)));
    topBar.removeFromLeft (gap);

    densitySlider.setBounds (topBar.removeFromLeft (juce::roundToInt (120.0f * scale)).reduced (0, juce::roundToInt (4.0f * scale)));
    topBar.removeFromLeft (gap);

    backButton.setBounds (topBar.removeFromLeft (juce::roundToInt (60.0f * scale)).reduced (0, juce::roundToInt (2.0f * scale)));
    topBar.removeFromLeft (gap);

    clearButton.setBounds (topBar.removeFromLeft (btnW).reduced (0, juce::roundToInt (2.0f * scale)));

    syncLabel.setBounds (topBar.removeFromRight (juce::roundToInt (120.0f * scale)).reduced (0, juce::roundToInt (4.0f * scale)));

    auto modeBar = bounds.removeFromTop (juce::roundToInt (28.0f * scale)).withTrimmedTop (juce::roundToInt (4.0f * scale));
    dragWavsButton.setBounds (modeBar.removeFromRight (juce::roundToInt (120.0f * scale)));
    modeBar.removeFromRight (juce::roundToInt (4.0f * scale));
    dragMidiButton.setBounds (modeBar.removeFromRight (juce::roundToInt (90.0f * scale)));
    for (auto* button : modeButtons)
    {
        button->setBounds (modeBar.removeFromLeft (juce::roundToInt (84.0f * scale)));
        modeBar.removeFromLeft (juce::roundToInt (4.0f * scale));
    }

    gridX = juce::roundToInt (90.0f * scale);
    gridY = bounds.getY() + juce::roundToInt (10.0f * scale);
    gridW = getWidth() - gridX - juce::roundToInt (10.0f * scale);
    gridH = getHeight() - gridY - juce::roundToInt (10.0f * scale);

    if (editMode == EditMode::locks)
    {
        auto strip = getLocalBounds().removeFromBottom (juce::roundToInt (44.0f * scale));
        gridH -= strip.getHeight();
        clearLocksButton.setBounds (strip.removeFromRight (juce::roundToInt (104.0f * scale)).withTrimmedTop (juce::roundToInt (18.0f * scale)));
        const int width = strip.getWidth() / numStepLocks;
        for (auto* c : lockControls)
        {
            auto area = strip.removeFromLeft (width).withTrimmedRight (juce::roundToInt (10.0f * scale));
            c->label.setFont (juce::FontOptions (10.0f * scale).withStyle ("Bold"));
            c->label.setBounds (area.removeFromTop (juce::roundToInt (18.0f * scale)));
            c->clear.setBounds (area.removeFromRight (area.getHeight()));
            c->slider.setBounds (area);
        }
    }

    gapX = juce::roundToInt (4.0f * scale);
    gapY = juce::roundToInt (4.0f * scale);

    cellW = (gridW - 15 * gapX) / 16;
    cellH = (gridH - 15 * gapY) / 16;
}

void SequencerGridComponent::setEditMode (EditMode mode)
{
    editMode = mode;
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == (int) mode, juce::dontSendNotification);

    const bool showLocks = mode == EditMode::locks;
    for (auto* c : lockControls)
    {
        c->label.setVisible (showLocks);
        c->slider.setVisible (showLocks);
        c->clear.setVisible (showLocks);
    }
    clearLocksButton.setVisible (showLocks);
    updateLockControls();
    resized();
    repaint();
}

// Unlocked values show the pad's own setting
void SequencerGridComponent::updateLockControls()
{
    const auto step = processor.getSequencerStep (lockPad, lockStep);
    for (int i = 0; i < lockControls.size(); ++i)
    {
        const auto lock = (StepLock) i;
        auto* c = lockControls[i];
        auto* param = processor.getAPVTS().getParameter (stepLockParameter (lock, lockPad));
        const auto& range = param->getNormalisableRange();
        const bool locked = step.locks.isLocked (lock);
        c->slider.setRange (range.start, range.end, range.interval);
        c->slider.setSkewFactor (range.skew);
        if (! c->slider.isMouseButtonDown())
            c->slider.setValue (locked ? step.locks[lock] : param->convertFrom0to1 (param->getValue()), juce::dontSendNotification);
        c->slider.setColour (juce::Slider::trackColourId, locked ? juce::Colour::fromString ("#FFC4A673") : juce::Colour::fromString ("#FF3A3A3A"));
        c->clear.setEnabled (locked);
        c->clear.setAlpha (locked ? 1.0f : 0.3f);
    }
    clearLocksButton.setEnabled (step.locks.any());
    repaint();
}

void SequencerGridComponent::paintStep (juce::Graphics& g, juce::Rectangle<float> cell, const Step& step, juce::Colour colour, int stepIndex, float scale)
{
    const float corner = 3.0f * scale;
    if (! step.on)
    {
        g.setColour (juce::Colour::fromString ("#FF1A1A1A"));
        g.fillRoundedRectangle (cell, corner);
        g.setColour (juce::Colour::fromString (stepIndex % 4 == 0 ? "#FF444444" : "#FF262626"));
        g.drawRoundedRectangle (cell, corner, 0.75f);
        return;
    }

    float amount = 1.0f;
    juce::String text;
    if (editMode == EditMode::velocity)
    {
        amount = (float) step.velocity / 127.0f;
        text = juce::String (step.velocity);
    }
    else if (editMode == EditMode::chance)
    {
        amount = (float) step.chance / 100.0f;
        text = juce::String (step.chance) + "%";
    }
    else if (editMode == EditMode::ratchet)
    {
        amount = (float) step.ratchet / (float) maxRatchet;
        text = "x" + juce::String (step.ratchet);
    }

    g.setColour (colour.withMultipliedBrightness (0.35f));
    g.fillRoundedRectangle (cell, corner);
    g.setColour (editMode == EditMode::steps ? colour.withMultipliedAlpha (0.35f + 0.65f * (float) step.velocity / 127.0f) : colour);
    g.fillRoundedRectangle (cell.withTop (cell.getBottom() - cell.getHeight() * amount), corner);

    // Ratchets as divisions, a chance as an open corner
    g.setColour (juce::Colour::fromString ("#FF0C0C0C"));
    for (int i = 1; i < step.ratchet; ++i)
        g.fillRect (cell.getX() + cell.getWidth() * (float) i / (float) step.ratchet - 0.75f, cell.getY(), 1.5f, cell.getHeight());
    if (step.chance < 100 && editMode == EditMode::steps)
    {
        juce::Path corners;
        corners.addTriangle (cell.getRight() - cell.getHeight() * 0.5f, cell.getY(), cell.getRight(), cell.getY(), cell.getRight(), cell.getY() + cell.getHeight() * 0.5f);
        g.fillPath (corners);
    }
    g.drawRoundedRectangle (cell, corner, 0.75f);

    if (step.locks.any())
    {
        const float size = juce::jmin (cell.getHeight(), cell.getWidth()) * 0.28f;
        g.setColour (juce::Colour::fromString ("#FFEFEBE0"));
        g.fillEllipse (cell.getX() + size * 0.5f, cell.getY() + size * 0.5f, size, size);
    }

    if (text.isNotEmpty())
    {
        g.setColour (juce::Colour::fromString ("#FFEFEBE0"));
        g.setFont (juce::FontOptions (juce::jmin (12.0f * scale, cell.getHeight() * 0.7f)).withStyle ("Bold"));
        g.drawText (text, cell, juce::Justification::centred, false);
    }
}

bool SequencerGridComponent::findCell (juce::Point<int> pos, int& pad, int& step) const
{
    if (pos.x < gridX || pos.y < gridY)
        return false;
    step = (pos.x - gridX) / (cellW + gapX);
    pad = (pos.y - gridY) / (cellH + gapY);
    return step < numSteps && pad < numPads;
}

void SequencerGridComponent::mouseDown (const juce::MouseEvent& e)
{
    pressedPad = -1;
    if (! findCell (e.getPosition(), pressedPad, pressedStep))
    {
        pressedPad = -1;
        return;
    }

    patternAtPress = processor.getPattern();
    auto step = processor.getSequencerStep (pressedPad, pressedStep);

    if (editMode == EditMode::locks)
    {
        step.on = true;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        lockPad = pressedPad;
        lockStep = pressedStep;
        updateLockControls();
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
    else if (editMode == EditMode::ratchet && ! e.mods.isShiftDown())
    {
        step.ratchet = step.ratchet % maxRatchet + 1;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        patternAtPress = processor.getPattern();
    }
    repaint();
}

void SequencerGridComponent::mouseDrag (const juce::MouseEvent& e)
{
    if (pressedPad < 0 || editMode == EditMode::locks)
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
// Shift the whole row moves
void SequencerGridComponent::dragValue (const juce::MouseEvent& e)
{
    if (! e.mouseWasDraggedSinceMouseDown())
        return;

    const float change = (float) -e.getDistanceFromDragStartY() / 100.0f;
    const auto row = (size_t) pressedPad;
    int first = pressedStep, last = pressedStep;
    if (e.mods.isShiftDown())
    {
        first = 0;
        last = numSteps - 1;
    }
    else
    {
        const int over = juce::jlimit (0, numSteps - 1, (e.x - gridX) / (cellW + gapX));
        first = juce::jmin (first, over);
        last = juce::jmax (last, over);
    }

    for (int i = first; i <= last; ++i)
    {
        auto step = patternAtPress[row][(size_t) i];
        if (! step.on)
            continue;
        // Steps swept over take the value of the one that was pressed
        const auto& from = e.mods.isShiftDown() ? step : patternAtPress[row][(size_t) pressedStep];
        if (editMode == EditMode::velocity)
            step.velocity = juce::jlimit (1, 127, juce::roundToInt ((float) from.velocity + change * 127.0f));
        else if (editMode == EditMode::chance)
            step.chance = juce::jlimit (0, 100, juce::roundToInt ((float) from.chance + change * 100.0f));
        else if (editMode == EditMode::ratchet)
            step.ratchet = juce::jlimit (1, maxRatchet, juce::roundToInt ((float) from.ratchet + change * 4.0f));
        processor.setSequencerStep (pressedPad, i, step);
    }
    repaint();
}
