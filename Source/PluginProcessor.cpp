#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "FactoryKits.h"
#include <algorithm>
#include <numeric>

namespace
{
constexpr double maxPadSeconds = 0.5;
constexpr const char* sampleStateName = "SAMPLE";
constexpr const char* currentMarkersStateName = "CURRENT_MARKERS";
constexpr const char* activeMarkersStateName = "ACTIVE_MARKERS";
constexpr const char* markerStateName = "MARKER";
constexpr const char* padStateName = "PAD";
constexpr const char* padAssignmentsStateName = "PAD_ASSIGNMENTS";
constexpr const char* ownSoundsStateName = "PAD_SOUNDS";
constexpr const char* ownSoundStateName = "PAD_SOUND";
constexpr const char* modulationStateName = "MODULATION";

// What a one-shot does to its pad's knobs: nothing between you and the file. The cutoff opens
// too, by the pad's kind of filter
constexpr std::pair<const char*, float> openKnobs[] = { { "pitch", 0.0f }, { "attack", 0.1f }, { "hold", longestHoldMs }, { "body", 0.0f },
                                                        { "resonance", 0.71f }, { "drive", 0.0f }, { "mono", 0.0f } };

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

// A session is this and the state as a binary ValueTree
constexpr char sessionMagic[8] = { 'G', 'D', 'S', 'E', 'S', 'S', '0', '1' };

// A kit file is this, the size and the hash of the data, and the data
constexpr char kitMagic[8] = { 'G', 'D', 'K', 'I', 'T', '0', '0', '1' };

// Kept with the session, never in a kit file
constexpr const char* kitNameProperty = "kitName";
constexpr const char* kitSourceProperty = "kitSource";
constexpr const char* padKindsProperty = "padKinds"; // only when pads were swapped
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

// Sessions and kits from before the kit effects (2026-12-17) load with an empty rack, not the
// one playing now
void addMissingEffects (juce::ValueTree& state)
{
    for (int s = 0; s < fx::numAllSlots; ++s)
        for (auto [what, value] : { std::pair<const char*, float> { "fxType", 0.0f }, { "fxOn", 1.0f }, { "fxMode", 0.0f }, { "fxA", 0.5f },
                                    { "fxB", 0.5f }, { "fxC", 0.5f }, { "fxD", 0.5f }, { "fxMix", 0.5f } })
            if (! state.getChildWithProperty ("id", fx::paramId (what, s)).isValid())
                setParam (state, fx::paramId (what, s), value);
}

// Sessions and kits from before the mixer (2026-12-22): nothing is sent, both channels are empty
void addMissingSends (juce::ValueTree& state)
{
    auto add = [&state] (const juce::String& id, float value)
    {
        if (! state.getChildWithProperty ("id", id).isValid())
            setParam (state, id, value);
    };
    for (int send = 0; send < fx::numSends; ++send)
    {
        for (int pad = 0; pad < numPads; ++pad)
            add (Sends::padParameter (send, pad), 0.0f);
        for (auto* what : { "returnLevel", "returnPan", "returnMute", "returnSolo" })
            add (Sends::returnParameter (what, send), 0.0f);
    }
}

// Sessions and kits from before the pads' own one-shots (2026-12-24)
void addMissingSampleKnobs (juce::ValueTree& state)
{
    for (int pad = 0; pad < numPads; ++pad)
        for (auto [what, value] : { std::pair<const char*, float> { "sampleStart", 0.0f }, { "sampleEnd", 1.0f }, { "sampleFade", 5.0f }, { "sampleGrains", 0.0f } })
            if (! state.getChildWithProperty ("id", what + juce::String (pad)).isValid())
                setParam (state, what + juce::String (pad), value);
}

void migrateState (juce::ValueTree& state)
{
    addMissingSampleKnobs (state);
    addMissingEffects (state);
    addMissingSends (state);
    // Everything from before Character sounds as it did
    if (! state.getChildWithProperty ("id", "character").isValid())
        setParam (state, "character", 0.0f);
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

// Main, and a stereo output for each DAW channel. They are off until the host turns them on,
// so one that knows only one output is as before. Each is named after the strip that gets it
// from "a channel each", so that the names make sense in a host that reads them only once
juce::String GranularDrumsProcessor::_stripName (int strip) const
{
    return strip < numPads ? juce::String (strip + 1) + " " + padName (strip) : "Send " + Sends::name (strip - numPads);
}

juce::AudioProcessor::BusesProperties GranularDrumsProcessor::_makeOutputs()
{
    auto buses = BusesProperties().withOutput ("Main", juce::AudioChannelSet::stereo(), true);
    for (int i = 1; i <= numDawChannels; ++i)
        buses = buses.withOutput ((i <= numPads ? juce::String (i) + " " + roleName (i - 1) : "Send " + Sends::name (i - 1 - numPads)) + " (Ch " + juce::String (i) + ")", juce::AudioChannelSet::stereo(), false);
    return buses;
}

GranularDrumsProcessor::GranularDrumsProcessor()
#ifndef JucePlugin_PreferredChannelConfigurations
     : AudioProcessor (_makeOutputs()),
#else
    :
#endif
    apvts (*this, nullptr, "Parameters", createParameterLayout()),
    kitSettings (apvts),
    distortionDrive (apvts.getRawParameterValue ("distortionDrive")),
    distortionOutput (apvts.getRawParameterValue ("distortionOutput")),
    character (apvts.getRawParameterValue ("character"))
{
    analysisEngine.onResultReady = [this] { triggerAsyncUpdate(); };
    for (int i = 0; i < numPads; ++i)
    {
        padKinds[(size_t) i] = i;
        muteParams[(size_t) i] = apvts.getRawParameterValue ("mute" + juce::String (i));
        soloParams[(size_t) i] = apvts.getRawParameterValue ("solo" + juce::String (i));
    }
    firstChannelParameter = apvts.getParameter (channelParameter (0))->getParameterIndex(); // they are the last ones
    for (auto* parameter : getParameters())
        parameter->addListener (this);
    fxRack.connect (apvts);
    sends.connect (apvts);
}

GranularDrumsProcessor::~GranularDrumsProcessor()
{
    for (auto* parameter : getParameters())
        parameter->removeListener (this);
    hostNotifier.cancelPendingUpdate();
    channelNamer.cancelPendingUpdate();
    latencyNotifier.cancelPendingUpdate();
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

        if (std::exchange (randomPadsWhenLoaded, false))
        {
            _randomizeAllPads();
            if (randomPatternWhenLoaded) // not before, or the old kit would play it for a moment
                _randomizePattern();
            apvts.state.setProperty (kitNameProperty, "Random: " + result.sample->name, nullptr);
        }
    }
    else
    {
        randomPadsWhenLoaded = false;
    }

    _kitChanged();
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
    if (sample == nullptr || padSlots[padIndex].own != nullptr)
        return {};

    return _insideSample (isSourceCharacter() ? padSlots[padIndex].source : padSlots[padIndex].region);
}

RegionMarker GranularDrumsProcessor::_insideSample (RegionMarker region) const
{
    region.lengthInSamples = juce::jlimit (0, juce::jmax (0, sample->buffer.getNumSamples() - region.sampleIndex), region.lengthInSamples);
    return region;
}

PadSound::Ptr GranularDrumsProcessor::getPlayedSound (int padIndex) const
{
    auto sound = padEngine.getPadSound (padIndex);
    return sound != nullptr && isSourceCharacter() && sound->source != nullptr ? sound->source : sound;
}

void GranularDrumsProcessor::_assignSliceToPad (int padIndex)
{
    const juce::ScopedLock lock (kitLock);
    const auto& own = padSlots[padIndex].own;
    ownSeconds[(size_t) padIndex] = own != nullptr ? (float) (own->buffer.getNumSamples() / own->sampleRate) : 0.0f;
    if (own != nullptr)
    {
        padEngine.setPadSound (padIndex, PadSound::makeOwn (own->buffer, own->sampleRate, padSlots[padIndex].seed, getPadKind (padIndex)));
        return;
    }
    if (sample == nullptr)
        return;

    // Both characters are ready, so that a hit can play either
    auto make = [&] (const RegionMarker& slice, const SourceProfile* profile) -> PadSound::Ptr
    {
        const auto region = _insideSample (slice);
        if (region.lengthInSamples <= 0)
            return nullptr;
        const int length = juce::jmin (region.lengthInSamples, juce::roundToInt (sample->sampleRate * maxPadSeconds));
        return new PadSound (sample->buffer, sample->sampleRate, region.sampleIndex, length, padSlots[padIndex].seed, getPadKind (padIndex), profile);
    };
    if (auto sound = make (padSlots[padIndex].region, nullptr))
    {
        const auto &classic = padSlots[padIndex].region, &source = padSlots[padIndex].source;
        sound->source = make (source, &sample->profile);
        if (sound->source != nullptr && source.sampleIndex == classic.sampleIndex && source.lengthInSamples == classic.lengthInSamples)
            sound->source->shareAudioOf (*sound);
        padEngine.setPadSound (padIndex, sound);
    }
}

std::array<bool, numPads> GranularDrumsProcessor::_updateSourceRegions()
{
    std::array<bool, numPads> moved {};
    std::array<RegionMarker, numPads> matched;
    if (sample != nullptr && std::any_of (std::begin (padSlots), std::end (padSlots), [] (const PadSlot& s) { return s.automatic; }))
        matched = SourceCharacter::matchSlices (_regionsInSelection(), sample->buffer, sample->sampleRate);
    for (size_t i = 0; i < moved.size(); ++i)
    {
        auto& slot = padSlots[i];
        const auto wanted = slot.automatic ? matched[(size_t) getPadKind ((int) i)] : slot.region;
        moved[i] = wanted.sampleIndex != slot.source.sampleIndex || wanted.lengthInSamples != slot.source.lengthInSamples;
        slot.source = wanted;
    }
    return moved;
}

void GranularDrumsProcessor::_clearPads()
{
    for (int i = 0; i < numPads; ++i)
        if (padSlots[i].own == nullptr)
        {
            padEngine.setPadSound (i, nullptr);
            ownSeconds[(size_t) i] = 0.0f;
        }
}

bool GranularDrumsProcessor::canLoadSound (const juce::String& path)
{
    for (auto* extension : { ".wav", ".aif", ".aiff", ".mp3", ".flac" })
        if (path.endsWithIgnoreCase (extension))
            return true;
    return false;
}

juce::Array<juce::File> GranularDrumsProcessor::getSoundsIn (const juce::File& folder)
{
    juce::Array<juce::File> sounds;
    if (folder.isDirectory())
        for (const auto& file : folder.findChildFiles (juce::File::findFiles | juce::File::ignoreHiddenFiles, false))
            if (canLoadSound (file.getFileName()))
                sounds.add (file);
    std::sort (sounds.begin(), sounds.end(), [] (const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural (b.getFileName()) < 0; });
    return sounds;
}

SampleData::Ptr GranularDrumsProcessor::getOwnSound (int padIndex) const
{
    const juce::ScopedLock lock (kitLock);
    return juce::isPositiveAndBelow (padIndex, numPads) ? padSlots[padIndex].own : nullptr;
}

juce::String GranularDrumsProcessor::getOwnSoundName (int padIndex) const
{
    const auto own = getOwnSound (padIndex);
    if (own == nullptr)
        return {};
    return canLoadSound (own->name) ? own->name.upToLastOccurrenceOf (".", false, false) : own->name;
}

bool GranularDrumsProcessor::hasOwnSounds() const
{
    const juce::ScopedLock lock (kitLock);
    return std::any_of (std::begin (padSlots), std::end (padSlots), [] (const PadSlot& s) { return s.own != nullptr; });
}

juce::String GranularDrumsProcessor::loadPadSound (int padIndex, const juce::File& file)
{
    if (! juce::isPositiveAndBelow (padIndex, numPads))
        return {};

    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr || reader->numChannels == 0 || ! (reader->sampleRate > 0.0))
        return "Can't read " + file.getFileName();
    if (reader->lengthInSamples <= 1)
        return file.getFileName() + " is empty";

