#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactorySounds.h"
#include "FactoryKits.h"
#include <algorithm>

namespace
{
constexpr double maxPadSeconds = 0.5;
constexpr const char* sampleStateName = "SAMPLE";
constexpr const char* currentMarkersStateName = "CURRENT_MARKERS";
constexpr const char* activeMarkersStateName = "ACTIVE_MARKERS";
constexpr const char* markerStateName = "MARKER";
constexpr const char* padStateName = "PAD";
constexpr const char* padAssignmentsStateName = "PAD_ASSIGNMENTS";

void removeChildrenWithName (juce::ValueTree& tree, const juce::Identifier& childName)
{
    for (int i = tree.getNumChildren() - 1; i >= 0; --i)
    {
        if (tree.getChild (i).hasType (childName))
            tree.removeChild (i, nullptr);
    }
}

juce::ValueTree createMarkerTree (const char* treeName, const std::vector<RegionMarker>& markers)
{
    juce::ValueTree tree (treeName);
    for (const auto& marker : markers)
    {
        juce::ValueTree markerTree (markerStateName);
        markerTree.setProperty ("sampleIndex", marker.sampleIndex, nullptr);
        markerTree.setProperty ("lengthInSamples", marker.lengthInSamples, nullptr);
        markerTree.setProperty ("confidence", marker.confidence, nullptr);
        markerTree.setProperty ("category", marker.category, nullptr);
        tree.addChild (markerTree, -1, nullptr);
    }
    return tree;
}

float getParam (const juce::ValueTree& state, const juce::String& id, float fallback)
{
    return (float) (double) state.getChildWithProperty ("id", id).getProperty ("value", fallback);
}

void setParam (juce::ValueTree& state, const juce::String& id, float value)
{
    auto param = state.getChildWithProperty ("id", id);
    if (! param.isValid())
    {
        param = juce::ValueTree ("PARAM");
        param.setProperty ("id", id, nullptr);
        state.addChild (param, -1, nullptr);
    }
    param.setProperty ("value", value, nullptr);
}

// Sessions without a version are from 0836c64 or earlier
constexpr int stateVersion = 2;

// A kit file is this, the size and the hash of the data, and the data
constexpr char kitMagic[8] = { 'G', 'D', 'K', 'I', 'T', '0', '0', '1' };

// Kept with the session, never in a kit file
constexpr const char* kitNameProperty = "kitName";
constexpr const char* kitSourceProperty = "kitSource";
constexpr const char* sessionOnlyProperties[] = { "winWidth", "winHeight", kitNameProperty, kitSourceProperty };

// "03 Night Market.gdkit" is "Night Market"; the number only orders the factory kits
juce::String kitNameFromFileName (const juce::String& fileName)
{
    auto name = fileName.upToLastOccurrenceOf (".", false, false).trim();
    const auto number = name.initialSectionContainingOnly ("0123456789");
    if (number.isNotEmpty() && name.length() > number.length() && name[number.length()] == ' ')
        name = name.substring (number.length() + 1).trim();
    return name;
}

// The factory kits in the order of their file names
std::vector<int> factoryKitResources()
{
    std::vector<int> found;
    for (int i = 0; i < FactoryKits::namedResourceListSize; ++i)
        if (juce::String::fromUTF8 (FactoryKits::originalFilenames[i]).endsWithIgnoreCase (".gdkit"))
            found.push_back (i);
    std::sort (found.begin(), found.end(), [] (int a, int b)
    {
        return juce::String::fromUTF8 (FactoryKits::originalFilenames[a]).compareNatural (juce::String::fromUTF8 (FactoryKits::originalFilenames[b])) < 0;
    });
    return found;
}

juce::int64 hashOf (const void* data, size_t size) // FNV-1a
{
    juce::uint64 hash = 14695981039346656037ull;
    for (size_t i = 0; i < size; ++i)
        hash = (hash ^ static_cast<const juce::uint8*> (data)[i]) * 1099511628211ull;
    return (juce::int64) hash;
}

void migrateState (juce::ValueTree& state)
{
    if ((int) state.getProperty ("stateVersion", 1) >= 2)
        return;

    // The output level did nothing while Mackity was off
    if (getParam (state, "distortionEnable", 1.0f) < 0.5f)
        setParam (state, "distortionOutput", 1.0f);

    // The attack was fixed, and there was no hold, no body and no choke groups
    for (int i = 0; i < numPads; ++i)
    {
        setParam (state, "attack" + juce::String (i), 1.5f);
        setParam (state, "hold" + juce::String (i), 0.0f);
        setParam (state, "body" + juce::String (i), 0.0f);
        setParam (state, "choke" + juce::String (i), 0.0f);

        // These were for all pads
        setParam (state, "grainSize" + juce::String (i), getParam (state, "globalGrainSize", 30.0f));
        setParam (state, "grainSpray" + juce::String (i), getParam (state, "globalGrainSpray", 10.0f));
        setParam (state, "resonance" + juce::String (i), juce::jlimit (0.3f, 6.0f, getParam (state, "globalFilterRes", 0.707f)));
        setParam (state, "grainReverse" + juce::String (i), getParam (state, "globalReverse", 0.1f));
    }

    // The four jitters became Variation, where 0.5 is what their defaults were
    setParam (state, "variation", juce::jlimit (0.0f, 1.0f, 0.125f * (getParam (state, "globalAnalogDrift", 0.75f) / 0.75f
                                                                      + getParam (state, "globalGrainSizeJitter", 0.2f) / 0.2f
                                                                      + getParam (state, "globalGrainPitchJitter", 1.0f)
                                                                      + getParam (state, "globalPanJitter", 0.45f) / 0.45f)));
    setParam (state, "directToGrains", getParam (state, "globalLayerBalance", 0.5f));

    // The sequencer always ran with the host
    state.getChildWithName ("SEQUENCER").setProperty ("playState", "1", nullptr);

    // Parameters that no longer exist
    for (auto* prefix : { "globalAnalogDrift", "globalGrain", "globalFilterRes", "globalPanJitter", "globalReverse", "globalLayer",
                          "globalResonator", "globalLfo", "modSrc", "modDst", "modDepth" })
        for (int i = state.getNumChildren(); --i >= 0;)
            if (state.getChild (i).getProperty ("id").toString().startsWith (prefix))
                state.removeChild (i, nullptr);
}

std::vector<RegionMarker> readMarkerTree (const juce::ValueTree& tree, int numSamplesInFile)
{
    std::vector<RegionMarker> markers;
    markers.reserve ((size_t) tree.getNumChildren());

    for (int i = 0; i < tree.getNumChildren(); ++i)
    {
        auto markerTree = tree.getChild (i);
        if (! markerTree.hasType (markerStateName))
            continue;

        RegionMarker marker;
        marker.sampleIndex = (int) markerTree.getProperty ("sampleIndex", 0);
        marker.lengthInSamples = (int) markerTree.getProperty ("lengthInSamples", 0);
        marker.confidence = (float) (double) markerTree.getProperty ("confidence", 0.0);
        marker.category = markerTree.getProperty ("category", "texture").toString();
        markers.push_back (marker);
    }

    // The first sessions stored no lengths: a region ended where the next began
    for (size_t i = 0; i < markers.size(); ++i)
        if (markers[i].lengthInSamples <= 0)
            markers[i].lengthInSamples = juce::jmax (0, (i + 1 < markers.size() ? markers[i + 1].sampleIndex : numSamplesInFile) - markers[i].sampleIndex);

    return markers;
}
}

