#include "PluginEditor.h"
#include "Fonts.h"

namespace
{
    const juce::String exportFolder = "Granular Drums export"; // where pads and loops dragged out are written
    constexpr int minWidth = 900, maxWidth = 1600;
    constexpr double aspect = (double) theme::width / (double) theme::height;
}

GranularDrumsEditor::Globals::Globals (GranularDrumsProcessor& p) : processor (p)
{
    struct Setting { const char* id; const char* name; const char* unit; };
    for (const auto& s : { Setting { "globalPitch", "Pitch", " st" }, Setting { "globalDecay", "Decay", "x" }, Setting { "variation", "Variation", "%" },
                           Setting { "directToGrains", "Direct / grains", "%" }, Setting { "globalFilterSweepTime", "Time", " s" },
                           Setting { "globalPitchSweepDepth", "Depth", " st" }, Setting { "distortionDrive", "Drive", "%" } })
    {
        auto* slider = sliders.add (new ValueSlider (p, s.id, s.name, s.unit, ValueSlider::Style::knob));
        slider->showParameter();
        slider->setAccent (theme::ink);
        if (juce::String (s.id).containsIgnoreCase ("sweep")) // under the heading Sweep; said in full to a screen reader
            slider->setSpokenName ("Sweep " + juce::String (s.name).toLowerCase());
        addAndMakeVisible (slider);
    }
    level.setTitle ("Level");
    level.setSliderStyle (juce::Slider::LinearVertical);
    level.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    level.onValueChange = [this] { repaint (levelValue); };
    levelAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (p.getAPVTS(), "distortionOutput", level);
    addAndMakeVisible (level);

    const char* const tips[] = { "Every pad shapes any sound into its drum: kick, snare, hat, tom",
                                 "The sound decides more itself: its own pitch, its own filter points, and its own notes under the kick" };
    const juce::StringArray characters { "Classic", "Source" };
    for (int i = 0; i < characters.size(); ++i)
    {
        auto* b = characterButtons.add (new juce::TextButton (characters[i]));
        b->setTitle ("Character " + characters[i]);
        b->setTooltip (tips[i]);
        b->setConnectedEdges (i == 0 ? juce::Button::ConnectedOnRight : juce::Button::ConnectedOnLeft);
        b->onClick = [this, i] { characterAttachment->setValueAsCompleteGesture ((float) i); };
        addAndMakeVisible (b);
    }
    characterAttachment = std::make_unique<juce::ParameterAttachment> (*p.getAPVTS().getParameter ("character"), [this] (float v)
    {
        for (int i = 0; i < characterButtons.size(); ++i)
            characterButtons[i]->setToggleState (i == juce::roundToInt (v), juce::dontSendNotification);
    });
    characterAttachment->sendInitialUpdate();
}

// The meter falls back slowly, about 20 dB a second
void GranularDrumsEditor::Globals::updateMeter()
{
    bool changed = false;
    for (int ch = 0; ch < 2; ++ch)
    {
        const float db = juce::Decibels::gainToDecibels (processor.takeOutputPeak (ch), -60.0f);
        const float shown = juce::jmax (db, meter[(size_t) ch] - 0.7f);
        changed = changed || std::abs (shown - meter[(size_t) ch]) > 0.05f;
        meter[(size_t) ch] = shown;
    }
    if (changed)
        repaint (meterArea);
}

// Kit row 5 "Out block" (2026-12-11): Kit | Sweep in one box, then Out: Drive
// (Mackity, always on), and Level as a fader beside the output meter
void GranularDrumsEditor::Globals::paint (juce::Graphics& g)
{
    theme::drawPanel (g, mainBox);
    theme::drawPanel (g, outBox);
    for (const auto& [area, title] : { std::pair { kitTitle, juce::String ("Kit") }, { sweepTitle, "Sweep" }, { outTitle, "Out" } })
    {
        g.setColour (theme::ink);
        g.setFont (theme::font (13.0f, theme::Weight::bold));
        g.drawText (title, area, juce::Justification::centredLeft, false);
    }
    g.setColour (theme::mute);
    g.setFont (theme::font (11.0f, theme::Weight::demi));
    g.drawText ("ALL PADS", kitTitle.withTrimmedLeft (28), juce::Justification::centredLeft, false);
    g.setColour (theme::ink);
    g.fillRect (divider, mainBox.getY() + 12, 2, mainBox.getHeight() - 24);

    // Two bars, -60 to 0 dB
    const int barW = 8;
    for (int ch = 0; ch < 2; ++ch)
    {
        const auto bar = meterArea.withWidth (barW).translated (ch * (barW + 4), 0).toFloat();
        g.setColour (theme::well);
        g.fillRoundedRectangle (bar, 3.0f);
        const float share = juce::jlimit (0.0f, 1.0f, (meter[(size_t) ch] + 60.0f) / 60.0f);
        if (share > 0.0f)
        {
            g.setColour (meter[(size_t) ch] > -0.5f ? juce::Colour (0xffe0533d) : theme::ink);
            g.fillRoundedRectangle (bar.withTop (bar.getBottom() - bar.getHeight() * share), 3.0f);
        }
    }
    // Named and valued like the knobs beside them
    g.setColour (theme::ink);
    g.setFont (theme::font (12.0f));
    g.drawText ("Level", levelName, juce::Justification::centred, false);
    g.drawText ("Character", characterName, juce::Justification::centred, false);
    g.setFont (theme::font (13.0f, theme::Weight::demi));
    g.drawText (juce::String (juce::roundToInt (level.getValue() * 100.0)) + "%", levelValue, juce::Justification::centred, false);
}