    auto loaded = std::make_shared<SampleData>();
    loaded->name = file.getFileName();
    loaded->path = file.getFullPathName();
    loaded->sampleRate = reader->sampleRate;
    const int length = (int) juce::jmin ((juce::int64) (maxOwnSeconds * reader->sampleRate), reader->lengthInSamples);
    loaded->buffer.setSize ((int) juce::jmin (2u, reader->numChannels), length);
    if (! reader->read (&loaded->buffer, 0, length, 0, true, true))
        return "Can't read " + file.getFileName();
    for (int ch = 0; ch < loaded->buffer.getNumChannels(); ++ch)
        for (auto* data = loaded->buffer.getWritePointer (ch), *end = data + length; data != end; ++data)
            if (! std::isfinite (*data))
                *data = 0.0f;
    if (loaded->buffer.getMagnitude (0, length) < 1.0e-5f)
        return file.getFileName() + " is silent";
    loaded->encoded = SampleCodec::encode (loaded->buffer, loaded->sampleRate);

    const juce::String n (padIndex);
    untouched = false;
    beginEdit();
    auto turn = [&] (const juce::String& id, float value)
    {
        auto* p = apvts.getParameter (id + n);
        p->setValueNotifyingHost (p->convertTo0to1 (value));
    };
    if (getOwnSound (padIndex) == nullptr)
    {
        // The first one opens the knobs; the next keeps what you made of them
        std::vector<std::pair<juce::String, float>> before;
        auto open = [&] (const juce::String& id, float value)
        {
            before.emplace_back (id, apvts.getParameter (id + n)->getValue());
            turn (id, value);
        };
        for (auto [id, value] : openKnobs)
            open (id, value);
        open ("cutoff", padShape (padIndex).filter == PadFilter::highPass ? 20.0f : 20000.0f);
        turn ("sampleFade", 5.0f);
        turn ("sampleGrains", 0.0f);
        const juce::ScopedLock lock (kitLock);
        padSlots[padIndex].knobsBefore = std::move (before);
    }
    turn ("sampleStart", 0.0f);
    turn ("sampleEnd", 1.0f);
    {
        const juce::ScopedLock lock (kitLock);
        auto& slot = padSlots[padIndex];
        slot.own = std::move (loaded);
        if (slot.seed == 0)
            slot.seed = _createPadSoundSeed();
        loadError.clear();
        _assignSliceToPad (padIndex);
    }
    endEdit();
    _kitChanged();
    return {};
}

void GranularDrumsProcessor::removePadSound (int padIndex)
{
    if (getOwnSound (padIndex) == nullptr)
        return;
    beginEdit();
    std::vector<std::pair<juce::String, float>> before;
    {
        const juce::ScopedLock lock (kitLock);
        auto& slot = padSlots[padIndex];
        slot.own = nullptr;
        before = std::exchange (slot.knobsBefore, {});
        padEngine.setPadSound (padIndex, nullptr);
        _assignSliceToPad (padIndex);
    }
    for (const auto& [id, value] : before)
        if (auto* p = apvts.getParameter (id + juce::String (padIndex)))
            p->setValueNotifyingHost (value);
    endEdit();
    _kitChanged();
}

juce::String GranularDrumsProcessor::stepPadSound (int padIndex, int delta)
{
    const auto own = getOwnSound (padIndex);
    if (own == nullptr || ! juce::File::isAbsolutePath (own->path))
        return {};
    const juce::File file (own->path);
    const auto sounds = getSoundsIn (file.getParentDirectory());
    const int count = sounds.size(), now = sounds.indexOf (file);
    if (count == 0)
        return "Can't find the folder of " + own->name;
    return loadPadSound (padIndex, sounds[now < 0 ? 0 : ((now + delta) % count + count) % count]);
}

int GranularDrumsProcessor::_createPadSoundSeed()
{
    return 1 + random.nextInt (0x3fffffff);
}

bool GranularDrumsProcessor::newOnesPlay()
{
    return newOnesPlayForTests.value_or (GranularDrumsEditor::playFile().loadFileAsString().trim() != "off");
}

void GranularDrumsProcessor::randomizeAllPads()
{
    _rememberKit();
    _randomizeAllPads();
}

void GranularDrumsProcessor::_randomizeAllPads()
{
    // Your own one-shots stay; the others are rolled
    for (int i = 0; i < numPads; ++i)
        if (getOwnSound (i) == nullptr)
            _randomizePad (i);
}

void GranularDrumsProcessor::randomizeKitAndSound (bool andPattern)
{
    const auto names = getFactorySounds();
    const auto now = getSample();
    juce::Array<int> others;
    for (int i = 0; i < names.size(); ++i)
        if (now == nullptr || names[i] != now->name)
            others.add (i);

    // Without the factory sounds it can still roll the pads
    _rememberKit (andPattern);
    if (others.isEmpty())
    {
        _randomizeAllPads();
        if (andPattern)
            _randomizePattern();
        return;
    }

    const int pick = others[random.nextInt (others.size())];
    const auto file = getFactorySoundFolder().getChildFile (names[pick] + ".flac");
    untouched = false;
    randomPadsWhenLoaded = true;
    randomPatternWhenLoaded = andPattern;
    analysisEngine.startAnalysis (file, names[pick]);
}

void GranularDrumsProcessor::setPadRegion (int padIndex, const RegionMarker& region)
{
    {
        const juce::ScopedLock lock (kitLock);
        if (sample == nullptr || ! juce::isPositiveAndBelow (padIndex, numPads))
            return;
        padSlots[padIndex].region = padSlots[padIndex].home = padSlots[padIndex].source = region;
        padSlots[padIndex].automatic = false;
        _assignSliceToPad (padIndex);
    }
    _kitChanged();
}

void GranularDrumsProcessor::randomizePad (int padIndex)
{
    // A pad with a one-shot takes another from the same folder
    if (const auto own = getOwnSound (padIndex); own != nullptr)
    {
        if (! juce::File::isAbsolutePath (own->path))
            return;
        auto others = getSoundsIn (juce::File (own->path).getParentDirectory());
        others.removeFirstMatchingValue (juce::File (own->path));
        if (! others.isEmpty())
            if (const auto error = loadPadSound (padIndex, others[random.nextInt (others.size())]); error.isNotEmpty())
                showError (error);
        return;
    }
    _rememberKit();
    _randomizePad (padIndex);
}

void GranularDrumsProcessor::_randomizePad (int padIndex)
{
    float randomPitch = 0.0f;
    {
        const juce::ScopedLock lock (kitLock);
        const auto regions = _regionsInSelection();
        if (regions.empty() || padIndex < 0 || padIndex >= numPads)
            return;

        auto& slot = padSlots[padIndex];
        slot.region = slot.home = slot.source = regions[(size_t) random.nextInt ((int) regions.size())];
        slot.automatic = false;
        slot.seed = _createPadSoundSeed();
        randomPitch = std::round (-12.0f + random.nextFloat() * 24.0f);
        _assignSliceToPad (padIndex);
    }

    // Randomize pitch parameter between -12 and +12 semitones
    if (auto* param = apvts.getParameter ("pitch" + juce::String (padIndex)))
    {
        param->setValueNotifyingHost (param->getNormalisableRange().convertTo0to1 (randomPitch));
    }

    _kitChanged();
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
    KitModulation storage;
    const auto kit = _readKit (storage);
    for (int pad = 0; pad < numPads; ++pad)
        longest = juce::jmax (longest, _longestHit (kit, pad));
    // A delay's or a reverb's tail in the kit effects, and in the sends before them
    return longest + 0.01 + (fxRack.isEmpty() ? 0.0 : 6.0) + (sends.isEmpty() ? 0.0 : 6.0);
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
    sentAudio.setSize (4, juce::jmax (512, samplesPerBlock));
    padEngine.prepare (sampleRate);
    sequencer.reset();
    mackityProcessor.prepareToPlay (sampleRate);
    fxRack.prepare (sampleRate);
    sends.prepare (sampleRate);
    ownBeat = 0.0;
    freeBeat = 0.0;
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

    // The DAW channels are stereo, or not there
    for (int i = 1; i < layouts.outputBuses.size(); ++i)
        if (! layouts.outputBuses[i].isDisabled() && layouts.outputBuses[i] != juce::AudioChannelSet::stereo())
            return false;

    return true;
  #endif
}

