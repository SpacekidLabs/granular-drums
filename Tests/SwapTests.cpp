#include "TestHelpers.h"
#include "../Source/PluginEditor.h"
#include <thread>

using namespace gdtest;

// Two pads trade places (2026-12-25): all that is a pad's goes along, and nothing sounds different
class SwapTests : public juce::UnitTest
{
public:
    SwapTests() : UnitTest ("Swapping pads") {}

    static constexpr double sr = 48000.0;

    static juce::MemoryBlock stateOf (Rig& rig)
    {
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        return state;
    }

    static float farthest (const Buffer& a, const Buffer& b)
    {
        if (a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != b.getNumChannels())
            return 1000.0f;
        float worst = 0.0f;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return worst;
    }

    // Boom Bap with its pattern, one pad with a file of its own, modulation, locks, sends and channels
    void fill (Rig& rig, bool ownSound = true)
    {
        expectEquals (rig.proc.loadKit (kitsAfterInit()[1], true), juce::String());
        if (ownSound)
            expectEquals (rig.proc.loadPadSound (5, writeWav ("swap own.wav", hitLoop (1, 0.5, sr), sr)), juce::String());
        rig.proc.changeModulation (0, [] (PadModulation& m) { m.of (ModSource::envelope, StepLock::cutoff) = 0.4f; m.of (ModSource::lfo1, StepLock::pan) = -0.3f; });
        rig.proc.changeModulation (5, [] (PadModulation& m) { m.of (ModSource::velocity, StepLock::level) = 0.2f; });
        Step locked;
        locked.on = true;
        locked.ratchet = 3;
        locked.locks[StepLock::pitch] = 7.0f;
        locked.later[1].locks[StepLock::pan] = -0.5f;
        locked.later[0].velocity = 40;
        rig.proc.setSequencerStep (0, 7, locked);
        rig.set ("pan0", -0.4f);
        rig.set ("choke5", 2.0f);
        rig.set (Sends::padParameter (0, 0), 0.5f);
        rig.set (Sends::padParameter (1, 5), 0.25f);
    }

    static juce::String nameOf (juce::AudioProcessorParameter* p) { return p->getName (200); }