// Every knob in the row gets the same column, Drive included; Level is one more
// column with its name and value on the knobs' lines
void GranularDrumsEditor::Globals::resized()
{
    constexpr int pad = 14, boxGap = 10, divide = 32, levelW = 72;
    const int knobW = (getWidth() - 4 * pad - boxGap - divide - levelW) / 7;
    mainBox = getLocalBounds().withWidth (2 * pad + 6 * knobW + divide);
    outBox = getLocalBounds().withLeft (mainBox.getRight() + boxGap);

    auto area = mainBox.reduced (pad, 6);
    auto section = [&] (int width, juce::Rectangle<int>& title)
    {
        auto s = area.removeFromLeft (width);
        title = s.removeFromTop (18);
        return s;
    };
    auto kit = section (4 * knobW, kitTitle);
    // The kit's four knobs stand closer, so that Character fits beside them
    constexpr int characterW = 124, overlap = 2;
    auto choice = kit.removeFromRight (characterW);
    const int kitKnobW = (kit.getWidth() - 4) / 4;
    for (int i = 0; i < 4; ++i)
        sliders[i]->setBounds (kit.removeFromLeft (kitKnobW));
    choice.removeFromBottom (18); // the switch says its value itself
    characterName = choice.removeFromBottom (16);
    const auto face2 = choice.withSizeKeepingCentre (characterW, 28);
    const int half = (characterW + overlap) / 2;
    characterButtons[0]->setBounds (face2.withWidth (half));
    characterButtons[1]->setBounds (face2.withLeft (face2.getX() + half - overlap));
    divider = area.getX() + divide / 2 - 1;
    area.removeFromLeft (divide);
    auto sweep = section (2 * knobW, sweepTitle);
    for (int i = 4; i < 6; ++i)
        sliders[i]->setBounds (sweep.removeFromLeft (knobW));

    auto out = outBox.reduced (pad, 6);
    outTitle = out.removeFromTop (18);
    sliders[6]->setBounds (out.removeFromLeft (knobW));
    auto column = out.withSizeKeepingCentre (levelW, out.getHeight());
    levelValue = column.removeFromBottom (16);
    column.removeFromBottom (2);
    levelName = column.removeFromBottom (16);
    auto face = column.withTop (outBox.getY() + 14).withTrimmedBottom (4);
    face = face.withSizeKeepingCentre (52, face.getHeight());
    meterArea = face.removeFromLeft (20);
    face.removeFromLeft (6);
    level.setBounds (face.removeFromLeft (26));
}