void GranularDrumsProcessor::processBlock (juce::AudioBuffer<float>& hostBuffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;
    auto totalNumInputChannels  = getTotalNumInputChannels();
    auto totalNumOutputChannels = getTotalNumOutputChannels();

    for (auto i = totalNumInputChannels; i < juce::jmin (totalNumOutputChannels, hostBuffer.getNumChannels()); ++i)
        hostBuffer.clear (i, 0, hostBuffer.getNumSamples());

    // Main alone from here on; the DAW channels the host has turned on beside it
    auto buffer = getBusBuffer (hostBuffer, false, 0);
    DawChannels channels {};
    for (int i = 1; i < getBusCount (false); ++i)
        if (const auto* bus = getBus (false, i); bus->isEnabled() && bus->getNumberOfChannels() == 2)
            if (const int first = getChannelIndexInProcessBlockBuffer (false, i, 0); first + 1 < hostBuffer.getNumChannels())
                channels[(size_t) i - 1] = { hostBuffer.getWritePointer (first), hostBuffer.getWritePointer (first + 1) };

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

    const juce::SpinLock::ScopedTryLockType stillPads (movingPads);
    const bool padsStandStill = stillPads.isLocked();

    // With Play on the sequencer follows the host, or its own clock if there is none
    bool currentlySynced = false;
    double currentHostBPM = 120.0;
    bool hostPlaying = false;
    StepSequencer::HostPosition position;

    if (auto* playHead = ownClock.load() ? nullptr : getPlayHead())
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

    // The LFOs follow the pattern while it or the DAW plays, and run on by themselves otherwise
    const double tempo = currentlySynced ? currentHostBPM : sequencerBpm.load();
    if (currentlySynced && hostPlaying)
        freeBeat = position.ppq;
    else if (sequencerPlaying && ! currentlySynced)
        freeBeat = sequencer.getInternalBeat();
    const ModClock modClock { freeBeat, tempo / 60.0 / sampleRate };
    freeBeat += numSamples * modClock.beatsPerSample;

    if (sequencerPlaying && currentlySynced && hostPlaying)
        sequencer.processHost (position, numSamples, sampleRate, blockEvents);
    else if (sequencerPlaying && ! currentlySynced)
        sequencer.processInternal (sequencerBpm, numSamples, sampleRate, blockEvents);
    else
        sequencer.stopped();

    blockEvents.sort();

    if (padsStandStill)
    {
        for (int i = 0; i < numPads; ++i)
            blockAudible[(size_t) i] = isPadAudible (i);
        blockSoloed = isAnyPadSoloed();
    }
    blockEvents.keepAudible (blockAudible);

    // Synced sweeps and echoes follow the DAW's position, or the plugin's own beat count with INT
    fx::Transport transport;
    if (currentlySynced)
    {
        transport = { currentHostBPM, position.ppq, hostPlaying };
    }
    else
    {
        transport = { sequencerBpm.load(), ownBeat, sequencerPlaying.load() };
        ownBeat += numSamples * sequencerBpm.load() / 60.0 / sampleRate;
    }

    // The pads, and the mixer's two sends back into them, before Out. Only a host that breaks its
    // word on the block size makes this allocate
    sentAudio.setSize (4, juce::jmax (sentAudio.getNumSamples(), numSamples), false, false, true);
    sentAudio.clear (0, numSamples);
    if (padsStandStill)
    {
        modulation.refresh (blockModulation, blockModulationVersion);
        blockKit = kitSettings.read();
        for (size_t pad = 0; pad < blockKit.size(); ++pad)
        {
            const auto moving = blockModulation[pad].sources();
            blockKit[pad].modulation = moving != 0 ? &blockModulation[pad] : nullptr;
            blockKit[pad].modulationSources = moving;
        }
    }
    padEngine.process (buffer, blockEvents, blockKit, sends.isEmpty() ? nullptr : &sentAudio, modClock, &channels, padsStandStill);
    sends.process (buffer, sentAudio, transport, blockSoloed, &channels);

    // Mackity is always on (2026-12-11): only its Drive is a control. The tests can bypass it
    mackityProcessor.processBlock (buffer, distortionDrive->load(), distortionOutput->load(), ! masterBypassForTests.load());

    // The kit effects, after Out (effects page, 2026-12-17)
    fxRack.process (buffer, transport);
    if (fxRack.getLatency() != getLatencySamples())
        latencyNotifier.triggerAsyncUpdate();

    // For the Out meter: the loudest sample since the editor last looked
    for (int ch = 0; ch < juce::jmin (2, buffer.getNumChannels()); ++ch)
        holdPeak (outputPeaks[(size_t) ch], buffer.getMagnitude (ch, 0, buffer.getNumSamples()));
}

void GranularDrumsProcessor::startAnalysis (const juce::File& file)
{
    untouched = false;
    randomPadsWhenLoaded = false;
    analysisEngine.startAnalysis (file);
}

namespace
{
bool hasSounds (const juce::File& folder)
{
    return folder.isDirectory() && folder.getNumberOfChildFiles (juce::File::findFiles, "*.flac") > 0;
}
}

// The one place the installer (or INSTALL.txt) puts the factory sounds for every format
juce::File GranularDrumsProcessor::getSharedSoundFolder()
{
   #if JUCE_MAC
    return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("Application Support/SpaceKidLabs/Granular Drums/Sounds");
   #elif JUCE_LINUX || JUCE_BSD
    // No sudo, and a Flatpak DAW can be let in with one flatpak override (#53). JUCE's
    // common folder here is /opt, which needs root and which a Flatpak can't see
    return juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile (".local/share/SpaceKidLabs/Granular Drums/Sounds");
   #else
    return juce::File::getSpecialLocation (juce::File::commonApplicationDataDirectory).getChildFile ("SpaceKidLabs/Granular Drums/Sounds");
   #endif
}

juce::Array<juce::File> GranularDrumsProcessor::getFactorySoundPlaces()
{
    juce::Array<juce::File> places;
   #if JUCE_LINUX || JUCE_BSD
    // Inside a Flatpak XDG_DATA_HOME is the app's own ~/.var/app/<id>/data
    if (const auto xdg = juce::SystemStats::getEnvironmentVariable ("XDG_DATA_HOME", {}); juce::File::isAbsolutePath (xdg))
        places.add (juce::File (xdg).getChildFile ("SpaceKidLabs/Granular Drums/Sounds"));
   #endif
    places.addIfNotAlreadyThere (getSharedSoundFolder());

    // Inside or next to the plug-in, as in the Windows zip and the Linux archive. The binary sits
    // up to three folders deep in its bundle (a CLAP on Linux is the binary itself)
    auto folder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    for (int depth = 0; depth < 4 && folder != folder.getParentDirectory(); ++depth, folder = folder.getParentDirectory())
    {
        if (folder.getFileName() == "Contents")
            places.addIfNotAlreadyThere (folder.getChildFile ("Resources/Sounds"));
        places.addIfNotAlreadyThere (folder.getChildFile ("Granular Drums Sounds"));
    }

   #if JUCE_LINUX || JUCE_BSD
    // Where older Linux builds told you to put them
    for (auto* root : { "/opt", "/usr/local/share", "/usr/share" })
        places.addIfNotAlreadyThere (juce::File (root).getChildFile ("SpaceKidLabs/Granular Drums/Sounds"));
   #endif

   #ifdef GRANULARDRUMS_DEV_SOUNDS
    places.addIfNotAlreadyThere (juce::File (GRANULARDRUMS_DEV_SOUNDS));
   #endif
    return places;
}

juce::File GranularDrumsProcessor::getFactorySoundFolder()
{
    for (const auto& place : getFactorySoundPlaces())
        if (hasSounds (place))
            return place;
    return {};
}

juce::StringArray GranularDrumsProcessor::getFactorySounds()
{
    juce::StringArray names;
    const auto folder = getFactorySoundFolder();
    if (folder == juce::File())
        return names;
    for (const auto& file : folder.findChildFiles (juce::File::findFiles, false, "*.flac", juce::File::FollowSymlinks::no))
        names.add (file.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

void GranularDrumsProcessor::loadFactorySound (int index)
{
    const auto names = getFactorySounds();
    if (! juce::isPositiveAndBelow (index, names.size()))
        return;
    untouched = false;
    randomPadsWhenLoaded = false;
    analysisEngine.startAnalysis (getFactorySoundFolder().getChildFile (names[index] + ".flac"), names[index]);
}

bool GranularDrumsProcessor::_readFactorySound (const juce::String& name, SampleData& destination)
{
    if (! getFactorySounds().contains (name))
        return false;
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (getFactorySoundFolder().getChildFile (name + ".flac")));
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
    // A new instance starts empty (2026-12-11), so the first thing seen is "drop any sound
    // here"; the Sound menu and the kits are one click away
    if (untouched && getFactorySounds().isEmpty())
    {
        // Name the folder it looked in (home as ~), so a sandboxed or Flatpak host can be pointed at it
        const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
        auto where = getSharedSoundFolder().getFullPathName();
        if (home.isNotEmpty() && where.startsWith (home + juce::File::getSeparatorString()))
            where = "~" + where.substring (home.length());
        showError ("Can't find the factory sounds in " + where + " or next to the plug-in. Reinstall, or drop a sound here");
    }
    return new GranularDrumsEditor (*this);
}

// Sessions are binary since 0.5.1 (#48): the sound inside them was text before, a third
// bigger and slow to read and write. Older ones are XML, and still open.
void GranularDrumsProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    destData.reset();
    juce::MemoryOutputStream out (destData, false);
    out.write (sessionMagic, sizeof (sessionMagic));
    _createState().writeToStream (out);
}

juce::ValueTree GranularDrumsProcessor::_createState()
{
    auto state = apvts.copyState();
    removeChildrenWithName (state, juce::Identifier (sampleStateName));
    removeChildrenWithName (state, juce::Identifier ("SEQUENCER"));
    removeChildrenWithName (state, juce::Identifier (ownSoundsStateName));
    removeChildrenWithName (state, juce::Identifier (modulationStateName));
    
    if (apvts.state.hasProperty ("winWidth"))
        state.setProperty ("winWidth", apvts.state.getProperty ("winWidth"), nullptr);
    if (apvts.state.hasProperty ("winHeight"))
        state.setProperty ("winHeight", apvts.state.getProperty ("winHeight"), nullptr);
    
    state.setProperty ("stateVersion", stateVersion, nullptr);
    juce::StringArray kinds;
    bool swapped = false;
    for (int pad = 0; pad < numPads; ++pad)
    {
        kinds.add (juce::String (getPadKind (pad)));
        swapped = swapped || getPadKind (pad) != pad;
    }
    if (swapped)
        state.setProperty (padKindsProperty, kinds.joinIntoString (" "), nullptr);
    else
        state.removeProperty (padKindsProperty, nullptr);
    state.addChild (_createSequencerState(), -1, nullptr);
    _writeSampleState (state);
    _writeOwnSounds (state);
    _writeModulation (state);
    return state;
}

juce::ValueTree GranularDrumsProcessor::_createSequencerState() const
{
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

        // A ratchet's later hits, where they don't follow the first
        for (int i = 0; i < numSteps; ++i)
            for (int h = 1; h < maxRatchet; ++h)
            {
                const auto& later = pattern[(size_t) pad][(size_t) i].later[(size_t) h - 1];
                if (later.isDefault())
                    continue;
                juce::ValueTree hitTree ("HIT");
                hitTree.setProperty ("pad", pad, nullptr);
                hitTree.setProperty ("step", i, nullptr);
                hitTree.setProperty ("hit", h, nullptr);
                if (later.velocity != LaterHit::follows)
                    hitTree.setProperty ("velocity", later.velocity, nullptr);
                if (later.chance != LaterHit::follows)
                    hitTree.setProperty ("chance", later.chance, nullptr);
                for (int l = 0; l < numStepLocks; ++l)
                    if (later.locks.isLocked ((StepLock) l))
                        hitTree.setProperty (stepLockName ((StepLock) l), later.locks[(StepLock) l], nullptr);
                seqTree.addChild (hitTree, -1, nullptr);
            }
    }
    seqTree.setProperty ("playState", sequencerPlaying.load() ? "1" : "0", nullptr);
    seqTree.setProperty ("bpm", sequencerBpm.load(), nullptr);
    seqTree.setProperty ("ownClock", ownClock.load(), nullptr);
    seqTree.setProperty ("density", patternDensity.load(), nullptr);
    return seqTree;
}

void GranularDrumsProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    juce::ValueTree state;
    if (sizeInBytes > (int) sizeof (sessionMagic) && std::memcmp (data, sessionMagic, sizeof (sessionMagic)) == 0)
    {
        state = juce::ValueTree::readFromData (static_cast<const char*> (data) + sizeof (sessionMagic), (size_t) sizeInBytes - sizeof (sessionMagic));
    }
    else if (std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes)); xmlState != nullptr)
    {
        state = juce::ValueTree::fromXml (*xmlState);
    }
    if (! state.hasType (apvts.state.getType()))
        return;

    // A session that is opened is no change to it, and what came before can't be undone into it
    const juce::ScopedValueSetter<bool> restoring (restoringSession, true);
    undoHistory.clear();
    editDepth = 0;
    _applyState (state);

    // A host that reads the outputs' names right after this gets the session's; the others are told
    if (juce::MessageManager::existsAndIsCurrentThread() && _nameChannels())
    {
        channelNamer.untold = true;
        channelNamer.triggerAsyncUpdate();
    }
}

void GranularDrumsProcessor::_applyState (juce::ValueTree newState)
{
    untouched = false;
    migrateState (newState);
    apvts.replaceState (newState);
    _setPadKinds (_readPadKinds (newState));
    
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
        for (const auto& hitTree : seqTree)
        {
            const int pad = hitTree.getProperty ("pad", -1), stepIndex = hitTree.getProperty ("step", -1), hit = hitTree.getProperty ("hit", -1);
            if (! hitTree.hasType ("HIT") || ! juce::isPositiveAndBelow (pad, numPads) || ! juce::isPositiveAndBelow (stepIndex, numSteps)
                || hit < 1 || hit >= maxRatchet)
                continue;
            auto& later = pattern[(size_t) pad][(size_t) stepIndex].later[(size_t) hit - 1];
            later.velocity = hitTree.getProperty ("velocity", LaterHit::follows);
            later.chance = hitTree.getProperty ("chance", LaterHit::follows);
            for (int l = 0; l < numStepLocks; ++l)
                if (hitTree.hasProperty (stepLockName ((StepLock) l)))
                    later.locks[(StepLock) l] = (float) (double) hitTree.getProperty (stepLockName ((StepLock) l));
        }
        sequencer.setPattern (pattern);
        sequencerPlaying = (seqTree.getProperty ("playState", "0") == "1");
        sequencerBpm = (double) seqTree.getProperty ("bpm", 120.0);
        ownClock = (bool) seqTree.getProperty ("ownClock", false);
        setPatternDensity ((float) (double) seqTree.getProperty ("density", 0.5));
    }
    
    // A file still loading belongs to the session that is being replaced
    analysisEngine.cancel();
    _restoreModulation (newState);
    _restoreSampleState (newState);
    _restoreOwnSounds (newState);
    _kitChanged();
}

juce::String GranularDrumsProcessor::saveKit (const juce::File& file, bool referToFactorySound)
{
    if (getSample() == nullptr && ! hasOwnSounds())
        return "There's no sound to save yet";

    auto state = _createState();
    for (auto* property : sessionOnlyProperties)
        state.removeProperty (property, nullptr);
    state.getChildWithName ("SEQUENCER").removeProperty ("playState", nullptr);
    for (auto pad : state.getChildWithName (ownSoundsStateName)) // where they were on your disk is nobody else's business
        pad.removeProperty ("path", nullptr);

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
        _kitChanged();
    }
    return {};
}

juce::String GranularDrumsProcessor::loadKit (const juce::File& file, bool withPattern)
{
    return loadKit (Kit { file.getFileNameWithoutExtension(), file }, withPattern);
}

juce::String GranularDrumsProcessor::loadKit (const Kit& kit, bool withPattern)
{
    if (kit.isInit())
    {
        // Everything as a new instance has it: no sound, every control at its default,
        // no steps. Only the window size, your clock choice and the DAW channels stay
        _rememberPattern();
        _arrangePads (_readPadKinds ({})); // so that swapped pads take their channels along
        auto state = std::make_unique<GranularDrumsProcessor>()->_createState();
        for (auto* property : { "winWidth", "winHeight" })
            if (apvts.state.hasProperty (property))
                state.setProperty (property, apvts.state.getProperty (property), nullptr);
        state.setProperty (kitNameProperty, kit.name, nullptr);
        state.setProperty (kitSourceProperty, kit.source(), nullptr);
        _keepChannels (state);
        state.getChildWithName ("SEQUENCER").setProperty ("ownClock", ownClock.load(), nullptr);
        state.getChildWithName ("SEQUENCER").setProperty ("playState", sequencerPlaying ? "1" : "0", nullptr);
        _applyState (state);
        return {};
    }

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
    return _loadKitData (contents, kit, withPattern);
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
    kits.push_back ({ "Init", {}, Kit::init }); // empty, always at the top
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

juce::String GranularDrumsProcessor::_loadKitData (const juce::MemoryBlock& contents, const Kit& kit, bool withPattern)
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
    // A kit can be of one-shots alone
    const bool onlyOneShots = ! sampleTree.isValid() && state.getChildWithName (ownSoundsStateName).getNumChildren() > 0;
    if (! onlyOneShots && ! _restoreEmbeddedAudio (sampleTree, audio))
    {
        if (sampleTree.hasProperty ("factorySound") && ! getFactorySounds().contains (sampleTree.getProperty ("factorySound").toString()))
            return "Can't find the factory sound " + sampleTree.getProperty ("factorySound").toString() + " for " + kit.name + ". Reinstall Granular Drums";
        return notAKit;
    }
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
    // The groove, mutes and solos carry on under the new kit. Where pads were swapped, here or in
    // the kit, they first follow their pads into the kit's order; at the end the kit comes into
    // the groove's, so that the kick's steps still play a kick, where you put it
    const auto order = getPadKinds();
    const auto groove = sequencer.getPattern();
    const bool anySteps = std::any_of (groove.begin(), groove.end(), [] (const auto& row) { return std::any_of (row.begin(), row.end(), [] (const Step& s) { return s.on; }); });
    if (withPattern)
        _rememberPattern();
    _arrangePads (_readPadKinds (state));
    if (withPattern)
    {
        state.getChildWithName ("SEQUENCER").setProperty ("playState", sequencerPlaying ? "1" : "0", nullptr);
    }
    else
    {
        removeChildrenWithName (state, "SEQUENCER");
        state.addChild (_createSequencerState(), -1, nullptr);
    }
    // Your clock choice stays when kits change
    state.getChildWithName ("SEQUENCER").setProperty ("ownClock", ownClock.load(), nullptr);
    for (int i = 0; i < numPads; ++i)
    {
        setParam (state, "mute" + juce::String (i), isPadMuted (i) ? 1.0f : 0.0f);
        setParam (state, "solo" + juce::String (i), isPadSoloed (i) ? 1.0f : 0.0f);
    }
    _keepChannels (state);
    for (int send = 0; send < fx::numSends; ++send)
    {
        setParam (state, Sends::returnParameter ("returnMute", send), isReturnMuted (send) ? 1.0f : 0.0f);
        setParam (state, Sends::returnParameter ("returnSolo", send), isReturnSoloed (send) ? 1.0f : 0.0f);
    }

    _applyState (state);
    if (! withPattern && anySteps)
        _arrangePads (order);
    return {};
}

void GranularDrumsProcessor::showError (const juce::String& error)
{
    const juce::ScopedLock lock (kitLock);
    loadError = error;
    _kitChanged();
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
        pad.setProperty ("automatic", padSlots[i].automatic, nullptr);
        pad.addChild (createMarkerTree ("REGION", { padSlots[i].region }), -1, nullptr);
        pad.addChild (createMarkerTree ("HOME", { padSlots[i].home }), -1, nullptr);
        pad.addChild (createMarkerTree ("SOURCE", { padSlots[i].source }), -1, nullptr);
        padTree.addChild (pad, -1, nullptr);
    }
    sampleTree.addChild (padTree, -1, nullptr);

    state.addChild (sampleTree, -1, nullptr);
}

void GranularDrumsProcessor::_writeOwnSounds (juce::ValueTree& state) const
{
    const juce::ScopedLock lock (kitLock);
    juce::ValueTree sounds (ownSoundsStateName);
    for (int i = 0; i < numPads; ++i)
    {
        const auto& slot = padSlots[i];
        if (slot.own == nullptr)
            continue;
        juce::ValueTree sound (ownSoundStateName);
        sound.setProperty ("index", i, nullptr);
        sound.setProperty ("name", slot.own->name, nullptr);
        sound.setProperty ("path", slot.own->path, nullptr);
        sound.setProperty ("seed", slot.seed, nullptr);
        sound.setProperty ("sampleRate", slot.own->sampleRate, nullptr);
        sound.setProperty ("numChannels", slot.own->buffer.getNumChannels(), nullptr);
        sound.setProperty ("numSamples", slot.own->buffer.getNumSamples(), nullptr);
        sound.setProperty ("format", slot.own->encoded.format, nullptr);
        sound.setProperty ("audio", juce::var (slot.own->encoded.data), nullptr);
        for (const auto& [id, value] : slot.knobsBefore)
        {
            juce::ValueTree knob ("BEFORE");
            knob.setProperty ("id", id, nullptr);
            knob.setProperty ("value", value, nullptr);
            sound.addChild (knob, -1, nullptr);
        }
        sounds.addChild (sound, -1, nullptr);
    }
    if (sounds.getNumChildren() > 0)
        state.addChild (sounds, -1, nullptr);
}