    void runTest() override
    {
        beginTest ("Every setting of the two pads trades places, and no other moves");
        {
            Rig rig;
            juce::Random r (5);
            for (auto* p : rig.proc.getParameters())
                p->setValueNotifyingHost (r.nextFloat());
            std::map<juce::String, float> before;
            for (auto* p : rig.proc.getParameters())
                before[nameOf (p)] = p->getValue();
            rig.proc.swapPads (2, 13);
            int moved = 0;
            for (auto* p : rig.proc.getParameters())
            {
                // By their names, so that a setting added later can't be forgotten
                auto name = nameOf (p);
                if (name.startsWith ("Pad 3 "))
                    name = "Pad 14 " + name.fromFirstOccurrenceOf ("Pad 3 ", false, false);
                else if (name.startsWith ("Pad 14 "))
                    name = "Pad 3 " + name.fromFirstOccurrenceOf ("Pad 14 ", false, false);
                moved += name != nameOf (p) ? 1 : 0;
                expect (before.count (name) == 1, name);
                expectWithinAbsoluteError (p->getValue(), before[name], 1.0e-4f, name);
            }
            expect (moved >= 50, juce::String (moved));
        }

        beginTest ("The sound, its kind, the modulation and the steps with their locks go along");
        {
            Rig rig;
            fill (rig);
            const auto pattern = rig.proc.getPattern();
            const auto m0 = rig.proc.getModulation (0), m5 = rig.proc.getModulation (5);
            const auto region = rig.proc.getPadRegion (0);
            const auto own = rig.proc.getOwnSound (5);
            rig.proc.stepSelection = { { 0, 7 }, { 9, 2 } };
            rig.proc.swapPads (0, 5);
            expect (rig.proc.getOwnSound (0) == own && rig.proc.getOwnSound (5) == nullptr);
            expectEquals (rig.proc.getPadRegion (5).sampleIndex, region.sampleIndex);
            expect (rig.proc.getModulation (5) == m0 && rig.proc.getModulation (0) == m5);
            expect (rig.proc.padName (0) == "snare" && rig.proc.padName (5) == "kick");
            expect (rig.proc.padColour (0) == roleColour (5) && rig.proc.padColour (5) == roleColour (0));
            expect (rig.proc.isStepSelected (5, 7) && rig.proc.isStepSelected (9, 2) && ! rig.proc.isStepSelected (0, 7));
            const auto after = rig.proc.getPattern();
            for (size_t pad = 0; pad < after.size(); ++pad)
                expect (after[pad] == pattern[pad == 0 ? 5 : pad == 5 ? 0 : pad]);
        }

        beginTest ("Every hit sounds as it did, from the other pad; and so does the whole pattern");
        for (bool source : { false, true })
        {
            Rig rig;
            fill (rig);
            rig.set ("character", source ? 1.0f : 0.0f);
            for (auto* p : rig.proc.getParameters()) // a kit's 7999.9995 Hz is 8000 once a parameter is set
                p->setValueNotifyingHost (p->getValue());
            std::vector<Buffer> before;
            for (int pad = 0; pad < numPads; ++pad)
                before.push_back (rig.proc.renderPad (pad));
            const auto loop = rig.proc.renderLoop();
            const auto tracks = rig.proc.renderTracks();
            expect (loop.getMagnitude (0, loop.getNumSamples()) > 0.1f);
            rig.proc.swapPads (0, 5);
            rig.proc.swapPads (9, 14);
            for (int pad = 0; pad < numPads; ++pad)
            {
                const int was = pad == 0 ? 5 : pad == 5 ? 0 : pad == 9 ? 14 : pad == 14 ? 9 : pad;
                expect (before[(size_t) was].getMagnitude (0, before[(size_t) was].getNumSamples()) > 0.001f);
                expect (farthest (rig.proc.renderPad (pad), before[(size_t) was]) < 1.0e-5f, "pad " + juce::String (pad + 1) + ": " + juce::String (farthest (rig.proc.renderPad (pad), before[(size_t) was]), 7));
            }
            // A step's chance is rolled pad by pad, so the kit's own must have none for this
            bool anyChance = false;
            for (const auto& row : rig.proc.getPattern())
                for (const auto& step : row)
                    anyChance = anyChance || (step.on && step.chance < 100);
            if (! anyChance)
                expect (farthest (rig.proc.renderLoop(), loop) < 1.0e-3f, "the loop: " + juce::String (farthest (rig.proc.renderLoop(), loop), 5));
            const auto now = rig.proc.renderTracks();
            for (int pad = 0; pad < numPads && ! anyChance; ++pad)
            {
                const int was = pad == 0 ? 5 : pad == 5 ? 0 : pad == 9 ? 14 : pad == 14 ? 9 : pad;
                float worst = 0.0f;
                for (int i = 0; i < juce::jmin (now.getNumSamples(), tracks.getNumSamples()); ++i)
                    worst = juce::jmax (worst, std::abs (now.getSample (2 * pad, i) - tracks.getSample (2 * was, i)));
                expect (worst < 1.0e-3f, "track " + juce::String (pad + 1) + ": " + juce::String (worst, 5));
            }
            // A sound made again (another recording, a session) is still its kind's
            const auto state = stateOf (rig);
            Rig other;
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            for (int pad : { 0, 5, 9, 14 })
                expect (farthest (other.proc.renderPad (pad), rig.proc.renderPad (pad)) < 1.0e-4f, "again, pad " + juce::String (pad + 1));
            expect (other.proc.getPadKinds() == rig.proc.getPadKinds());
        }

        beginTest ("While it plays: hits that ring go on, nothing clicks, and the next ones are right");
        {
            Rig still (sr, 256), swapped (sr, 256);
            for (auto* rig : { &still, &swapped })
            {
                fill (*rig);
                rig->set ("decay0", 2.0f);
                rig->set ("hold0", 300.0f);
                rig->proc.prepareToPlay (sr, 256);
            }
            swapped.beforeBlock = [&] (int pos, int) { if (pos == 256 * 20) swapped.proc.swapPads (0, 5); };
            const auto expected = still.render (96000, { Rig::on (0), Rig::on (5, 256 * 15), Rig::on (0, 60000), Rig::on (5, 80000) });
            const auto got = swapped.render (96000, { Rig::on (0), Rig::on (5, 256 * 15), Rig::on (5, 60000), Rig::on (0, 80000) });
            expect (rms (expected, 256 * 20, 256) > 0.001f, "nothing rang");
            expect (farthest (expected, got) < 1.0e-4f, juce::String (farthest (expected, got), 6));

            // The sequencer too
            Rig a (sr, 256), b (sr, 256);
            for (auto* rig : { &a, &b })
            {
                fill (*rig);
                auto pattern = rig->proc.getPattern();
                for (auto& row : pattern)
                    for (auto& step : row)
                    {
                        step.chance = 100;
                        for (auto& later : step.later)
                            later.chance = LaterHit::follows;
                    }
                rig->proc.setPattern (pattern);
                rig->proc.setOwnClock (true);
                rig->proc.setSequencerPlaying (true);
                rig->proc.prepareToPlay (sr, 256);
            }
            b.beforeBlock = [&] (int pos, int)
            {
                if (pos % (256 * 50) == 0 && pos > 0)
                    b.proc.swapPads ((pos / (256 * 50)) % 16, (pos / (256 * 50) * 7 + 3) % 16);
            };
            const auto plain = a.render (240128), busy = b.render (240128);
            expect (plain.getMagnitude (0, plain.getNumSamples()) > 0.05f);
            expect (farthest (plain, busy) < 1.0e-3f, juce::String (farthest (plain, busy), 6));
        }

        beginTest ("Swapped again and again while another thread plays: no gap, no jump");
        {
            Rig rig (sr, 128), calm (sr, 128);
            for (auto* r : { &rig, &calm })
            {
                fill (*r, false);
                r->proc.setOwnClock (true);
                r->proc.setSequencerPlaying (true);
                r->proc.prepareToPlay (sr, 128);
            }
            const auto reference = calm.render ((int) sr * 6);
            Buffer heard;
            std::atomic<bool> done { false };
            std::thread audio ([&] { heard = rig.render ((int) sr * 6); done = true; });
            juce::Random r (3);
            int swaps = 0;
            while (! done)
            {
                rig.proc.swapPads (r.nextInt (numPads), r.nextInt (numPads));
                ++swaps;
                std::this_thread::sleep_for (std::chrono::microseconds (300));
            }
            audio.join();
            expect (swaps > 20, juce::String (swaps));
            const float usual = maxStep (reference, 0, reference.getNumSamples()), most = maxStep (heard, 0, heard.getNumSamples());
            expect (most < usual * 1.6f, juce::String (most, 3) + " after " + juce::String (usual, 3) + ", " + juce::String (swaps) + " swaps");
            const float loud = reference.getRMSLevel (0, 0, reference.getNumSamples()), now = heard.getRMSLevel (0, 0, heard.getNumSamples());
            expect (std::abs (db (now) - db (loud)) < 1.5f, juce::String (db (now) - db (loud), 2) + " dB");
        }

        beginTest ("One undo puts everything back, and a pad on itself or none is nothing");
        {
            Rig rig;
            fill (rig);
            const auto before = stateOf (rig);
            const int steps = rig.proc.getUndoSteps();
            rig.proc.swapPads (4, 4);
            rig.proc.swapPads (-1, 4);
            rig.proc.swapPads (4, 16);
            expectEquals (rig.proc.getUndoSteps(), steps);
            const int changes = rig.proc.getStateChangeCount();
            rig.proc.swapPads (0, 5);
            expectEquals (rig.proc.getUndoSteps(), steps + 1);
            expect (rig.proc.getStateChangeCount() > changes);
            expect (stateOf (rig) != before);
            rig.set ("level5", -6.0f);
            rig.proc.beginEdit();
            rig.set ("pitch0", 3.0f);
            rig.proc.endEdit();
            rig.proc.undo();
            rig.set ("level5", 0.0f);
            const float level = rig.get ("level0");
            rig.proc.undo();
            expect (rig.proc.getPadKind (0) == 0 && rig.proc.getOwnSound (5) != nullptr);
            expectEquals (rig.get ("level5"), level);
            rig.set ("level0", 0.0f);

            Rig clean;
            fill (clean);
            const auto was = stateOf (clean);
            clean.proc.swapPads (0, 5);
            clean.proc.swapPads (5, 11);
            clean.proc.undo();
            clean.proc.undo();
            expect (stateOf (clean) == was, "not all of it came back");
        }

        beginTest ("Kits: the groove keeps its order under another kit; a kit with its pattern brings its own; Init starts afresh");
        {
            Rig rig;
            fill (rig, false);
            const auto mine = tempDir().getChildFile ("swapped.gdkit");
            rig.proc.swapPads (0, 5);
            rig.proc.setPadMuted (5, true);
            const auto order = rig.proc.getPadKinds();
            const auto pattern = rig.proc.getPattern();
            expectEquals (rig.proc.saveKit (mine), juce::String());

            Rig plain;
            expectEquals (plain.proc.loadKit (kitsAfterInit()[2], true), juce::String());
            expectEquals (rig.proc.loadKit (kitsAfterInit()[2]), juce::String());
            expect (rig.proc.getPadKinds() == order && rig.proc.getPattern() == pattern && rig.proc.isPadMuted (5));
            expect (farthest (rig.proc.renderPad (5), plain.proc.renderPad (0)) < 1.0e-4f, "the new kit's kick is where the kick was put");
            expect (farthest (rig.proc.renderPad (1), plain.proc.renderPad (1)) < 1.0e-4f);

            // With its pattern the kit is as it was saved; mutes follow their pads
            expectEquals (rig.proc.loadKit (kitsAfterInit()[2], true), juce::String());
            expect (rig.proc.getPadKind (0) == 0 && rig.proc.getPattern() == plain.proc.getPattern() && rig.proc.isPadMuted (0) && ! rig.proc.isPadMuted (5));
            rig.proc.undo();
            expect (rig.proc.getPadKinds() == order && rig.proc.getPattern() == pattern);

            Rig other;
            expectEquals (other.proc.loadKit (mine), juce::String()); // no steps yet: as saved
            expect (other.proc.getPadKinds() == order);
            expectEquals (plain.proc.loadKit (mine), juce::String()); // under a groove of its own
            expect (plain.proc.getPadKind (0) == 0);
            plain.proc.setSequencerBpm (other.proc.getSequencerBpm()); // the LFOs follow it
            for (auto* r : { &plain, &other }) // 7999.9995 Hz is 8000 once a pad was moved
                for (auto* p : r->proc.getParameters())
                    p->setValueNotifyingHost (p->getValue());
            expect (farthest (plain.proc.renderPad (0), other.proc.renderPad (5)) < 1.0e-4f, juce::String (farthest (plain.proc.renderPad (0), other.proc.renderPad (5)), 6));
            for (auto* p : plain.proc.getParameters())
                if (const auto n = nameOf (p); n.startsWith ("Pad 1 ") && ! n.contains ("Channel"))
                    for (auto* q : other.proc.getParameters())
                        if (nameOf (q) == n.replace ("Pad 1 ", "Pad 6 "))
                            expectWithinAbsoluteError (p->getValue(), q->getValue(), 1.0e-5f, n);

            expectEquals (rig.proc.loadKit (GranularDrumsProcessor::getKits()[0]), juce::String());
            expect (rig.proc.getPadKind (0) == 0 && rig.proc.getPadKind (5) == 5);
        }

        beginTest ("A random pattern has kicks on the kick, and new pads keep their kinds");
        {
            Rig rig;
            fill (rig, false);
            for (int pad : { 0, 1, 2, 3 })
                rig.proc.swapPads (pad, pad + 8);
            for (int i = 0; i < 10; ++i)
            {
                rig.proc.randomizePattern();
                const auto p = rig.proc.getPattern();
                expect (p[8][0].on || p[9][0].on, "the one is a kick's");
            }
            rig.proc.randomizeAllPads();
            expect (rig.proc.padName (8) == "kick" && rig.proc.padName (0) == "hat");
            expectWithinAbsoluteError (rig.proc.getPlayedSound (8)->shape.bodyHz, roleShape (0).bodyHz, 0.01f);
        }

        beginTest ("Its DAW channel goes along, so each track still gets the sound it had");
        {
            Rig rig;
            fill (rig, false);
            rig.proc.setAllChannels ([] (int strip) { return strip < numPads ? strip + 1 : 0; });
            rig.proc.swapPads (0, 5);
            expectEquals (rig.proc.getChannel (5), 1);
            expectEquals (rig.proc.getChannel (0), 6);
            expectEquals (rig.proc.getChannelName (1), juce::String ("6 kick (Ch 1)"));
        }

        beginTest ("With the mouse: a pad onto another, in the pads and in the rows of All pads");
        for (bool rows : { false, true })
        {
            Rig rig;
            fill (rig);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            editor.getSequencer().setAllPads (rows);
            pumpMessages (50);
            const auto placeOf = [&] (int pad)
            {
                return rows ? editor.getLocalArea (&editor.getSequencer(), editor.getSequencer().getRowBounds (pad)).removeFromLeft (60)
                            : editor.getLocalArea (&editor.getPadGrid(), editor.getPadGrid().padBounds (pad));
            };
            const auto drag = [&] (int pad, juce::Point<int> to, bool letGo = true)
            {
                const auto start = placeOf (pad).getCentre();
                auto* c = rows ? (juce::Component*) &editor.getSequencer() : editor.getPadGrid().getChildComponent (pad);
                const auto now = juce::Time::getCurrentTime();
                const auto from = c->getLocalPoint (&editor, start).toFloat(), end = c->getLocalPoint (&editor, to).toFloat();
                const auto send = [&] (juce::Point<float> at, bool moved)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, from, now, 1, moved);
                };
                c->mouseDown (send (from, false));
                if (to != start)
                    for (float t : { 0.1f, 0.5f, 1.0f })
                    {
                        c->mouseDrag (send (from + (end - from) * t, true));
                        editor.createComponentSnapshot (editor.getLocalBounds());
                    }
                if (letGo)
                    c->mouseUp (send (end, to != start));
            };
            const auto before = stateOf (rig);
            const int steps = rig.proc.getUndoSteps();
            drag (0, placeOf (0).getCentre()); // a click
            drag (0, placeOf (0).getCentre().translated (12, 4)); // back on itself
            drag (0, { 600, 60 }); // the recording
            drag (0, placeOf (5).getCentre(), false); // still in the hand
            expect (stateOf (rig) == before);
            expectEquals (rig.proc.getUndoSteps(), steps);

