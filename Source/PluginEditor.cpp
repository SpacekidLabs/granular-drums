#include "PluginProcessor.h"
#include "PluginEditor.h"

GranularDrumsEditor::GranularDrumsEditor (GranularDrumsProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), padGrid (p), sequencerGrid (p),
      globalPitchKnob (p.getAPVTS(), "globalPitch", "PITCH MACRO", " st"),
      globalDecayKnob (p.getAPVTS(), "globalDecay", "DECAY MACRO", "x"),
      distortionDriveKnob (p.getAPVTS(), "distortionDrive", "DRIVE"),
      distortionOutputKnob (p.getAPVTS(), "distortionOutput", "LEVEL")
{
    setLookAndFeel (&customLookAndFeel);

    addAndMakeVisible (waveformDisplay);
    addAndMakeVisible (padGrid);
    addChildComponent (sequencerGrid);
    
    // Navigation Tabs Setup
    samplerTabButton.setButtonText ("SAMPLER");
    samplerTabButton.setToggleState (true, juce::dontSendNotification);
    samplerTabButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    samplerTabButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFC4A673")); // Muted brass
    samplerTabButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFA0A0A0"));
    samplerTabButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF121212"));
    addAndMakeVisible (samplerTabButton);
    samplerTabButton.onClick = [this] { setTabActive (Tab::sampler); };

    sequencerTabButton.setButtonText ("SEQUENCER");
    sequencerTabButton.setToggleState (false, juce::dontSendNotification);
    sequencerTabButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    sequencerTabButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFC4A673"));
    sequencerTabButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFA0A0A0"));
    sequencerTabButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF121212"));
    addAndMakeVisible (sequencerTabButton);
    sequencerTabButton.onClick = [this] { setTabActive (Tab::sequencer); };

    engineTabButton.setButtonText ("ENGINE");
    engineTabButton.setToggleState (false, juce::dontSendNotification);
    engineTabButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    engineTabButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFC4A673"));
    engineTabButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFA0A0A0"));
    engineTabButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF121212"));
    addAndMakeVisible (engineTabButton);
    engineTabButton.onClick = [this] { setTabActive (Tab::engine); };

    saveKitButton.onClick = [this] { chooseKit (true); };
    loadKitButton.onClick = [this] { chooseKit (false); };
    addAndMakeVisible (saveKitButton);
    addAndMakeVisible (loadKitButton);

    globalRandomButton.setButtonText ("GLOBAL RANDOMIZE");
    globalRandomButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FFFF9F1C"));
    globalRandomButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FF0C0C0C"));
    globalRandomButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFEFEBE0"));
    globalRandomButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FF0C0C0C"));
    addAndMakeVisible (globalRandomButton);
    globalRandomButton.onClick = [this] { audioProcessor.randomizeAllPads(); };
    
    addAndMakeVisible (globalPitchKnob);
    addAndMakeVisible (globalDecayKnob);

    auto addEngineKnob = [this] (const char* id, const char* text, const char* suffix)
    {
        addChildComponent (engineKnobs.add (new Knob (audioProcessor.getAPVTS(), id, text, suffix)));
    };

    addEngineKnob ("variation", "VARIATION", "");
    addEngineKnob ("directToGrains", "DIRECT / GRAINS", "");
    addEngineKnob ("globalFilterSweepTime", "SWEEP TIME", " s");
    addEngineKnob ("globalPitchSweepDepth", "SWEEP DEPTH", " st");

    auto addPadKnob = [this] (const char* id, const char* text, const char* suffix)
    {
        auto knob = std::make_unique<Knob> (audioProcessor.getAPVTS(), id + juce::String (selectedPad), text, suffix);
        addChildComponent (*knob);
        padKnobs.push_back ({ std::move (knob), id });
    };

    addPadKnob ("pitch", "PITCH", " st");
    addPadKnob ("attack", "ATTACK", " ms");
    addPadKnob ("hold", "HOLD", " ms");
    addPadKnob ("decay", "DECAY", " s");
    addPadKnob ("body", "BODY", "");
    addPadKnob ("level", "LEVEL", " dB");
    addPadKnob ("pan", "PAN", "");
    addPadKnob ("choke", "CHOKE", "");
    addPadKnob ("cutoff", "CUTOFF", " Hz");
    addPadKnob ("resonance", "RESONANCE", "");
    addPadKnob ("drive", "DRIVE", "");
    addPadKnob ("grainSize", "GRAIN SIZE", " ms");
    addPadKnob ("grainSpray", "GRAIN SPRAY", " ms");
    addPadKnob ("grainDensity", "DENSITY", " /s");
    addPadKnob ("grainReverse", "REVERSE", "");

    for (int i = 0; i < numPads; ++i)
    {
        auto* button = padSelectButtons.add (new juce::TextButton (juce::String (i + 1)));
        button->setColour (juce::TextButton::buttonOnColourId, roleColour (i));
        button->onClick = [this, i] { selectPad (i); };
        addChildComponent (button);
    }

    // Master Distortion setup
    distortionEnableButton.setButtonText ("MACKITY");
    distortionEnableButton.setClickingTogglesState (true);
    distortionEnableButton.setColour (juce::TextButton::buttonColourId, juce::Colour::fromString ("#FF252525"));
    distortionEnableButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour::fromString ("#FFAC4444")); // Vintage warm lamp red
    distortionEnableButton.setColour (juce::TextButton::textColourOffId, juce::Colour::fromString ("#FFA0A0A0"));
    distortionEnableButton.setColour (juce::TextButton::textColourOnId, juce::Colour::fromString ("#FFEFEBE0"));
    addAndMakeVisible (distortionEnableButton);
    distortionEnableAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        audioProcessor.getAPVTS(), "distortionEnable", distortionEnableButton);

    addAndMakeVisible (distortionDriveKnob);
    addAndMakeVisible (distortionOutputKnob);

    waveformDisplay.onFileDropped = [this] (const juce::File& file)
    {
        // Tell processor to start analysis
        audioProcessor.startAnalysis (file);
    };

    waveformDisplay.onSelectionFinished = [this] (float start, float end)
    {
        if (auto* startParam = audioProcessor.getAPVTS().getParameter ("selectionStart"))
            startParam->setValueNotifyingHost (start);
        if (auto* endParam = audioProcessor.getAPVTS().getParameter ("selectionEnd"))
            endParam->setValueNotifyingHost (end);
            
        audioProcessor.updateActiveSlices();
        updateWaveforms();
    };
    
    padGrid.onPadClicked = [this] (int padIndex)
    {
        audioProcessor.triggerPad (padIndex);
        selectPad (padIndex);
    };
    
    padGrid.onPadRandomizeClicked = [this] (int padIndex) {
        audioProcessor.randomizePad (padIndex);
    };

    setResizable (true, true);
    setResizeLimits (600, 420, 1600, 1120);
    if (auto* constrainer = getConstrainer())
        constrainer->setFixedAspectRatio (1000.0 / 700.0);
        
    int width = 1000;
    int height = 700;
    auto& state = audioProcessor.getAPVTS().state;
    if (state.isValid())
    {
        width = state.getProperty ("winWidth", 1000);
        height = state.getProperty ("winHeight", 700);
    }
    setSize (width, height);

    // Initialise UI with current state if processor already has data
    updateWaveforms();
    
    selectPad (0);
    setTabActive (Tab::sampler);
    
    startTimerHz (30);
}