GranularDrumsEditor::GranularDrumsEditor (GranularDrumsProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), globals (p), padGrid (p), padPanel (p), effectsPage (p), mixerPage (p), sequencer (p), lockStrip (p)
{
    setLookAndFeel (&lookAndFeel);
    addAndMakeVisible (content);

    // Font round F2 (2026-12-11): the title in Space Grotesk Bold, built in
    static const auto titleFace = juce::Typeface::createSystemTypefaceFor (Fonts::spacegrotesklatin700normal_ttf, Fonts::spacegrotesklatin700normal_ttfSize);
    title.setFont (juce::Font (juce::FontOptions (titleFace).withPointHeight (19.0f)));
    title.setText ("Granular Drums", juce::dontSendNotification);
    title.setBorderSize ({});

    // Top bar round (2026-12-24, 2 "Icons only" with 4 "One box for the kit"): all that is
    // the kit's in one box, then the recording, the pages, and Play | BPM | Sync
    previousKitButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    kitButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    nextKitButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    saveKitButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    randomKitButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    for (auto [button, glyph] : { std::pair<juce::Button*, const char*> { &kitButton, "kit" }, { &saveKitButton, "save" }, { &randomKitButton, "random" }, { &soundsButton, "sound" },
                                  { &padsButton, "pads" }, { &mixerButton, "mixer" }, { &syncButton, "sync" } })
        button->getProperties().set ("glyph", glyph);
    kitButton.getProperties().set ("icon", "menu");
    effectsButton.getProperties().set ("shown", "FX");
    saveKitButton.setTooltip ("Save this kit");
    padsButton.setTooltip ("Pads");
    mixerButton.setTooltip ("Mixer");
    effectsButton.setTooltip ("Effects");
    previousKitButton.getProperties().set ("icon", "previous");
    nextKitButton.getProperties().set ("icon", "next");
    playButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    playButton.getProperties().set ("icon", "play");
    bpmSlider.getProperties().set ("joined", true);
    syncButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    syncButton.setTooltip ("Sync. On: follows the DAW's tempo and transport. Off: the plugin's own tempo, with Play");
    syncButton.onClick = [this] { audioProcessor.setOwnClock (! audioProcessor.isOwnClock()); };
    undoButton.getProperties().set ("icon", "undo");
    soundsButton.getProperties().set ("icon", "menu");
    soundsButton.setTooltip ("Factory sounds. Drop a WAV on the plugin for your own");

    soundsButton.onClick = [this] { chooseSound(); };
    kitButton.onClick = [this] { showKitMenu(); };
    previousKitButton.onClick = [this] { stepKit (-1); };
    nextKitButton.onClick = [this] { stepKit (1); };
    previousKitButton.setTooltip ("Previous kit");
    nextKitButton.setTooltip ("Next kit");
    saveKitButton.onClick = [this] { saveKit(); };
    randomKitButton.onClick = [this]
    {
        if (juce::ModifierKeys::currentModifiers.isAltDown())
            audioProcessor.randomizeAllPads();
        else
            audioProcessor.randomizeKitAndSound();
    };
    randomKitButton.setTooltip ("A random factory sound with new pads. Option-click (Alt-click): new pads, same sound");
    undoButton.onClick = [this] { audioProcessor.undo(); };
    undoButton.setTooltip ("Undo the last change (Cmd+Z)");
    playButton.onClick = [this] { audioProcessor.setSequencerPlaying (! audioProcessor.isSequencerPlaying()); };

    bpmSlider.setTitle ("BPM");
    bpmSlider.setSliderStyle (juce::Slider::LinearBar);
    bpmSlider.setRange (60.0, 240.0, 1.0);
    bpmSlider.setTextValueSuffix (" BPM");
    bpmSlider.setValue (audioProcessor.getSequencerBpm(), juce::dontSendNotification);
    bpmSlider.onValueChange = [this] { audioProcessor.setSequencerBpm (bpmSlider.getValue()); };

    waveform.onSelectionFinished = [this] (float start, float end)
    {
        auto& state = audioProcessor.getAPVTS();
        audioProcessor.beginEdit();
        state.getParameter ("selectionStart")->setValueNotifyingHost (start);
        state.getParameter ("selectionEnd")->setValueNotifyingHost (end);
        audioProcessor.updateActiveSlices();
        audioProcessor.endEdit();
        updateSound();
    };
    waveform.onPadFlagClicked = [this] (int pad) { selectPad (pad); };

    auto hit = [this] (int pad)
    {
        audioProcessor.triggerPad (pad);
        selectPad (pad);
    };
    padGrid.onPadClicked = hit;
    sequencer.onPadClicked = hit;
    padPanel.getBrowser().onDragged = [this] (const juce::File& file, const juce::MouseEvent& e, bool dropped)
    {
        soundDragged (file, content.getLocalPoint (e.eventComponent, e.getPosition()), dropped);
    };
    auto& strip = sequencer.getModStrip();
    strip.onSourceChosen = [this] { showModulation(); };
    padPanel.onSourceUsed = [this] (int source)
    {
        if (sequencer.getEditMode() == SequencerGridComponent::EditMode::mod)
            sequencer.getModStrip().setSource (source);
    };
    strip.onDragged = [this] (int source, const juce::MouseEvent& e, bool dropped)
    {
        auto& modStrip = sequencer.getModStrip();
        const int target = padPanel.isVisible() ? padPanel.targetAt (padPanel.getLocalPoint (&modStrip, e.getPosition())) : -1;
        padPanel.setDropTarget (dropped ? -1 : target);
        dragOverlay.source = dropped ? -1 : source;
        dragOverlay.from = content.getLocalPoint (&modStrip, modStrip.pillBounds (source).toFloat().getCentre());
        dragOverlay.to = content.getLocalPoint (&modStrip, e.position);
        dragOverlay.repaint();
        if (dropped && target >= 0)
        {
            showModulation(); // to this pad or the whole kit, as chosen now
            padPanel.connect (source, target);
        }
    };
    sequencer.onStepPressed = [this] (int pad) { selectPad (pad); };
    sequencer.onViewChanged = [this]
    {
        if (sequencer.isShowingAllPads() || sequencer.getEditMode() == SequencerGridComponent::EditMode::mod)
            page = Page::pads; // all pads takes the room the other pages were in; the modulation needs the knobs
        layout();
        updatePadPanel();
    };

    // Effects page (2026-12-17) and Mixer (2026-12-22): Pads | Mixer | Effects beside Random
    padsButton.setConnectedEdges (juce::Button::ConnectedOnRight);
    mixerButton.setConnectedEdges (juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    effectsButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    padsButton.onClick = [this] { showPage (Page::pads); };
    mixerButton.onClick = [this] { showPage (Page::mixer); };
    effectsButton.onClick = [this] { showPage (Page::effects); };
    padsButton.setTooltip ("The pads and the chosen pad's settings");
    mixerButton.setTooltip ("Every pad's level, pan and sends, and two send channels with effects of their own");
    effectsButton.setTooltip ("Kit effects: up to five signature effects on the whole kit, after Out");
    content.addAndMakeVisible (padsButton);
    content.addAndMakeVisible (mixerButton);
    content.addAndMakeVisible (effectsButton);
    content.addChildComponent (effectsPage);
    content.addChildComponent (mixerPage);
    mixerPage.onPadClicked = hit;
    mixerPage.onPadSelected = [this] (int pad) { selectPad (pad); };

    for (juce::Component* c : std::initializer_list<juce::Component*> { &title, &logo, &soundsButton, &previousKitButton, &kitButton, &nextKitButton, &saveKitButton, &randomKitButton, &undoButton, &playButton, &bpmSlider,
                                                                        &syncButton, &waveform, &globals, &padGrid, &padPanel, &sequencer })
        content.addAndMakeVisible (c);
    content.addChildComponent (lockStrip);
    content.addAndMakeVisible (dragOverlay);
    content.addChildComponent (updateBanner); // shows itself when a newer version is out

    sendLookAndFeelChange(); // the sliders made their text boxes before they had a parent
    addChildComponent (tooltips); // last, so tips show above everything
    tooltips.setLookAndFeel (&lookAndFeel);
    layout();
    updateSound();
    selectPad (0);
    timerCallback();

    setWantsKeyboardFocus (true);
    setResizable (true, true);
    setResizeLimits (minWidth, juce::roundToInt (minWidth / aspect), maxWidth, juce::roundToInt (maxWidth / aspect));
    getConstrainer()->setFixedAspectRatio (aspect);

    // A session opens at its own size; a new one at the size you last used anywhere
    const int lastUsed = windowSizeFile().loadFileAsString().getIntValue();
    const int width = juce::jlimit (minWidth, maxWidth, (int) audioProcessor.getAPVTS().state.getProperty ("winWidth", lastUsed > 0 ? lastUsed : theme::width));
    setSize (width, juce::roundToInt (width / aspect));
    startTimerHz (30);
}

GranularDrumsEditor::~GranularDrumsEditor()
{
    stopTimer();
    tooltips.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void GranularDrumsEditor::paint (juce::Graphics& g) { g.fillAll (theme::ground); }

void GranularDrumsEditor::resized()
{
    content.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) theme::width));

    // Not while the host is still setting the editor up
    auto& state = audioProcessor.getAPVTS().state;
    if (isShowing() && getWidth() >= minWidth && state.isValid())
    {
        state.setProperty ("winWidth", getWidth(), nullptr);
        state.setProperty ("winHeight", getHeight(), nullptr);
        const auto file = windowSizeFile();
        if (file.loadFileAsString().getIntValue() != getWidth() && file.getParentDirectory().createDirectory())
            file.replaceWithText (juce::String (getWidth()));
    }
}

