#include "TestHelpers.h"
#include "../Source/PluginEditor.h"
#include "FactoryKitRecipes.h"

int runSpeed (const juce::ArgumentList& args);
int renderBeats (const juce::ArgumentList&);

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ArgumentList args (argc, argv);
    // No update checks from the tests, unless one is asked for
    if (juce::SystemStats::getEnvironmentVariable ("SPACEKIDLABS_UPDATE_TEST", {}).isEmpty())
        setenv ("SPACEKIDLABS_UPDATE_OFF", "1", 1);
    GranularDrumsProcessor::newOnesPlayForTests = false; // a test turns Play on itself, whatever you chose

    if (args.containsOption ("--write-fixture"))
    {
        // Run once with a build of 0836c64
        gdtest::Rig rig (48000.0, 512);
        auto wav = gdtest::writeWav ("fixture.wav", gdtest::hitLoop (6, 0.25, 44100.0), 44100.0, 16);
        wav.moveFileTo (juce::File ("/tmp/granular-drums-fixture.wav"));
        rig.load (juce::File ("/tmp/granular-drums-fixture.wav"));
        for (int p = 0; p < 16; ++p)
        {
            rig.set ("pitch" + juce::String (p), (float) (p - 8));
            rig.set ("decay" + juce::String (p), 0.1f + 0.05f * (float) p);
            rig.set ("mono" + juce::String (p), p % 2 ? 1.0f : 0.0f);
            for (int s = 0; s < 16; ++s)
                rig.proc.setSequencerStep (p, s, { (p + s) % 5 == 0 });
        }
        rig.set ("globalGrainSize", 42.0f);
        rig.set ("globalGrainSpray", 20.0f);
        rig.set ("globalReverse", 0.3f);
        rig.set ("globalFilterRes", 1.5f);
        rig.set ("globalAnalogDrift", 1.5f);
        rig.set ("globalGrainSizeJitter", 0.4f);
        rig.set ("globalGrainPitchJitter", 2.0f);
        rig.set ("globalPanJitter", 0.9f);
        rig.set ("globalLayerBalance", 0.7f);
        rig.set ("globalLayerDelay", 12.0f);
        rig.set ("globalResonatorMix", 0.25f);
        rig.set ("globalLfoRate", 3.0f);
        rig.set ("modSrc1", 1.0f);
        rig.set ("modDst1", 4.0f);
        rig.set ("modDepth1", 0.5f);
        rig.proc.setMasterBypassForTests (false);
        rig.set ("distortionDrive", 0.35f);
        rig.set ("distortionOutput", 0.6f);
        rig.set ("selectionEnd", 0.9f);
        rig.proc.setSequencerBpm (133.0);
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        return juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").replaceWithData (state.getData(), state.getSize()) ? 0 : 1;
    }

    if (args.containsOption ("--snapshot"))
    {
        // The editor as a PNG at 2x, for mockup rounds without a DAW
        gdtest::Rig rig (48000.0, 512);
        int snapshotPad = 0;
        if (args.containsOption ("--demo"))
        {
            // The kick's pattern from the steps area mockups: velocities, a x3 ratchet, a 60% chance
            const std::pair<int, int> hits[] = { { 0, 127 }, { 3, 89 }, { 6, 108 }, { 8, 127 }, { 10, 102 }, { 13, 76 } };
            for (auto [index, velocity] : hits)
            {
                Step s;
                s.on = true;
                s.velocity = velocity;
                if (index == 10)
                    s.ratchet = 3;
                if (index == 13)
                    s.chance = 60;
                rig.proc.setSequencerStep (0, index, s);
            }
        }
        if (! args.containsOption ("--empty")) // a new instance opens empty since 2026-12-11
            rig.proc.loadFactorySound (0);
        if (args.containsOption ("--kit")) // a kit with its pattern, by its place in the kit menu (0 = Init)
        {
            rig.proc.loadKit (GranularDrumsProcessor::getKits()[(size_t) args.getValueForOption ("--kit").getIntValue()], true);
            gdtest::pumpMessages (4000);
        }
        if (args.containsOption ("--source")) // Character: Source
            rig.set ("character", 1.0f);
        if (args.containsOption ("--pad"))
            snapshotPad = args.getValueForOption ("--pad").getIntValue();
        if (args.containsOption ("--crowded")) // a random kit and sound, pads often close together
            rig.proc.randomizeKitAndSound();
        if (args.containsOption ("--effects")) // the kit effects, by name: --effects=comp,diode,crush-off,delay,reverb
        {
            auto& state = rig.proc.getAPVTS();
            auto set = [&] (const juce::String& id, float v) { auto* p = state.getParameter (id); p->setValueNotifyingHost (p->convertTo0to1 (v)); };
            const auto names = juce::StringArray::fromTokens (args.getValueForOption ("--effects"), ",", "");
            for (int s = 0; s < juce::jmin (fx::numSlots, names.size()); ++s)
            {
                const auto name = names[s].upToFirstOccurrenceOf ("-", false, false).toUpperCase();
                const int type = fx::typeNames().indexOf (name);
                if (type <= 0)
                    continue;
                const auto& info = fx::info (type);
                set (fx::paramId ("fxType", s), (float) type);
                set (fx::paramId ("fxOn", s), names[s].endsWith ("-off") ? 0.0f : 1.0f);
                set (fx::paramId ("fxMode", s), (float) info.defaultMode);
                const char* ids[] = { "fxA", "fxB", "fxC", "fxD" };
                for (int k = 0; k < fx::numKnobs; ++k)
                    set (fx::paramId (ids[k], s), info.defaults[(size_t) k]);
                set (fx::paramId ("fxMix", s), info.mix);
            }
        }
        std::unique_ptr<juce::AudioProcessorEditor> editor (rig.proc.createEditor());
        editor->setSize (theme::width, theme::height); // not the size you last gave the window
        dynamic_cast<GranularDrumsEditor*> (editor.get())->selectPad (snapshotPad);
        gdtest::pumpMessages (4000);
        auto press = [&] (const juce::String& text)
        {
            std::function<juce::Button* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
            {
                if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == text)
                    return b;
                for (auto* child : c.getChildren())
                    if (auto* found = find (*child))
                        return found;
                return nullptr;
            };
            if (auto* button = find (*editor))
                button->triggerClick();
            gdtest::pumpMessages (500);
        };
        if (args.containsOption ("--effects") || args.containsOption ("--effects-page"))
            press ("Effects");
        if (args.containsOption ("--own")) // one-shots from a folder on pads 1, 6, 9 and 14, or on the first few: --own=folder --owned=9
        {
            const auto sounds = GranularDrumsProcessor::getSoundsIn (juce::File (args.getValueForOption ("--own")));
            const int pads[] = { 0, 5, 8, 13 }, count = args.containsOption ("--owned") ? args.getValueForOption ("--owned").getIntValue() : 4;
            for (int i = 0; i < juce::jmin (count, sounds.size()); ++i)
                std::cout << rig.proc.loadPadSound (args.containsOption ("--owned") ? i : pads[i], sounds[i]);
            gdtest::pumpMessages (500);
        }
        gdtest::PlayHead daw; // --daw: following a DAW that plays
        if (args.containsOption ("--daw"))
        {
            daw.info.setBpm (124.0);
            daw.info.setPpqPosition (0.0);
            daw.info.setIsPlaying (true);
            rig.proc.setPlayHead (&daw);
            rig.render (4096);
            gdtest::pumpMessages (200);
            rig.proc.setPlayHead (nullptr);
        }
        if (args.containsOption ("--selection")) // the recording's start and end: --selection=0.15,0.74
        {
            const auto at = juce::StringArray::fromTokens (args.getValueForOption ("--selection"), ",", "");
            for (auto* c : dynamic_cast<GranularDrumsEditor*> (editor.get())->getSequencer().getParentComponent()->getChildren())
                if (auto* w = dynamic_cast<MainWaveformDisplay*> (c))
                    w->onSelectionFinished (at[0].getFloatValue(), at[1].getFloatValue());
            gdtest::pumpMessages (800);
        }
        if (args.containsOption ("--locked")) // four locks on the pad's first step; --locked=3: on hit 3 of a ratchet
        {
            const int hit = args.getValueForOption ("--locked").getIntValue() - 1;
            auto step = rig.proc.getSequencerStep (snapshotPad, 0);
            step.on = true;
            step.ratchet = hit > 0 ? 4 : 1;
            rig.proc.setSequencerStep (snapshotPad, 0, step);
            rig.proc.changeLockedSteps (snapshotPad, 0, juce::jmax (0, hit), [] (StepLocks& l)
            {
                l[StepLock::pitch] = 5.0f;
                l[StepLock::level] = -4.0f;
                l[StepLock::decay] = 0.32f;
                l[StepLock::cutoff] = 1800.0f;
            });
        }
        if (args.containsOption ("--press")) // a button, by its text
            press (args.getValueForOption ("--press"));
        if (args.containsOption ("--files"))
            press ("Files");
        if (args.containsOption ("--mod")) // the Mod tab, with a few knobs moved
        {
            rig.proc.changeModulation (snapshotPad, [] (PadModulation& m)
            {
                m.of (ModSource::envelope, StepLock::cutoff) = 0.3f;
                m.of (ModSource::lfo1, StepLock::grainSize) = 0.2f;
                m.of (ModSource::lfo1, StepLock::cutoff) = -0.1f;
                m.of (ModSource::random, StepLock::pan) = 0.25f;
                m.of (ModSource::velocity, StepLock::pitch) = 0.14f;
            });
            if (args.containsOption ("--every-source")) // on some knobs
                rig.proc.changeModulation (snapshotPad, [] (PadModulation& m)
                {
                    for (auto lock : { StepLock::attack, StepLock::level, StepLock::grainSpray })
                        for (int source = 0; source < numModSources; ++source)
                            m.of ((ModSource) source, lock) = source == 3 ? -0.5f : 0.35f;
                });
            press ("Mod");
            dynamic_cast<GranularDrumsEditor*> (editor.get())->getSequencer().getModStrip().setSource (args.getValueForOption ("--mod").getIntValue());
            if (args.containsOption ("--target")) // a source held over a knob, by its StepLock
            {
                auto& e = *dynamic_cast<GranularDrumsEditor*> (editor.get());
                const int target = args.getValueForOption ("--target").getIntValue();
                e.getPadPanel().setDropTarget (target);
                e.getSequencer().getModPage().setDropTarget (target);
            }
        }
        if (args.containsOption ("--dragged")) // a sound of the Files list held over a place: --dragged=x,y
        {
            const auto at = juce::StringArray::fromTokens (args.getValueForOption ("--dragged"), ",", "");
            auto& panel = dynamic_cast<GranularDrumsEditor*> (editor.get())->getPadPanel();
            const juce::Point<float> place ((float) at[0].getIntValue(), (float) at[1].getIntValue());
            const auto now = juce::Time::getCurrentTime();
            panel.getBrowser().onDragged (juce::File ("/Tom low dusty.wav"), { juce::Desktop::getInstance().getMainMouseSource(), place, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, editor.get(), editor.get(), now, place, now, 1, true }, false);
        }
        if (args.containsOption ("--drop")) // a file held over a place in the window: --drop=x,y
        {
            const auto at = juce::StringArray::fromTokens (args.getValueForOption ("--drop"), ",", "");
            dynamic_cast<GranularDrumsEditor*> (editor.get())->fileDragEnter ({ "/a sound.wav" }, at[0].getIntValue(), at[1].getIntValue());
        }
        if (args.containsOption ("--mixer"))
        {
            // The Mixer tab; --mixer=demo as in its mockup: effects in both sends, pads sent to them, playing
            if (args.getValueForOption ("--mixer") == "demo")
            {
                FxSlot::setEffect (rig.proc, fx::sendSlot (0, 0), fx::delay);
                FxSlot::setEffect (rig.proc, fx::sendSlot (0, 1), fx::phaser);
                FxSlot::setEffect (rig.proc, fx::sendSlot (1, 0), fx::reverb);
                const int toA[] = { 0, 0, 10, 0, 35, 0, 50, 20, 0, 15, 30, 0, 40, 25, 60, 45 }, toB[] = { 5, 0, 0, 0, 30, 45, 20, 10, 10, 0, 0, 25, 35, 50, 20, 30 };
                const float pan[] = { 0, 0, 0, 0, 0, -20, 15, 0, 25, -30, 10, -15, -40, 40, 35, -50 };
                for (int p = 0; p < numPads; ++p)
                {
                    rig.set (Sends::padParameter (0, p), (float) toA[p] / 100.0f);
                    rig.set (Sends::padParameter (1, p), (float) toB[p] / 100.0f);
                    rig.set ("pan" + juce::String (p), pan[p] / 100.0f);
                }
                rig.set ("returnLevelA", -3.0f);
                rig.set ("returnLevelB", -5.0f);
                rig.proc.setPadMuted (3, true);
                rig.proc.setSequencerPlaying (true);
                rig.render (48000);
            }
            press ("Mixer");
        }
        if (args.containsOption ("--channels")) // on DAW channels: --channels=1,1,0,0,2...
        {
            rig.proc.enableAllBuses();
            const auto channels = juce::StringArray::fromTokens (args.getValueForOption ("--channels"), ",", "");
            for (int strip = 0; strip < juce::jmin (channels.size(), numPads + fx::numSends); ++strip)
                rig.proc.setChannel (strip, channels[strip].getIntValue());
            gdtest::pumpMessages (300);
        }
        if (args.containsOption ("--muted"))
            rig.proc.setPadMuted (args.getValueForOption ("--muted").getIntValue(), true);
        dynamic_cast<GranularDrumsEditor*> (editor.get())->getSequencer().setLanes (! args.containsOption ("--boxes")); // not what the user last chose
        if (args.containsOption ("--allpads"))
        {
            // Press "All pads", as a user would
            std::function<juce::Button* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
            {
                if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == "All pads")
                    return b;
                for (auto* child : c.getChildren())
                    if (auto* found = find (*child))
                        return found;
                return nullptr;
            };
            if (auto* button = find (*editor))
                button->triggerClick();
            gdtest::pumpMessages (500);
        }
        if (args.containsOption ("--carry")) // a pad held over another place: --carry=0,250,470
        {
            const auto at = juce::StringArray::fromTokens (args.getValueForOption ("--carry"), ",", "");
            auto& window = *dynamic_cast<GranularDrumsEditor*> (editor.get());
            const int pad = at[0].getIntValue();
            auto& steps = window.getSequencer();
            auto* c = steps.isShowingAllPads() ? (juce::Component*) &steps : window.getPadGrid().getChildComponent (pad);
            const auto from = steps.isShowingAllPads() ? steps.getRowBounds (pad).getPosition().translated (40, 10).toFloat() : juce::Point<float> (45.0f, 30.0f);
            const auto to = c->getLocalPoint (&window, juce::Point<float> (at[1].getFloatValue(), at[2].getFloatValue()));
            const auto now = juce::Time::getCurrentTime();
            for (auto [where, moved] : { std::pair { from, false }, std::pair { to, true } })
            {
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), where, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, from, now, 1, moved);
                moved ? c->mouseDrag (e) : c->mouseDown (e);
            }
            if (at.size() > 3) // and let go
                c->mouseUp ({ juce::Desktop::getInstance().getMainMouseSource(), to, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, from, now, 1, true });
            gdtest::pumpMessages (300);
        }
        if (args.containsOption ("--set")) // parameters by id: --set=pitch0:12,cutoff0:400
        {
            for (const auto& pair : juce::StringArray::fromTokens (args.getValueForOption ("--set"), ",", ""))
                rig.set (pair.upToFirstOccurrenceOf (":", false, false), pair.fromFirstOccurrenceOf (":", false, false).getFloatValue());
            gdtest::pumpMessages (200);
        }
        if (args.containsOption ("--playing")) // the pattern, stopped in its middle
        {
            rig.proc.setSequencerPlaying (true);
            rig.render (52800);
            dynamic_cast<GranularDrumsEditor*> (editor.get())->tickForBench();
        }
        if (args.containsOption ("--hit")) // the pad just played
        {
            rig.proc.triggerPad (args.getValueForOption ("--hit").getIntValue());
            rig.render (512);
            dynamic_cast<GranularDrumsEditor*> (editor.get())->tickForBench();
        }
        if (args.containsOption ("--film")) // a drag as it is seen, 60 pictures a second into a folder: --film=list, file or pad; --film-to=folder
        {
            auto& window = *dynamic_cast<GranularDrumsEditor*> (editor.get());
            auto& overlay = window.getDragOverlay();
            const auto what = args.getValueForOption ("--film");
            const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--film-to"));
            folder.createDirectory();
            gdtest::pumpMessages (300);
            overlay.setSteppedByHand();
            auto tone = gdtest::sine (180.0, 1.2, 48000.0);
            for (int i = 0; i < tone.getNumSamples(); ++i)
                tone.setSample (0, i, tone.getSample (0, i) * std::exp (-(float) i / 12000.0f));
            const auto file = gdtest::writeWav ("Tom low.wav", tone, 48000.0);
            const auto now = juce::Time::getCurrentTime();
            const auto padAt = [&] (int pad) { return window.getLocalArea (&window.getPadGrid(), window.getPadGrid().padBounds (pad)).getCentre().toFloat(); };
            const auto a = what == "pad" ? padAt (0) : juce::Point<float> (620.0f, 420.0f), b = padAt (9);
            juce::Component* c = what == "pad" ? window.getPadGrid().getChildComponent (0) : editor.get();
            const auto event = [&] (juce::Point<float> at)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), c->getLocalPoint (editor.get(), at), juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, c->getLocalPoint (editor.get(), a), now, 1, true);
            };
            int number = 0;
            const auto shoot = [&]
            {
                juce::FileOutputStream out (folder.getChildFile (juce::String (number++).paddedLeft ('0', 3) + ".png"));
                out.setPosition (0);
                out.truncate();
                juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), out);
            };
            if (args.containsOption ("--own-pad"))
            {
                rig.proc.loadPadSound (0, file);
                window.tickForBench();
            }
            if (what == "pad")
                c->mouseDown (event (a));
            for (int i = 0; i <= 60; ++i)
            {
                const float t = juce::jmin (1.0f, (float) i / 24.0f), eased = t * t * (3.0f - 2.0f * t);
                const auto at = a + (b - a) * eased;
                const bool drop = i == 32;
                if (i <= 32)
                {
                    if (what == "file")
                        drop ? window.filesDropped ({ file.getFullPathName() }, (int) at.x, (int) at.y) : window.fileDragMove ({ file.getFullPathName() }, (int) at.x, (int) at.y);
                    else if (what == "pad")
                        drop ? c->mouseUp (event (at)) : c->mouseDrag (event (at));
                    else
                        window.getPadPanel().getBrowser().onDragged (file, event (at), drop);
                }
                overlay.advance (1.0 / 60.0);
                if (i % 2 == 0)
                    window.tickForBench();
                shoot();
            }
            return 0;
        }
        if (args.containsOption ("--popup")) // the real menu of a button, by its text: --popup=Play:file.png
        {
            const auto wanted = args.getValueForOption ("--popup");
            std::function<juce::TextButton* (juce::Component&)> find = [&] (juce::Component& c) -> juce::TextButton*
            {
                for (auto* child : c.getChildren())
                {
                    if (auto* b = dynamic_cast<juce::TextButton*> (child); b != nullptr && b->getButtonText() == wanted.upToFirstOccurrenceOf (":", false, false))
                        return b;
                    if (auto* b = find (*child))
                        return b;
                }
                return nullptr;
            };
            auto* button = find (*editor);
            if (button == nullptr)
                return 1;
            auto& desktop = juce::Desktop::getInstance();
            const int before = desktop.getNumComponents();
            const auto now = juce::Time::getCurrentTime();
            static_cast<juce::Component*> (button)->mouseDown ({ desktop.getMainMouseSource(), { 5.0f, 5.0f }, juce::ModifierKeys::rightButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, button, button, now, { 5.0f, 5.0f }, now, 1, false });
            if (desktop.getNumComponents() == before && button->onClick)
                button->onClick();
            if (desktop.getNumComponents() == before)
                return 1;
            auto* menu = desktop.getComponent (desktop.getNumComponents() - 1);
            std::cout << "menu " << menu->getWidth() << " x " << menu->getHeight() << "\n";
            const auto picture = menu->createComponentSnapshot (menu->getLocalBounds(), true, 2.0f);
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (wanted.fromFirstOccurrenceOf (":", false, false));
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (picture, out);
            juce::PopupMenu::dismissAllActiveMenus();
        }
        if (args.containsOption ("--menu"))
        {
            // The kit menu and a tooltip, drawn by the editor's look as the menu window draws them
            auto& lf = editor->getLookAndFeel();
            struct Row { const char* text; int kind; bool ticked = false; bool active = true; }; // 0 item, 1 header, 2 separator, 3 sub-menu
            const Row rows[] = { { "Init", 0 }, { "Factory kits", 1 }, { "Boom Bap", 0 }, { "Four on the Floor", 0 }, { "Trap Glass", 0 },
                                 { "Junkyard", 0, true }, { "Found Objects", 0 }, { "Perc Ritual", 0 }, { "Tape Haze", 0 }, { "Noise Forge", 0 },
                                 { "Your kits", 1 }, { "Save kit puts yours here", 0, false, false }, { "", 2 }, { "Load with its pattern", 3 },
                                 { "Open a kit file...", 0 }, { "Show your kits folder", 0 } };
            const int w = 240, border = lf.getPopupMenuBorderSize();
            int h = 2 * border;
            for (auto& r : rows)
                h += r.kind == 2 ? 11 : r.kind == 1 ? 30 : 28;
            juce::Image menuImage (juce::Image::ARGB, (w + 340) * 2, (h + 20) * 2, true);
            juce::Graphics g (menuImage);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            g.fillAll (juce::Colour (0xffe3e9ef));
            {
                juce::Graphics::ScopedSaveState s (g);
                g.setOrigin (10, 10);
                lf.drawPopupMenuBackground (g, w, h);
                int y = border;
                for (auto& r : rows)
                {
                    const int rh = r.kind == 2 ? 11 : r.kind == 1 ? 30 : 28;
                    const juce::Rectangle<int> area (border, y, w - 2 * border, rh);
                    if (r.kind == 1)
                        lf.drawPopupMenuSectionHeader (g, area, r.text);
                    else
                        lf.drawPopupMenuItem (g, area, r.kind == 2, r.active, juce::String (r.text) == "Four on the Floor", r.ticked, r.kind == 3,
                                              r.text, {}, nullptr, nullptr);
                    y += rh;
                }
            }
            juce::TooltipWindow tip;
            const auto tipBounds = lf.getTooltipBounds ("A random pattern for this pad only", { 0, 0 }, { 0, 0, 1000, 1000 });
            g.setOrigin (w + 40, 30);
            lf.drawTooltip (g, "A random pattern for this pad only", tipBounds.getWidth(), tipBounds.getHeight());
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--menu"));
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (menuImage, out);
        }
        if (args.containsOption ("--channel-menu"))
        {
            auto& lf = editor->getLookAndFeel();
            MixerPage page (rig.proc);
            const auto menu = page.makeChannelMenu (8);
            const int w = 330, border = lf.getPopupMenuBorderSize();
            int h = 2 * border;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
                h += it.getItem().isSeparator ? 11 : 28;
            juce::Image image (juce::Image::ARGB, w * 2, h * 2, true);
            juce::Graphics g (image);
            g.addTransform (juce::AffineTransform::scale (2.0f));
            lf.drawPopupMenuBackground (g, w, h);
            int y = border;
            for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            {
                const auto& item = it.getItem();
                const int rh = item.isSeparator ? 11 : 28;
                lf.drawPopupMenuItem (g, { border, y, w - 2 * border, rh }, item.isSeparator, item.isEnabled, false, item.isTicked, false, item.text,
                                      item.shortcutKeyDescription, nullptr, nullptr);
                y += rh;
            }
            const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--channel-menu"));
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
        }
        if (args.containsOption ("--hover")) // a knob by its title, as under the mouse
        {
            std::function<void (juce::Component&)> mark = [&] (juce::Component& c)
            {
                if (auto* slider = dynamic_cast<juce::Slider*> (&c); slider != nullptr && slider->getTitle() == args.getValueForOption ("--hover"))
                    slider->getProperties().set ("hover", true);
                for (auto* child : c.getChildren())
                    mark (*child);
            };
            mark (*editor);
        }
        const auto image = editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f);
        if (args.containsOption ("--state")) // the session as it stands, for trying it in a host
        {
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--state")).replaceWithData (state.getData(), state.getSize());
        }
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--snapshot"));
        file.deleteFile();
        juce::FileOutputStream out (file);
        return out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out) ? 0 : 1;
    }

    if (args.containsOption ("--make-factory-kits"))
        return makeFactoryKits (juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--make-factory-kits")));

    if (args.containsOption ("--render-kits"))
        return renderFactoryKits (juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--render-kits")));

    if (args.containsOption ("--speed"))
        return runSpeed (args);

    if (args.containsOption ("--render-beat"))
        return renderBeats (args);

    if (args.containsOption ("--fx-makeup"))
    {
        // The makeup table's rows: each effect at its default knobs, Mix 0 .. 100 %, the dB that
        // bring it back to the dry loop's RMS, averaged over the factory kits (makeup off)
        fx::setMakeupForTests (false);
        gdtest::Rig rig (48000.0, 512);
        rig.proc.setMasterBypassForTests (false);
        auto rmsOf = [] (const juce::AudioBuffer<float>& b)
        {
            const float l = b.getRMSLevel (0, 0, b.getNumSamples()), r = b.getRMSLevel (1, 0, b.getNumSamples());
            return gdtest::db (std::sqrt (0.5f * (l * l + r * r)));
        };
        const auto kits = GranularDrumsProcessor::getKits();
        std::array<std::array<double, 11>, fx::numTypes> sum {};
        const int numKits = GranularDrumsProcessor::getNumFactoryKits();
        for (int k = 1; k <= numKits; ++k)
        {
            rig.proc.loadKit (kits[(size_t) k], true);
            gdtest::pumpMessages (3000);
            rig.set ("fxType0", 0.0f);
            const float dry = rmsOf (rig.proc.renderLoop());
            for (int t = 1; t < fx::numTypes; ++t)
            {
                const auto& info = fx::info (t);
                rig.set ("fxType0", (float) t);
                rig.set ("fxOn0", 1.0f);
                rig.set ("fxMode0", (float) info.defaultMode);
                const char* ids[] = { "fxA0", "fxB0", "fxC0", "fxD0" };
                for (int i = 0; i < fx::numKnobs; ++i)
                    rig.set (ids[i], info.defaults[(size_t) i]);
                for (int m = 0; m <= 10; ++m)
                {
                    rig.set ("fxMix0", (float) m / 10.0f);
                    sum[(size_t) t][(size_t) m] += dry - rmsOf (rig.proc.renderLoop());
                }
            }
            rig.set ("fxType0", 0.0f);
            std::cerr << "." << std::flush;
        }
        std::cerr << std::endl;
        for (int t = 1; t < fx::numTypes; ++t)
        {
            juce::String row ("        { ");
            for (int m = 0; m <= 10; ++m)
            {
                const double v = sum[(size_t) t][(size_t) m] / numKits;
                row << juce::String (v, 1) << "f" << (m < 10 ? ", " : "");
            }
            std::cout << row << " }, // " << fx::info (t).name << std::endl;
        }
        return 0;
    }

    if (args.containsOption ("--fx-levels"))
    {
        // Each factory kit's loop into the kit effects, then each effect at its defaults on it
        gdtest::Rig rig (48000.0, 512);
        rig.proc.setMasterBypassForTests (false);
        auto stats = [] (const juce::AudioBuffer<float>& b)
        {
            const float peak = juce::jmax (b.getMagnitude (0, 0, b.getNumSamples()), b.getMagnitude (1, 0, b.getNumSamples()));
            const float r = std::sqrt (0.5f * (b.getRMSLevel (0, 0, b.getNumSamples()) * b.getRMSLevel (0, 0, b.getNumSamples())
                                               + b.getRMSLevel (1, 0, b.getNumSamples()) * b.getRMSLevel (1, 0, b.getNumSamples())));
            return std::pair { gdtest::db (peak), gdtest::db (r) };
        };
        const auto kits = GranularDrumsProcessor::getKits();
        juce::String header ("kit                 in pk/rms");
        for (int t = 1; t < fx::numTypes; ++t)
            header << "  " << juce::String (fx::info (t).name).paddedRight (' ', 7);
        std::cout << header << "   (each effect: rms change dB / peak dBFS)" << std::endl;
        for (int k = 1; k <= GranularDrumsProcessor::getNumFactoryKits(); ++k)
        {
            rig.proc.loadKit (kits[(size_t) k], true);
            gdtest::pumpMessages (3000);
            rig.set ("fxType0", 0.0f);
            const auto [pk, r] = stats (rig.proc.renderLoop());
            juce::String line = kits[(size_t) k].name.substring (0, 18).paddedRight (' ', 19) + juce::String (pk, 1).paddedLeft (' ', 6) + "/" + juce::String (r, 1).paddedRight (' ', 6);
            for (int t = 1; t < fx::numTypes; ++t)
            {
                const auto& info = fx::info (t);
                rig.set ("fxType0", (float) t);
                rig.set ("fxOn0", 1.0f);
                rig.set ("fxMode0", (float) info.defaultMode);
                const char* ids[] = { "fxA0", "fxB0", "fxC0", "fxD0" };
                for (int i = 0; i < fx::numKnobs; ++i)
                    rig.set (ids[i], info.defaults[(size_t) i]);
                rig.set ("fxMix0", info.mix);
                const auto [wp, wr] = stats (rig.proc.renderLoop());
                line << "  " << (juce::String (wr - r, 1) + "/" + juce::String (wp, 1)).paddedRight (' ', 7);
            }
            rig.set ("fxType0", 0.0f);
            std::cout << line << std::endl;
        }
        return 0;
    }

    if (args.containsOption ("--cpu"))
    {
        // Every pad hit four times a second for 20 seconds, as a share of one core
        gdtest::Rig rig (48000.0, 512);
        rig.load (gdtest::hitLoop (24, 0.4, 48000.0, 0.05, 2), 48000.0);
        for (int p = 0; p < 16; ++p)
            rig.set ("decay" + juce::String (p), 0.5f);
        if (args.containsOption ("--source"))
            rig.set ("character", 1.0f);
        // --cpu --fx=pitch,comp,...: with these kit effects at their defaults
        const auto effects = juce::StringArray::fromTokens (args.getValueForOption ("--fx"), ",", "");
        for (int s = 0; s < juce::jmin (fx::numSlots, effects.size()); ++s)
        {
            const int type = fx::typeNames().indexOf (effects[s].toUpperCase());
            if (type <= 0)
                continue;
            const auto& info = fx::info (type);
            rig.set (fx::paramId ("fxType", s), (float) type);
            rig.set (fx::paramId ("fxMode", s), (float) info.defaultMode);
            const char* ids[] = { "fxA", "fxB", "fxC", "fxD" };
            for (int k = 0; k < fx::numKnobs; ++k)
                rig.set (fx::paramId (ids[k], s), info.defaults[(size_t) k]);
            rig.set (fx::paramId ("fxMix", s), info.mix);
        }
        if (args.containsOption ("--channels")) // every pad on a DAW channel of its own
        {
            rig.proc.enableAllBuses();
            rig.proc.prepareToPlay (48000.0, 512);
            rig.proc.setAllChannels ([] (int strip) { return 1 + strip; });
        }
        if (args.containsOption ("--sends"))
        {
            // --sends: every pad to both of the mixer's sends, with all six of their places filled
            const int types[] = { fx::delay, fx::phaser, fx::diode, fx::reverb, fx::chorus, fx::diode };
            for (int s = 0; s < fx::numAllSlots - fx::numSlots; ++s)
                FxSlot::setEffect (rig.proc, fx::numSlots + s, types[s]);
            for (int p = 0; p < 16; ++p)
                for (int send = 0; send < fx::numSends; ++send)
                    rig.set (Sends::padParameter (send, p), 0.5f);
        }
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            GranularDrumsProcessor fresh;
            const auto made = juce::Time::getMillisecondCounterHiRes();
            fresh.prepareToPlay (48000.0, 512);
            std::cout << "A new instance: " << juce::String (made - start, 1) << " ms, ready to play after " << juce::String (juce::Time::getMillisecondCounterHiRes() - made, 1) << " ms more" << std::endl;
        }
        std::vector<gdtest::MidiHit> hits;
        for (int k = 0; k < 80; ++k)
            for (int p = 0; p < 16; ++p)
                hits.push_back (gdtest::Rig::on (p, k * 12000));
        rig.render (48000, { gdtest::Rig::on (0) });
        double best = 1.0e9;
        for (int run = 0; run < 3; ++run)
        {
            const auto start = juce::Time::getMillisecondCounterHiRes();
            rig.render (20 * 48000, hits);
            best = juce::jmin (best, juce::Time::getMillisecondCounterHiRes() - start);
        }
        std::cout << "CPU, 16 pads at 48 kHz: " << juce::String (best / 20000.0 * 100.0, 1) << "%" << std::endl;
        return 0;
    }

    if (args.containsOption ("--screenshots"))
    {
        gdtest::Rig rig;
        rig.load (gdtest::hitLoop (24, 0.5, 48000.0), 48000.0);
        rig.proc.randomizePattern();
        const int sequencerMode = args.getValueForOption ("--mode").getIntValue();
        juce::Random r (4);
        for (int p = 0; p < 16; ++p)
            for (int s = 0; s < 16; ++s)
            {
                auto step = rig.proc.getSequencerStep (p, s);
                step.velocity = 30 + r.nextInt (98);
                step.chance = r.nextInt (3) == 0 ? 60 : 100;
                step.ratchet = r.nextInt (5) == 0 ? 3 : 1;
                if (r.nextInt (6) == 0)
                    step.locks[StepLock::pitch] = 5.0f;
                if (step.ratchet > 1)
                {
                    step.later[0].velocity = 25;
                    step.later[1].chance = 40;
                }
                rig.proc.setSequencerStep (p, s, step);
            }
        rig.proc.setPadMuted (2, true);
        auto locked = rig.proc.getSequencerStep (5, 4);
        locked.on = true;
        locked.locks[StepLock::cutoff] = 800.0f;
        locked.locks[StepLock::level] = -12.0f;
        rig.proc.setSequencerStep (5, 4, locked);
        // An off step holding a lock (#44), and steps picked with Shift-click (#46)
        auto offLocked = rig.proc.getSequencerStep (5, 9);
        offLocked.on = false;
        offLocked.locks[StepLock::decay] = 0.2f;
        rig.proc.setSequencerStep (5, 9, offLocked);
        rig.proc.stepSelection = { { 5, 4 }, { 5, 9 }, { 5, 12 } };
        if (args.containsOption ("--source"))
            rig.set ("character", 1.0f);
        const auto folder = juce::File (args.getValueForOption ("--screenshots"));
        auto shoot = [&] (GranularDrumsProcessor& proc, const juce::String& name, int width, bool allPads, int pad, int mode)
        {
            std::unique_ptr<juce::AudioProcessorEditor> base (proc.createEditor());
            auto* editor = dynamic_cast<GranularDrumsEditor*> (base.get());
            editor->setSize (width, juce::roundToInt ((float) width * 0.7f));
            editor->getSequencer().setLanes (true);
            editor->getSequencer().setAllPads (allPads);
            editor->getSequencer().setEditMode ((SequencerGridComponent::EditMode) mode);
            editor->selectPad (pad);
            gdtest::pumpMessages (100);
            const auto image = editor->createComponentSnapshot (editor->getLocalBounds());
            const auto file = folder.getChildFile (name + ".png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (image, out);
        };
        shoot (rig.proc, "page", 1100, false, 8, sequencerMode);
        shoot (rig.proc, "page-900", 900, false, 8, 1);
        shoot (rig.proc, "locks", 1100, false, 5, 4);
        shoot (rig.proc, "all", 1100, true, 4, sequencerMode);
        shoot (rig.proc, "all-ratchet", 1100, true, 4, 3);
        shoot (rig.proc, "all-locks", 1100, true, 4, 4);
        rig.proc.showError ("Can't read Kit 1.gdkit");
        shoot (rig.proc, "error", 1100, false, 13, 2);
        GranularDrumsProcessor fresh;
        shoot (fresh, "empty", 1100, false, 0, 0);
        if (juce::SystemStats::getEnvironmentVariable ("SPACEKIDLABS_UPDATE_TEST", {}).isNotEmpty())
        {
            // The banner, with a real answer from the site
            GranularDrumsProcessor proc;
            std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
            editor->setSize (1100, 770);
            gdtest::pumpMessages (5000);
            const auto file = folder.getChildFile ("update.png");
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (editor->createComponentSnapshot (editor->getLocalBounds()), out);
        }
        return 0;
    }

    juce::UnitTestRunner runner;
    runner.setAssertOnFailure (false);

    if (args.containsOption ("--only"))
    {
        juce::Array<juce::UnitTest*> wanted;
        for (auto* test : juce::UnitTest::getAllTests())
            if (test->getName().containsIgnoreCase (args.getValueForOption ("--only")))
                wanted.add (test);
        runner.runTests (wanted);
    }
    else
    {
        runner.runAllTests();
    }

    int failures = 0;
    for (int i = 0; i < runner.getNumResults(); ++i)
        failures += runner.getResult (i)->failures;
    std::cout << (failures == 0 ? "All tests passed" : "FAILED: " + std::to_string (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
