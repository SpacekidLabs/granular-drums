#pragma once

#include <JuceHeader.h>
#include "DSP/AnalysisEngine.h"
#include "DSP/PadEngine.h"
#include "DSP/PatternTools.h"
#include "DSP/MackityProcessor.h"
#include "DSP/FxRack.h"
#include "DSP/Sends.h"
#include <optional>

class GranularDrumsProcessor  : public juce::AudioProcessor, private juce::AsyncUpdater, private juce::AudioProcessorParameter::Listener
{
public:
    GranularDrumsProcessor();
    ~GranularDrumsProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    void startAnalysis (const juce::File& file);

    // The factory sounds are files, installed once for every format (#37). Looked for, in the
    // order of getFactorySoundPlaces(): the shared folder (on Linux $XDG_DATA_HOME first, then
    // ~/.local/share, #53), then Contents/Resources/Sounds inside the plug-in's bundle or a
    // "Granular Drums Sounds" folder next to it, then (Linux) /opt and /usr/share, then (dev
    // builds) the repository's Sounds folder. Empty if none is found.
    static juce::File getFactorySoundFolder();
    static juce::File getSharedSoundFolder();
    static juce::Array<juce::File> getFactorySoundPlaces();
    static juce::StringArray getFactorySounds();
    void loadFactorySound (int index);
    void triggerPad (int padIndex);

    // A kit is one file with its sound, settings and pattern. Both return an error, or nothing.
    // A factory kit names its factory sound instead of carrying it.
    juce::String saveKit (const juce::File& file, bool referToFactorySound = false);
    juce::String loadKit (const juce::File& file, bool withPattern = false);
    static constexpr auto kitExtension = ".gdkit";

    // The factory kits, then the user's from getUserKitFolder(), each by name
    struct Kit
    {
        juce::String name;
        juce::File file;       // a user kit
        int factoryIndex = -1; // a factory kit, or init
        static constexpr int init = -2; // Init: empty, always first
        bool isInit() const { return factoryIndex == init; }
        juce::String source() const { return isInit() ? juce::String ("init") : factoryIndex >= 0 ? "factory:" + name : file.getFullPathName(); }
    };
    static std::vector<Kit> getKits();
    static int getNumFactoryKits();
    static juce::File getUserKitFolder();
    // A kit switch keeps the pattern playing (#38); withPattern brings the kit's own
    juce::String loadKit (const Kit&, bool withPattern = false);

    // The kit loaded or saved last; empty once another sound is loaded
    juce::String getKitName() const;
    juce::String getKitSource() const;
    void showError (const juce::String& error);

    // Copies, safe on any thread but the audio thread
    SampleData::Ptr getSample() const;
    RegionMarker getPadRegion (int padIndex) const; // what it plays in the character chosen now; zero length if the pad is empty

    // Classic: the pads shape every sound the same. Source: the sound decides more of it itself
    // (SourceCharacter.h). Every hit picks its sound, so switching is instant and exact.
    bool isSourceCharacter() const { return character->load() > 0.5f; }
    // The pad's sound for the character chosen now, or null
    PadSound::Ptr getPlayedSound (int padIndex) const;
    juce::String getLoadError() const;

    // One-shots: a pad can play a file of its own in place of its slice of the recording. It
    // starts as recorded: its knobs are opened up, and go back when the file is removed. Each
    // returns an error, or nothing, and is one undo step
    juce::String loadPadSound (int padIndex, const juce::File& file);
    void removePadSound (int padIndex);
    SampleData::Ptr getOwnSound (int padIndex) const; // null: a slice of the recording
    juce::String getOwnSoundName (int padIndex) const; // without the extension
    bool hasOwnSounds() const;
    bool hasPadSound (int padIndex) const { return getOwnSound (padIndex) != nullptr || getPadRegion (padIndex).lengthInSamples > 0; }
    juce::String stepPadSound (int padIndex, int delta); // the next or previous file in its folder
    static juce::Array<juce::File> getSoundsIn (const juce::File& folder);
    static bool canLoadSound (const juce::String& path);
    static constexpr double maxOwnSeconds = 30.0; // longer files are cut there