void GranularDrumsProcessor::_restoreOwnSounds (const juce::ValueTree& state)
{
    const juce::ScopedLock lock (kitLock);
    for (const auto& sound : state.getChildWithName (ownSoundsStateName))
    {
        const int index = sound.getProperty ("index", -1);
        auto restored = std::make_shared<SampleData>();
        if (! juce::isPositiveAndBelow (index, numPads) || ! _restoreEmbeddedAudio (sound, *restored))
            continue;
        restored->name = sound.getProperty ("name").toString();
        restored->path = sound.getProperty ("path").toString();
        restored->sampleRate = juce::jmax (1.0, (double) sound.getProperty ("sampleRate", 44100.0));
        auto& slot = padSlots[index];
        slot.own = std::move (restored);
        if (slot.seed == 0)
            slot.seed = (int) sound.getProperty ("seed", 0);
        if (slot.seed == 0)
            slot.seed = _createPadSoundSeed();
        slot.knobsBefore.clear();
        for (const auto& knob : sound)
            if (knob.hasType ("BEFORE"))
                slot.knobsBefore.emplace_back (knob.getProperty ("id").toString(), (float) (double) knob.getProperty ("value"));
        _assignSliceToPad (index);
    }
}

bool GranularDrumsProcessor::isAnythingModulated() const
{
    for (int pad = 0; pad < numPads; ++pad)
        if (modulation.getPad (pad).any())
            return true;
    return false;
}

void GranularDrumsProcessor::disconnectModulation (int padIndex)
{
    beginEdit();
    for (int pad = 0; pad < numPads; ++pad)
        if (padIndex < 0 || pad == padIndex)
            changeModulation (pad, [] (PadModulation& m) { m.amount = {}; });
    endEdit();
}

void GranularDrumsProcessor::copyModulation (StepLock target, int fromPad)
{
    const auto from = modulation.getPad (fromPad);
    beginEdit();
    for (int pad = 0; pad < numPads; ++pad)
        changeModulation (pad, [&] (PadModulation& m)
        {
            for (int s = 0; s < numModSources; ++s)
                m.of ((ModSource) s, target) = from.of ((ModSource) s, target);
        });
    endEdit();
}

// Only what isn't as in a new kit, by name
void GranularDrumsProcessor::_writeModulation (juce::ValueTree& state) const
{
    juce::ValueTree all (modulationStateName);
    const auto kit = modulation.get();
    if (kit == KitModulation())
        return;
    for (int k = 0; k < numModKnobs; ++k)
        all.setProperty (modKnobInfo ((ModKnob) k).id, kit[0][(ModKnob) k], nullptr);
    for (int i = 0; i < numPads; ++i)
    {
        const auto& m = kit[(size_t) i];
        if (! m.any())
            continue;
        juce::ValueTree pad (padStateName);
        pad.setProperty ("index", i, nullptr);
        for (int s = 0; s < numModSources; ++s)
            for (int t = 0; t < numModTargets; ++t)
                if (const float amount = m.of ((ModSource) s, (StepLock) t); ! juce::exactlyEqual (amount, 0.0f))
                {
                    juce::ValueTree route ("ROUTE");
                    route.setProperty ("source", modSourceName ((ModSource) s), nullptr);
                    route.setProperty ("target", stepLockName ((StepLock) t), nullptr);
                    route.setProperty ("amount", amount, nullptr);
                    pad.addChild (route, -1, nullptr);
                }
        all.addChild (pad, -1, nullptr);
    }
    state.addChild (all, -1, nullptr);
}

void GranularDrumsProcessor::_restoreModulation (const juce::ValueTree& state)
{
    KitModulation kit;
    const auto all = state.getChildWithName (modulationStateName);
    // The first test builds of 0.9 had these knobs in every pad: the first pad that uses them has the say
    auto knobs = all;
    if (! all.hasProperty (modKnobInfo (ModKnob::envShape).id))
        for (const auto& pad : all)
            if (pad.getNumChildren() > 0)
            {
                knobs = pad;
                break;
            }
    std::array<float, numModKnobs> knob;
    for (int k = 0; k < numModKnobs; ++k)
    {
        const auto& info = modKnobInfo ((ModKnob) k);
        knob[(size_t) k] = juce::jlimit (0.0f, info.choices > 0 ? (float) (info.choices - 1) : 1.0f, (float) (double) knobs.getProperty (info.id, info.defaultValue));
    }
    for (auto& m : kit)
        m.knob = knob;
    for (const auto& pad : all)
    {
        const int index = pad.getProperty ("index", -1);
        if (! juce::isPositiveAndBelow (index, numPads))
            continue;
        auto& m = kit[(size_t) index];
        for (const auto& route : pad)
            for (int s = 0; s < numModSources; ++s)
                for (int t = 0; t < numModTargets; ++t)
                    if (route.getProperty ("source").toString() == modSourceName ((ModSource) s) && route.getProperty ("target").toString() == stepLockName ((StepLock) t))
                        m.of ((ModSource) s, (StepLock) t) = juce::jlimit (-1.0f, 1.0f, (float) (double) route.getProperty ("amount"));
    }
    modulation.set (kit);
}

KitSettings GranularDrumsProcessor::_readKit (KitModulation& storage) const
{
    storage = modulation.get();
    auto kit = kitSettings.read();
    for (size_t pad = 0; pad < kit.size(); ++pad)
        kit[pad].modulation = storage[pad].any() ? &storage[pad] : nullptr;
    return kit;
}

double GranularDrumsProcessor::_longestHit (const KitSettings& kit, int pad) const
{
    return PadVoice::longestSeconds (kit[(size_t) pad], ownSeconds[(size_t) pad].load());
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
    restored->profile = SourceProfile (restored->buffer, restored->sampleRate);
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
            slot.automatic = (bool) pad.getProperty ("automatic", false);
            if (const auto source = readMarkerTree (pad.getChildWithName ("SOURCE"), numSamples); ! source.empty())
                slot.source = source.front();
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

    // Sessions from before Character didn't say; pads still in the order of the file are as it gave them
    const auto& markers = sample->markers;
    bool saysSo = false, inOrder = ! markers.empty();
    for (int i = 0; i < numPads; ++i)
    {
        saysSo = saysSo || padTree.getChildWithProperty ("index", i).hasProperty ("automatic");
        inOrder = inOrder && padSlots[i].home.sampleIndex == markers[(size_t) i % markers.size()].sampleIndex;
    }
    // Newer ones keep their slices as saved: matching again could swap two that are nearly the same
    if (! saysSo)
    {
        for (auto& slot : padSlots)
            slot.automatic = inOrder;
        _updateSourceRegions();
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
            juce::ParameterID ("pan" + n, 1), "Pad " + juce::String (i + 1) + " Pan", juce::NormalisableRange<float> (-1.0f, 1.0f, 0.01f), 0.0f, panAttributes()));

        // The hats choke each other
        juce::StringArray groups { "Off" };
        for (int g = 1; g <= numChokeGroups; ++g)
            groups.add (juce::String (g));
        params.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID ("choke" + n, 1),
                                                                        "Pad " + juce::String (i + 1) + " Choke Group", groups,
                                                                        shape.role == PadRole::hat ? 1 : 0));

        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID ("mono" + n, 1),
                                                                      "Pad " + juce::String (i + 1) + " Mono", false));
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID ("mute" + n, 1),
                                                                      "Pad " + juce::String (i + 1) + " Mute", false));
        params.push_back (std::make_unique<juce::AudioParameterBool> (juce::ParameterID ("solo" + n, 1),
                                                                      "Pad " + juce::String (i + 1) + " Solo", false));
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
    
    fx::addParameters (params);

    // New ones go last, so that the others keep their places in hosts that count them
    params.push_back (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID ("character", 1), "Character",
                                                                    juce::StringArray { "Classic", "Source" }, 0));
    Sends::addParameters (params);

    // The pads' own one-shots (2026-12-24)
    for (int i = 0; i < numPads; ++i)
    {
        const juce::String n (i);
        auto addFloat = [&] (const char* id, const char* name, juce::NormalisableRange<float> range, float defaultValue)
        {
            params.push_back (std::make_unique<juce::AudioParameterFloat> (juce::ParameterID (id + n, 2),
                                                                           "Pad " + juce::String (i + 1) + " Sample " + name, range, defaultValue));
        };
        addFloat ("sampleStart", "Start", { 0.0f, 1.0f, 0.0001f }, 0.0f);
        addFloat ("sampleEnd", "End", { 0.0f, 1.0f, 0.0001f }, 1.0f);
        addFloat ("sampleFade", "Fade", { 0.0f, 2000.0f, 0.1f, 0.3f }, 5.0f);
        addFloat ("sampleGrains", "Direct to Grains", { 0.0f, 1.0f, 0.01f }, 0.0f);
    }

    // The DAW channel of each strip in the Mixer (2026-12-25). Part of how the session is wired,
    // so not for automation
    juce::StringArray places { "Main" };
    for (int i = 1; i <= numDawChannels; ++i)
        places.add ("Ch " + juce::String (i));
    for (int strip = 0; strip < numPads + fx::numSends; ++strip)
        params.push_back (std::make_unique<juce::AudioParameterChoice> (
            juce::ParameterID (channelParameter (strip), 2),
            (strip < numPads ? "Pad " + juce::String (strip + 1) : "Send " + Sends::name (strip - numPads)) + " Channel",
            places, 0, juce::AudioParameterChoiceAttributes().withAutomatable (false)));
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

        std::array<bool, numPads> toAssign {};
        std::vector<RegionMarker> used;
        std::vector<int> toReassign;
        for (int i = 0; i < numPads; ++i)
        {
            auto& slot = padSlots[i];
            const auto before = slot.region;

            if (isNewFileLoaded)
            {
                slot.region = slot.home = regions[(size_t) i % regions.size()];
                slot.automatic = true;
            }
            else if (available (slot.home))
                slot.region = slot.home;
            else if (! available (slot.region))
                toReassign.push_back (i);

            if (isNewFileLoaded || slot.seed == 0)
                slot.seed = _createPadSoundSeed();

            if (toReassign.empty() || toReassign.back() != i)
            {
                used.push_back (slot.region);
                toAssign[(size_t) i] = isNewFileLoaded || ! same (before, slot.region);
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
            toAssign[(size_t) toReassign[k]] = true;
        }

        const auto moved = _updateSourceRegions();
        for (int i = 0; i < numPads; ++i)
            if ((toAssign[(size_t) i] || moved[(size_t) i]) && (padSlots[i].own == nullptr || isNewFileLoaded)) // a one-shot is heard in place of its slice
                _assignSliceToPad (i);
    }

    if (isNewFileLoaded)
        for (int i = 0; i < numPads; ++i)
            if (auto* param = apvts.getParameter ("decay" + juce::String (i)); param != nullptr && getOwnSound (i) == nullptr)
                param->setValueNotifyingHost (param->getNormalisableRange().convertTo0to1 (padShape (i).decay));

    _kitChanged();
}

std::array<int, numPads> GranularDrumsProcessor::getPadKinds() const
{
    std::array<int, numPads> kinds;
    for (int pad = 0; pad < numPads; ++pad)
        kinds[(size_t) pad] = getPadKind (pad);
    return kinds;
}