GranularDrumsProcessor::GranularDrumsProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (BusesProperties()
                     #if ! JucePlugin_IsMidiEffect
                      #if ! JucePlugin_IsSynth
                       .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      #endif
                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                     #endif
                       ),
#else
    :
#endif
    apvts (*this, nullptr, "Parameters", createParameterLayout()),
    kitSettings (apvts),
    distortionEnable (apvts.getRawParameterValue ("distortionEnable")),
    distortionDrive (apvts.getRawParameterValue ("distortionDrive")),
    distortionOutput (apvts.getRawParameterValue ("distortionOutput"))
{
    analysisEngine.onResultReady = [this] { triggerAsyncUpdate(); };
}

GranularDrumsProcessor::~GranularDrumsProcessor()
{
    analysisEngine.cancel();
    analysisEngine.onResultReady = nullptr;
    cancelPendingUpdate();
}

void GranularDrumsProcessor::handleAsyncUpdate()
{
    AnalysisEngine::Result result;
    if (! analysisEngine.takeResult (result))
        return;

    {
        const juce::ScopedLock lock (kitLock);
        loadError = result.error;
        if (result.sample != nullptr)
            sample = result.sample;
    }

    if (result.sample != nullptr)
    {
        // Reset selection parameters to default whole-file range (0.0 to 1.0)
        if (auto* startParam = apvts.getParameter ("selectionStart"))
            startParam->setValueNotifyingHost (0.0f);
        if (auto* endParam = apvts.getParameter ("selectionEnd"))
            endParam->setValueNotifyingHost (1.0f);

        // A new sound isn't the kit any more
        apvts.state.removeProperty (kitNameProperty, nullptr);
        apvts.state.removeProperty (kitSourceProperty, nullptr);

        updateActiveSlices (true);
    }

    ++kitVersion;
}

SampleData::Ptr GranularDrumsProcessor::getSample() const
{
    const juce::ScopedLock lock (kitLock);
    return sample;
}

juce::String GranularDrumsProcessor::getLoadError() const
{
    const juce::ScopedLock lock (kitLock);
    return loadError;
}

RegionMarker GranularDrumsProcessor::getPadRegion (int padIndex) const
{
    const juce::ScopedLock lock (kitLock);
    if (sample == nullptr)
        return {};

    auto region = padSlots[padIndex].region;
    region.lengthInSamples = juce::jlimit (0, juce::jmax (0, sample->buffer.getNumSamples() - region.sampleIndex), region.lengthInSamples);
    return region;
}

void GranularDrumsProcessor::_assignSliceToPad (int padIndex)
{
    const juce::ScopedLock lock (kitLock);
    const auto region = getPadRegion (padIndex);
    if (region.lengthInSamples <= 0)
        return;

    const int length = juce::jmin (region.lengthInSamples, juce::roundToInt (sample->sampleRate * maxPadSeconds));
    padEngine.setPadSound (padIndex, new PadSound (sample->buffer, sample->sampleRate, region.sampleIndex, length, padSlots[padIndex].seed, padIndex));
}

void GranularDrumsProcessor::_clearPads()
{
    for (int i = 0; i < numPads; ++i)
        padEngine.setPadSound (i, nullptr);
}

int GranularDrumsProcessor::_createPadSoundSeed()
{
    return 1 + random.nextInt (0x3fffffff);
}

void GranularDrumsProcessor::randomizeAllPads()
{
    for (int i = 0; i < numPads; ++i)
        randomizePad (i);
}

void GranularDrumsProcessor::setPadRegion (int padIndex, const RegionMarker& region)
{
    {
        const juce::ScopedLock lock (kitLock);
        if (sample == nullptr || ! juce::isPositiveAndBelow (padIndex, numPads))
            return;
        padSlots[padIndex].region = padSlots[padIndex].home = region;
        _assignSliceToPad (padIndex);
    }
    ++kitVersion;
}

void GranularDrumsProcessor::randomizePad (int padIndex)
{
    float randomPitch = 0.0f;
    {
        const juce::ScopedLock lock (kitLock);
        const auto regions = _regionsInSelection();
        if (regions.empty() || padIndex < 0 || padIndex >= numPads)
            return;

        auto& slot = padSlots[padIndex];
        slot.region = slot.home = regions[(size_t) random.nextInt ((int) regions.size())];
        slot.seed = _createPadSoundSeed();
        randomPitch = std::round (-12.0f + random.nextFloat() * 24.0f);
        _assignSliceToPad (padIndex);
    }

    // Randomize pitch parameter between -12 and +12 semitones
    if (auto* param = apvts.getParameter ("pitch" + juce::String (padIndex)))
    {
        param->setValueNotifyingHost (param->getNormalisableRange().convertTo0to1 (randomPitch));
    }

    ++kitVersion;
}

