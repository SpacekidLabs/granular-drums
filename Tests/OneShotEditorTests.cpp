#include "TestHelpers.h"
#include <set>
#include "../Source/PluginEditor.h"

using namespace gdtest;

// The window's part of the pads' own one-shots and of the modulation
class OneShotEditorTests : public juce::UnitTest
{
public:
    OneShotEditorTests() : UnitTest ("One-shot windows") {}

    static juce::MemoryBlock stateOf (Rig& rig)
    {
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        return state;
    }

    void runTest() override
    {
        const double sr = 48000.0;
        const auto folder = tempDir().getChildFile ("window sounds");
        folder.createDirectory();
        const auto a = writeWav ("window sounds/a.wav", noise (0.3, sr), sr), b = writeWav ("window sounds/b.wav", sine (300.0, 0.4, sr), sr);

        beginTest ("A file goes where it is let go: a pad, the chosen pad's panel, or the recording");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);

            const juce::StringArray fileA { a.getFullPathName() }, fileB { b.getFullPathName() };
            editor.fileDragEnter (fileA, 150, 460); // pad 10
            editor.fileDragMove (fileA, 151, 461);
            editor.filesDropped (fileA, 151, 461);
            expectEquals (rig.proc.getOwnSoundName (9), juce::String ("a"));
            expect (rig.proc.getSample() == nullptr && ! rig.proc.isAnalyzing());
            pumpMessages (200);

            editor.selectPad (3);
            editor.filesDropped (fileB, 700, 400);
            expectEquals (rig.proc.getOwnSoundName (3), juce::String ("b"));
            pumpMessages (200);
            editor.filesDropped (fileB, 150, 460); // another one in its place
            expectEquals (rig.proc.getOwnSoundName (9), juce::String ("b"));

            editor.filesDropped (fileA, 108, 400); // between two pads
            expect (! rig.proc.isAnalyzing() && rig.proc.getSample() == nullptr);

            editor.filesDropped (fileA, 200, 100); // the waveform
            for (int i = 0; i < 2000 && rig.proc.isAnalyzing(); ++i)
                pumpMessages (5);
            pumpMessages (50);
            expect (rig.proc.getSample() != nullptr);
            expectEquals (rig.proc.getOwnSoundName (3), juce::String ("b"));