// The window width you last set, for every new Granular Drums
juce::File GranularDrumsEditor::windowSizeFile()
{
    const auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    return base.getChildFile ("Application Support/SpaceKidLabs/Granular Drums/window width.txt");
   #else
    return base.getChildFile ("SpaceKidLabs/Granular Drums/window width.txt");
   #endif
}

void GranularDrumsEditor::layout()
{
    content.setBounds (0, 0, theme::width, theme::height);

    constexpr int gap = 10;
    auto area = content.getLocalBounds().reduced (14);
    auto head = area.removeFromTop (40).withSizeKeepingCentre (area.getWidth(), 28);
    title.setBounds (head.removeFromLeft (juce::roundToInt (juce::GlyphArrangement::getStringWidth (title.getFont(), title.getText())) + 14));
    logo.setBounds (head.removeFromLeft (112).withSizeKeepingCentre (112, 26));
    // Right to left; a space of -2 joins two segments (their outlines overlap)
    for (auto [component, w, space] : { std::tuple<juce::Component*, int, int> { &undoButton, 32, 14 }, { &syncButton, 34, -2 }, { &bpmSlider, 72, -2 }, { &playButton, 36, 14 },
                                        { &effectsButton, 38, -2 }, { &mixerButton, 38, -2 }, { &padsButton, 38, 14 }, { &soundsButton, 175, 14 },
                                        { &randomKitButton, 32, -2 }, { &saveKitButton, 32, -2 },
                                        { &nextKitButton, 24, -2 }, { &kitButton, 175, -2 }, { &previousKitButton, 24, 0 } })
    {
        component->setBounds (head.removeFromRight (w));
        if (space < 0)
            head.setRight (head.getRight() - space);
        else
            head.removeFromRight (space);
    }

    area.removeFromTop (gap);
    waveform.setBounds (area.removeFromTop (96));
    dragOverlay.setBounds (content.getLocalBounds());
    area.removeFromTop (gap);
    auto underWaveform = area;
    globals.setBounds (area.removeFromTop (112));
    area.removeFromTop (gap);

    const bool all = sequencer.isShowingAllPads();
    const bool locks = all && sequencer.getEditMode() == SequencerGridComponent::EditMode::locks;
    globals.setVisible (page != Page::mixer);
    padGrid.setVisible (! all && page == Page::pads);
    padPanel.setVisible (! all && page == Page::pads);
    effectsPage.setVisible (! all && page == Page::effects);
    mixerPage.setVisible (! all && page == Page::mixer);
    padsButton.setToggleState (page == Page::pads, juce::dontSendNotification);
    mixerButton.setToggleState (page == Page::mixer, juce::dontSendNotification);
    effectsButton.setToggleState (page == Page::effects, juce::dontSendNotification);
    lockStrip.setVisible (locks);
    if (locks)
    {
        lockStrip.setBounds (area.removeFromBottom (112));
        area.removeFromBottom (gap);
    }
    if (! all)
    {
        auto middle = area.removeFromTop (area.getHeight() - 132 - gap);
        area.removeFromTop (gap);
        effectsPage.setBounds (middle);
        mixerPage.setBounds (underWaveform.withBottom (middle.getBottom()));
        padGrid.setBounds (middle.removeFromLeft (400));
        middle.removeFromLeft (gap);
        padPanel.setBounds (middle);
    }
    sequencer.setBounds (area);

    // "Update available", over the bottom of the sequencer
    updateBanner.setBounds (juce::Rectangle<int> (560, 48).withCentre ({ theme::width / 2, theme::height - 38 }));
}