    // Modulation (Modulation.h). The amounts are the pad's, the sources' knobs every pad's. Wrap a
    // gesture in beginEdit and endEdit, as with any edit by hand
    PadModulation getModulation (int padIndex) const { return modulation.getPad (padIndex); }
    juce::uint32 getModulationVersion() const { return modulation.getVersion(); }
    template <typename Change>
    void changeModulation (int padIndex, Change&& change)
    {
        auto m = modulation.getPad (padIndex);
        change (m);
        modulation.setPad (padIndex, m);
        _stateChanged();
    }
    // Two pads trade places with all that is theirs: sound, kind, knobs, modulation, steps, mute and
    // solo, sends and DAW channel. So nothing sounds different; only the pads, their MIDI notes and
    // what the DAW automates by pad number are the other's now. One undo step
    void swapPads (int a, int b);
    // What a pad is for goes with it: which of the sixteen kinds of PadRole.h it is, first its own number
    int getPadKind (int pad) const { return padKinds[(size_t) juce::jlimit (0, numPads - 1, pad)].load (std::memory_order_relaxed); }
    std::array<int, numPads> getPadKinds() const;
    const RoleShape& padShape (int pad) const { return roleShape (getPadKind (pad)); }
    juce::String padName (int pad) const { return roleName (getPadKind (pad)); }
    juce::Colour padColour (int pad) const { return roleColour (getPadKind (pad)); }

    bool isAnythingModulated() const;
    void disconnectModulation (int padIndex); // -1: on every pad. One undo step, like the next
    void copyModulation (StepLock target, int fromPad); // what moves this knob, to every other pad

    // Goes up whenever the sample or the pads change
    int getKitVersion() const { return kitVersion.load(); }

    void updateActiveSlices (bool isNewFileLoaded = false);
    void randomizeAllPads();
    void randomizePad (int padIndex);
    // The header's random button: a random factory sound, then new pads (#36), and with them a new pattern
    void randomizeKitAndSound (bool andPattern = false);
    void setPadRegion (int padIndex, const RegionMarker& region); // for making kits
    bool isPadPlaying (int padIndex) const { return padEngine.isPadPlaying (padIndex); }

    const PadEngine& getPadEngine() const { return padEngine; }
    juce::AudioProcessorValueTreeState& getAPVTS() { return apvts; }
    
    bool isAnalyzing() const { return analysisEngine.isAnalyzing(); }
    float getAnalysisProgress() const { return analysisEngine.getProgress(); }

    // Sequencer API
    Step getSequencerStep (int pad, int step) const { return sequencer.getStep (pad, step); }
    void setSequencerStep (int pad, int step, const Step& s) { sequencer.setStep (pad, step, s); _stateChanged(); }
    Pattern getPattern() const { return sequencer.getPattern(); }
    void setPattern (const Pattern& p) { sequencer.setPattern (p); _stateChanged(); }
    bool isSequencerPlaying() const { return sequencerPlaying; }
    void setSequencerPlaying (bool play) { sequencerPlaying = play; _stateChanged(); }
    // Whether Play is on in a new instance, as chosen in its button's menu; a saved session keeps its own
    static bool newOnesPlay();
    static inline std::optional<bool> newOnesPlayForTests;
    double getSequencerBpm() const { return sequencerBpm; }
    void setSequencerBpm (double bpm) { sequencerBpm = bpm; _stateChanged(); }
    int getCurrentActiveStep() const { return sequencer.getCurrentStep(); }
    bool isSyncedToHost() const { return isSyncedToHostCached.load(); }
    // INT: the plugin's own tempo even in a DAW. DAW (default): follow the DAW when there is one
    bool isOwnClock() const { return ownClock.load(); }
    void setOwnClock (bool own) { ownClock = own; _stateChanged(); }
    // The output's peak since the last call, 0..; channel 0 or 1
    float takeOutputPeak (int channel) { return outputPeaks[(size_t) channel].exchange (0.0f); }
    // The same for a pad after its Level, and for a send's return
    float takePadPeak (int pad) { return padEngine.takePadPeak (pad); }
    float takeReturnPeak (int send, int channel) { return sends.takePeak (send, channel); }
    bool isSequencerRunning() const { return sequencerPlaying && (! isSyncedToHostCached || hostPlayingCached); }
    double getHostBpm() const { return hostBPMCached.load(); }
    