GranularDrumsEditor::~GranularDrumsEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void GranularDrumsEditor::loadKit (const juce::File& file)
{
    const auto error = audioProcessor.loadKit (file);
    if (error.isNotEmpty())
    {
        setTabActive (Tab::sampler);
        audioProcessor.showError (error);
    }
}

void GranularDrumsEditor::chooseKit (bool save)
{
    const juce::String pattern = juce::String ("*") + GranularDrumsProcessor::kitExtension;
    const auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    kitChooser = std::make_unique<juce::FileChooser> (save ? "Save kit" : "Load kit", save ? folder.getChildFile ("Kit" + juce::String (GranularDrumsProcessor::kitExtension)) : folder, pattern);

    using Browser = juce::FileBrowserComponent;
    const int flags = save ? Browser::saveMode | Browser::canSelectFiles | Browser::warnAboutOverwriting
                           : Browser::openMode | Browser::canSelectFiles;
    kitChooser->launchAsync (flags, [safe = juce::Component::SafePointer<GranularDrumsEditor> (this), save] (const juce::FileChooser& chooser)
    {
        const auto file = chooser.getResult();
        if (safe == nullptr || file == juce::File())
            return;
        if (! save)
        {
            safe->loadKit (file);
            return;
        }
        const auto error = safe->audioProcessor.saveKit (file.hasFileExtension (GranularDrumsProcessor::kitExtension) ? file : juce::File (file.getFullPathName() + GranularDrumsProcessor::kitExtension));
        if (error.isNotEmpty())
        {
            safe->setTabActive (Tab::sampler);
            safe->audioProcessor.showError (error);
        }
    });
}