void GranularDrumsEditor::timerCallback()
{
    globals.updateMeter();
    waveform.setAnalysisState (audioProcessor.isAnalyzing(), audioProcessor.getAnalysisProgress());
    if (audioProcessor.getKitVersion() != shownKitVersion || audioProcessor.isSourceCharacter() != shownSource)
        updateSound();

    const bool synced = audioProcessor.isSyncedToHost();
    if (! bpmSlider.isMouseButtonDown())
        bpmSlider.setValue (synced ? audioProcessor.getHostBpm() : audioProcessor.getSequencerBpm(), juce::dontSendNotification);
    // Following the DAW the box is a readout of its tempo, not a greyed-out control
    if ((bool) bpmSlider.getProperties()["follows"] != synced)
    {
        bpmSlider.getProperties().set ("follows", synced);
        bpmSlider.setInterceptsMouseClicks (! synced, false);
        bpmSlider.setTooltip (synced ? "The DAW's tempo. Turn Sync off to set your own" : juce::String());
        bpmSlider.repaint();
    }
    syncButton.setToggleState (synced, juce::dontSendNotification);
    const auto kitName = audioProcessor.getKitName();
    kitButton.setButtonText (kitName.isEmpty() ? "Kits" : kitName);
    kitButton.setTooltip (kitName.isEmpty() ? "Factory kits and yours" : kitName);
    undoButton.setEnabled (audioProcessor.canUndo());
    const bool playing = audioProcessor.isSequencerPlaying();
    playButton.setToggleState (playing, juce::dontSendNotification);
    playButton.setButtonText (playing ? "Stop" : "Play");
    playButton.setTooltip (playing ? "Stop" : "Play the pattern");

    updateHitPictures();
    sequencer.update();
    if (padGrid.isVisible())
        padGrid.update();
    if (padPanel.isVisible())
        padPanel.update();
    if (effectsPage.isVisible())
        effectsPage.update();
    if (mixerPage.isVisible())
        mixerPage.update (globals.meter);
    if (lockStrip.isVisible())
        lockStrip.update();
}

bool GranularDrumsEditor::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0))
    {
        audioProcessor.undo();
        return true;
    }
    return false;
}

void GranularDrumsEditor::updateHitPictures()
{
    // The parameters' values, found by name once rather than 30 times a second
    if (hitParameters[0][0] == nullptr)
    {
        static const char* const padIds[] = { "pitch", "attack", "hold", "decay", "body", "grainSize", "grainSpray", "grainDensity",
                                              "grainReverse", "cutoff", "resonance", "drive", "level", "pan", "mono", "sampleStart", "sampleEnd", "sampleFade", "sampleGrains" };
        static const char* const globalIds[] = { "globalPitch", "globalDecay", "variation", "directToGrains", "globalFilterSweepTime", "globalPitchSweepDepth", "character" };
        static_assert (std::size (padIds) + std::size (globalIds) == numHitSettings);
        auto& state = audioProcessor.getAPVTS();
        for (int pad = 0; pad < numPads; ++pad)
        {
            size_t i = 0;
            for (auto* id : padIds)
                hitParameters[(size_t) pad][i++] = state.getRawParameterValue (id + juce::String (pad));
            for (auto* id : globalIds)
                hitParameters[(size_t) pad][i++] = state.getRawParameterValue (id);
        }
    }

    if (audioProcessor.getModulationVersion() != drawnModulationVersion)
    {
        drawnModulationVersion = audioProcessor.getModulationVersion();
        for (int pad = 0; pad < numPads; ++pad)
            if (const auto m = audioProcessor.getModulation (pad); ! (m == drawnModulation[(size_t) pad]))
            {
                // A source's own controls change nothing while it isn't connected
                if (m.any() || drawnModulation[(size_t) pad].any())
                    settingsDrawn[(size_t) pad] = false;
                drawnModulation[(size_t) pad] = m;
            }
    }

    int rendered = 0;
    for (int pad = 0; pad < numPads; ++pad)
    {
        HitSettings now;
        for (size_t i = 0; i < now.size(); ++i)
            now[i] = hitParameters[(size_t) pad][i]->load();
        if ((settingsDrawn[(size_t) pad] && now == drawnSettings[(size_t) pad]) || ! audioProcessor.hasPadSound (pad))
            continue;
        drawnSettings[(size_t) pad] = now;
        settingsDrawn[(size_t) pad] = true;
        hits[(size_t) pad] = audioProcessor.renderPad (pad, nullptr, 2.0); // no more is drawn
        peaksToFind |= juce::uint32 (1) << pad;
        ++rendered;
    }
    if (rendered == 0)
        return;

    // One span of time for every pad, the longest hit's, so that their lengths compare
    const double rate = audioProcessor.getSampleRate() > 0.0 ? audioProcessor.getSampleRate() : 44100.0;
    int longest = 0;
    for (const auto& hit : hits)
        longest = juce::jmax (longest, hit.getNumSamples());
    const int span = juce::jlimit (juce::roundToInt (rate * 0.25), juce::roundToInt (rate * 2.0), longest);
    if (span != hitSpan)
        peaksToFind = (juce::uint32) ((1u << numPads) - 1); // every picture is to the new scale
    hitSpan = span;

    // The others are drawn already, from the same hit at the same span
    for (int pad = 0; pad < numPads; ++pad)
    {
        if (((peaksToFind >> pad) & 1u) == 0)
            continue;
        WavePeaks big, small;
        big.findHit (hits[(size_t) pad], span, 90);
        small.findHit (hits[(size_t) pad], span, 40);
        padGrid.setPadPeaks (pad, big);
        sequencer.setPadPeaks (pad, small);
    }
    peaksToFind = 0;
}