    void clearPattern();
    void randomizePattern();
    void clearRow (int pad);
    void randomizeRow (int pad);

    // Steps picked with Shift-click, edited together (#46). Interface only, not saved.
    struct StepRef
    {
        int pad = 0, step = 0;
        bool operator== (const StepRef& o) const { return pad == o.pad && step == o.step; }
    };
    std::vector<StepRef> stepSelection;
    bool isStepSelected (int pad, int step) const { return std::find (stepSelection.begin(), stepSelection.end(), StepRef { pad, step }) != stepSelection.end(); }

    // Changes the step being locked, and every other picked step with it. The others
    // take the same hit of a ratchet where they have it, or their first.
    template <typename Change>
    void changeLockedSteps (int pad, int step, int hit, Change&& change)
    {
        auto one = [&] (int p, int s, int h)
        {
            auto value = getSequencerStep (p, s);
            change (value.ownLocks (h < value.ratchet ? h : 0));
            setSequencerStep (p, s, value);
        };
        one (pad, step, hit);
        if (isStepSelected (pad, step))
            for (const auto& ref : stepSelection)
                if (! (ref == StepRef { pad, step }))
                    one (ref.pad, ref.step, hit);
    }

    // Steps back through the random rolls and clears: of the kit, a pad, the pattern or a row (#39),
    // and every edit by hand: steps, locks, knobs, mute and solo, the selection (#48)
    bool canUndo() const { return ! undoHistory.empty(); }
    int getUndoSteps() const { return (int) undoHistory.size(); }
    void undo();

    // An edit by hand, from mouse down to mouse up, is one undo step. They nest; the
    // last endEdit keeps what changed, if anything did. Knob gestures open one by themselves.
    void beginEdit();
    void endEdit();
    void endAllEdits(); // the window closed in the middle of one

    // How often the host was asked to mark the session changed, so that it saves it (#48).
    // Restoring a session doesn't count.
    int getStateChangeCount() const { return stateChangeCount.load(); }

    // Mute and solo are host parameters (#40)
    bool isPadMuted (int pad) const;
    bool isPadSoloed (int pad) const;
    void setPadMuted (int pad, bool);
    void setPadSoloed (int pad, bool);
    bool isPadAudible (int pad) const;
    bool isAnyPadSoloed() const;
    // The returns' own
    bool isReturnMuted (int send) const;
    bool isReturnSoloed (int send) const;
    void setReturnMuted (int send, bool);
    void setReturnSoloed (int send, bool);

    // The DAW channel a strip of the Mixer plays on: the pads, then the returns A and B. 0 is
    // Main; a pad on another leaves after its Level and Pan, without Drive, Out's Level and the
    // kit effects. Loading a kit keeps them
    static juce::String channelParameter (int strip); // channel0..15, returnChannelA, returnChannelB
    int getChannel (int strip) const;
    void setChannel (int strip, int channel);
    void setAllChannels (const std::function<int (int)>& channelOf);
    juce::String getChannelName (int channel) const; // 1.., what the DAW lists it as
    bool isChannelOpen (int channel) const; // whether the host has turned it on; until then Main plays it. AU and CLAP always say yes
    float getPatternDensity() const { return patternDensity; }
    void setPatternDensity (float density) { patternDensity = juce::jlimit (0.0f, 1.0f, density); _stateChanged(); }

    // One pad's hit at full velocity with its whole tail, as it plays before the master section
    // (sent, if given, gets what it sends to A and B, as long as the hit)
    juce::AudioBuffer<float> renderPad (int padIndex, juce::AudioBuffer<float>* sent = nullptr, double atMostSeconds = 1000.0) const;

    // Written into a folder, for dragging out
    juce::File exportMidi (const juce::File& folder) const;
    juce::Array<juce::File> exportWavs (const juce::File& folder) const; // every pad's one-shot
    juce::File exportOneShot (int pad, const juce::File& folder) const;
    juce::File exportLoop (const juce::File& folder) const;
    juce::Array<juce::File> exportTracks (const juce::File& folder) const; // renderTracks, a file for each that sounds
    // The pattern as one seamless loop through the output, four bars long; more passes
    // before the one kept only for the tests
    juce::AudioBuffer<float> renderLoop (int extraPasses = 0) const;
    juce::AudioBuffer<float> renderTracks() const; // 36 channels: every pad's, then the two returns'