const juce::String GranularDrumsProcessor::getName() const
{
    return JucePlugin_Name;
}

bool GranularDrumsProcessor::acceptsMidi() const
{
   #if JucePlugin_WantsMidiInput
    return true;
   #else
    return false;
   #endif
}

bool GranularDrumsProcessor::producesMidi() const
{
   #if JucePlugin_ProducesMidiOutput
    return true;
   #else
    return false;
   #endif
}

bool GranularDrumsProcessor::isMidiEffect() const
{
   #if JucePlugin_IsMidiEffect
    return true;
   #else
    return false;
   #endif
}

double GranularDrumsProcessor::getTailLengthSeconds() const
{
    double longest = 0.0;
    for (const auto& pad : kitSettings.read())
        longest = juce::jmax (longest, 0.001 * pad.attackMs + 0.001 * pad.holdMs + pad.decay * 1.3); // the decay varies by up to 30%
    return longest + 0.01;
}

int GranularDrumsProcessor::getNumPrograms()
{
    return 1;
}

int GranularDrumsProcessor::getCurrentProgram()
{
    return 0;
}

void GranularDrumsProcessor::setCurrentProgram (int index)
{
    juce::ignoreUnused (index);
}

const juce::String GranularDrumsProcessor::getProgramName (int index)
{
    juce::ignoreUnused (index);
    return {};
}

void GranularDrumsProcessor::changeProgramName (int index, const juce::String& newName)
{
    juce::ignoreUnused (index, newName);
}

void GranularDrumsProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    padEngine.prepare (sampleRate);
    sequencer.reset();
    mackityProcessor.prepareToPlay (sampleRate);
}

void GranularDrumsProcessor::releaseResources()
{
}

bool GranularDrumsProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
  #if JucePlugin_IsMidiEffect
    juce::ignoreUnused (layouts);
    return true;
  #else
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::mono()
     && layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo())
        return false;

   #if ! JucePlugin_IsSynth
    if (layouts.getMainOutputChannelSet() != layouts.getMainInputChannelSet())
        return false;
   #endif

    return true;
  #endif
}

void GranularDrumsProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    int numSamples = buffer.getNumSamples();
    double sampleRate = getSampleRate();
    if (sampleRate <= 0.0) sampleRate = 44100.0;

    // Hits are one-shot: note-offs are ignored
    blockEvents.clear();
    for (const auto metadata : midiMessages)
    {
        const auto message = metadata.getMessage();
        if (message.isNoteOn())
            blockEvents.add ({ metadata.samplePosition, message.getNoteNumber() - firstPadNote, message.getFloatVelocity(), {} });
        else if (message.isAllSoundOff())
            padEngine.allSoundOff();
    }

    // With Play on the sequencer follows the host, or its own clock if there is none
    bool currentlySynced = false;
    double currentHostBPM = 120.0;
    bool hostPlaying = false;
    StepSequencer::HostPosition position;

    if (auto* playHead = getPlayHead())
    {
        if (auto positionInfo = playHead->getPosition())
        {
            currentlySynced = true;
            currentHostBPM = positionInfo->getBpm().orFallback (120.0);
            hostPlaying = positionInfo->getIsPlaying();

            position.ppq = positionInfo->getPpqPosition().orFallback (0.0);
            position.bpm = currentHostBPM;
            if (const auto loop = positionInfo->getLoopPoints())
            {
                position.looping = positionInfo->getIsLooping();
                position.loopStart = loop->ppqStart;
                position.loopEnd = loop->ppqEnd;
            }
        }
    }

    isSyncedToHostCached.store (currentlySynced);
    hostPlayingCached.store (hostPlaying);
    hostBPMCached.store (currentHostBPM);

    if (sequencerPlaying && currentlySynced && hostPlaying)
        sequencer.processHost (position, numSamples, sampleRate, blockEvents);
    else if (sequencerPlaying && ! currentlySynced)
        sequencer.processInternal (sequencerBpm, numSamples, sampleRate, blockEvents);
    else
        sequencer.stopped();

    blockEvents.sort();
    padEngine.process (buffer, blockEvents, kitSettings.read());

    mackityProcessor.processBlock (buffer, distortionDrive->load(), distortionOutput->load(), distortionEnable->load() > 0.5f);
}

void GranularDrumsProcessor::startAnalysis (const juce::File& file)
{
    untouched = false;
    analysisEngine.startAnalysis (file);
}

juce::StringArray GranularDrumsProcessor::getFactorySounds()
{
    juce::StringArray names;
    for (int i = 0; i < FactorySounds::namedResourceListSize; ++i)
        names.add (juce::String::fromUTF8 (FactorySounds::originalFilenames[i]).upToLastOccurrenceOf (".", false, false));
    return names;
}

void GranularDrumsProcessor::loadFactorySound (int index)
{
    if (! juce::isPositiveAndBelow (index, FactorySounds::namedResourceListSize))
        return;
    untouched = false;
    int size = 0;
    const auto* data = FactorySounds::getNamedResource (FactorySounds::namedResourceList[index], size);
    analysisEngine.startAnalysis (data, (size_t) size, getFactorySounds()[index]);
}

bool GranularDrumsProcessor::_readFactorySound (const juce::String& name, SampleData& destination)
{
    const int index = getFactorySounds().indexOf (name);
    if (index < 0)
        return false;
    int size = 0;
    const auto* data = FactorySounds::getNamedResource (FactorySounds::namedResourceList[index], size);
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (std::make_unique<juce::MemoryInputStream> (data, (size_t) size, false)));
    if (reader == nullptr || ! AnalysisEngine::read (std::move (reader), name, destination, [] (float) { return true; }).isEmpty())
        return false;
    destination.encoded = SampleCodec::encode (destination.buffer, destination.sampleRate);
    return true;
}

void GranularDrumsProcessor::triggerPad (int padIndex)
{
    padEngine.triggerPad (padIndex);
}

