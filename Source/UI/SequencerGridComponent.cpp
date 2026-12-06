#include "SequencerGridComponent.h"
#include "Theme.h"

SequencerGridComponent::SequencerGridComponent (GranularDrumsProcessor& proc)
    : processor (proc)
{
    const char* modes[] = { "Steps", "Velocity", "Chance", "Ratchet", "Locks" };
    for (int i = 0; i < 5; ++i)
    {
        auto* button = modeButtons.add (new juce::TextButton (modes[i]));
        button->onClick = [this, i] { setEditMode ((EditMode) i); };
        addAndMakeVisible (button);
    }
    allPadsButton.onClick = [this] { setAllPads (! allPads); };
    addAndMakeVisible (allPadsButton);

    randomizeButton.onClick = [this] { processor.randomizePattern(); };
    addAndMakeVisible (randomizeButton);
    clearButton.onClick = [this] { processor.clearPattern(); };
    addAndMakeVisible (clearButton);

    densityLabel.setText ("Density", juce::dontSendNotification);
    densityLabel.setBorderSize ({});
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
    dragWavsButton.makeFiles = [this, folder]
    {
        juce::StringArray paths;
        for (const auto& file : processor.exportWavs (folder()))
            paths.add (file.getFullPathName());
        return paths;
    };
    addAndMakeVisible (dragMidiButton);
    addAndMakeVisible (dragWavsButton);

    setEditMode (EditMode::steps);
}

void SequencerGridComponent::update()
{
    if (! densitySlider.isMouseButtonDown())
        densitySlider.setValue (processor.getPatternDensity(), juce::dontSendNotification);
    repaint (gridArea);
}

void SequencerGridComponent::setEditMode (EditMode mode)
{
    editMode = mode;
    for (int i = 0; i < modeButtons.size(); ++i)
        modeButtons[i]->setToggleState (i == (int) mode, juce::dontSendNotification);
    repaint();
    if (onViewChanged)
        onViewChanged();
}

void SequencerGridComponent::setAllPads (bool all)
{
    allPads = all;
    allPadsButton.setToggleState (all, juce::dontSendNotification);
    if (onViewChanged)
        onViewChanged();
    repaint();
}

void SequencerGridComponent::setSelectedPad (int pad)
{
    selectedPad = pad;
    repaint();
}

void SequencerGridComponent::setPadWaveformData (int pad, SampleData::Ptr sample, int start, int length)
{
    auto& p = peaks[(size_t) pad];
    p.columns.clear();
    if (sample != nullptr)
        p.find (sample->buffer, start, length, 40);
    repaint();
}

juce::Rectangle<int> SequencerGridComponent::rowBounds (int row) const
{
    const int n = numRows(), h = gridArea.getHeight() + gap;
    const int top = gridArea.getY() + row * h / n;
    return { gridArea.getX(), top, gridArea.getWidth(), (row + 1) * h / n - row * h / n - gap };
}

juce::Rectangle<int> SequencerGridComponent::toggleBounds (int row, bool solo) const
{
    auto area = nameBounds (row).reduced (5, 3);
    const int size = juce::jmin (20, area.getHeight());
    auto both = area.removeFromRight (2 * size + 3);
    return (solo ? both.removeFromRight (size) : both.removeFromLeft (size)).withSizeKeepingCentre (size, size);
}