// Each pad's own number unless the state says otherwise, and says it right: every kind once
std::array<int, numPads> GranularDrumsProcessor::_readPadKinds (const juce::ValueTree& state)
{
    std::array<int, numPads> own, read {};
    std::iota (own.begin(), own.end(), 0);
    const auto text = juce::StringArray::fromTokens (state.getProperty (padKindsProperty).toString(), false);
    if (text.size() != numPads)
        return own;
    for (int pad = 0; pad < numPads; ++pad)
        read[(size_t) pad] = text[pad].getIntValue();
    return std::is_permutation (read.begin(), read.end(), own.begin()) ? read : own;
}

void GranularDrumsProcessor::_setPadKinds (const std::array<int, numPads>& kinds)
{
    if (kinds == getPadKinds())
        return;
    for (size_t pad = 0; pad < kinds.size(); ++pad)
        padKinds[pad] = kinds[pad];
    channelNamer.triggerAsyncUpdate();
}

void GranularDrumsProcessor::swapPads (int a, int b)
{
    if (a == b || ! juce::isPositiveAndBelow (a, numPads) || ! juce::isPositiveAndBelow (b, numPads))
        return;
    _remember ({}); // the order is all it takes to go back
    _swapPads (a, b);
}

void GranularDrumsProcessor::_arrangePads (const std::array<int, numPads>& kinds)
{
    for (int pad = 0; pad < numPads; ++pad)
        for (int other = pad + 1; other < numPads && getPadKind (pad) != kinds[(size_t) pad]; ++other)
            if (getPadKind (other) == kinds[(size_t) pad])
                _swapPads (pad, other);
}

void GranularDrumsProcessor::_swapPads (int a, int b)
{
    {
        // The audio goes on meanwhile, with the pads as they were
        const juce::SpinLock::ScopedLockType moving (movingPads);

        auto trade = [this] (const juce::String& idA, const juce::String& idB)
        {
            auto *pa = apvts.getParameter (idA), *pb = apvts.getParameter (idB);
            const float va = pa->getValue(), vb = pb->getValue();
            if (juce::exactlyEqual (va, vb))
                return;
            pa->setValueNotifyingHost (vb);
            pb->setValueNotifyingHost (va);
        };
        for (auto* id : { "pitch", "attack", "hold", "decay", "body", "grainSize", "grainSpray", "grainDensity", "grainReverse", "cutoff",
                          "resonance", "drive", "level", "pan", "choke", "mono", "mute", "solo", "sampleStart", "sampleEnd", "sampleFade", "sampleGrains" })
            trade (id + juce::String (a), id + juce::String (b));
        for (int send = 0; send < fx::numSends; ++send)
            trade (Sends::padParameter (send, a), Sends::padParameter (send, b));
        trade (channelParameter (a), channelParameter (b));

        auto kit = modulation.get();
        std::swap (kit[(size_t) a], kit[(size_t) b]);
        modulation.set (kit);

        auto kinds = getPadKinds();
        std::swap (kinds[(size_t) a], kinds[(size_t) b]);
        _setPadKinds (kinds);
        {
            const juce::ScopedLock lock (kitLock);
            std::swap (padSlots[a], padSlots[b]);
            ownSeconds[(size_t) a] = ownSeconds[(size_t) b].exchange (ownSeconds[(size_t) a]);
        }
        for (auto& ref : stepSelection)
            ref.pad = ref.pad == a ? b : ref.pad == b ? a : ref.pad;

        // Last what plays by itself, in no time at all
        const auto pattern = sequencer.getPattern();
        for (int step = 0; step < numSteps; ++step)
        {
            sequencer.setStep (a, step, pattern[(size_t) b][(size_t) step]);
            sequencer.setStep (b, step, pattern[(size_t) a][(size_t) step]);
        }
        padEngine.swapPads (a, b);
    }
    _kitChanged();
}

void GranularDrumsProcessor::_remember (UndoPoint point)
{
    point.kinds = getPadKinds();
    undoHistory.push_back (std::move (point));
    if (undoHistory.size() > 64)
        undoHistory.erase (undoHistory.begin());
}

void GranularDrumsProcessor::_rememberPattern()
{
    UndoPoint point;
    point.pattern = sequencer.getPattern();
    _remember (std::move (point));
}

// What a random roll of the pads or the sound changes
void GranularDrumsProcessor::_rememberKit (bool andPattern)
{
    UndoPoint point;
    point.hasKit = true;
    if (andPattern)
        point.pattern = sequencer.getPattern();
    {
        const juce::ScopedLock lock (kitLock);
        point.sample = sample;
        std::copy (std::begin (padSlots), std::end (padSlots), point.slots.begin());
    }
    auto keep = [&] (const juce::String& id)
    {
        if (auto* p = apvts.getParameter (id))
            point.parameters.emplace_back (id, p->getValue());
    };
    for (int i = 0; i < numPads; ++i)
    {
        keep ("pitch" + juce::String (i));
        keep ("decay" + juce::String (i));
    }
    keep ("selectionStart");
    keep ("selectionEnd");
    point.kitName = apvts.state.getProperty (kitNameProperty);
    point.kitSource = apvts.state.getProperty (kitSourceProperty);
    _remember (std::move (point));
}

void GranularDrumsProcessor::undo()
{
    if (undoHistory.empty())
        return;
    auto point = std::move (undoHistory.back());
    undoHistory.pop_back();

    _arrangePads (point.kinds);
    if (point.pattern.has_value())
        sequencer.setPattern (*point.pattern);
    if (point.modulation.has_value())
        modulation.set (*point.modulation);

    for (const auto& [id, value] : point.parameters)
        if (auto* p = apvts.getParameter (id); p != nullptr && p->getValue() != value)
            p->setValueNotifyingHost (value);

    if (point.hasKit)
    {
        // A random sound that is still loading is dropped
        if (randomPadsWhenLoaded)
        {
            analysisEngine.cancel();
            randomPadsWhenLoaded = false;
        }
        {
            const juce::ScopedLock lock (kitLock);
            const bool newSound = sample != point.sample;
            sample = point.sample;
            std::copy (point.slots.begin(), point.slots.end(), std::begin (padSlots));
            if (newSound)
                loadError.clear();
            _clearPads();
            for (int i = 0; i < numPads; ++i)
                _assignSliceToPad (i);
        }
        auto restore = [this] (const char* property, const juce::var& value)
        {
            if (value.isVoid())
                apvts.state.removeProperty (property, nullptr);
            else
                apvts.state.setProperty (property, value, nullptr);
        };
        restore (kitNameProperty, point.kitName);
        restore (kitSourceProperty, point.kitSource);
        _kitChanged();
    }
    _stateChanged();
}

void GranularDrumsProcessor::_stateChanged()
{
    if (restoringSession)
        return;
    ++stateChangeCount;
    hostNotifier.triggerAsyncUpdate();
}

GranularDrumsProcessor::Snapshot GranularDrumsProcessor::_snapshot() const
{
    Snapshot snapshot;
    snapshot.pattern = sequencer.getPattern();
    for (auto* parameter : getParameters())
        snapshot.parameters.push_back (parameter->getValue());
    {
        const juce::ScopedLock lock (kitLock);
        snapshot.sample = sample;
        std::copy (std::begin (padSlots), std::end (padSlots), snapshot.slots.begin());
    }
    snapshot.kitName = apvts.state.getProperty (kitNameProperty);
    snapshot.kitSource = apvts.state.getProperty (kitSourceProperty);
    snapshot.modulation = modulation.get();
    return snapshot;
}

void GranularDrumsProcessor::beginEdit()
{
    if (editDepth++ == 0)
        editStart = _snapshot();
}

// Keeps what the edit changed, as it was before
void GranularDrumsProcessor::endEdit()
{
    if (editDepth == 0 || --editDepth > 0)
        return;

    const auto now = _snapshot();
    UndoPoint point;
    if (! (now.pattern == editStart.pattern))
        point.pattern = editStart.pattern;
    if (now.modulation != editStart.modulation)
        point.modulation = editStart.modulation;

    const auto& parameters = getParameters();
    for (int i = 0; i < parameters.size(); ++i)
        if (now.parameters[(size_t) i] != editStart.parameters[(size_t) i])
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameters[i]))
                point.parameters.emplace_back (withId->paramID, editStart.parameters[(size_t) i]);

    auto sameSlot = [] (const PadSlot& a, const PadSlot& b)
    {
        auto same = [] (const RegionMarker& x, const RegionMarker& y) { return x.sampleIndex == y.sampleIndex && x.lengthInSamples == y.lengthInSamples; };
        return a.own == b.own && a.seed == b.seed && a.automatic == b.automatic && same (a.region, b.region) && same (a.home, b.home) && same (a.source, b.source);
    };
    if (now.sample != editStart.sample || ! std::equal (now.slots.begin(), now.slots.end(), editStart.slots.begin(), sameSlot))
    {
        point.hasKit = true;
        point.sample = editStart.sample;
        point.slots = editStart.slots;
        point.kitName = editStart.kitName;
        point.kitSource = editStart.kitSource;
    }

    if (point.pattern.has_value() || point.modulation.has_value() || point.hasKit || ! point.parameters.empty())
        _remember (std::move (point));
    editStart = {};
}

// A knob, a button or a slider of the plug-in's own, turned by hand
void GranularDrumsProcessor::parameterGestureChanged (int index, bool gestureIsStarting)
{
    if (! juce::MessageManager::existsAndIsCurrentThread())
        return;
    if (gestureIsStarting)
    {
        openGestures.push_back (index);
        beginEdit();
    }
    else
    {
        if (const auto at = std::find (openGestures.begin(), openGestures.end(), index); at != openGestures.end())
            openGestures.erase (at);
        endEdit();
    }
}

void GranularDrumsProcessor::endAllEdits()
{
    const auto open = openGestures;
    for (const int index : open)
        getParameters()[index]->endChangeGesture();
    while (editDepth > 0)
        endEdit();
}

void GranularDrumsProcessor::clearPattern()
{
    _rememberPattern();
    sequencer.setPattern ({});
    _stateChanged();
}

void GranularDrumsProcessor::randomizePattern()
{
    _rememberPattern();
    _randomizePattern();
}

void GranularDrumsProcessor::_randomizePattern()
{
    const juce::ScopedLock lock (kitLock);
    const auto rolled = PatternTools::randomPattern (patternDensity, random);
    Pattern pattern;
    for (int pad = 0; pad < numPads; ++pad)
        pattern[(size_t) pad] = rolled[(size_t) getPadKind (pad)];
    sequencer.setPattern (pattern);
    _stateChanged();
}