bool GranularDrumsProcessor::hasEditor() const
{
    return true;
}

juce::AudioProcessorEditor* GranularDrumsProcessor::createEditor()
{
    // A new instance starts with a sound; one whose session was restored keeps what it had
    if (untouched)
        loadFactorySound (0);
    return new GranularDrumsEditor (*this);
}

void GranularDrumsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    std::unique_ptr<juce::XmlElement> xml (_createState().createXml());
    copyXmlToBinary (*xml, destData);
}

juce::ValueTree GranularDrumsProcessor::_createState()
{
    auto state = apvts.copyState();
    removeChildrenWithName (state, juce::Identifier (sampleStateName));
    removeChildrenWithName (state, juce::Identifier ("SEQUENCER"));
    
    if (apvts.state.hasProperty ("winWidth"))
        state.setProperty ("winWidth", apvts.state.getProperty ("winWidth"), nullptr);
    if (apvts.state.hasProperty ("winHeight"))
        state.setProperty ("winHeight", apvts.state.getProperty ("winHeight"), nullptr);
    
    juce::ValueTree seqTree ("SEQUENCER");
    const auto pattern = sequencer.getPattern();
    for (int pad = 0; pad < numPads; ++pad)
    {
        juce::String stepString;
        juce::StringArray velocities, chances, ratchets;
        for (const auto& step : pattern[(size_t) pad])
        {
            stepString += step.on ? "1" : "0";
            velocities.add (juce::String (step.velocity));
            chances.add (juce::String (step.chance));
            ratchets.add (juce::String (step.ratchet));
        }
        const juce::String n (pad);
        seqTree.setProperty ("pad" + n, stepString, nullptr);
        seqTree.setProperty ("velocity" + n, velocities.joinIntoString (" "), nullptr);
        seqTree.setProperty ("chance" + n, chances.joinIntoString (" "), nullptr);
        seqTree.setProperty ("ratchet" + n, ratchets.joinIntoString (" "), nullptr);

        for (int i = 0; i < numSteps; ++i)
        {
            const auto& locks = pattern[(size_t) pad][(size_t) i].locks;
            if (! locks.any())
                continue;
            juce::ValueTree lockTree ("LOCK");
            lockTree.setProperty ("pad", pad, nullptr);
            lockTree.setProperty ("step", i, nullptr);
            for (int l = 0; l < numStepLocks; ++l)
                if (locks.isLocked ((StepLock) l))
                    lockTree.setProperty (stepLockName ((StepLock) l), locks[(StepLock) l], nullptr);
            seqTree.addChild (lockTree, -1, nullptr);
        }
    }
    seqTree.setProperty ("playState", sequencerPlaying.load() ? "1" : "0", nullptr);
    seqTree.setProperty ("bpm", sequencerBpm.load(), nullptr);
    seqTree.setProperty ("density", patternDensity.load(), nullptr);
    
    state.setProperty ("stateVersion", stateVersion, nullptr);
    state.addChild (seqTree, -1, nullptr);
    _writeSampleState (state);
    return state;
}

void GranularDrumsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        _applyState (juce::ValueTree::fromXml (*xmlState));
}

void GranularDrumsProcessor::_applyState (juce::ValueTree newState)
{
    untouched = false;
    migrateState (newState);
    apvts.replaceState (newState);
    
    auto seqTree = newState.getChildWithName ("SEQUENCER");
    if (seqTree.isValid())
    {
        Pattern pattern;
        for (int pad = 0; pad < numPads; ++pad)
        {
            const juce::String n (pad);
            const auto stepString = seqTree.getProperty ("pad" + n, "").toString();
            auto numbers = [&seqTree, &n] (const char* name)
            {
                return juce::StringArray::fromTokens (seqTree.getProperty (name + n, "").toString(), false);
            };
            const auto velocities = numbers ("velocity"), chances = numbers ("chance"), ratchets = numbers ("ratchet");
            for (int i = 0; i < numSteps; ++i)
            {
                auto& step = pattern[(size_t) pad][(size_t) i];
                step.on = stepString[i] == '1';
                if (i < velocities.size())
                    step.velocity = velocities[i].getIntValue();
                if (i < chances.size())
                    step.chance = chances[i].getIntValue();
                if (i < ratchets.size())
                    step.ratchet = ratchets[i].getIntValue();
            }
        }
        for (const auto& lockTree : seqTree)
        {
            const int pad = lockTree.getProperty ("pad", -1), stepIndex = lockTree.getProperty ("step", -1);
            if (! lockTree.hasType ("LOCK") || ! juce::isPositiveAndBelow (pad, numPads) || ! juce::isPositiveAndBelow (stepIndex, numSteps))
                continue;
            for (int l = 0; l < numStepLocks; ++l)
                if (lockTree.hasProperty (stepLockName ((StepLock) l)))
                    pattern[(size_t) pad][(size_t) stepIndex].locks[(StepLock) l] = (float) (double) lockTree.getProperty (stepLockName ((StepLock) l));
        }
        sequencer.setPattern (pattern);
        sequencerPlaying = (seqTree.getProperty ("playState", "0") == "1");
        sequencerBpm = (double) seqTree.getProperty ("bpm", 120.0);
        setPatternDensity ((float) (double) seqTree.getProperty ("density", 0.5));
    }
    
    // A file still loading belongs to the session that is being replaced
    analysisEngine.cancel();
    _restoreSampleState (newState);
    ++kitVersion;
}