void GranularDrumsEditor::timerCallback()
{
    waveformDisplay.setAnalysisState (audioProcessor.isAnalyzing(), audioProcessor.getAnalysisProgress());
    if (audioProcessor.getKitVersion() != shownKitVersion)
        updateWaveforms();
    
    // Update playing highlight on pads
    for (int i = 0; i < 16; ++i)
        padGrid.setPadPlaying (i, audioProcessor.isPadPlaying (i));
}

void GranularDrumsEditor::paint (juce::Graphics& g)
{
    float scale = (float) getWidth() / 1000.0f;

    // Matte flat black background
    g.fillAll (juce::Colour::fromString("#FF0C0C0C"));
    
    // Header text (scaled dynamically)
    g.setColour (juce::Colour::fromString("#FFEFEBE0"));
    g.setFont (juce::FontOptions(24.0f * scale).withStyle("Bold"));
    g.drawText ("Granular Drums", juce::roundToInt (20.0f * scale), juce::roundToInt (10.0f * scale), 
                juce::roundToInt (170.0f * scale), juce::roundToInt (30.0f * scale), 
                juce::Justification::centredLeft, true);
    
    int numOutChannels = audioProcessor.getTotalNumOutputChannels();
    juce::String channelConfig = (numOutChannels == 1) ? "MONO" : "STEREO";
    
    g.setColour (juce::Colour::fromString("#FFFF9F1C")); // Gold accent
    g.setFont (juce::FontOptions(12.0f * scale).withStyle("Bold"));
    g.drawText (channelConfig, juce::roundToInt (205.0f * scale), juce::roundToInt (17.0f * scale), 
                juce::roundToInt (80.0f * scale), juce::roundToInt (20.0f * scale), 
                juce::Justification::centredLeft, true);

    // Draw plates and labels if we are on the ENGINE tab
    if (activeTab == Tab::engine)
    {
        int headerH = juce::roundToInt (45.0f * scale);
        
        int contentW = getWidth() - juce::roundToInt (40.0f * scale); // 20px padding left/right
        int contentH = getHeight() - headerH - juce::roundToInt (30.0f * scale); // 10px top, 20px bottom padding
        int contentX = juce::roundToInt (20.0f * scale);
        int contentY = headerH + juce::roundToInt (10.0f * scale);
        
        int panelWidth = (contentW - juce::roundToInt (20.0f * scale)) / 2; // 20px gap
        
        // Draw left plate (Macros)
        int leftPanelX = contentX;
        g.setColour (juce::Colour::fromString ("#FF141414")); // Recessed plate dark charcoal
        g.fillRoundedRectangle ((float)leftPanelX, (float)contentY, (float)panelWidth, (float)contentH, 8.0f * scale);
        g.setColour (juce::Colour::fromString ("#FF222222")); // Fine border
        g.drawRoundedRectangle ((float)leftPanelX, (float)contentY, (float)panelWidth, (float)contentH, 8.0f * scale, 1.5f * scale);
        
        // Draw right plate (Mackity DSP)
        int rightPanelX = leftPanelX + panelWidth + juce::roundToInt (20.0f * scale);
        g.setColour (juce::Colour::fromString ("#FF141414"));
        g.fillRoundedRectangle ((float)rightPanelX, (float)contentY, (float)panelWidth, (float)contentH, 8.0f * scale);
        g.setColour (juce::Colour::fromString ("#FF222222"));
        g.drawRoundedRectangle ((float)rightPanelX, (float)contentY, (float)panelWidth, (float)contentH, 8.0f * scale, 1.5f * scale);
        
        // Section titles
        g.setColour (juce::Colour::fromString ("#FFC4A673")); // Gold/brass accent
        g.setFont (juce::FontOptions (16.0f * scale).withStyle ("Bold"));
        
        g.drawText ("ENGINE CONTROLS", leftPanelX, contentY + juce::roundToInt (20.0f * scale), panelWidth, juce::roundToInt (25.0f * scale),
                    juce::Justification::centred, true);

        g.drawText ("PAD " + juce::String (selectedPad + 1) + " " + roleName (selectedPad).toUpperCase(),
                    rightPanelX, contentY + juce::roundToInt (20.0f * scale), panelWidth, juce::roundToInt (25.0f * scale),
                    juce::Justification::centred, true);

        g.setFont (juce::FontOptions (13.0f * scale).withStyle ("Bold"));
        g.drawText ("MACKITY MASTER DSP", leftPanelX, mackityArea.getY() - juce::roundToInt (22.0f * scale), panelWidth, juce::roundToInt (20.0f * scale),
                    juce::Justification::centred, true);
    }
}