            drag (0, placeOf (5).getCentre());
            expect (rig.proc.getPadKind (5) == 0 && rig.proc.getPadKind (0) == 5);
            expectEquals (rig.proc.getUndoSteps(), steps + 1);
            drag (15, placeOf (5).getCentre());
            expect (rig.proc.getPadKind (5) == 15 && rig.proc.getPadKind (15) == 0);
            rig.proc.undo();
            rig.proc.undo();
            pumpMessages (100);
            expect (stateOf (rig) == before);
        }

        beginTest ("Everything in the window follows: what a pad is called, its colour, and the chosen one's knobs");
        {
            Rig rig;
            fill (rig);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            pumpMessages (100);
            const auto colourOf = [&] (int pad)
            {
                const auto place = editor.getLocalArea (&editor.getPadGrid(), editor.getPadGrid().padBounds (pad));
                return editor.createComponentSnapshot (editor.getLocalBounds()).getPixelAt (place.getX() + 7, place.getBottom() - 12);
            };
            const auto kick = colourOf (1), hat = colourOf (9);
            expect (kick != hat);
            rig.proc.swapPads (1, 9); // not by hand: as an undo or a session does it
            editor.tickForBench();
            pumpMessages (100);
            expect (colourOf (1) == hat && colourOf (9) == kick);
            expectEquals (editor.getPadGrid().getChildComponent (9)->getTitle(), juce::String ("Pad 10 kick"));
        }
    }
};

static SwapTests swapTests;