juce::String GranularDrumsProcessor::saveKit (const juce::File& file, bool referToFactorySound)
{
    if (getSample() == nullptr)
        return "There's no sound to save yet";

    auto state = _createState();
    for (auto* property : sessionOnlyProperties)
        state.removeProperty (property, nullptr);
    state.getChildWithName ("SEQUENCER").removeProperty ("playState", nullptr);

    if (referToFactorySound)
    {
        auto sampleTree = state.getChildWithName (juce::Identifier (sampleStateName));
        const auto name = sampleTree.getProperty ("name").toString();
        if (! getFactorySounds().contains (name))
            return name + " isn't a factory sound";
        sampleTree.removeProperty ("audio", nullptr);
        sampleTree.removeProperty ("format", nullptr);
        sampleTree.setProperty ("factorySound", name, nullptr);
    }

    juce::MemoryBlock data;
    {
        juce::MemoryOutputStream out (data, false);
        state.writeToStream (out);
    }

    juce::MemoryBlock contents;
    {
        juce::MemoryOutputStream out (contents, false);
        out.write (kitMagic, sizeof (kitMagic));
        out.writeInt64 ((juce::int64) data.getSize());
        out.writeInt64 (hashOf (data.getData(), data.getSize()));
        out << data;
    }
    if (! file.replaceWithData (contents.getData(), contents.getSize()))
        return "Can't write " + file.getFileName();

    if (! referToFactorySound)
    {
        apvts.state.setProperty (kitNameProperty, file.getFileNameWithoutExtension(), nullptr);
        apvts.state.setProperty (kitSourceProperty, file.getFullPathName(), nullptr);
        ++kitVersion;
    }
    return {};
}

juce::String GranularDrumsProcessor::loadKit (const juce::File& file)
{
    return loadKit (Kit { file.getFileNameWithoutExtension(), file });
}

juce::String GranularDrumsProcessor::loadKit (const Kit& kit)
{
    juce::MemoryBlock contents;
    if (kit.factoryIndex >= 0)
    {
        const auto resources = factoryKitResources();
        if (! juce::isPositiveAndBelow (kit.factoryIndex, (int) resources.size()))
            return "There's no factory kit " + kit.name;
        int size = 0;
        const auto* data = FactoryKits::getNamedResource (FactoryKits::namedResourceList[resources[(size_t) kit.factoryIndex]], size);
        contents.append (data, (size_t) size);
    }
    else if (! kit.file.existsAsFile() || ! kit.file.loadFileAsData (contents))
    {
        return "Can't read " + kit.file.getFileName();
    }
    return _loadKitData (contents, kit);
}

int GranularDrumsProcessor::getNumFactoryKits() { return (int) factoryKitResources().size(); }

juce::File GranularDrumsProcessor::getUserKitFolder()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Application Support/SpaceKidLabs/Granular Drums/Kits");
   #else
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("SpaceKidLabs/Granular Drums/Kits");
   #endif
}

std::vector<GranularDrumsProcessor::Kit> GranularDrumsProcessor::getKits()
{
    std::vector<Kit> kits;
    const auto resources = factoryKitResources();
    for (size_t i = 0; i < resources.size(); ++i)
        kits.push_back ({ kitNameFromFileName (juce::String::fromUTF8 (FactoryKits::originalFilenames[resources[i]])), {}, (int) i });

    auto files = getUserKitFolder().findChildFiles (juce::File::findFiles, true, juce::String ("*") + kitExtension, juce::File::FollowSymlinks::no);
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b)
    {
        return a.getFileNameWithoutExtension().compareNatural (b.getFileNameWithoutExtension()) < 0;
    });
    for (const auto& file : files)
        kits.push_back ({ file.getFileNameWithoutExtension(), file });
    return kits;
}

juce::String GranularDrumsProcessor::getKitName() const { return apvts.state.getProperty (kitNameProperty).toString(); }
juce::String GranularDrumsProcessor::getKitSource() const { return apvts.state.getProperty (kitSourceProperty).toString(); }

juce::String GranularDrumsProcessor::_loadKitData (const juce::MemoryBlock& contents, const Kit& kit)
{
    const auto fileName = kit.factoryIndex >= 0 ? kit.name : kit.file.getFileName();
    const juce::String notAKit = fileName + " isn't a Granular Drums kit, or it's damaged";

    juce::MemoryInputStream in (contents, false);
    char magic[sizeof (kitMagic)] = {};
    if (in.read (magic, (int) sizeof (magic)) != (int) sizeof (magic) || std::memcmp (magic, kitMagic, sizeof (magic)) != 0)
        return notAKit;
    const auto size = in.readInt64();
    const auto hash = in.readInt64();
    const auto* data = static_cast<const char*> (contents.getData()) + in.getPosition();
    if (size != in.getNumBytesRemaining() || hash != hashOf (data, (size_t) size))
        return notAKit;

    auto state = juce::ValueTree::readFromData (data, (size_t) size);
    if (! state.hasType (apvts.state.getType()))
        return notAKit;
    if ((int) state.getProperty ("stateVersion", 1) > stateVersion)
        return fileName + " was saved by a newer version of Granular Drums";

    auto sampleTree = state.getChildWithName (juce::Identifier (sampleStateName));
    SampleData audio;
    if (! _restoreEmbeddedAudio (sampleTree, audio))
        return notAKit;
    sampleTree.removeProperty ("sourcePath", nullptr);

    // From here on the session carries the sound, as with any other
    if (sampleTree.hasProperty ("factorySound"))
    {
        sampleTree.setProperty ("format", audio.encoded.format, nullptr);
        sampleTree.setProperty ("audio", juce::var (audio.encoded.data), nullptr);
        sampleTree.removeProperty ("factorySound", nullptr);
    }

    for (auto* property : sessionOnlyProperties)
        state.removeProperty (property, nullptr);
    for (auto* property : { "winWidth", "winHeight" })
        if (apvts.state.hasProperty (property))
            state.setProperty (property, apvts.state.getProperty (property), nullptr);
    state.setProperty (kitNameProperty, kit.name, nullptr);
    state.setProperty (kitSourceProperty, kit.source(), nullptr);
    state.getChildWithName ("SEQUENCER").setProperty ("playState", sequencerPlaying ? "1" : "0", nullptr);

    _rememberPattern();
    _applyState (state);
    return {};
}

void GranularDrumsProcessor::showError (const juce::String& error)
{
    const juce::ScopedLock lock (kitLock);
    loadError = error;
    ++kitVersion;
}