void GranularDrumsEditor::resized()
{
    int w = getWidth();
    int h = getHeight();
    // Only update stored size if the editor is actively showing on screen,
    // to prevent initial host layout/binding calls from overwriting the stored size.
    if (isShowing() && w >= 600 && h >= 420)
    {
        auto& state = audioProcessor.getAPVTS().state;
        if (state.isValid())
        {
            state.setProperty ("winWidth", w, nullptr);
            state.setProperty ("winHeight", h, nullptr);
        }
    }

    float scale = (float) getWidth() / 1000.0f;
    auto bounds = getLocalBounds();
    
    // Header space layout
    int headerH = juce::roundToInt (45.0f * scale);
    auto headerBounds = bounds.removeFromTop (headerH);
    
    int tabW = juce::roundToInt (90.0f * scale);
    int tabH = juce::roundToInt (24.0f * scale);
    int gap = juce::roundToInt (10.0f * scale);
    
    headerBounds.removeFromRight (juce::roundToInt (20.0f * scale));
    
    auto r1 = headerBounds.removeFromRight (tabW).removeFromTop (tabH);
    engineTabButton.setBounds (r1.translated (0, (headerH - tabH) / 2));
    
    headerBounds.removeFromRight (gap);
    
    auto r2 = headerBounds.removeFromRight (tabW).removeFromTop (tabH);
    sequencerTabButton.setBounds (r2.translated (0, (headerH - tabH) / 2));
    
    headerBounds.removeFromRight (gap);
    
    auto r3 = headerBounds.removeFromRight (tabW).removeFromTop (tabH);
    samplerTabButton.setBounds (r3.translated (0, (headerH - tabH) / 2));

    headerBounds.removeFromRight (gap * 3);
    auto kitRow = headerBounds.withHeight (tabH).translated (0, (headerH - tabH) / 2);
    loadKitButton.setBounds (kitRow.removeFromRight (tabW));
    kitRow.removeFromRight (gap);
    saveKitButton.setBounds (kitRow.removeFromRight (tabW));

    // Handle visible layouts depending on active tab
    if (activeTab == Tab::sequencer)
    {
        sequencerGrid.setBounds (bounds.reduced (juce::roundToInt (20.0f * scale), juce::roundToInt (10.0f * scale)));
    }
    else if (activeTab == Tab::sampler)
    {
        // WaveformDisplay takes 35% of the remaining height
        waveformDisplay.setBounds (bounds.removeFromTop (juce::roundToInt (bounds.getHeight() * 0.35f))
                                         .reduced (juce::roundToInt (20.0f * scale), 0));
        
        // Spacing
        bounds.removeFromTop (juce::roundToInt (10.0f * scale));
        
        // Middle row containing macros and randomize button
        auto middleRow = bounds.removeFromTop (juce::roundToInt (35.0f * scale));
        int colW = middleRow.getWidth() / 3;
        
        globalPitchKnob.setLayout (scale, true);
        globalPitchKnob.setBounds (middleRow.removeFromLeft (colW).reduced (juce::roundToInt (10.0f * scale), 0));
        globalDecayKnob.setLayout (scale, true);
        globalDecayKnob.setBounds (middleRow.removeFromRight (colW).reduced (juce::roundToInt (10.0f * scale), 0));
        
        // Center: Randomize button
        globalRandomButton.setBounds (middleRow.reduced (juce::roundToInt (10.0f * scale), juce::roundToInt (2.0f * scale)));
        
        // Spacing
        bounds.removeFromTop (juce::roundToInt (10.0f * scale));
        
        // PadGrid takes the remaining space
        padGrid.setBounds (bounds.reduced (juce::roundToInt (20.0f * scale), 0));
    }
    else if (activeTab == Tab::engine)
    {
        // Engine Tab Layout
        int contentW = bounds.getWidth() - juce::roundToInt (40.0f * scale); // 20px padding left/right
        int contentH = bounds.getHeight() - juce::roundToInt (30.0f * scale); // 10px top, 20px bottom padding
        int contentX = bounds.getX() + juce::roundToInt (20.0f * scale);
        int contentY = bounds.getY() + juce::roundToInt (10.0f * scale);
        
        int panelWidth = (contentW - juce::roundToInt (20.0f * scale)) / 2; // 20px gap
        
        // Left Panel bounds (Macros)
        juce::Rectangle<int> leftPanelBounds (contentX, contentY, panelWidth, contentH);
        
        // Right Panel bounds (Mackity DSP)
        juce::Rectangle<int> rightPanelBounds (contentX + panelWidth + juce::roundToInt (20.0f * scale), contentY, panelWidth, contentH);
        
        // --- Left Panel Layout (Macros) ---
        auto leftArea = leftPanelBounds.reduced (juce::roundToInt (25.0f * scale));
        leftArea.removeFromTop (juce::roundToInt (35.0f * scale)); // spacer for title
        
        // Randomize button at the bottom
        auto btnArea = leftArea.removeFromBottom (juce::roundToInt (60.0f * scale));
        int btnW = juce::roundToInt (200.0f * scale);
        int btnH = juce::roundToInt (36.0f * scale);
        globalRandomButton.setBounds (btnArea.getX() + (btnArea.getWidth() - btnW) / 2,
                                      btnArea.getY() + (btnArea.getHeight() - btnH) / 2,
                                      btnW, btnH);
                                      
        // Spacing
        leftArea.removeFromBottom (juce::roundToInt (10.0f * scale));
        
        mackityArea = leftArea.removeFromBottom (juce::roundToInt (70.0f * scale));
        leftArea.removeFromBottom (juce::roundToInt (30.0f * scale)); // its title
        auto mackity = mackityArea;
        auto rEnable = mackity.removeFromLeft (mackity.getWidth() / 3).reduced (juce::roundToInt (5.0f * scale));
        distortionEnableButton.setBounds (rEnable.withSizeKeepingCentre (rEnable.getWidth(), juce::roundToInt (28.0f * scale)));
        layoutKnobs ({ &distortionDriveKnob, &distortionOutputKnob }, mackity, 2, scale);

        juce::Array<Knob*> knobs { &globalPitchKnob, &globalDecayKnob };
        for (auto* knob : engineKnobs)
            knobs.add (knob);
        layoutKnobs (knobs, leftArea, 3, scale);
        
        // --- Right Panel Layout (selected pad) ---
        auto rightArea = rightPanelBounds.reduced (juce::roundToInt (25.0f * scale));
        rightArea.removeFromTop (juce::roundToInt (30.0f * scale)); // spacer for title

        const int buttonH = juce::roundToInt (24.0f * scale);
        const int buttonGap = juce::roundToInt (4.0f * scale);
        for (int row = 0; row < 2; ++row)
        {
            auto rowArea = rightArea.removeFromTop (buttonH + buttonGap);
            const int buttonW = rowArea.getWidth() / 8;
            for (int c = 0; c < 8; ++c)
                padSelectButtons[row * 8 + c]->setBounds (rowArea.removeFromLeft (buttonW).reduced (buttonGap / 2));
        }

        rightArea.removeFromTop (juce::roundToInt (10.0f * scale));
        juce::Array<Knob*> knobsOfPad;
        for (auto& padKnob : padKnobs)
            knobsOfPad.add (padKnob.knob.get());
        layoutKnobs (knobsOfPad, rightArea, 4, scale);
    }
}