void GranularDrumsEditor::showPage (Page newPage)
{
    page = newPage;
    if (page != Page::pads && sequencer.isShowingAllPads())
        sequencer.setAllPads (false); // calls layout
    layout();
    if (page == Page::effects)
        effectsPage.update();
    if (page == Page::mixer)
        mixerPage.update (globals.meter);
}

void GranularDrumsEditor::selectPad (int pad)
{
    selectedPad = pad;
    padGrid.setSelectedPad (pad);
    mixerPage.setSelectedPad (pad);
    waveform.setSelectedPad (pad);
    sequencer.setSelectedPad (pad);
    updatePadPanel();
}

void GranularDrumsEditor::updatePadPanel()
{
    const bool locks = sequencer.getEditMode() == SequencerGridComponent::EditMode::locks;
    padPanel.showPad (selectedPad, locks ? sequencer.getLockStep() : -1, sequencer.getLockHit());
    lockStrip.showStep (selectedPad, sequencer.getLockStep(), sequencer.getLockHit());
    showModulation();
}

void GranularDrumsEditor::showModulation()
{
    const auto& strip = sequencer.getModStrip();
    padPanel.showModulation (sequencer.getEditMode() == SequencerGridComponent::EditMode::mod ? strip.getSource() : -1, strip.isWholeKit());
}

void GranularDrumsEditor::updateSound()
{
    shownKitVersion = audioProcessor.getKitVersion();
    shownSource = audioProcessor.isSourceCharacter(); // the pads may play other slices
    const auto sample = audioProcessor.getSample();
    auto& state = audioProcessor.getAPVTS();
    waveform.setSelectionRatios (state.getRawParameterValue ("selectionStart")->load(), state.getRawParameterValue ("selectionEnd")->load());
    waveform.setSample (sample);
    soundsButton.setButtonText (sample != nullptr ? sample->name : juce::String ("Pick a sound"));
    waveform.setMessage (audioProcessor.getLoadError());

    for (int pad = 0; pad < numPads; ++pad)
    {
        const auto region = audioProcessor.getPadRegion (pad);
        waveform.setPadRegion (pad, region);
        padGrid.setOwnName (pad, audioProcessor.getOwnSoundName (pad));
        if (! audioProcessor.hasPadSound (pad))
        {
            padGrid.setPadWaveformData (pad, nullptr, 0, 0);
            sequencer.setPadWaveformData (pad, nullptr, 0, 0);
            hits[(size_t) pad] = {};
            peaksToFind |= juce::uint32 (1) << pad;
        }
        settingsDrawn[(size_t) pad] = false; // drawn again from the new sound
    }
    updateHitPictures();
}

void GranularDrumsEditor::showKitError (const juce::String& error)
{
    if (error.isNotEmpty())
        audioProcessor.showError (error);
}

void GranularDrumsEditor::chooseSound()
{
    const auto names = GranularDrumsProcessor::getFactorySounds();
    const auto sample = audioProcessor.getSample();
    juce::PopupMenu menu;
    for (int i = 0; i < names.size(); ++i)
        menu.addItem (i + 1, names[i], true, sample != nullptr && sample->name == names[i]);
    if (names.isEmpty())
        menu.addItem (-1, "No factory sounds found: drop a sound on the waveform", false, false);
    menu.setLookAndFeel (&lookAndFeel); // pop-ups in the plug-in's look
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (soundsButton).withMinimumNumColumns (2), [safe = juce::Component::SafePointer<GranularDrumsEditor> (this)] (int id)
    {
        if (safe != nullptr && id > 0)
            safe->audioProcessor.loadFactorySound (id - 1);
    });
}

void GranularDrumsEditor::showKitMenu()
{
    const auto kits = GranularDrumsProcessor::getKits();
    const auto current = audioProcessor.getKitSource();
    constexpr int openId = 100000, folderId = 100001, withPatternId = 50000;

    juce::PopupMenu menu;
    bool anyOfYours = false;
    for (size_t i = 0; i < kits.size(); ++i)
    {
        if (kits[i].factoryIndex == 0)
            menu.addSectionHeader ("Factory kits");
        if (kits[i].factoryIndex == -1 && ! anyOfYours)
        {
            menu.addSectionHeader ("Your kits");
            anyOfYours = true;
        }
        menu.addItem ((int) i + 1, kits[i].name, true, kits[i].source() == current);
    }
    if (! anyOfYours)
    {
        menu.addSectionHeader ("Your kits");
        menu.addItem (-1, "Save kit puts yours here", false, false);
    }
    menu.addSeparator();
    juce::PopupMenu withPattern;
    for (size_t i = 0; i < kits.size(); ++i)
        if (! kits[i].isInit())
            withPattern.addItem (withPatternId + (int) i, kits[i].name);
    menu.addSubMenu ("Load with its pattern", withPattern);
    menu.addItem (openId, "Open a kit file...");
    menu.addItem (folderId, "Show your kits folder");

    menu.setLookAndFeel (&lookAndFeel); // pop-ups in the plug-in's look
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (kitButton), [safe = juce::Component::SafePointer<GranularDrumsEditor> (this), kits] (int id)
    {
        if (safe == nullptr || id == 0)
            return;
        if (id == openId)
            safe->openKitFile();
        else if (id == folderId)
        {
            const auto folder = GranularDrumsProcessor::getUserKitFolder();
            folder.createDirectory();
            folder.startAsProcess();
        }
        else if (juce::isPositiveAndBelow (id - withPatternId, (int) kits.size()))
            safe->loadKit (kits[(size_t) (id - withPatternId)], true);
        else if (juce::isPositiveAndBelow (id - 1, (int) kits.size()))
            safe->loadKit (kits[(size_t) id - 1]);
    });
}