juce::Rectangle<int> SequencerGridComponent::getCellBounds (int row, int step) const
{
    const auto area = rowBounds (row).withTrimmedLeft (nameWidth + gap);
    const int w = area.getWidth() + gap;
    return { area.getX() + step * w / numSteps, area.getY(), (step + 1) * w / numSteps - step * w / numSteps - gap, area.getHeight() };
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

void SequencerGridComponent::paint (juce::Graphics& g)
{
    theme::drawPanel (g, getLocalBounds());
    const int now = processor.isSequencerRunning() ? processor.getCurrentActiveStep() : -1;

    for (int row = 0; row < numRows(); ++row)
    {
        const int pad = padOfRow (row);
        const bool lit = processor.isPadPlaying (pad);
        const auto name = nameBounds (row);
        theme::drawBox (g, name.toFloat(), lit ? theme::ink : roleColour (pad), 5.0f, allPads && pad == selectedPad ? 4.0f : 2.0f);
        const auto colour = lit ? theme::panel : theme::ink;
        const auto muteBox = toggleBounds (row, false), soloBox = toggleBounds (row, true);
        g.setColour (colour.withAlpha (0.7f));
        peaks[(size_t) pad].draw (g, name.reduced (5, 4).withRight (muteBox.getX() - 4).removeFromRight (40).toFloat());
        g.setColour (colour);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (juce::String (pad + 1) + " " + roleName (pad), name.reduced (8, 0), juce::Justification::centredLeft, false);

        // Mute and solo
        const auto font = theme::font (juce::jmin (12.0f, (float) muteBox.getHeight() * 0.7f), theme::Weight::bold);
        for (auto [box, on, fill, letter] : { std::tuple { muteBox, processor.isPadMuted (pad), theme::ink, "M" },
                                              std::tuple { soloBox, processor.isPadSoloed (pad), theme::solo, "S" } })
        {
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
            {
                juce::Graphics::ScopedSaveState faded (g);
                if (! audible)
                    g.beginTransparencyLayer (0.35f);
                paintStep (g, cell, processor.getSequencerStep (pad, step), roleColour (pad), step, step == now);
                if (! audible)
                    g.endTransparencyLayer();
            }
            if (editMode == EditMode::locks && pad == selectedPad && step == lockStep)
            {
                g.setColour (theme::chosen);
                g.drawRoundedRectangle (cell.reduced (1.5f), 5.0f, 3.0f);
            }
        }
    }
}

void SequencerGridComponent::resized()
{
    auto area = getLocalBounds().reduced (10, 8);
    auto bar = area.removeFromTop (28);
    area.removeFromTop (8);
    gridArea = area;

    for (auto* button : modeButtons)
    {
        button->setBounds (bar.removeFromLeft (66));
        bar.removeFromLeft (4);
    }
    bar.removeFromLeft (12);
    allPadsButton.setBounds (bar.removeFromLeft (72));

    for (auto [component, w] : { std::pair<juce::Component*, int> { &dragWavsButton, 84 }, { &dragMidiButton, 82 }, { &clearButton, 56 },
                                 { &densitySlider, 90 }, { &densityLabel, 48 }, { &randomizeButton, 130 } })
    {
        component->setBounds (bar.removeFromRight (w));
        bar.removeFromRight (component == &densityLabel ? 8 : 4);
    }
}

void SequencerGridComponent::paintStep (juce::Graphics& g, juce::Rectangle<float> cell, const Step& step, juce::Colour colour, int stepIndex, bool now) const
{
    const float corner = 5.0f;
    if (! step.on)
    {
        theme::drawBox (g, cell, now ? theme::mute : theme::well, corner, stepIndex % 4 == 0 ? 2.0f : 1.0f, now ? theme::ink : theme::mute);
        return;
    }

    float amount = (float) step.velocity / 127.0f;
    juce::String text;
    if (editMode == EditMode::velocity)
    {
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
        text = juce::String::fromUTF8 ("\xc3\x97") + juce::String (step.ratchet);
    }

    {
        juce::Graphics::ScopedSaveState saved (g);
        juce::Path clip;
        clip.addRoundedRectangle (cell.reduced (1.0f), corner);
        g.reduceClipRegion (clip);
        g.fillAll (now ? theme::panel : theme::stepOn);
        g.setColour (colour);
        g.fillRect (cell.withTop (cell.getBottom() - cell.getHeight() * amount));

        // Ratchets as divisions, a chance as an open corner
        g.setColour (theme::ink);
        for (int i = 1; i < step.ratchet; ++i)
            g.fillRect (cell.getX() + cell.getWidth() * (float) i / (float) step.ratchet - 0.75f, cell.getY(), 1.5f, cell.getHeight());
        if (step.chance < 100 && editMode == EditMode::steps)
        {
            const float size = juce::jmin (14.0f, cell.getHeight() * 0.5f);
            juce::Path open;
            open.addTriangle (cell.getRight() - size, cell.getY(), cell.getRight(), cell.getY(), cell.getRight(), cell.getY() + size);
            g.fillPath (open);
        }
    }
    g.setColour (theme::ink);
    g.drawRoundedRectangle (cell.reduced (1.0f), corner, now ? 4.0f : 2.0f);

    if (step.locks.any())
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withPosition (cell.getX() + 5.0f, cell.getY() + 5.0f));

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

void SequencerGridComponent::mouseDown (const juce::MouseEvent& e)
{
    pressedPad = -1;
    if (! findCell (e.getPosition(), pressedPad, pressedStep))
    {
        pressedPad = -1;
        for (int row = 0; row < numRows(); ++row)
        {
            if (! nameBounds (row).contains (e.getPosition()))
                continue;
            const int pad = padOfRow (row);
            if (toggleBounds (row, false).expanded (1).contains (e.getPosition()))
                processor.setPadMuted (pad, ! processor.isPadMuted (pad));
            else if (toggleBounds (row, true).expanded (1).contains (e.getPosition()))
                processor.setPadSoloed (pad, ! processor.isPadSoloed (pad));
            else if (e.mods.isPopupMenu())
                showRowMenu (pad);
            else if (onPadClicked)
                onPadClicked (pad);
            repaint();
        }
        return;
    }
    if (editMode == EditMode::locks)
        lockStep = pressedStep;
    if (onStepPressed)
        onStepPressed (pressedPad);

    patternAtPress = processor.getPattern();
    auto step = processor.getSequencerStep (pressedPad, pressedStep);

    if (editMode == EditMode::locks)
    {
        step.on = true;
        processor.setSequencerStep (pressedPad, pressedStep, step);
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
    else if (editMode == EditMode::ratchet && ! e.mods.isShiftDown())
    {
        step.ratchet = step.ratchet % maxRatchet + 1;
        processor.setSequencerStep (pressedPad, pressedStep, step);
        patternAtPress = processor.getPattern();
    }
    repaint();
}

void SequencerGridComponent::showRowMenu (int pad)
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Pad " + juce::String (pad + 1) + " " + roleName (pad));
    menu.addItem ("Randomise this row", [this, pad] { processor.randomizeRow (pad); repaint(); });
    menu.addItem ("Clear this row", [this, pad] { processor.clearRow (pad); repaint(); });
    menu.addSeparator();
    menu.addItem ("Mute", true, processor.isPadMuted (pad), [this, pad] { processor.setPadMuted (pad, ! processor.isPadMuted (pad)); repaint(); });
    menu.addItem ("Solo", true, processor.isPadSoloed (pad), [this, pad] { processor.setPadSoloed (pad, ! processor.isPadSoloed (pad)); repaint(); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition() }));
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