    void setRandomSeed (juce::int64 seed) { random.setSeed (seed); } // for repeatable tests
    void setMasterBypassForTests (bool bypass) { masterBypassForTests = bypass; } // Mackity off, for exact comparisons

private:
    static BusesProperties _makeOutputs();
    juce::String _stripName (int strip) const; // "1 kick", "Send A"
    bool _nameChannels(); // message thread; true if a name changed
    int firstChannelParameter = 0;

    // The outputs' names follow what plays on them, and the host hears of it
    struct ChannelNamer : juce::AsyncUpdater
    {
        explicit ChannelNamer (GranularDrumsProcessor& p) : owner (p) {}
        void handleAsyncUpdate() override;
        GranularDrumsProcessor& owner;
        bool untold = false; // renamed, but the host wasn't told
    };
    ChannelNamer channelNamer { *this };
    void handleAsyncUpdate() override;
    bool untouched = true; // nothing was loaded or restored yet
    struct PadSlot
    {
        RegionMarker region; // what the pad plays
        RegionMarker home;   // what it was given by loading or randomising; the selection may keep it away for a while
        int seed = 0;
        bool automatic = false; // the region is the one the file gave it, not a roll or a kit's
        RegionMarker source;    // what the pad plays with Character: Source; the region, or if automatic the slice that suits its role
        SampleData::Ptr own;    // a one-shot in place of all that, or null
        std::vector<std::pair<juce::String, float>> knobsBefore; // that one opened up, by id without the pad, normalised
    };

    // What an undo puts back
    struct UndoPoint
    {
        std::optional<Pattern> pattern;
        bool hasKit = false;
        SampleData::Ptr sample;
        std::array<PadSlot, numPads> slots;
        std::vector<std::pair<juce::String, float>> parameters; // normalised
        juce::var kitName, kitSource;
        std::optional<KitModulation> modulation;
        std::array<int, numPads> kinds {}; // the order of the pads then; _remember fills it in
    };
    std::vector<UndoPoint> undoHistory;

    // What an edit by hand started from
    struct Snapshot
    {
        Pattern pattern;
        std::vector<float> parameters; // normalised, in getParameters() order
        SampleData::Ptr sample;
        std::array<PadSlot, numPads> slots;
        juce::var kitName, kitSource;
        KitModulation modulation;
    };
    Snapshot _snapshot() const;
    Snapshot editStart;
    int editDepth = 0;
    std::vector<int> openGestures; // the parameters being turned by hand
    void parameterValueChanged (int index, float) override;
    void parameterGestureChanged (int, bool gestureIsStarting) override;