void GranularDrumsEditor::stepKit (int delta)
{
    const auto kits = GranularDrumsProcessor::getKits();
    if (kits.empty())
        return;
    const auto current = audioProcessor.getKitSource();
    const auto found = std::find_if (kits.begin(), kits.end(), [&current] (const auto& kit) { return kit.source() == current; });
    const int count = (int) kits.size();
    // From no kit, next is the first and previous the last
    const int index = found == kits.end() ? (delta > 0 ? 0 : count - 1) : (((int) (found - kits.begin()) + delta) % count + count) % count;
    loadKit (kits[(size_t) index]);
}

void GranularDrumsEditor::loadKit (const GranularDrumsProcessor::Kit& kit, bool withPattern)
{
    showKitError (audioProcessor.loadKit (kit, withPattern));
}

void GranularDrumsEditor::openKitFile()
{
    const juce::String extension = GranularDrumsProcessor::kitExtension;
    auto folder = GranularDrumsProcessor::getUserKitFolder();
    if (! folder.isDirectory())
        folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    kitChooser = std::make_unique<juce::FileChooser> ("Open kit", folder, "*" + extension);
    kitChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                             [safe = juce::Component::SafePointer<GranularDrumsEditor> (this)] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        if (safe != nullptr && file != juce::File())
            safe->showKitError (safe->audioProcessor.loadKit (file));
    });
}

void GranularDrumsEditor::saveKit()
{
    const juce::String extension = GranularDrumsProcessor::kitExtension;
    const auto folder = GranularDrumsProcessor::getUserKitFolder();
    folder.createDirectory();
    const auto name = audioProcessor.getKitName();
    kitChooser = std::make_unique<juce::FileChooser> ("Save kit", folder.getChildFile ((name.isEmpty() ? "Kit" : name) + extension), "*" + extension);

    using Browser = juce::FileBrowserComponent;
    kitChooser->launchAsync (Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting,
                             [safe = juce::Component::SafePointer<GranularDrumsEditor> (this), extension] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        safe->showKitError (safe->audioProcessor.saveKit (file.hasFileExtension (extension) ? file : juce::File (file.getFullPathName() + extension)));
    });
}

// Some Linux hosts and file managers (Flatpak DAWs, Bitwig's browser) hand over dropped files as
// file:// URIs with %20-style escapes, or with a stray \r from text/uri-list, instead of plain paths
// (granular-drums#54). Turn every entry into a plain path; ones that already are stay as they are.
static juce::StringArray droppedPaths (const juce::StringArray& files)
{
    juce::StringArray out;
    for (auto f : files)
    {
        f = f.trim();
        if (f.startsWithIgnoreCase ("file://"))
        {
            f = juce::URL::removeEscapeChars (f.substring (7));
            if (! f.startsWithChar ('/')) // file://host/path
                f = f.fromFirstOccurrenceOf ("/", true, false);
        }
        if (f.isNotEmpty())
            out.add (f);
    }
    return out;
}

bool GranularDrumsEditor::isKit (const juce::StringArray& files)
{
    const auto paths = droppedPaths (files);
    return paths.size() == 1 && paths[0].endsWithIgnoreCase (GranularDrumsProcessor::kitExtension);
}

bool GranularDrumsEditor::isInterestedInFileDrag (const juce::StringArray& files) { return isKit (files) || MainWaveformDisplay::canLoad (droppedPaths (files)); }

void GranularDrumsEditor::fileDragEnter (const juce::StringArray& files, int x, int y) { showDropPlace (files, x, y); }

// Which pad a file dropped here is for: the pad under it, or the chosen one over its panel. -1: none
int GranularDrumsEditor::padForDrop (juce::Point<int> at, bool& overPads) const
{
    overPads = false;
    if (padGrid.isVisible() && padGrid.getBounds().contains (at))
    {
        overPads = true;
        return padGrid.padAt (at - padGrid.getPosition());
    }
    if (padPanel.isVisible() && padPanel.getBounds().contains (at))
    {
        overPads = true;
        return selectedPad;
    }
    return -1;
}

void GranularDrumsEditor::showDropPlace (const juce::StringArray& files, int x, int y)
{
    bool overPads = false;
    const int pad = isKit (files) ? -1 : padForDrop (toContent (x, y), overPads);
    waveform.setDropHint (overPads ? juce::String() : isKit (files) ? "Drop to load this kit" : audioProcessor.getSample() != nullptr ? "Drop to replace the sound" : "Drop to load this sound");
    if ((int) (std::exchange (dragOverlay.overPads, overPads) != overPads) + (int) (std::exchange (dragOverlay.pad, pad) != pad) > 0)
        dragOverlay.repaint();
}

void GranularDrumsEditor::fileDragMove (const juce::StringArray& files, int x, int y) { showDropPlace (files, x, y); }

void GranularDrumsEditor::fileDragExit (const juce::StringArray&)
{
    waveform.setDropHint ({});
    dragOverlay.overPads = false;
    dragOverlay.repaint();
}

void GranularDrumsEditor::putOnPad (int pad, const juce::File& file)
{
    showKitError (audioProcessor.loadPadSound (pad, file));
    selectPad (pad);
}

