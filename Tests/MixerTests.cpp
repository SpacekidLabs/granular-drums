#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

// The Mixer tab's engine and page (DSP/Sends, UI/MixerPage, 2026-12-22)
class MixerTests : public juce::UnitTest
{
public:
    MixerTests() : UnitTest ("Mixer") {}

    static constexpr double sr = 48000.0;

    static bool loadSound (Rig& rig)
    {
        rig.set ("variation", 0.0f);
        return rig.load (hitLoop (16, 0.25, sr, 0.05, 2), sr);
    }

    // The same start for every render: nothing rings, the same hit numbers
    static Buffer play (Rig& rig, int samples, std::vector<MidiHit> hits)
    {
        rig.proc.prepareToPlay (rig.sampleRate, rig.blockSize);
        return rig.render (samples, std::move (hits));
    }

    static float difference (const Buffer& a, const Buffer& b)
    {
        float worst = a.getNumSamples() == b.getNumSamples() ? 0.0f : 99.0f;
        for (int ch = 0; ch < 2 && worst < 99.0f; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return worst;
    }

    static Buffer minus (const Buffer& a, const Buffer& b)
    {
        Buffer d (a);
        for (int ch = 0; ch < 2; ++ch)
            d.addFrom (ch, 0, b, ch, 0, a.getNumSamples(), -1.0f);
        return d;
    }

    static float level (const Buffer& b) { return db (std::sqrt (0.5f * (juce::square (rms (b, 0, b.getNumSamples(), 0)) + juce::square (rms (b, 0, b.getNumSamples(), 1))))); }

    static void put (Rig& rig, int send, int slot, int type) { FxSlot::setEffect (rig.proc, fx::sendSlot (send, slot), type); }

    void runTest() override
    {
        const std::vector<MidiHit> hits { Rig::on (0), Rig::on (4, 12000), Rig::on (8, 20000) };
        const int length = 96000;

        beginTest ("A new instance sends nothing, and both channels are empty");
        {
            Rig rig;
            for (int send = 0; send < fx::numSends; ++send)
            {
                for (int pad = 0; pad < numPads; ++pad)
                    expectEquals (rig.get (Sends::padParameter (send, pad)), 0.0f);
                for (int i = 0; i < fx::numSendSlots; ++i)
                    expectEquals (FxSlot::typeOf (rig.proc, fx::sendSlot (send, i)), (int) fx::none);
                expectWithinAbsoluteError (rig.get (Sends::returnParameter ("returnLevel", send)), 0.0f, 1.0e-5f);
            }
            juce::StringArray ids;
            for (auto* p : rig.proc.getParameters())
                ids.add (dynamic_cast<juce::AudioProcessorParameterWithID*> (p)->paramID);
            const int all = ids.size();
            ids.removeDuplicates (false);
            expectEquals (ids.size(), all, "every parameter has its own id");
        }

        Rig rig;
        expect (loadSound (rig));
        const auto dry = play (rig, length, hits);
        expect (level (dry) > -60.0f);

        beginTest ("Sending to an empty channel, or one whose effect is off, changes nothing at all");
        {
            for (int pad = 0; pad < numPads; ++pad)
                for (int send = 0; send < fx::numSends; ++send)
                    rig.set (Sends::padParameter (send, pad), 1.0f);
            rig.set ("returnSoloA", 1.0f); // nothing in it to hear
            expectEquals (difference (play (rig, length, hits), dry), 0.0f);
            rig.set ("returnSoloA", 0.0f);
            put (rig, 0, 0, fx::delay);
            rig.set (fx::paramId ("fxOn", fx::sendSlot (0, 0)), 0.0f);
            expectEquals (difference (play (rig, length, hits), dry), 0.0f);
            put (rig, 0, 0, fx::none);
        }

        beginTest ("Effects in both channels and no pad sent: exactly the pads");
        {
            for (int pad = 0; pad < numPads; ++pad)
                for (int send = 0; send < fx::numSends; ++send)
                    rig.set (Sends::padParameter (send, pad), 0.0f);
            put (rig, 0, 0, fx::delay);
            put (rig, 1, 0, fx::reverb);
            expectEquals (rig.get (fx::paramId ("fxMix", fx::sendSlot (0, 0))), 1.0f, "an echo in a send is all echo");
            expectEquals (rig.get (fx::paramId ("fxMix", fx::sendSlot (1, 0))), 1.0f, "a reverb too");
            expectEquals (difference (play (rig, length, hits), dry), 0.0f);
        }

        beginTest ("Each effect, sent to: the pads stay as they were, and what comes back is about as loud");
        for (int type = 1; type < fx::numTypes; ++type)
        {
            put (rig, 0, 0, type);
            rig.set ("sendA4", 1.0f);
            const auto both = play (rig, length, hits);
            const auto back = minus (both, dry);
            expect (level (back) > level (dry) - 24.0f && level (back) < level (dry) + 6.0f, juce::String (fx::info (type).name) + ": " + juce::String (level (back) - level (dry), 1) + " dB");
            logMessage (juce::String (fx::info (type).name) + " comes back at " + juce::String (level (back) - level (dry), 1) + " dB of the pads");
            // Before the snare's hit nothing was sent
            expect (back.getMagnitude (0, 12000) < 1.0e-6f, "only the pad that is sent");
        }

        // From here: DELAY in A, REVERB in B, the snare sent to A
        put (rig, 0, 0, fx::delay);
        rig.set ("sendA4", 1.0f);
        const auto sentToA = play (rig, length, hits);
        const auto fromA = minus (sentToA, dry);

        beginTest ("The send knob, the pad's Level and the return's Level each scale what comes back");
        {
            rig.set ("sendA4", 0.5f);
            expectWithinAbsoluteError (level (minus (play (rig, length, hits), dry)) - level (fromA), -6.0f, 0.6f, "half");
            rig.set ("sendA4", 1.0f);

            rig.set ("returnLevelA", -12.0f);
            expectWithinAbsoluteError (level (minus (play (rig, length, hits), dry)) - level (fromA), -12.0f, 0.1f, "Return at -12");
            rig.set ("returnLevelA", 0.0f);

            rig.set ("sendA4", 0.0f);
            rig.set ("level4", -12.0f);
            const auto quietDry = play (rig, length, hits);
            rig.set ("sendA4", 1.0f);
            expectWithinAbsoluteError (level (minus (play (rig, length, hits), quietDry)) - level (fromA), -12.0f, 0.6f, "after the pad's Level");
            rig.set ("level4", 0.0f);
        }

        beginTest ("The return's Pan");
        {
            rig.set ("returnPanA", -1.0f);
            const auto left = minus (play (rig, length, hits), dry);
            expect (left.getMagnitude (0, 0, length) > 1.0e-3f && left.getMagnitude (1, 0, length) < 1.0e-6f);
            rig.set ("returnPanA", 0.0f);
        }

        beginTest ("Mute and solo of a return, alone and with a soloed pad");
        {
            // DELAY's tape wobble carries on from one render to the next; DIODE is the same every time
            put (rig, 0, 0, fx::diode);
            const auto together = play (rig, length, hits);
            expectEquals (difference (play (rig, length, hits), together), 0.0f);
            const auto back = minus (together, dry);

            rig.proc.setReturnMuted (0, true);
            expect (difference (play (rig, length, hits), dry) < 1.0e-6f, "muted: only the pads");
            rig.proc.setReturnMuted (0, false);

            rig.proc.setReturnSoloed (0, true);
            expect (difference (play (rig, length, hits), back) < 1.0e-5f, "soloed: only what comes back");
            rig.proc.setReturnSoloed (1, true);
            rig.proc.setReturnMuted (0, true);
            expect (play (rig, length, hits).getMagnitude (0, length) < 1.0e-6f, "mute wins, and nothing is sent to B");
            rig.proc.setReturnMuted (0, false);
            rig.proc.setReturnSoloed (1, false);

            rig.proc.setPadSoloed (4, true);
            const auto snareAndEcho = play (rig, length, hits);
            rig.proc.setReturnSoloed (0, false);
            expect (difference (play (rig, length, hits), snareAndEcho) < 1.0e-6f, "a soloed pad is heard with its echo either way");
            expect (snareAndEcho.getMagnitude (0, 11900) < 1.0e-6f && level (snareAndEcho) > level (back));
            rig.proc.setPadSoloed (4, false);
            put (rig, 0, 0, fx::delay);
        }

        beginTest ("The same with any block size");
        for (int block : { 32, 511, 2048 })
        {
            Rig other (sr, block);
            other.proc.setStateInformation (stateOf (rig).getData(), (int) stateOf (rig).getSize());
            pumpMessages (30);
            // The effects take their controls block by block and the hits land anywhere in one: near, not equal
            const auto out = play (other, length, hits);
            expect (std::abs (level (minus (out, dry)) - level (fromA)) < 0.5f, juce::String (block) + ": " + juce::String (level (minus (out, dry)) - level (fromA), 2) + " dB");
        }

        beginTest ("The controls move without clicks");
        {
            // A steady tone through each gain: the largest step stays near the tone's own
            Sends sends;
            sends.connect (rig.proc.getAPVTS());
            put (rig, 0, 0, fx::diode);
            for (auto* id : { "returnLevelA", "returnMuteA", "returnPanA", "returnSoloA" })
            {
                sends.prepare (sr);
                const auto tone = sine (200.0, 1.0, sr, 0.25f, 4);
                Buffer out (2, tone.getNumSamples());
                out.clear();
                for (int pos = 0; pos + 480 <= tone.getNumSamples(); pos += 480)
                {
                    if (pos == 24000)
                        rig.set (id, juce::String (id) == "returnLevelA" ? -40.0f : 1.0f);
                    Buffer block (out.getArrayOfWritePointers(), 2, pos, 480), sent (4, 480);
                    for (int ch = 0; ch < 4; ++ch)
                        sent.copyFrom (ch, 0, tone, ch, pos, 480);
                    for (int ch = 0; ch < 2; ++ch)
                        block.copyFrom (ch, 0, tone, ch, pos, 480);
                    sends.process (block, sent, {}, false);
                }
                const float steady = maxStep (out, 12000, 23900), moving = maxStep (out, 23900, 28000);
                expect (moving < steady * 1.6f, juce::String (id) + ": " + juce::String (moving / steady, 2) + " times the tone's step");
                rig.set (id, 0.0f);
            }
            put (rig, 0, 0, fx::delay);
        }

        beginTest ("Silence in, silence out: an echo and a reverb end");
        {
            rig.set ("sendB4", 1.0f);
            const auto out = play (rig, (int) (sr * 14.0), hits);
            expect (db (out.getMagnitude (out.getNumSamples() - (int) sr, (int) sr)) < -90.0f);
            const double tail = rig.proc.getTailLengthSeconds();
            expect (tail >= 6.0, "the host is told of the tail");
            rig.set ("sendB4", 0.0f);
        }

        beginTest ("The meters: a pad after its Level, a return, and nothing for the others");
        {
            play (rig, length, hits);
            for (int pad = 0; pad < numPads; ++pad)
                rig.proc.takePadPeak (pad);
            for (int send = 0; send < 2; ++send)
                for (int ch = 0; ch < 2; ++ch)
                    rig.proc.takeReturnPeak (send, ch);
            play (rig, length, { Rig::on (4) });
            const float snare = rig.proc.takePadPeak (4), echo = rig.proc.takeReturnPeak (0, 0);
            expect (snare > 0.01f && echo > 0.001f);
            expectEquals (rig.proc.takePadPeak (4), 0.0f, "taken once");
            expectEquals (rig.proc.takePadPeak (0), 0.0f);
            expect (rig.proc.takeReturnPeak (1, 0) < 1.0e-6f, "nothing goes to B");
        }

        beginTest ("The dragged-out loop and one-shot have the sends in them");
        {
            Pattern p;
            p[4][4].on = true;
            rig.proc.setPattern (p);
            const auto with = rig.proc.renderLoop();
            const auto shot = [&] { const auto f = rig.proc.exportOneShot (4, tempDir().getChildFile ("mixer shots")); return f.getSize(); };
            const auto longShot = shot();
            rig.set ("sendA4", 0.0f);
            const auto without = rig.proc.renderLoop();
            expect (level (minus (with, without)) > -60.0f, "the loop has the echoes");
            expect (longShot > shot() * 2, "the one-shot rings on with them");
            rig.set ("sendA4", 1.0f);
        }

        beginTest ("Saved with sessions and kits; those from before open with nothing sent");
        {
            rig.set ("sendB9", 0.4f);
            rig.set ("returnPanB", 0.25f);
            Rig back;
            back.proc.setStateInformation (stateOf (rig).getData(), (int) stateOf (rig).getSize());
            for (auto* id : { "sendA4", "sendB9", "returnPanB", "sendAfxType0", "sendBfxType0", "sendAfxMix0" })
                expectWithinAbsoluteError (back.get (id), rig.get (id), 1.0e-6f, id);

            const auto file = tempDir().getChildFile (juce::String ("mixer") + GranularDrumsProcessor::kitExtension);
            expect (rig.proc.saveKit (file).isEmpty());
            Rig kit;
            kit.proc.setReturnMuted (0, true);
            expect (kit.proc.loadKit (file).isEmpty());
            expectWithinAbsoluteError (kit.get ("sendB9"), 0.4f, 1.0e-6f);
            expectEquals (FxSlot::typeOf (kit.proc, fx::sendSlot (0, 0)), (int) fx::delay);
            expect (kit.proc.isReturnMuted (0), "your mutes stay under a new kit");

            // A factory kit was made before the mixer
            expect (kit.proc.loadKit (kitsAfterInit()[0]).isEmpty());
            expectEquals (kit.get ("sendB9"), 0.0f);
            expectEquals (FxSlot::typeOf (kit.proc, fx::sendSlot (0, 0)), (int) fx::none);
            file.deleteFile();
        }

        beginTest ("Adding an effect is one undo step, and so is a mute");
        {
            const int steps = rig.proc.getUndoSteps();
            put (rig, 1, 1, fx::phaser);
            expectEquals (rig.proc.getUndoSteps(), steps + 1);
            expectEquals (FxSlot::typeOf (rig.proc, fx::sendSlot (1, 1)), (int) fx::phaser);
            rig.proc.undo();
            expectEquals (FxSlot::typeOf (rig.proc, fx::sendSlot (1, 1)), (int) fx::none);
            rig.proc.setReturnMuted (1, true);
            rig.proc.undo();
            expect (! rig.proc.isReturnMuted (1));
        }

        beginTest ("The page: every control works its own parameter, and the tabs switch");
        {
            std::unique_ptr<juce::AudioProcessorEditor> base (rig.proc.createEditor());
            auto& editor = dynamic_cast<GranularDrumsEditor&> (*base);
            auto& page = editor.getMixerPage();
            expect (! page.isVisible());
            editor.showPage (GranularDrumsEditor::Page::mixer);
            expect (page.isVisible() && ! editor.getEffectsPage().isVisible());

            int found = 0;
            for (int pad = 0; pad < numPads; ++pad)
            {
                const auto n = juce::String (pad), t = "Pad " + juce::String (pad + 1);
                for (const auto& [title, id, value] : { std::tuple { t + " Send A", "sendA" + n, 0.3 }, std::tuple { t + " Send B", "sendB" + n, 0.6 },
                                                        std::tuple { t + " Pan", "pan" + n, -0.2 }, std::tuple { t + " Level", "level" + n, -7.0 } })
                    found += moves (rig, page, title, id, value) ? 1 : 0;
            }
            expectEquals (found, 64);
            for (const auto& [title, id, value] : { std::tuple { "Send A Pan", "returnPanA", 0.5 }, std::tuple { "Send B Return", "returnLevelB", -9.0 },
                                                    std::tuple { "Drive", "distortionDrive", 0.7 }, std::tuple { "Level", "distortionOutput", 0.5 } })
                expect (moves (rig, page, title, id, value), title);

            for (const auto& [title, id] : { std::pair { "Pad 7 Mute", "mute6" }, { "Pad 7 Solo", "solo6" }, { "Send A Mute", "returnMuteA" }, { "Send B Solo", "returnSoloB" } })
            {
                auto* button = dynamic_cast<juce::Button*> (findTitled (page, title));
                expect (button != nullptr && ! button->getToggleState(), title);
                if (button == nullptr)
                    continue;
                button->onClick();
                expectEquals (rig.get (id), 1.0f, title);
                expect (button->getToggleState());
                button->onClick();
                expectEquals (rig.get (id), 0.0f, title);
            }

            // Clicks: a strip's name plays the pad, its empty parts only pick it, and beside the fader is not the fader
            auto* strip = findStrip (page, "Pad 7");
            expect (strip != nullptr);
            if (strip != nullptr)
            {
                int clicked = -1, picked = -1;
                const auto playPad = std::exchange (page.onPadClicked, [&] (int p) { clicked = p; });
                const auto pickPad = std::exchange (page.onPadSelected, [&] (int p) { picked = p; });
                strip->mouseDown (clickAt (*strip, { 25, 18 }));
                expect (clicked == 6 && picked == -1);
                auto* level = findTitled (page, "Pad 7 Level");
                const auto fader = level->getBounds();
                expect (strip->getComponentAt (strip->getWidth() / 2 - 13, fader.getY() + 40) == strip, "the meter");
                expect (strip->getComponentAt (strip->getWidth() / 2 + 7, fader.getY() + 40) == level, "the fader");
                strip->mouseDown (clickAt (*strip, { 12, fader.getY() + 40 }));
                expect (picked == 6);
                page.onPadClicked = playPad;
                page.onPadSelected = pickPad;
            }

            // A small slot: the dot turns its effect off and on, the cross takes it out
            juce::Array<FxSlot*> slots;
            for (auto* c : page.getChildren())
                if (auto* slot = dynamic_cast<FxSlot*> (c))
                    slots.add (slot);
            expectEquals (slots.size(), fx::numSends * fx::numSendSlots);
            auto& first = *slots[0];
            first.createComponentSnapshot (first.getLocalBounds()); // drawing it finds the places to click
            const int at = fx::sendSlot (0, 0);
            expectEquals (FxSlot::typeOf (rig.proc, at), (int) fx::delay);
            const auto dot = juce::Point<int> (first.getWidth() - 32, 15), cross = juce::Point<int> (first.getWidth() - 16, 15);
            first.mouseUp (clickAt (first, dot));
            expect (! FxSlot::isOn (rig.proc, at));
            first.mouseUp (clickAt (first, dot));
            expect (FxSlot::isOn (rig.proc, at));
            first.mouseUp (clickAt (first, cross));
            expectEquals (FxSlot::typeOf (rig.proc, at), (int) fx::none);

            // Nothing of a strip hangs out of the page or over its neighbour
            for (auto* c : page.getChildren())
            {
                expect (page.getLocalBounds().contains (c->getBounds()));
                for (auto* inner : c->getChildren())
                    expect (! inner->isVisible() || c->getLocalBounds().contains (inner->getBounds()), c->getTitle() + " / " + inner->getTitle());
                for (auto* other : page.getChildren())
                    expect (other == c || ! other->getBounds().intersects (c->getBounds()));
            }

            // All pads needs the room, and the tabs say so
            editor.getSequencer().setAllPads (true);
            expect (editor.getPage() == GranularDrumsEditor::Page::pads && ! page.isVisible());
            editor.showPage (GranularDrumsEditor::Page::mixer);
            expect (page.isVisible() && ! editor.getSequencer().isShowingAllPads());
        }
    }

private:
    static juce::MemoryBlock stateOf (Rig& rig)
    {
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        return state;
    }

    static juce::MouseEvent clickAt (juce::Component& c, juce::Point<int> p)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(), juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, p.toFloat(), now, 1, false };
    }

    static juce::Component* findStrip (juce::Component& page, const juce::String& title)
    {
        for (auto* child : page.getChildren())
            if (child->getTitle() == title)
                return child;
        return nullptr;
    }

    static juce::Component* findTitled (juce::Component& parent, const juce::String& title)
    {
        for (auto* child : parent.getChildren())
        {
            if (child->getTitle() == title && child->getNumChildComponents() < 3) // the strip has a title too
                return child;
            if (auto* found = findTitled (*child, title))
                return found;
        }
        return nullptr;
    }

    static bool moves (Rig& rig, juce::Component& page, const juce::String& title, const juce::String& id, double value)
    {
        auto* slider = dynamic_cast<juce::Slider*> (findTitled (page, title));
        if (slider == nullptr)
            return false;
        slider->setValue (value, juce::sendNotificationSync);
        return std::abs ((double) rig.get (id) - value) < 0.011;
    }
};

static MixerTests mixerTests;