void GranularDrumsEditor::layoutKnobs (const juce::Array<Knob*>& knobs, juce::Rectangle<int> area, int columns, float scale)
{
    const int rows = (knobs.size() + columns - 1) / columns;
    const int rowH = area.getHeight() / rows;
    const int colW = area.getWidth() / columns;
    for (int i = 0; i < knobs.size(); ++i)
    {
        knobs[i]->setLayout (scale, false);
        knobs[i]->setBounds (juce::Rectangle<int> (area.getX() + (i % columns) * colW, area.getY() + (i / columns) * rowH, colW, rowH)
                                 .reduced (juce::roundToInt (8.0f * scale), juce::roundToInt (3.0f * scale)));
    }
}

void GranularDrumsEditor::setTabActive (Tab newTab)
{
    activeTab = newTab;
    
    samplerTabButton.setToggleState (activeTab == Tab::sampler, juce::dontSendNotification);
    sequencerTabButton.setToggleState (activeTab == Tab::sequencer, juce::dontSendNotification);
    engineTabButton.setToggleState (activeTab == Tab::engine, juce::dontSendNotification);
    
    // Sampler components visibility
    bool isSampler = (activeTab == Tab::sampler);
    waveformDisplay.setVisible (isSampler);
    padGrid.setVisible (isSampler);
    
    // Sequencer components visibility
    bool isSequencer = (activeTab == Tab::sequencer);
    sequencerGrid.setVisible (isSequencer);
    
    // Engine components visibility
    bool isEngine = (activeTab == Tab::engine);
    bool showMacrosAndRandom = (activeTab == Tab::sampler || activeTab == Tab::engine);
    globalRandomButton.setVisible (showMacrosAndRandom);
    globalPitchKnob.setVisible (showMacrosAndRandom);
    globalDecayKnob.setVisible (showMacrosAndRandom);

    for (auto* knob : engineKnobs)
        knob->setVisible (isEngine);

    for (auto& padKnob : padKnobs)
        padKnob.knob->setVisible (isEngine);
    for (auto* button : padSelectButtons)
        button->setVisible (isEngine);

    distortionEnableButton.setVisible (isEngine);
    distortionDriveKnob.setVisible (isEngine);
    distortionOutputKnob.setVisible (isEngine);
    
    resized();
    repaint();
}