void GranularDrumsProcessor::_writeSampleState (juce::ValueTree& state) const
{
    const juce::ScopedLock lock (kitLock);
    if (sample == nullptr)
        return;

    const auto& buffer = sample->buffer;
    juce::ValueTree sampleTree (sampleStateName);
    sampleTree.setProperty ("name", sample->name, nullptr);
    sampleTree.setProperty ("sampleRate", sample->sampleRate, nullptr);
    sampleTree.setProperty ("numChannels", buffer.getNumChannels(), nullptr);
    sampleTree.setProperty ("numSamples", buffer.getNumSamples(), nullptr);

    sampleTree.setProperty ("format", sample->encoded.format, nullptr);
    sampleTree.setProperty ("audio", juce::var (sample->encoded.data), nullptr);
    sampleTree.addChild (createMarkerTree (currentMarkersStateName, sample->markers), -1, nullptr);

    juce::ValueTree padTree (padAssignmentsStateName);
    for (int i = 0; i < numPads; ++i)
    {
        juce::ValueTree pad (padStateName);
        pad.setProperty ("index", i, nullptr);
        pad.setProperty ("seed", padSlots[i].seed, nullptr);
        pad.addChild (createMarkerTree ("REGION", { padSlots[i].region }), -1, nullptr);
        pad.addChild (createMarkerTree ("HOME", { padSlots[i].home }), -1, nullptr);
        padTree.addChild (pad, -1, nullptr);
    }
    sampleTree.addChild (padTree, -1, nullptr);

    state.addChild (sampleTree, -1, nullptr);
}

void GranularDrumsProcessor::_setNoSample()
{
    const juce::ScopedLock lock (kitLock);
    sample = nullptr;
    std::fill_n (padSlots, numPads, PadSlot {});
    _clearPads();
}

void GranularDrumsProcessor::_restoreSampleState (const juce::ValueTree& state)
{
    const juce::ScopedLock lock (kitLock);
    loadError.clear();

    auto sampleTree = state.getChildWithName (sampleStateName);
    auto restored = std::make_shared<SampleData>();
    restored->sampleRate = (double) sampleTree.getProperty ("sampleRate", 44100.0);

    // The session's own copy wins over the file it came from, which may have changed
    const auto sourcePath = sampleTree.getProperty ("sourcePath", "").toString();
    const juce::File sourceFile (juce::File::isAbsolutePath (sourcePath) ? sourcePath : juce::String());
    bool didRestoreAudio = _restoreEmbeddedAudio (sampleTree, *restored);
    if (! didRestoreAudio && sourceFile.existsAsFile())
        didRestoreAudio = analysisEngine.readFile (sourceFile, *restored, [] (float) { return true; }).isEmpty();

    if (! didRestoreAudio)
    {
        _setNoSample();
        return;
    }

    if (restored->encoded.data.isEmpty())
        restored->encoded = SampleCodec::encode (restored->buffer, restored->sampleRate);
    restored->name = sampleTree.hasProperty ("name") ? sampleTree.getProperty ("name").toString() : sourceFile.getFileName();
    restored->markers = readMarkerTree (sampleTree.getChildWithName (currentMarkersStateName), restored->buffer.getNumSamples());
    sample = restored;
    _restorePadAssignments (sampleTree);
}

bool GranularDrumsProcessor::_restoreEmbeddedAudio (const juce::ValueTree& sampleTree, SampleData& destination)
{
    const int numChannels = (int) sampleTree.getProperty ("numChannels", 0);
    const int numSamples = (int) sampleTree.getProperty ("numSamples", 0);
    if (numChannels <= 0 || numSamples <= 0)
        return false;

    if (auto* data = sampleTree.getProperty ("audio").getBinaryData())
    {
        destination.encoded = { sampleTree.getProperty ("format").toString(), *data };
        return SampleCodec::decode (destination.encoded.format, *data, numChannels, numSamples, destination.buffer);
    }

    // A factory kit's sound is inside the plug-in
    if (sampleTree.hasProperty ("factorySound"))
        return _readFactorySound (sampleTree.getProperty ("factorySound").toString(), destination)
            && destination.buffer.getNumChannels() == numChannels && destination.buffer.getNumSamples() == numSamples;

    // Up to 0836c64: 16-bit, clipped at 0 dB
    auto audioVar = sampleTree.getProperty ("embeddedPcm16");
    auto* audioBlock = audioVar.getBinaryData();
    if (audioBlock == nullptr || audioBlock->getSize() < (size_t) numChannels * (size_t) numSamples * sizeof (short))
        return false;

    destination.buffer.setSize (numChannels, numSamples);
    juce::MemoryInputStream audioIn (*audioBlock, false);
    for (int i = 0; i < numSamples; ++i)
        for (int channel = 0; channel < numChannels; ++channel)
            destination.buffer.setSample (channel, i, (float) audioIn.readShort() / 32768.0f);

    return true;
}

void GranularDrumsProcessor::_restorePadAssignments (const juce::ValueTree& sampleTree)
{
    const int numSamples = sample->buffer.getNumSamples();
    const auto padTree = sampleTree.getChildWithName (padAssignmentsStateName);
    std::fill_n (padSlots, numPads, PadSlot {});
    bool anyRegion = false;

    // Sessions up to 0836c64 stored an index into the regions inside the selection
    const auto active = readMarkerTree (sampleTree.getChildWithName (activeMarkersStateName), numSamples);

    for (int i = 0; i < numPads; ++i)
    {
        auto& slot = padSlots[i];
        const auto pad = padTree.getChildWithProperty ("index", i);
        if (pad.isValid())
        {
            const auto region = readMarkerTree (pad.getChildWithName ("REGION"), numSamples);
            const auto home = readMarkerTree (pad.getChildWithName ("HOME"), numSamples);
            if (! region.empty())
                slot.region = slot.home = region.front();
            if (! home.empty())
                slot.home = home.front();
            slot.seed = (int) pad.getProperty ("seed", 0);
        }
        else
        {
            const int index = (int) padTree.getProperty ("pad" + juce::String (i), i);
            if (index >= 0 && index < (int) active.size())
                slot.region = slot.home = active[(size_t) index];
            slot.seed = (int) padTree.getProperty ("seed" + juce::String (i), 0);
        }

        if (slot.seed == 0)
            slot.seed = _createPadSoundSeed();
        anyRegion = anyRegion || slot.region.lengthInSamples > 0;
    }

    if (! anyRegion)
    {
        updateActiveSlices();
        return;
    }

    _clearPads();
    for (int i = 0; i < numPads; ++i)
        _assignSliceToPad (i);
}