            // A pad dragged out and let go over the pads again
            const auto out = rig.proc.exportOneShot (3, tempDir().getChildFile ("Granular Drums export").getChildFile ("now"));
            expect (out.existsAsFile());
            editor.filesDropped (juce::StringArray (out.getFullPathName()), 50, 330);
            expect (rig.proc.getOwnSound (0) == nullptr);
        }

        beginTest ("Every knob takes a source, and what can't be seen takes none");
        {
            Rig rig (sr, 512);
            PadPanel panel (rig.proc);
            panel.setBounds (0, 0, 662, 322);
            for (bool own : { false, true })
            {
                if (own)
                    expectEquals (rig.proc.loadPadSound (0, a), juce::String());
                panel.showPad (0);
                panel.showModulation (1, false);
                std::set<int> found;
                for (int y = 0; y < 322; y += 3)
                    for (int x = 0; x < 662; x += 3)
                        found.insert (panel.targetAt ({ x, y }));
                expectEquals ((int) found.size(), numModTargets + 1);
                panel.showFiles (true);
                expectEquals (panel.targetAt ({ 60, 170 }), -1);
                panel.showFiles (false);
            }
            const auto before = stateOf (rig);
            panel.connect (1, (int) StepLock::cutoff);
            expectEquals (rig.proc.getModulation (0).of (ModSource::lfo1, StepLock::cutoff), 0.25f);
            expectEquals (rig.proc.getModulation (1).of (ModSource::lfo1, StepLock::cutoff), 0.0f);
            rig.proc.undo();
            expectEquals (rig.proc.getModulation (0).of (ModSource::lfo1, StepLock::cutoff), 0.0f);
            panel.showModulation (1, true);
            panel.connect (0, (int) StepLock::pitch);
            for (int pad = 0; pad < numPads; ++pad)
                expect (! juce::exactlyEqual (rig.proc.getModulation (pad).of (ModSource::envelope, StepLock::pitch), 0.0f));
            rig.proc.undo();
            expect (stateOf (rig) == before);
        }

        beginTest ("With the mouse: a source dragged to a knob, its amount turned by the dot, taken off by a double click");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            editor.getSequencer().setEditMode (SequencerGridComponent::EditMode::mod);
            pumpMessages (60);
            auto& strip = editor.getSequencer().getModStrip();
            auto& panel = editor.getPadPanel();
            const auto event = [] (juce::Component& c, juce::Point<float> at, juce::Point<float> from, int clicks = 1)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, at != from);
            };
            const auto amount = [&] { return rig.proc.getModulation (0).of (ModSource::lfo2, StepLock::resonance); };

            juce::Point<int> knob; // the first place that means Resonance
            for (int y = 0; y < panel.getHeight() && knob.isOrigin(); y += 2)
                for (int x = 0; x < panel.getWidth() && knob.isOrigin(); x += 2)
                    if (panel.targetAt ({ x, y }) == (int) StepLock::resonance)
                        knob = { x + 6, y + 6 };
            const auto start = strip.pillBounds ((int) ModSource::lfo2).toFloat().getCentre(), end = strip.getLocalPoint (&panel, knob).toFloat();
            strip.mouseDown (event (strip, start, start));
            strip.mouseDrag (event (strip, (start + end) * 0.5f, start));
            strip.mouseDrag (event (strip, end, start));
            editor.createComponentSnapshot (editor.getLocalBounds());
            expectEquals (amount(), 0.0f);
            strip.mouseUp (event (strip, end, start));
            expectEquals (amount(), 0.25f);
            expectEquals (strip.getSource(), (int) ModSource::lfo2);

            juce::Component* rings = nullptr;
            for (auto* c : panel.getChildren())
                if (c->getTitle() == "Modulation amounts")
                    rings = c;
            expect (rings != nullptr);
            juce::Point<float> dot;
            for (int y = 0; y < rings->getHeight() && dot.isOrigin(); ++y)
                for (int x = 0; x < rings->getWidth() && dot.isOrigin(); ++x)
                    if (rings->hitTest (x, y))
                        dot = { (float) x, (float) y + 3.0f };
            expect (! dot.isOrigin());
            rings->mouseDown (event (*rings, dot, dot));
            rings->mouseDrag (event (*rings, dot.translated (0.0f, -40.0f), dot));
            expectWithinAbsoluteError (amount(), 0.5f, 0.01f);
            rings->mouseDrag (event (*rings, dot.translated (0.0f, 80.0f), dot));
            expectWithinAbsoluteError (amount(), -0.25f, 0.01f);
            rings->mouseUp (event (*rings, dot.translated (0.0f, 80.0f), dot));
            rig.proc.undo(); // the whole drag at once
            expectWithinAbsoluteError (amount(), 0.25f, 0.001f);
            pumpMessages (100);
            rings->mouseDoubleClick (event (*rings, dot, dot, 2));
            expectEquals (amount(), 0.0f);

            // Let go beside every knob: nothing
            strip.mouseDown (event (strip, start, start));
            strip.mouseDrag (event (strip, start.translated (0.0f, 40.0f), start));
            strip.mouseUp (event (strip, start.translated (0.0f, 40.0f), start));
            expect (! rig.proc.getModulation (0).any());
        }

        beginTest ("With the mouse: a sound dragged from the Files list onto any pad, and a click for the chosen one");
        {
            const auto sounds = folder.getChildFile ("list");
            sounds.deleteRecursively();
            sounds.createDirectory();
            for (const char* name : { "one", "three", "two" })
                expect (a.copyFileTo (sounds.getChildFile (juce::String (name) + ".wav")));
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& panel = editor.getPadPanel();
            panel.showFiles (true);
            auto& browser = panel.getBrowser();
            browser.openFolder (sounds);
            juce::ListBox* list = nullptr;
            for (auto* c : browser.getChildren())
                if (c->getTitle() == "Sounds")
                    list = dynamic_cast<juce::ListBox*> (c);
            expect (list != nullptr);
            pumpMessages (200);

            // Pressed on a row, moved to a place in the window, let go: as JUCE sends it, to the row and to who listens
            const auto drag = [&] (int row, juce::Point<int> to, bool letGo = true)
            {
                auto* c = list->getComponentAt (list->getRowPosition (row, true).getPosition().translated (30, 10));
                expect (c != nullptr && c != list);
                const auto now = juce::Time::getCurrentTime();
                const juce::Point<float> from (30.0f, 10.0f), end = c->getLocalPoint (&editor, to).toFloat();
                const auto send = [&] (juce::Point<float> at, bool moved)
                {
                    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, from, now, 1, moved);
                };
                auto& heard = static_cast<juce::Component&> (browser);
                c->mouseDown (send (from, false));
                heard.mouseDown (send (from, false));
                if (! to.isOrigin())
                    for (float t : { 0.3f, 0.7f, 1.0f })
                    {
                        const auto e = send (from + (end - from) * t, true);
                        c->mouseDrag (e);
                        heard.mouseDrag (e);
                    }
                if (! letGo)
                {
                    editor.createComponentSnapshot (editor.getLocalBounds());
                    return;
                }
                const auto e = send (to.isOrigin() ? from : end, ! to.isOrigin());
                c->mouseUp (e);
                heard.mouseUp (e);
            };

            editor.selectPad (2);
            drag (1, { 150, 460 }, false);
            for (int pad = 0; pad < numPads; ++pad)
                expect (rig.proc.getOwnSound (pad) == nullptr); // nothing on the way
            drag (1, { 150, 460 });
            expectEquals (rig.proc.getOwnSoundName (9), juce::String ("three"));
            expect (rig.proc.getOwnSound (2) == nullptr);
            expect (panel.isShowingFiles());
            drag (0, { 50, 330 });
            drag (2, { 380, 580 });
            expectEquals (rig.proc.getOwnSoundName (0), juce::String ("one"));
            expectEquals (rig.proc.getOwnSoundName (15), juce::String ("two"));
            rig.proc.undo();
            expect (rig.proc.getOwnSound (15) == nullptr);

            drag (0, { 700, 420 }); // back over the list
            drag (0, { 500, 700 }); // the steps
            drag (0, { 108, 400 }); // between two pads
            int owned = 0;
            for (int pad = 0; pad < numPads; ++pad)
                owned += rig.proc.getOwnSound (pad) != nullptr ? 1 : 0;
            expectEquals (owned, 2);
            expect (rig.proc.getSample() == nullptr && ! rig.proc.isAnalyzing());

            editor.selectPad (4);
            drag (2, {}); // a click
            expectEquals (rig.proc.getOwnSoundName (4), juce::String ("two"));

            drag (1, { 200, 100 }); // the recording's place
            for (int i = 0; i < 2000 && rig.proc.isAnalyzing(); ++i)
                pumpMessages (5);
            pumpMessages (50);
            expect (rig.proc.getSample() != nullptr);
        }

        beginTest ("Looking around changes nothing: Files, the Mod tab, its pads and sources, the other pages");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            expectEquals (rig.proc.loadPadSound (6, a), juce::String());
            rig.proc.changeModulation (6, false, [] (PadModulation& m) { m.of (ModSource::random, StepLock::pan) = 0.4f; m.knob[(size_t) ModKnob::lfo1Rate] = 3.0f; });
            pumpMessages (700);
            const auto before = stateOf (rig);
            {
                std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
                auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
                editor.setSize (theme::width, theme::height);
                auto& sequencer = editor.getSequencer();
                for (int pad : { 6, 0, 6, 15 })
                {
                    editor.selectPad (pad);
                    editor.getPadPanel().showFiles (true);
                    pumpMessages (100);
                    editor.getPadPanel().showFiles (false);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::mod);
                    for (int source = 0; source < numModSources; ++source)
                        sequencer.getModStrip().setSource (source);
                    sequencer.getModStrip().setWholeKit (true);
                    pumpMessages (60);
                    sequencer.getModStrip().setWholeKit (false);
                    editor.showPage (GranularDrumsEditor::Page::mixer);
                    pumpMessages (60);
                    editor.showPage (GranularDrumsEditor::Page::pads);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::locks);
                    pumpMessages (60);
                    sequencer.setAllPads (true);
                    pumpMessages (60);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::mod);
                    expect (! sequencer.isShowingAllPads());
                    pumpMessages (60);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::steps);
                }
            }
            expect (stateOf (rig) == before);
        }

        beginTest ("The sound box is there for every pad, also in Files, and Files goes there and back");
        {
            const auto sounds = folder.getChildFile ("box");
            sounds.deleteRecursively();
            sounds.createDirectory();
            for (const char* name : { "one", "three", "two" })
                expect (a.copyFileTo (sounds.getChildFile (juce::String (name) + ".wav")));
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            expectEquals (rig.proc.loadPadSound (6, sounds.getChildFile ("one.wav")), juce::String());
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& panel = editor.getPadPanel();
            const auto button = [&] (const juce::String& text)
            {
                for (auto* c : panel.getChildren())
                    if (auto* b = dynamic_cast<juce::TextButton*> (c); b != nullptr && b->isVisible() && b->getButtonText() == text)
                        return b;
                return (juce::TextButton*) nullptr;
            };
            const auto click = [&] (const juce::String& text)
            {
                auto* b = button (text);
                expect (b != nullptr && b->isEnabled(), text);
                if (b != nullptr && b->onClick)
                    b->onClick();
                editor.tickForBench();
            };
            editor.selectPad (6);
            for (const bool files : { false, true })
            {
                expect (panel.isShowingFiles() == files);
                expect (button ("one") != nullptr);
                click (">");
                expect (button ("three") != nullptr, "the next file, by name");
                click ("<");
                expect (button ("one") != nullptr);
                expect (panel.isShowingFiles() == files, "stepping stays where it is");
                click ("Files");
            }
            expect (! panel.isShowingFiles());

            editor.selectPad (3); // no file of its own
            expect (button ("From the recording") != nullptr);
            expect (! button (">")->isEnabled() && ! button ("<")->isEnabled());
            expect (button ("Random sound")->isEnabled());

            // Nothing in the header or over the steps covers anything else
            for (const bool files : { false, true })
                for (int pad : { 6, 3 })
                {
                    editor.selectPad (pad);
                    panel.showFiles (files);
                    editor.tickForBench();
                    for (auto* parent : { (juce::Component*) &panel, (juce::Component*) &editor.getSequencer() })
                        for (auto* x : parent->getChildren())
                            for (auto* y : parent->getChildren())
                                if (x < y && x->isVisible() && y->isVisible() && dynamic_cast<juce::Button*> (x) != nullptr && dynamic_cast<juce::Button*> (y) != nullptr)
                                    expect (x->getBounds().getIntersection (y->getBounds()).getWidth() <= 2, x->getName() + " and " + y->getName());
                }
        }

        beginTest ("A file dragged over a pad marks that pad and leaves the rest of the window as it is");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            pumpMessages (300);
            const auto changed = [&] (const juce::Image& x, const juce::Image& y)
            {
                juce::Rectangle<int> area;
                for (int row = 0; row < x.getHeight(); ++row)
                    for (int column = 0; column < x.getWidth(); ++column)
                        if (x.getPixelAt (column, row) != y.getPixelAt (column, row))
                            area = area.isEmpty() ? juce::Rectangle<int> (column, row, 1, 1) : area.getUnion ({ column, row, 1, 1 });
                return area;
            };
            const auto pad = editor.getLocalArea (&editor.getPadGrid(), editor.getPadGrid().padBounds (2));
            const auto before = editor.createComponentSnapshot (editor.getLocalBounds());
            const juce::StringArray files { a.getFullPathName() };
            editor.fileDragEnter (files, pad.getCentreX(), pad.getCentreY());
            const auto marked = changed (before, editor.createComponentSnapshot (editor.getLocalBounds()));
            expect (! marked.isEmpty() && pad.expanded (4).contains (marked), marked.toString());
            editor.fileDragExit (files);
            expect (changed (before, editor.createComponentSnapshot (editor.getLocalBounds())).isEmpty());
        }

        beginTest ("Everything keeps up while the pad's file comes, goes and is undone");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            juce::Random random (3);
            for (int i = 0; i < 60; ++i)
            {
                const int pad = random.nextInt (numPads);
                editor.selectPad (pad);
                if (random.nextInt (4) == 0)
                    editor.getPadPanel().showFiles (! editor.getPadPanel().isShowingFiles());
                switch (random.nextInt (5))
                {
                    case 0: case 1: rig.proc.loadPadSound (pad, random.nextBool() ? a : b); break;
                    case 2: rig.proc.removePadSound (pad); break;
                    case 3: rig.proc.undo(); break;
                    default: rig.proc.randomizePad (pad); break;
                }
                editor.tickForBench();
                editor.createComponentSnapshot (editor.getLocalBounds());
            }
        }
    }
};

static OneShotEditorTests oneShotEditorTests;