    // The host hears of changes it can't see, such as the pattern and the sound, on the message thread
    struct HostNotifier : juce::AsyncUpdater
    {
        explicit HostNotifier (GranularDrumsProcessor& p) : owner (p) {}
        void handleAsyncUpdate() override { owner.updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true)); }
        GranularDrumsProcessor& owner;
    };
    HostNotifier hostNotifier { *this };

    // The kit effects' latency (if one ever looks ahead) goes to the host on the message thread
    struct LatencyNotifier : juce::AsyncUpdater
    {
        explicit LatencyNotifier (GranularDrumsProcessor& p) : owner (p) {}
        void handleAsyncUpdate() override { owner.setLatencySamples (owner.fxRack.getLatency()); }
        GranularDrumsProcessor& owner;
    };
    LatencyNotifier latencyNotifier { *this };
    std::atomic<int> stateChangeCount { 0 };
    bool restoringSession = false;
    void _stateChanged();
    void _kitChanged() { ++kitVersion; _stateChanged(); }

    void _remember (UndoPoint);
    void _swapPads (int a, int b);
    void _arrangePads (const std::array<int, numPads>& kinds); // swaps until they are in this order
    void _setPadKinds (const std::array<int, numPads>&);
    static std::array<int, numPads> _readPadKinds (const juce::ValueTree& state);
    void _rememberPattern();
    void _rememberKit (bool andPattern = false);
    void _randomizeAllPads();
    void _randomizePattern();
    void _randomizePad (int padIndex);
    juce::ValueTree _createSequencerState() const;
    juce::ValueTree _createState();
    void _applyState (juce::ValueTree newState);
    void _setNoSample();
    void _clearPads();
    void _assignSliceToPad (int padIndex);
    RegionMarker _insideSample (RegionMarker) const;
    std::array<bool, numPads> _updateSourceRegions(); // the pads whose region moved
    int _createPadSoundSeed();
    void _restoreSampleState (const juce::ValueTree& state);
    void _writeSampleState (juce::ValueTree& state) const;
    static bool _restoreEmbeddedAudio (const juce::ValueTree& sampleTree, SampleData& destination);
    static bool _readFactorySound (const juce::String& name, SampleData& destination);
    juce::String _loadKitData (const juce::MemoryBlock& contents, const Kit& kit, bool withPattern);
    void _restorePadAssignments (const juce::ValueTree& sampleTree);
    void _writeOwnSounds (juce::ValueTree& state) const;
    void _restoreOwnSounds (const juce::ValueTree& state);
    void _writeModulation (juce::ValueTree& state) const;
    void _restoreModulation (const juce::ValueTree& state);
    KitSettings _readKit (KitModulation& storage) const; // with the modulation, kept in storage
    double _longestHit (const KitSettings&, int pad) const; // seconds
    std::vector<RegionMarker> _regionsInSelection() const;

    juce::AudioProcessorValueTreeState apvts;
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    AnalysisEngine analysisEngine;
    PadEngine padEngine;
    PadEventList blockEvents;
    ModulationStore modulation;
    // Held while two pads trade places. The audio thread only tries it: a block that comes in the
    // middle plays on with the settings of the one before
    juce::SpinLock movingPads;
    KitSettings blockKit;
    std::array<bool, numPads> blockAudible {};
    bool blockSoloed = false;
    std::array<std::atomic<int>, numPads> padKinds {};
    KitModulation blockModulation; // the audio thread's copy
    juce::uint32 blockModulationVersion = 0;
    double freeBeat = 0.0; // the LFOs' position while nothing plays
    std::array<std::atomic<float>, numPads> ownSeconds {}; // the length of each pad's one-shot, 0 without
    KitSettingsReader kitSettings;
    MackityProcessor mackityProcessor;
    fx::Rack fxRack;
    double ownBeat = 0.0; // the beat count fxRack follows with INT
    Sends sends; // the mixer's A and B, before Mackity
    juce::AudioBuffer<float> sentAudio; // what the pads send in this block
    std::unique_ptr<fx::Rack> _makeExportEffects (double rate) const;
    std::unique_ptr<Sends> _makeExportSends (double rate) const;
    juce::AudioBuffer<float> _renderPattern (int extraPasses, bool asTracks) const;
    void _keepChannels (juce::ValueTree& state) const;
    std::array<std::atomic<float>, 2> outputPeaks {};
    std::atomic<bool> masterBypassForTests { false };
    std::atomic<float>* distortionDrive;
    std::atomic<float>* distortionOutput;
    std::atomic<float>* character;
    
    // Guards what follows; never taken on the audio thread
    juce::CriticalSection kitLock;
    SampleData::Ptr sample;
    PadSlot padSlots[numPads];
    bool randomPadsWhenLoaded = false; // a sound picked by the random button
    bool randomPatternWhenLoaded = false; // with those pads
    juce::String loadError;
    juce::Random random;
    std::atomic<int> kitVersion { 0 };

    // Sequencer state and tracking
    StepSequencer sequencer;
    std::array<std::atomic<float>*, numPads> muteParams {}, soloParams {};
    std::atomic<float> patternDensity { 0.5f };
    std::atomic<bool> sequencerPlaying { newOnesPlay() };
    std::atomic<double> sequencerBpm { 120.0 };
    std::atomic<bool> ownClock { false };

    std::atomic<bool> isSyncedToHostCached { false };
    std::atomic<bool> hostPlayingCached { false };
    std::atomic<double> hostBPMCached { 120.0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GranularDrumsProcessor)
};