// From the Files list: to a pad, or to the recording's place. Anywhere else it changes nothing
void GranularDrumsEditor::soundDragged (const juce::File& file, juce::Point<int> at, bool dropped)
{
    const bool overWave = waveform.getBounds().contains (at);
    const int pad = padGrid.getBounds().contains (at) ? padGrid.padAt (at - padGrid.getPosition()) : -1;
    waveform.setDropHint (dropped || ! overWave ? juce::String() : audioProcessor.getSample() != nullptr ? "Drop to replace the sound" : "Drop to load this sound");
    dragOverlay.overPads = ! dropped && ! overWave;
    dragOverlay.pad = pad;
    dragOverlay.file = dropped ? juce::String() : file.getFileNameWithoutExtension();
    dragOverlay.to = at.toFloat();
    dragOverlay.repaint();
    if (! dropped)
        return;
    if (overWave)
    {
        audioProcessor.startAnalysis (file);
    }
    else if (pad >= 0)
    {
        putOnPad (pad, file);
        if (padPanel.getBrowser().isAlone() && audioProcessor.getOwnSound (pad) != nullptr)
            audioProcessor.triggerPad (pad);
    }
}

void GranularDrumsEditor::DragOverlay::paint (juce::Graphics& g)
{
    if (overPads)
    {
        // Two places to drop: a pad, or the recording for the whole kit
        g.setColour (theme::ground.withAlpha (0.6f));
        g.fillRect (editor.globals.getBounds().expanded (2));
        g.fillRect (editor.sequencer.getBounds().expanded (2));
        const auto wave = editor.waveform.getBounds().toFloat();
        theme::drawBox (g, wave, theme::panel.withAlpha (0.93f), 10.0f);
        juce::Path line, dashed;
        line.addRoundedRectangle (wave.reduced (10.0f), 6.0f);
        const float dashes[] = { 7.0f, 5.0f };
        juce::PathStrokeType (2.0f).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (theme::mute);
        g.fillPath (dashed);
        g.setColour (theme::ink);
        g.setFont (theme::font (20.0f, theme::Weight::demi));
        g.drawText (editor.audioProcessor.getSample() != nullptr ? "New recording for the whole kit" : "Recording for the whole kit", wave, juce::Justification::centred, false);
        g.setColour (theme::chosen);
        g.drawRoundedRectangle (editor.padGrid.getBounds().toFloat().expanded (5.0f), 13.0f, 4.0f);
        if (pad >= 0)
        {
            const auto box = editor.padGrid.padBounds (pad).translated (editor.padGrid.getX(), editor.padGrid.getY()).toFloat();
            if (file.isEmpty()) // from the list, the file's name is at the pointer already
            {
                g.setColour (theme::panel.withAlpha (0.55f));
                g.fillRoundedRectangle (box.reduced (1.0f), 9.0f);
                g.setColour (theme::ink);
                g.setFont (theme::font (15.0f, theme::Weight::bold));
                g.drawText ("On pad " + juce::String (pad + 1), box, juce::Justification::centred, false);
            }
            g.setColour (theme::chosen);
            g.drawRoundedRectangle (box, 11.0f, 4.0f);
        }
    }

    if (file.isNotEmpty())
    {
        const auto font = theme::font (13.0f, theme::Weight::bold);
        const float w = juce::jmin (180.0f, juce::GlyphArrangement::getStringWidth (font, file) + 22.0f);
        const auto label = juce::Rectangle<float> (w, 24.0f).withPosition (to.translated (12.0f, 10.0f)).constrainedWithin (getLocalBounds().toFloat());
        theme::drawBox (g, label, theme::panel, 7.0f);
        g.setColour (theme::ink);
        g.setFont (font);
        g.drawText (file, label.reduced (9.0f, 0.0f), juce::Justification::centredLeft, true);
    }

    if (source >= 0)
    {
        juce::Path line, dashed;
        line.startNewSubPath (from);
        const float rise = juce::jmax (30.0f, std::abs (to.y - from.y) * 0.6f);
        line.cubicTo (from.translated (0.0f, -rise), to.translated (0.0f, rise * 0.6f), to);
        const float dashes[] = { 5.0f, 5.0f };
        juce::PathStrokeType (2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (theme::mod.withAlpha (0.8f));
        g.fillPath (dashed);
        ModStrip::drawPill (g, juce::Rectangle<float> ((float) ModStrip::pillWidth (source), 22.0f).withPosition (to.translated (8.0f, -34.0f)), source, true);
    }
}

void GranularDrumsEditor::filesDropped (const juce::StringArray& dropped, int x, int y)
{
    waveform.setDropHint ({});
    dragOverlay.overPads = false;
    dragOverlay.repaint();
    const auto files = droppedPaths (dropped);
    bool overPads = false;
    const int pad = isKit (files) ? -1 : padForDrop (toContent (x, y), overPads);
    if (isKit (files))
    {
        showKitError (audioProcessor.loadKit (juce::File (files[0])));
        return;
    }
    // The first sound file: some hosts' browsers drag more than one file, or a side file
    // (Ableton's .asd) along with it
    for (const auto& path : files)
        if (const juce::File file (path); file.existsAsFile() && MainWaveformDisplay::canLoad (juce::StringArray (path)))
        {
            if (! overPads)
                audioProcessor.startAnalysis (file);
            else if (pad >= 0 && ! path.contains (exportFolder)) // not a pad let go of again over the pads
                putOnPad (pad, file);
            break; // only the first
        }
}
