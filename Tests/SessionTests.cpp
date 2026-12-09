#include "TestHelpers.h"

using namespace gdtest;

// #48: the host hears of every change, so it saves it; Undo takes back edits by hand;
// sessions are binary, smaller and quicker, and old XML ones still open
class SessionTests : public juce::UnitTest
{
public:
    SessionTests() : UnitTest ("Session") {}

    static void gesture (Rig& rig, const juce::String& id, float value)
    {
        auto* p = rig.proc.getAPVTS().getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }

    void runTest() override
    {
        const auto kits = GranularDrumsProcessor::getKits();

        beginTest ("Every change the host can't see is told to it, and opening a session isn't one");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            auto told = [&] (auto&& change)
            {
                const int before = rig.proc.getStateChangeCount();
                change();
                return rig.proc.getStateChangeCount() > before;
            };
            expect (told ([&] { rig.proc.setSequencerStep (2, 5, { true }); }), "a step");
            expect (told ([&] { rig.proc.changeLockedSteps (2, 5, 0, [] (StepLocks& l) { l[StepLock::pitch] = 3.0f; }); }), "a lock");
            expect (told ([&] { rig.proc.clearRow (2); }), "a cleared row");
            expect (told ([&] { rig.proc.randomizePattern(); }), "a random pattern");
            expect (told ([&] { rig.proc.setSequencerBpm (99.0); }), "the tempo");
            expect (told ([&] { rig.proc.setSequencerPlaying (true); }), "play");
            expect (told ([&] { rig.proc.setPatternDensity (0.2f); }), "the density");
            expect (told ([&] { rig.proc.randomizePad (4); }), "a random pad");
            expect (told ([&] { rig.proc.loadKit (kits[1]); }), "a kit");
            expect (told ([&] { rig.proc.undo(); }), "an undo");

            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            Rig other;
            const int before = other.proc.getStateChangeCount();
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (other.proc.getStateChangeCount(), before, "opening a session");
        }

        beginTest ("Undo takes back steps, locks, knobs, mute and solo, newest first, one drag at a time");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            const auto start = rig.proc.getPattern();
            const auto steps = rig.proc.getUndoSteps();

            // A drag across steps is one undo step
            rig.proc.beginEdit();
            for (int s = 0; s < 4; ++s)
                rig.proc.setSequencerStep (15, s, { ! start[15][(size_t) s].on });
            rig.proc.endEdit();
            const auto painted = rig.proc.getPattern();

            rig.proc.beginEdit();
            rig.proc.changeLockedSteps (15, 0, 0, [] (StepLocks& l) { l[StepLock::decay] = 0.2f; });
            rig.proc.endEdit();
            const auto locked = rig.proc.getPattern();

            const float decay = rig.get ("decay3");
            gesture (rig, "decay3", 1.7f);
            rig.proc.setPadMuted (5, true);
            rig.proc.setPadSoloed (6, true);

            // A click that changes nothing leaves nothing to undo
            rig.proc.beginEdit();
            rig.proc.endEdit();
            expectEquals (rig.proc.getUndoSteps(), steps + 5);

            rig.proc.undo();
            expect (! rig.proc.isPadSoloed (6), "the solo");
            expect (rig.proc.isPadMuted (5));
            rig.proc.undo();
            expect (! rig.proc.isPadMuted (5), "the mute");
            expectWithinAbsoluteError (rig.get ("decay3"), 1.7f, 0.01f);
            rig.proc.undo();
            expectWithinAbsoluteError (rig.get ("decay3"), decay, 0.01f, "the knob");
            expect (rig.proc.getPattern() == locked);
            rig.proc.undo();
            expect (rig.proc.getPattern() == painted, "the lock");
            rig.proc.undo();
            expect (rig.proc.getPattern() == start, "the drag, as one");
            expectEquals (rig.proc.getUndoSteps(), steps);
        }

        beginTest ("Undo takes back a new selection on the waveform and the pads it moved");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            const float start = rig.get ("selectionStart"), end = rig.get ("selectionEnd");
            std::vector<RegionMarker> before;
            for (int p = 0; p < numPads; ++p)
                before.push_back (rig.proc.getPadRegion (p));

            rig.proc.beginEdit();
            rig.set ("selectionStart", 0.6f);
            rig.set ("selectionEnd", 0.7f);
            rig.proc.updateActiveSlices();
            rig.proc.endEdit();
            int moved = 0;
            for (int p = 0; p < numPads; ++p)
                moved += rig.proc.getPadRegion (p).sampleIndex != before[(size_t) p].sampleIndex ? 1 : 0;
            expect (moved > 0);

            rig.proc.undo();
            expectWithinAbsoluteError (rig.get ("selectionStart"), start, 0.001f);
            expectWithinAbsoluteError (rig.get ("selectionEnd"), end, 0.001f);
            for (int p = 0; p < numPads; ++p)
                expectEquals (rig.proc.getPadRegion (p).sampleIndex, before[(size_t) p].sampleIndex);
        }

        beginTest ("Opening a session starts Undo afresh");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            rig.proc.clearPattern();
            expect (rig.proc.canUndo());
            rig.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (! rig.proc.canUndo());
        }

        beginTest ("Sessions are binary and a quarter smaller; sessions saved as XML by 0.5.0 still open");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[2], true).isEmpty());
            rig.proc.setSequencerStep (1, 3, { true });
            gesture (rig, "pitch2", 5.0f);

            juce::MemoryBlock binary;
            rig.proc.getStateInformation (binary);
            Rig fromBinary;
            fromBinary.proc.setStateInformation (binary.getData(), (int) binary.getSize());

            // What 0.5.0 wrote: the same state, as XML
            auto tree = juce::ValueTree::readFromData (static_cast<const char*> (binary.getData()) + 8, binary.getSize() - 8);
            expect (tree.isValid());
            juce::MemoryBlock xml;
            juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), xml);
            Rig fromXml;
            fromXml.proc.setStateInformation (xml.getData(), (int) xml.getSize());

            logMessage ("XML " + juce::String ((int) xml.getSize()) + " bytes, binary " + juce::String ((int) binary.getSize()));
            expect (binary.getSize() < xml.getSize() * 4 / 5);

            for (auto* restored : { &fromBinary, &fromXml })
            {
                expect (restored->proc.getPattern() == rig.proc.getPattern());
                expectWithinAbsoluteError (restored->get ("pitch2"), 5.0f, 0.01f);
                expectEquals (restored->proc.getKitName(), kits[2].name);
                expect (restored->proc.getSample() != nullptr);
                expectEquals (restored->proc.getSample()->buffer.getNumSamples(), rig.proc.getSample()->buffer.getNumSamples());
                for (int p = 0; p < numPads; ++p)
                    expectEquals (restored->proc.getPadRegion (p).sampleIndex, rig.proc.getPadRegion (p).sampleIndex);
            }
        }
    }
};

static SessionTests sessionTests;