juce::AudioProcessorValueTreeState::ParameterLayout GranularDrumsProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    juce::NormalisableRange<float> cutoffRange (20.0f, 20000.0f,
                                                [] (float start, float end, float v) { return start * std::pow (end / start, v); },
                                                [] (float start, float end, float v) { return std::log (v / start) / std::log (end / start); },
                                                [] (float start, float end, float v) { return juce::jlimit (start, end, std::round (v)); });

    for (int i = 0; i < numPads; ++i)
    {
        const juce::String n (i);
        const auto& shape = roleShape (i);
        auto addFloat = [&] (const char* id, const char* name, juce::NormalisableRange<float> range, float defaultValue)
        {
            params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id + n, 1),
                                                                           "Pad " + juce::String (i + 1) + " " + name, range, defaultValue));
        };

        addFloat ("pitch", "Pitch", { -24.0f, 24.0f, 0.1f }, 0.0f);
        addFloat ("attack", "Attack", { 0.1f, 200.0f, 0.1f, 0.35f }, shape.attackMs);
        addFloat ("hold", "Hold", { 0.0f, 500.0f, 0.1f, 0.35f }, shape.holdMs);
        addFloat ("decay", "Decay", { 0.01f, 3.0f, 0.01f, 0.4f }, shape.decay);
        addFloat ("body", "Body", { 0.0f, 1.0f, 0.01f }, shape.body);
        addFloat ("grainSize", "Grain Size", { 5.0f, 100.0f, 0.1f, 0.5f }, 30.0f);
        addFloat ("grainSpray", "Grain Spray", { 0.0f, 50.0f, 0.1f, 0.5f }, 10.0f);
        addFloat ("grainDensity", "Grain Density", { 10.0f, 300.0f, 1.0f, 0.6f }, 150.0f);
        addFloat ("grainReverse", "Grain Reverse", { 0.0f, 1.0f, 0.01f }, 0.1f);
        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID ("cutoff" + n, 1), "Pad " + juce::String (i + 1) + " Cutoff", cutoffRange, shape.cutoff,
            juce::AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int)
                {
                    return v < 1000.0f ? juce::String (juce::roundToInt (v)) + " Hz" : juce::String (v / 1000.0f, 2) + " kHz";
                })
                .withValueFromStringFunction ([] (const juce::String& text)
                {
                    const float v = text.getFloatValue();
                    return text.containsIgnoreCase ("k") ? v * 1000.0f : v;
                })));
        addFloat ("resonance", "Resonance", { 0.3f, 6.0f, 0.01f, 0.5f }, 0.71f);
        addFloat ("drive", "Drive", { 0.0f, 1.0f, 0.01f }, 0.0f);
        addFloat ("level", "Level", { silentLevelDb, 6.0f, 0.1f, 3.0f }, 0.0f);

        params.push_back (std::make_unique<juce::AudioParameterFloat> (
            juce::ParameterID ("pan" + n, 1), "Pad " + juce::String (i + 1) + " Pan", juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f,
            juce::AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int)
            {
                const int percent = juce::roundToInt (std::abs (v) * 100.0f);
                return percent == 0 ? juce::String ("C") : (v < 0.0f ? "L" : "R") + juce::String (percent);
            }).withValueFromStringFunction ([] (const juce::String& text)
            {
                const float v = text.retainCharacters ("0123456789.").getFloatValue() * 0.01f;
                return text.trim().startsWithIgnoreCase ("L") || text.trim().startsWith ("-") ? -v : v;
            })));

        // The hats choke each other
        juce::StringArray groups { "Off" };
        for (int g = 1; g <= numChokeGroups; ++g)
            groups.add (juce::String (g));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID ("choke" + n, 1),
                                                                        "Pad " + juce::String (i + 1) + " Choke Group", groups,
                                                                        shape.role == PadRole::hat ? 1 : 0));

        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID ("mono" + n, 1),
                                                                      "Pad " + juce::String (i + 1) + " Mono", false));
    }

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("selectionStart", 1),
        "Selection Start",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f),
        0.0f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("selectionEnd", 1),
        "Selection End",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.001f),
        1.0f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("globalPitch", 1),
        "Global Pitch Macro",
        juce::NormalisableRange<float> (-24.0f, 24.0f, 0.1f),
        0.0f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("globalDecay", 1),
        "Global Decay Macro",
        juce::NormalisableRange<float> (0.1f, 4.0f, 0.01f, 0.5f), // 0.1x to 4.0x, 0.5 skew
        2.0f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("globalFilterSweepTime", 1),
        "Filter Sweep Time",
        juce::NormalisableRange<float> (0.01f, 2.0f, 0.01f, 0.5f),
        0.3f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("globalPitchSweepDepth", 1),
        "Pitch Sweep Depth",
        juce::NormalisableRange<float> (0.0f, 48.0f, 0.1f, 0.5f),
        18.0f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("variation", 1),
        "Variation",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.5f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("directToGrains", 1),
        "Direct to Grains",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.5f
    ));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID ("distortionEnable", 1),
        "Master Distortion Enable",
        true
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("distortionDrive", 1),
        "Master Distortion Drive",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.2f
    ));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID ("distortionOutput", 1),
        "Master Distortion Output",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f),
        0.8f
    ));
    
    return { params.begin(), params.end() };
}