void GranularDrumsProcessor::clearRow (int pad)
{
    if (! juce::isPositiveAndBelow (pad, numPads))
        return;
    if (editDepth == 0) // else that edit is the undo step
        _rememberPattern();
    for (int step = 0; step < numSteps; ++step)
        sequencer.setStep (pad, step, {});
    _stateChanged();
}

// The row as a whole random pattern would have it, with the same density
void GranularDrumsProcessor::randomizeRow (int pad)
{
    if (! juce::isPositiveAndBelow (pad, numPads))
        return;
    if (editDepth == 0) // else that edit is the undo step
        _rememberPattern();
    const juce::ScopedLock lock (kitLock);
    // A kit's pattern often leaves a pad out (it plays one of the two kicks, one of the
    // hats...), so roll until this pad plays, and plays something new
    const auto kind = (size_t) getPadKind (pad);
    auto playsIn = [kind] (const Pattern& p)
    {
        int hits = 0;
        for (const auto& step : p[kind])
            hits += step.on ? 1 : 0;
        return hits;
    };
    const auto current = sequencer.getPattern();
    Pattern rolled;
    for (int attempt = 0; attempt < 1000; ++attempt)
    {
        // Some pads only play when it is busier (percussion at Density 0): go up bit by bit
        const float density = juce::jmin (1.0f, patternDensity + 0.1f * (float) (attempt / 100));
        rolled = PatternTools::randomPattern (density, random);
        bool same = true;
        for (int step = 0; step < numSteps; ++step)
            same = same && rolled[kind][(size_t) step].on == current[(size_t) pad][(size_t) step].on;
        if (playsIn (rolled) > 0 && ! same)
            break;
    }
    for (int step = 0; step < numSteps; ++step)
        sequencer.setStep (pad, step, rolled[kind][(size_t) step]);
    _stateChanged();
}

bool GranularDrumsProcessor::isPadMuted (int pad) const { return muteParams[(size_t) pad]->load() > 0.5f; }
bool GranularDrumsProcessor::isPadSoloed (int pad) const { return soloParams[(size_t) pad]->load() > 0.5f; }

bool GranularDrumsProcessor::isAnyPadSoloed() const
{
    return std::any_of (soloParams.begin(), soloParams.end(), [] (const auto* solo) { return solo->load() > 0.5f; });
}

bool GranularDrumsProcessor::isReturnMuted (int send) const { return apvts.getRawParameterValue (Sends::returnParameter ("returnMute", send))->load() > 0.5f; }
bool GranularDrumsProcessor::isReturnSoloed (int send) const { return apvts.getRawParameterValue (Sends::returnParameter ("returnSolo", send))->load() > 0.5f; }

bool GranularDrumsProcessor::isPadAudible (int pad) const
{
    if (isPadMuted (pad))
        return false;
    if (isPadSoloed (pad))
        return true;
    return ! isAnyPadSoloed();
}

namespace
{
void setBool (juce::AudioProcessorValueTreeState& state, const juce::String& id, bool on)
{
    if (auto* p = state.getParameter (id))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (on ? 1.0f : 0.0f);
        p->endChangeGesture();
    }
}
}

void GranularDrumsProcessor::setPadMuted (int pad, bool on) { setBool (apvts, "mute" + juce::String (pad), on); }
void GranularDrumsProcessor::setPadSoloed (int pad, bool on) { setBool (apvts, "solo" + juce::String (pad), on); }
void GranularDrumsProcessor::setReturnMuted (int send, bool on) { setBool (apvts, Sends::returnParameter ("returnMute", send), on); }
void GranularDrumsProcessor::setReturnSoloed (int send, bool on) { setBool (apvts, Sends::returnParameter ("returnSolo", send), on); }

juce::String GranularDrumsProcessor::channelParameter (int strip)
{
    return strip < numPads ? "channel" + juce::String (strip) : Sends::returnParameter ("returnChannel", strip - numPads);
}

int GranularDrumsProcessor::getChannel (int strip) const
{
    return juce::roundToInt (apvts.getRawParameterValue (channelParameter (strip))->load());
}

void GranularDrumsProcessor::setChannel (int strip, int channel)
{
    if (auto* p = apvts.getParameter (channelParameter (strip)); p != nullptr && getChannel (strip) != channel)
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) channel));
        p->endChangeGesture();
    }
}

void GranularDrumsProcessor::setAllChannels (const std::function<int (int)>& channelOf)
{
    beginEdit(); // one undo step
    for (int strip = 0; strip < numPads + fx::numSends; ++strip)
        setChannel (strip, channelOf (strip));
    endEdit();
}

// What the DAW lists it as: "1 kick (Ch 1)", "9-12 hat (Ch 9)", "13, 15 tom, perc (Ch 13)"
juce::String GranularDrumsProcessor::getChannelName (int channel) const
{
    const auto number = "Ch " + juce::String (channel);
    juce::StringArray numbers, roles, names;
    for (int pad = 0; pad < numPads; ++pad)
    {
        if (getChannel (pad) != channel)
            continue;
        int last = pad;
        while (last + 1 < numPads && getChannel (last + 1) == channel)
            ++last;
        numbers.add (juce::String (pad + 1) + (last > pad ? "-" + juce::String (last + 1) : juce::String()));
        for (int p = pad; p <= last; ++p)
            roles.addIfNotAlreadyThere (padName (p));
        pad = last;
    }
    if (! numbers.isEmpty())
        names.add (numbers.joinIntoString (", ") + " " + roles.joinIntoString (", "));
    for (int strip = numPads; strip < numPads + fx::numSends; ++strip)
        if (getChannel (strip) == channel)
            names.add (_stripName (strip));
    // Nothing on it: the strip it is for, unless that went elsewhere
    if (names.isEmpty() && getChannel (channel - 1) == 0)
        names.add (_stripName (channel - 1));
    return names.isEmpty() ? number : names.joinIntoString (", ") + " (" + number + ")";
}

// Not as an Audio Unit: names that differ from a new instance's can crash Live 11 when it
// duplicates a plug-in with more than 16 outputs (JUCE CHANGES.txt in its AudioUnitSDK)
bool GranularDrumsProcessor::_nameChannels()
{
    bool changed = false;
    if (wrapperType != wrapperType_AudioUnit)
        for (int channel = 1; channel <= numDawChannels; ++channel)
            if (const auto name = getChannelName (channel); getBus (false, channel)->getName() != name)
            {
                getBus (false, channel)->setName (name);
                changed = true;
            }
    return changed;
}

void GranularDrumsProcessor::parameterValueChanged (int index, float)
{
    if (index >= firstChannelParameter)
        channelNamer.triggerAsyncUpdate();
}

void GranularDrumsProcessor::ChannelNamer::handleAsyncUpdate()
{
    if (! owner._nameChannels() && ! std::exchange (untold, false))
        return;
    ChangeDetails details;
    details.busNamesChanged = true;
    owner.updateHostDisplay (details);
}

bool GranularDrumsProcessor::isChannelOpen (int channel) const
{
    const auto* bus = getBus (false, channel);
    return bus != nullptr && bus->isEnabled();
}

// They belong to the session in the DAW, not to the kit
void GranularDrumsProcessor::_keepChannels (juce::ValueTree& state) const
{
    for (int strip = 0; strip < numPads + fx::numSends; ++strip)
        setParam (state, channelParameter (strip), (float) getChannel (strip));
}