void GranularDrumsEditor::selectPad (int padIndex)
{
    selectedPad = padIndex;
    for (auto& padKnob : padKnobs)
        padKnob.knob->attach (padKnob.id + juce::String (selectedPad));
    for (int i = 0; i < numPads; ++i)
        padSelectButtons[i]->setToggleState (i == selectedPad, juce::dontSendNotification);
    if (activeTab == Tab::engine)
        repaint();
}

void GranularDrumsEditor::updateWaveforms()
{
    shownKitVersion = audioProcessor.getKitVersion();
    const auto sample = audioProcessor.getSample();

    waveformDisplay.setSelectionRatios (audioProcessor.getAPVTS().getRawParameterValue ("selectionStart")->load(),
                                        audioProcessor.getAPVTS().getRawParameterValue ("selectionEnd")->load());
    waveformDisplay.setSample (sample);
    waveformDisplay.setMessage (audioProcessor.getLoadError());

    for (int i = 0; i < numPads; ++i)
    {
        const auto region = audioProcessor.getPadRegion (i);
        padGrid.setPadWaveformData (i, region.lengthInSamples > 0 ? sample : nullptr, region.sampleIndex, region.lengthInSamples);
    }
}

bool GranularDrumsEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    return (files.size() == 1 && files[0].endsWithIgnoreCase (GranularDrumsProcessor::kitExtension)) || waveformDisplay.isInterestedInFileDrag (files);
}

void GranularDrumsEditor::fileDragEnter (const juce::StringArray& files, int x, int y)
{
    // Convert coordinates to waveformDisplay's local space
    if (files.size() == 1 && files[0].endsWithIgnoreCase (GranularDrumsProcessor::kitExtension))
    {
        loadKit (juce::File (files[0]));
        return;
    }
    auto localPt = waveformDisplay.getLocalPoint (this, juce::Point<int> (x, y));
    waveformDisplay.fileDragEnter (files, localPt.x, localPt.y);
}

void GranularDrumsEditor::fileDragExit (const juce::StringArray& files)
{
    waveformDisplay.fileDragExit (files);
}

void GranularDrumsEditor::filesDropped (const juce::StringArray& files, int x, int y)
{
    if (files.size() == 1 && files[0].endsWithIgnoreCase (GranularDrumsProcessor::kitExtension))
    {
        loadKit (juce::File (files[0]));
        return;
    }
    auto localPt = waveformDisplay.getLocalPoint (this, juce::Point<int> (x, y));
    waveformDisplay.filesDropped (files, localPt.x, localPt.y);
}