std::vector<RegionMarker> GranularDrumsProcessor::_regionsInSelection() const
{
    std::vector<RegionMarker> regions;
    if (sample == nullptr)
        return regions;

    const auto numSamplesInFile = (float) sample->buffer.getNumSamples();
    const float endRatio = apvts.getRawParameterValue ("selectionEnd")->load();
    const float startRatio = juce::jmin (apvts.getRawParameterValue ("selectionStart")->load(), endRatio - 0.01f);
    const int start = juce::jmax (0, juce::roundToInt (startRatio * numSamplesInFile));
    const int end = juce::roundToInt (endRatio * numSamplesInFile);

    for (const auto& marker : sample->markers)
        if (marker.sampleIndex < end && marker.sampleIndex + marker.lengthInSamples > start)
            regions.push_back (marker);

    if (regions.empty())
        regions.push_back ({ start, juce::jmax (1, end - start), 1.0f, "texture" });

    return regions;
}

void GranularDrumsProcessor::updateActiveSlices (bool isNewFileLoaded)
{
    {
        const juce::ScopedLock lock (kitLock);
        const auto regions = _regionsInSelection();
        if (regions.empty())
        {
            _clearPads();
            return;
        }

        auto same = [] (const RegionMarker& a, const RegionMarker& b) { return a.sampleIndex == b.sampleIndex && a.lengthInSamples == b.lengthInSamples; };
        auto available = [&] (const RegionMarker& r) { return std::any_of (regions.begin(), regions.end(), [&] (const RegionMarker& m) { return same (m, r); }); };

        std::vector<RegionMarker> used;
        std::vector<int> toReassign;
        for (int i = 0; i < numPads; ++i)
        {
            auto& slot = padSlots[i];
            const auto before = slot.region;

            if (isNewFileLoaded)
                slot.region = slot.home = regions[(size_t) i % regions.size()];
            else if (available (slot.home))
                slot.region = slot.home;
            else if (! available (slot.region))
                toReassign.push_back (i);

            if (isNewFileLoaded || slot.seed == 0)
                slot.seed = _createPadSoundSeed();

            if (toReassign.empty() || toReassign.back() != i)
            {
                used.push_back (slot.region);
                if (isNewFileLoaded || ! same (before, slot.region))
                    _assignSliceToPad (i);
            }
        }

        // First the regions no pad has, then around again
        std::vector<RegionMarker> order;
        for (int pass = 0; pass < 2; ++pass)
            for (const auto& r : regions)
                if ((pass == 1) == std::any_of (used.begin(), used.end(), [&] (const RegionMarker& m) { return same (m, r); }))
                    order.push_back (r);

        for (size_t k = 0; k < toReassign.size(); ++k)
        {
            padSlots[toReassign[k]].region = order[k % order.size()];
            _assignSliceToPad (toReassign[k]);
        }
    }

    if (isNewFileLoaded)
        for (int i = 0; i < numPads; ++i)
            if (auto* param = apvts.getParameter ("decay" + juce::String (i)))
                param->setValueNotifyingHost (param->getNormalisableRange().convertTo0to1 (roleShape (i).decay));

    ++kitVersion;
}

void GranularDrumsProcessor::_rememberPattern()
{
    patternHistory.push_back (sequencer.getPattern());
    if (patternHistory.size() > 64)
        patternHistory.erase (patternHistory.begin());
}

void GranularDrumsProcessor::clearPattern()
{
    _rememberPattern();
    sequencer.setPattern ({});
}

void GranularDrumsProcessor::randomizePattern()
{
    _rememberPattern();
    const juce::ScopedLock lock (kitLock);
    sequencer.setPattern (PatternTools::randomPattern (patternDensity, random));
}

void GranularDrumsProcessor::previousPattern()
{
    if (patternHistory.empty())
        return;
    sequencer.setPattern (patternHistory.back());
    patternHistory.pop_back();
}

juce::AudioBuffer<float> GranularDrumsProcessor::renderPad (int padIndex) const
{
    const auto sound = padEngine.getPadSound (padIndex);
    if (sound == nullptr || sound->audio.getNumSamples() < 2)
        return {};

    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const auto kit = kitSettings.read();
    const auto& s = kit[(size_t) padIndex];

    auto engine = std::make_unique<PadEngine>();
    engine->prepare (rate);
    engine->setPadSound (padIndex, sound);
    PadEventList events;
    events.add ({ 0, padIndex, 1.0f, {} });

    juce::AudioBuffer<float> audio (2, juce::roundToInt (rate * (0.001 * (s.attackMs + s.holdMs) + s.decay * 1.3 + 0.02)));
    audio.clear();
    engine->process (audio, events, kit);

    int length = audio.getNumSamples();
    while (length > 1 && juce::jmax (std::abs (audio.getSample (0, length - 1)), std::abs (audio.getSample (1, length - 1))) < 1.0e-6f)
        --length;
    audio.setSize (2, length, true);
    return audio;
}

juce::File GranularDrumsProcessor::exportMidi (const juce::File& folder) const
{
    folder.createDirectory();
    const auto file = folder.getChildFile ("Granular Drums pattern.mid");
    file.deleteFile();
    juce::FileOutputStream stream (file);
    const double bpm = isSyncedToHost() ? getHostBpm() : getSequencerBpm();
    return stream.openedOk() && PatternTools::toMidi (getPattern(), bpm).writeTo (stream, 0) ? file : juce::File();
}

juce::Array<juce::File> GranularDrumsProcessor::exportWavs (const juce::File& folder) const
{
    folder.createDirectory();
    juce::Array<juce::File> files;
    juce::WavAudioFormat wav;
    for (int pad = 0; pad < numPads; ++pad)
    {
        const auto audio = renderPad (pad);
        if (audio.getNumSamples() == 0)
            continue;

        // 32-bit float, so nothing clips
        const auto file = folder.getChildFile (juce::String (pad + 1).paddedLeft ('0', 2) + " " + roleName (pad) + ".wav");
        file.deleteFile();
        auto stream = std::make_unique<juce::FileOutputStream> (file);
        if (! stream->openedOk())
            continue;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), getSampleRate() > 0.0 ? getSampleRate() : 44100.0, 2, 32, {}, 0));
        if (writer == nullptr)
            continue;
        stream.release();
        if (writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples()))
            files.add (file);
    }
    return files;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GranularDrumsProcessor();
}