juce::AudioBuffer<float> GranularDrumsProcessor::renderPad (int padIndex, juce::AudioBuffer<float>* sent, double atMostSeconds) const
{
    const auto sound = padEngine.getPadSound (padIndex);
    if (sound == nullptr || sound->audio().getNumSamples() < 2)
        return {};

    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    KitModulation storage;
    const auto kit = _readKit (storage);

    auto engine = std::make_unique<PadEngine>();
    engine->prepare (rate);
    engine->setPadSound (padIndex, sound);
    PadEventList events;
    events.add ({ 0, padIndex, 1.0f, {} });

    juce::AudioBuffer<float> audio (2, juce::roundToInt (rate * juce::jmin (atMostSeconds, _longestHit (kit, padIndex) + 0.02)));
    audio.clear();
    if (sent != nullptr)
    {
        sent->setSize (4, audio.getNumSamples());
        sent->clear();
    }
    engine->process (audio, events, kit, sent, { 0.0, (isSyncedToHost() ? getHostBpm() : getSequencerBpm()) / 60.0 / rate });

    int length = audio.getNumSamples();
    while (length > 1 && juce::jmax (std::abs (audio.getSample (0, length - 1)), std::abs (audio.getSample (1, length - 1))) < 1.0e-6f)
        --length;
    audio.setSize (2, length, true);
    if (sent != nullptr)
        sent->setSize (4, length, true);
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

namespace
{
// 32-bit float, so nothing clips
bool writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double rate)
{
    file.deleteFile();
    auto stream = std::make_unique<juce::FileOutputStream> (file);
    if (! stream->openedOk())
        return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (stream.get(), rate, 2, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

void trimSilence (juce::AudioBuffer<float>& audio)
{
    int length = audio.getNumSamples();
    while (length > 1 && juce::jmax (std::abs (audio.getSample (0, length - 1)), std::abs (audio.getSample (1, length - 1))) < 1.0e-6f)
        --length;
    audio.setSize (2, length, true);
}
}

// One pad's hit through the output as the plug-in plays it: the sends it has, Mackity's
// Drive and the Level, from silence, as a hit on its own sounds
juce::File GranularDrumsProcessor::exportOneShot (int pad, const juce::File& folder) const
{
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    auto mixer = _makeExportSends (rate);
    juce::AudioBuffer<float> sent;
    auto audio = renderPad (pad, mixer != nullptr ? &sent : nullptr);
    if (audio.getNumSamples() == 0)
        return {};
    const double bpm = isSyncedToHost() ? getHostBpm() : getSequencerBpm();

    // Room for the sends, Mackity's filters and the kit effects to ring out, then the silence after is cut again
    auto effects = _makeExportEffects (rate);
    const int late = effects != nullptr ? effects->getLatency() : 0;
    audio.setSize (2, audio.getNumSamples() + juce::roundToInt (rate * (effects != nullptr || mixer != nullptr ? 8.0 : 0.25)) + late, true, true);
    if (mixer != nullptr)
    {
        mixer->ignoreSolos(); // one-shots are of every pad, muted and soloed ones too
        sent.setSize (4, audio.getNumSamples(), true, true);
        for (int start = 0; start < audio.getNumSamples(); start += 512)
        {
            const int len = juce::jmin (512, audio.getNumSamples() - start);
            juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, start, len), sentBlock (sent.getArrayOfWritePointers(), 4, start, len);
            mixer->process (block, sentBlock, { bpm, start * bpm / 60.0 / rate, true }, false);
        }
    }
    MackityProcessor output;
    output.prepareToPlay (rate);
    output.processBlock (audio, distortionDrive->load(), distortionOutput->load(), ! masterBypassForTests.load());
    if (effects != nullptr)
    {
        for (int start = 0; start < audio.getNumSamples(); start += 512)
        {
            const int len = juce::jmin (512, audio.getNumSamples() - start);
            juce::AudioBuffer<float> block (audio.getArrayOfWritePointers(), 2, start, len);
            effects->process (block, { bpm, start * bpm / 60.0 / rate, true });
        }
        // An effect that looks ahead delays the sound: the hit starts at the file's start
        const int lateNow = effects->getLatency();
        if (lateNow > 0)
            for (int ch = 0; ch < 2; ++ch)
            {
                auto* d = audio.getWritePointer (ch);
                std::memmove (d, d + lateNow, sizeof (float) * (size_t) (audio.getNumSamples() - lateNow));
                juce::FloatVectorOperations::clear (d + audio.getNumSamples() - lateNow, lateNow);
            }
    }
    trimSilence (audio);

    folder.createDirectory();
    const auto file = folder.getChildFile (juce::String (pad + 1).paddedLeft ('0', 2) + " " + padName (pad) + ".wav");
    return writeWav (file, audio, rate) ? file : juce::File();
}

juce::Array<juce::File> GranularDrumsProcessor::exportWavs (const juce::File& folder) const
{
    juce::Array<juce::File> files;
    for (int pad = 0; pad < numPads; ++pad)
        if (const auto file = exportOneShot (pad, folder); file != juce::File())
            files.add (file);
    return files;
}

// Four bars of the pattern as it sounds, made to loop without a seam: each bar rolls its
// steps' chances (the same every pass), each hit's variation restarts each pass, and the
// passes run until every tail and Mackity's loudness match have settled. The last pass
// is kept: its start holds the tails of its own end, as when it loops.
juce::AudioBuffer<float> GranularDrumsProcessor::renderLoop (int extraPasses) const { return _renderPattern (extraPasses, false); }

// The same four bars before Out, taken apart: left and right of each pad after its Level and
// Pan, then of what comes back from A and B
juce::AudioBuffer<float> GranularDrumsProcessor::renderTracks() const { return _renderPattern (0, true); }

juce::AudioBuffer<float> GranularDrumsProcessor::_renderPattern (int extraPasses, bool asTracks) const
{
    const double rate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    const double bpm = isSyncedToHost() ? getHostBpm() : getSequencerBpm();
    const double samplesPerBeat = rate * 60.0 / juce::jlimit (20.0, 999.0, bpm);
    constexpr int bars = 4;
    const int loopLength = juce::roundToInt (bars * numSteps * StepSequencer::beatsPerStep * samplesPerBeat);
    KitModulation storage;
    auto kit = _readKit (storage);
    for (int pad = 0; pad < numPads; ++pad)
        kit[(size_t) pad].channel = asTracks ? pad + 1 : 0;
    const auto pattern = getPattern();

    std::vector<PadEvent> hits;
    juce::Random chance (20251130);
    double tail = 0.0;
    for (int pad = 0; pad < numPads; ++pad)
    {
        tail = juce::jmax (tail, _longestHit (kit, pad) + 0.02);
        if (! isPadAudible (pad))
            continue;
        for (int bar = 0; bar < bars; ++bar)
        for (int index = 0; index < numSteps; ++index)
        {
            const auto& step = pattern[(size_t) pad][(size_t) index];
            if (! step.on)
                continue;
            std::array<int, 8> rolled;
            rolled.fill (-1);
            for (int hit = 0; hit < step.ratchet; ++hit)
            {
                const int roll = step.hasOwnChance (hit) ? hit : 0;
                auto& plays = rolled[(size_t) juce::jlimit (0, 7, roll)];
                if (plays < 0)
                    plays = step.chanceOf (hit) >= 100 || chance.nextFloat() * 100.0f < (float) step.chanceOf (hit) ? 1 : 0;
                if (plays == 0)
                    continue;
                const double ppq = (bar * numSteps + index + (double) hit / step.ratchet) * StepSequencer::beatsPerStep;
                const int at = juce::jmin (loopLength - 1, (int) std::floor (ppq * samplesPerBeat + 0.5));
                hits.push_back ({ at, pad, (float) step.velocityOf (hit) / 127.0f, step.locksOf (hit) });
            }
        }
    }
    std::stable_sort (hits.begin(), hits.end(), [] (const PadEvent& a, const PadEvent& b) { return a.sample < b.sample; });

    auto engine = std::make_unique<PadEngine>();
    engine->prepare (rate);
    for (int pad = 0; pad < numPads; ++pad)
        engine->setPadSound (pad, padEngine.getPadSound (pad));
    MackityProcessor output;
    output.prepareToPlay (rate);
    auto effects = asTracks ? nullptr : _makeExportEffects (rate);
    auto mixer = _makeExportSends (rate);
    for (const bool rings : { effects != nullptr, mixer != nullptr })
        tail += rings ? 6.0 : 0.0; // echoes and reverb settle too
    juce::AudioBuffer<float> sent (4, 512);

    // With an effect that looks ahead the sound comes later: one more pass, and the loop
    // is read that much later, so it still starts on the one
    int late = 0;
    if (effects != nullptr)
    {
        juce::AudioBuffer<float> silence (2, 32);
        silence.clear();
        effects->process (silence, { bpm, 0.0, true });
        late = juce::jmin (effects->getLatency(), loopLength);
    }
    const int passes = 1 + (int) std::ceil ((tail + 6.0) * rate / loopLength) + extraPasses + (late > 0 ? 1 : 0);
    static_assert (numDawChannels == numPads + fx::numSends);
    const int channels = asTracks ? 2 * (numPads + fx::numSends) : 2;
    juce::AudioBuffer<float> pass (channels, loopLength), previous (channels, late > 0 ? loopLength : 0);
    constexpr int blockSize = 512;
    juce::AudioBuffer<float> nowhere (2, blockSize); // Main of the tracks: everything has its own place
    if (asTracks && mixer != nullptr)
        mixer->separateReturns();
    for (int p = 0; p < passes; ++p)
    {
        engine->restartHits();
        if (late > 0)
            previous.makeCopyOf (pass);
        pass.clear();
        size_t next = 0;
        for (int start = 0; start < loopLength; start += blockSize)
        {
            const int n = juce::jmin (blockSize, loopLength - start);
            PadEventList events;
            for (; next < hits.size() && hits[next].sample < start + n; ++next)
            {
                auto e = hits[next];
                e.sample -= start;
                events.add (e);
            }
            juce::AudioBuffer<float> block (asTracks ? nowhere.getArrayOfWritePointers() : pass.getArrayOfWritePointers(), 2, asTracks ? 0 : start, n);
            DawChannels places {};
            if (asTracks)
            {
                block.clear();
                for (size_t i = 0; i < (size_t) (numPads + fx::numSends); ++i)
                    places[i] = { pass.getWritePointer (2 * (int) i, start), pass.getWritePointer (2 * (int) i + 1, start) };
            }
            const auto* own = asTracks ? &places : nullptr;
            const fx::Transport transport { bpm, (start + (double) p * loopLength) / samplesPerBeat, true };
            // The LFOs' slowest cycle is the loop's length, so each pass is the same to them
            const ModClock clock { start / samplesPerBeat, 1.0 / samplesPerBeat };
            if (mixer != nullptr)
            {
                juce::AudioBuffer<float> sentBlock (sent.getArrayOfWritePointers(), 4, n);
                sentBlock.clear();
                engine->process (block, events, kit, &sentBlock, clock, own);
                mixer->process (block, sentBlock, transport, isAnyPadSoloed(), own);
            }
            else
            {
                engine->process (block, events, kit, nullptr, clock, own);
            }
            if (asTracks)
                continue;
            output.processBlock (block, distortionDrive->load(), distortionOutput->load(), ! masterBypassForTests.load());
            if (effects != nullptr)
                effects->process (block, transport);
        }
    }
    if (late == 0)
        return pass;
    juce::AudioBuffer<float> shifted (2, loopLength);
    for (int ch = 0; ch < 2; ++ch)
    {
        shifted.copyFrom (ch, 0, previous, ch, late, loopLength - late);
        shifted.copyFrom (ch, loopLength - late, pass, ch, 0, late);
    }
    return shifted;
}

// A second rack for drag-outs, with the window's settings; none when the rack is empty
std::unique_ptr<fx::Rack> GranularDrumsProcessor::_makeExportEffects (double rate) const
{
    if (fxRack.isEmpty())
        return {};
    auto rack = std::make_unique<fx::Rack>();
    rack->connect (const_cast<juce::AudioProcessorValueTreeState&> (apvts));
    rack->prepare (rate);
    return rack;
}

std::unique_ptr<Sends> GranularDrumsProcessor::_makeExportSends (double rate) const
{
    if (sends.isEmpty())
        return {};
    auto mixer = std::make_unique<Sends>();
    mixer->connect (const_cast<juce::AudioProcessorValueTreeState&> (apvts));
    mixer->prepare (rate);
    return mixer;
}

juce::File GranularDrumsProcessor::exportLoop (const juce::File& folder) const
{
    const auto audio = renderLoop();
    if (audio.getNumSamples() == 0)
        return {};
    folder.createDirectory();
    const double bpm = isSyncedToHost() ? getHostBpm() : getSequencerBpm();
    const auto file = folder.getChildFile ("Granular Drums loop " + juce::String (juce::roundToInt (bpm)) + " BPM 4 bars.wav");
    return writeWav (file, audio, getSampleRate() > 0.0 ? getSampleRate() : 44100.0) ? file : juce::File();
}

// For a DAW track each: what plays in the pattern, every file as long as the loop. What a pad
// sends to A and B is in the returns' own files
juce::Array<juce::File> GranularDrumsProcessor::exportTracks (const juce::File& folder) const
{
    auto audio = renderTracks();
    const int length = audio.getNumSamples();
    juce::Array<juce::File> files;
    folder.createDirectory();
    for (int strip = 0; strip < numPads + fx::numSends; ++strip)
    {
        const juce::AudioBuffer<float> track (audio.getArrayOfWritePointers() + 2 * strip, 2, length);
        if (track.getMagnitude (0, length) < 1.0e-5f)
            continue;
        const auto name = strip < numPads ? juce::String (strip + 1).paddedLeft ('0', 2) + " " + padName (strip) : "Send " + Sends::name (strip - numPads);
        if (const auto file = folder.getChildFile (name + ".wav"); writeWav (file, track, getSampleRate() > 0.0 ? getSampleRate() : 44100.0))
            files.add (file);
    }
    return files;
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new GranularDrumsProcessor();
}
