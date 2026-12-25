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

            // A pad's WAV that was dragged out earlier is a file like any other
            const auto out = rig.proc.exportOneShot (3, tempDir().getChildFile ("Granular Drums export").getChildFile ("now"));
            expect (out.existsAsFile());
            editor.filesDropped (juce::StringArray (out.getFullPathName()), 50, 330);
            expect (rig.proc.getOwnSound (0) != nullptr);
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
                panel.showModulation (1);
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
            expect (stateOf (rig) == before);
        }

        beginTest ("The pad panel: Pitch, Level, Pan and Body on top, even columns, nothing over anything else");
        {
            Rig rig (sr, 512);
            rig.load (hitLoop (24, 0.5, sr), sr);
            PadPanel panel (rig.proc);
            panel.setBounds (0, 0, 662, 322);
            auto boundsOf = [&panel] (const char* id)
            {
                for (auto* child : panel.getChildren())
                    if (auto* s = dynamic_cast<ValueSlider*> (child); s != nullptr && s->getParameter() == id)
                        return s->getBounds();
                return juce::Rectangle<int>();
            };
            auto check = [&] (const juce::String& what)
            {
                juce::Array<juce::Rectangle<int>> taken;
                for (auto* child : panel.getChildren())
                    if (child->isVisible() && (dynamic_cast<ValueSlider*> (child) != nullptr || dynamic_cast<juce::Button*> (child) != nullptr))
                    {
                        const auto b = child->getBounds();
                        expect (panel.getLocalBounds().contains (b), what);
                        for (const auto& other : taken)
                            expect (b.getIntersection (other).getWidth() <= 2 || b.getIntersection (other).getHeight() <= 0, what + ": " + b.toString() + " and " + other.toString());
                        taken.add (b);
                    }
                expect (boundsOf ("pitch").getBottom() < boundsOf ("attack").getY(), what);
                expect (boundsOf ("pitch").getX() < boundsOf ("level").getX() && boundsOf ("level").getX() < boundsOf ("pan").getX() && boundsOf ("pan").getX() < boundsOf ("body").getX(), what);
            };
            panel.showPad (0);
            check ("Classic");
            expectWithinAbsoluteError (boundsOf ("cutoff").getWidth(), boundsOf ("attack").getWidth(), 1);
            expectWithinAbsoluteError (boundsOf ("cutoff").getX() - boundsOf ("attack").getX(), boundsOf ("grainSize").getX() - boundsOf ("cutoff").getX(), 1);

            // With Source the body's notes stand beside it, and leave again
            const auto classic = boundsOf ("body");
            rig.set ("character", 1.0f);
            for (int i = 0; i < 100 && ! rig.proc.getPlayedSound (0)->isSource; ++i)
                pumpMessages (20);
            panel.update();
            check ("Source");
            expect (boundsOf ("body").getX() < classic.getX());
            rig.set ("character", 0.0f);
            for (int i = 0; i < 100 && rig.proc.getPlayedSound (0)->isSource; ++i)
                pumpMessages (20);
            panel.update();
            expect (boundsOf ("body") == classic);

            expectEquals (rig.proc.loadPadSound (0, a), juce::String());
            panel.update();
            check ("a file of its own");
            panel.showPad (3, 2);
            check ("a step's locks");
        }

        beginTest ("Around a knob every source that moves it has its own colour");
        {
            Rig rig (sr, 512);
            rig.proc.changeModulation (0, [] (PadModulation& m)
            {
                m.of (ModSource::envelope, StepLock::pan) = 0.15f;
                m.of (ModSource::random, StepLock::pan) = 0.15f;
                m.of (ModSource::velocity, StepLock::pan) = -0.3f;
            });
            PadPanel panel (rig.proc);
            panel.setBounds (0, 0, 662, 322);
            panel.showPad (0);
            auto has = [&panel] (juce::Colour colour)
            {
                const auto picture = panel.createComponentSnapshot (panel.getLocalBounds(), false, 2.0f);
                for (int y = 0; y < picture.getHeight(); ++y)
                    for (int x = 0; x < picture.getWidth(); ++x)
                    {
                        const auto c = picture.getPixelAt (x, y);
                        if (std::abs (c.getRed() - colour.getRed()) + std::abs (c.getGreen() - colour.getGreen()) + std::abs (c.getBlue() - colour.getBlue()) <= 6)
                            return true;
                    }
                return false;
            };
            auto pale = [] (ModSource s, float amount) { return theme::panel.interpolatedWith (theme::modSource ((int) s), amount); };
            for (auto s : { ModSource::envelope, ModSource::random, ModSource::velocity })
                expect (has (pale (s, 0.65f)), modSourceName (s) + ", outside the Mod tab");
            expect (! has (pale (ModSource::lfo2, 0.65f)));
            panel.showModulation ((int) ModSource::random);
            expect (has (theme::modSource ((int) ModSource::random)) && has (pale (ModSource::envelope, 0.45f)) && has (pale (ModSource::velocity, 0.45f)));
        }

        for (bool open : { false, true })
        {
            beginTest (juce::String ("With the mouse: a source dragged to a knob, its amount turned by the dot, taken off by a double click") + (open ? ", with All pads on" : ""));
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            editor.getSequencer().setEditMode (SequencerGridComponent::EditMode::mod);
            editor.getSequencer().setAllPads (open);
            pumpMessages (60);
            auto& strip = editor.getSequencer().getModStrip();
            ModKnobs& panel = open ? (ModKnobs&) editor.getSequencer().getModPage() : editor.getPadPanel();
            expect (panel.isShowing() || panel.isVisible());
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
            rig.proc.changeModulation (6, [] (PadModulation& m) { m.of (ModSource::random, StepLock::pan) = 0.4f; m.knob[(size_t) ModKnob::lfo1Rate] = 3.0f; });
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
                    pumpMessages (60);
                    editor.showPage (GranularDrumsEditor::Page::mixer);
                    pumpMessages (60);
                    editor.showPage (GranularDrumsEditor::Page::pads);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::locks);
                    pumpMessages (60);
                    sequencer.setAllPads (true);
                    pumpMessages (60);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::mod);
                    expect (sequencer.isModOpen());
                    for (int source = 0; source < numModSources; ++source)
                        sequencer.getModStrip().setSource (source);
                    pumpMessages (60);
                    sequencer.setAllPads (false);
                    pumpMessages (60);
                    sequencer.setEditMode (SequencerGridComponent::EditMode::steps);
                }
            }
            expect (stateOf (rig) == before);
        }

        beginTest ("In every view each part has its own place, and the Kit row makes room only where it should");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& sequencer = editor.getSequencer();
            auto& content = *sequencer.getParentComponent();
            LockStrip* locks = nullptr;
            for (auto* c : content.getChildren())
                if (auto* found = dynamic_cast<LockStrip*> (c))
                    locks = found;
            expect (locks != nullptr);
            using Mode = SequencerGridComponent::EditMode;
            juce::Rectangle<int> kit; // the Kit row, found by what stands in the lock strip's place
            auto inKitRow = [&]
            {
                juce::Component* found = nullptr;
                for (auto* c : content.getChildren())
                    if (c->isVisible() && c != locks && c->getBounds() == locks->getBounds())
                        found = c;
                return found;
            };
            const auto onePad = [&] { return sequencer.getCellBounds (0, 0).getHeight(); };
            const int stepsAll = [&] { sequencer.setAllPads (true); const int h = onePad(); sequencer.setAllPads (false); return h; }();
            for (auto mode : { Mode::steps, Mode::velocity, Mode::chance, Mode::ratchet, Mode::locks, Mode::mod })
                for (bool all : { false, true, false })
                {
                    sequencer.setEditMode (mode);
                    sequencer.setAllPads (all);
                    const auto where = "mode " + juce::String ((int) mode) + (all ? ", all pads" : "");
                    std::vector<juce::Component*> parts;
                    for (auto* c : content.getChildren())
                        if (c->isVisible() && c->getHeight() >= 90 && c->getHeight() < theme::height) // the panels
                            parts.push_back (c);
                    for (size_t i = 0; i < parts.size(); ++i)
                    {
                        expect (content.getLocalBounds().contains (parts[i]->getBounds()), where);
                        for (size_t j = 0; j < i; ++j)
                            expect (! parts[i]->getBounds().intersects (parts[j]->getBounds()), where + ": " + parts[i]->getBounds().toString() + " and " + parts[j]->getBounds().toString());
                    }
                    expect (locks->isVisible() == (all && mode == Mode::locks), where);
                    expect ((inKitRow() != nullptr) == ! (all && (mode == Mode::locks || mode == Mode::mod)), where);
                    expect (sequencer.getModPage().isVisible() == (all && mode == Mode::mod), where);
                    if (all && mode != Mode::mod)
                        expectEquals (onePad(), stepsAll, where); // rows as tall in Locks as in the others
                }
            expect (stepsAll >= 22);
        }

        beginTest ("The step's values: fourteen knobs in groups; each locks its own, and Clear takes all off");
        {
            Rig rig (sr, 512);
            expectEquals (rig.proc.loadPadSound (6, a), juce::String());
            rig.proc.setSequencerStep (6, 2, { true });
            LockStrip strip (rig.proc);
            strip.setBounds (0, 0, 1072, 112);
            strip.showStep (6, 2);
            std::vector<ValueSlider*> knobs;
            juce::Button* clear = nullptr;
            for (auto* c : strip.getChildren())
            {
                if (auto* k = dynamic_cast<ValueSlider*> (c))
                    knobs.push_back (k);
                else if (auto* b = dynamic_cast<juce::Button*> (c))
                    clear = b;
            }
            expectEquals ((int) knobs.size(), numStepLocks);
            expect (clear != nullptr && ! clear->isEnabled());
            auto inner = [] (ValueSlider& k)
            {
                for (auto* c : k.getChildren())
                    if (auto* found = dynamic_cast<juce::Slider*> (c))
                        return found;
                return (juce::Slider*) nullptr;
            };
            auto locked = [&] { return rig.proc.getSequencerStep (6, 2).locks; };
            const auto before = stateOf (rig);
            for (size_t i = 0; i < knobs.size(); ++i)
            {
                auto& k = *knobs[i];
                expect (strip.getLocalBounds().reduced (4).contains (k.getBounds()), k.getParameter());
                if (i > 0)
                    expect (knobs[i - 1]->getRight() <= k.getX(), k.getParameter());
                auto& slider = *inner (k);
                const float own = rig.get (k.getParameter() + "6");
                slider.setValue (slider.proportionOfLengthToValue (0.37), juce::sendNotificationSync);
                for (int l = 0; l < numStepLocks; ++l)
                    expect (locked().isLocked ((StepLock) l) == (stepLockName ((StepLock) l) == k.getParameter()), k.getParameter());
                expectEquals (rig.get (k.getParameter() + "6"), own);
                expectEquals ((int) slider.getProperties()["look"], 2);
                strip.update();
                expect (clear->isEnabled());
                const auto now = juce::Time::getCurrentTime();
                slider.mouseDoubleClick ({ juce::Desktop::getInstance().getMainMouseSource(), {}, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &slider, &slider, now, {}, now, 2, false });
                expect (! locked().any(), k.getParameter());
                expectEquals ((int) slider.getProperties()["look"], 1);
                strip.update();
                expectWithinAbsoluteError ((float) slider.getValue(), own, juce::jmax (0.02f, std::abs (own) * 0.01f), k.getParameter());
            }
            expect (stateOf (rig) == before);
            for (auto* k : knobs)
                inner (*k)->setValue (inner (*k)->proportionOfLengthToValue (0.6), juce::sendNotificationSync);
            strip.update();
            clear->onClick();
            strip.update();
            expect (! locked().any() && ! clear->isEnabled());
            for (auto* k : knobs)
                expectEquals ((int) inner (*k)->getProperties()["look"], 1);
        }

        beginTest ("Mod with All pads on: every knob takes a source, the row of pads chooses, and the tabs stay in reach");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& sequencer = editor.getSequencer();
            auto& page = sequencer.getModPage();
            auto press = [&] (const juce::String& text) // through what lies on top there
            {
                std::function<juce::Button* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Button*
                {
                    if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->isVisible() && (b->getButtonText() == text || b->getName() == text))
                        return b;
                    for (auto* child : c.getChildren())
                        if (auto* found = child->isVisible() ? find (*child) : nullptr)
                            return found;
                    return nullptr;
                };
                auto* b = find (sequencer);
                expect (b != nullptr, text);
                if (b == nullptr)
                    return;
                expect (sequencer.getComponentAt (sequencer.getLocalPoint (b, b->getLocalBounds().getCentre())) == b, text + " is covered");
                b->onClick();
            };
            press ("All pads");
            press ("Mod");
            expect (sequencer.isModOpen());

            std::array<juce::Rectangle<int>, numModTargets> places;
            std::set<int> found;
            for (int y = 0; y < page.getHeight(); y += 4)
                for (int x = 0; x < page.getWidth(); x += 4)
                    if (const int t = page.targetAt ({ x, y }); found.insert (t).second && t >= 0)
                        places[(size_t) t] = { x, y, 1, 1 };
            expectEquals ((int) found.size(), numModTargets + 1);
            for (auto* c : page.getChildren())
                if (auto* k = dynamic_cast<ValueSlider*> (c))
                {
                    expect (page.getLocalBounds().contains (k->getBounds()), k->getParameter());
                    expect (k->isLarge() && k->getKnobRadius() >= 40.0f);
                    const int t = page.targetAt ((k->getPosition().toFloat() + k->getKnobCentre()).roundToInt());
                    expect (t >= 0 && stepLockName ((StepLock) t) == k->getParameter());
                    for (auto* other : page.getChildren())
                        if (auto* o = dynamic_cast<ValueSlider*> (other); o != nullptr && o != k)
                            expect (! o->getBounds().intersects (k->getBounds()));
                }

            // Each pad its own connection, by its button
            for (int pad : { 4, 15, 0 })
            {
                press (juce::String (pad + 1) + " " + roleName (pad));
                page.connect ((int) ModSource::lfo2, (int) StepLock::drive);
                for (int p = 0; p < numPads; ++p)
                    expect (juce::exactlyEqual (rig.proc.getModulation (p).of (ModSource::lfo2, StepLock::drive), 0.0f) == (p != pad));
                expectEquals (sequencer.getModStrip().getSource(), (int) ModSource::lfo2);
                rig.proc.undo();
            }
            // Its knobs turn the pad's own values
            for (auto* c : page.getChildren())
                if (auto* k = dynamic_cast<ValueSlider*> (c); k != nullptr && k->getParameter() == "decay")
                    for (auto* s : k->getChildren())
                        if (auto* slider = dynamic_cast<juce::Slider*> (s))
                            slider->setValue (0.5, juce::sendNotificationSync);
            expectWithinAbsoluteError (rig.get ("decay0"), 0.5f, 0.01f);

            // Every source on one knob, drawn while nothing is broken by it
            rig.proc.changeModulation (0, [] (PadModulation& m)
            {
                for (int s = 0; s < numModSources; ++s)
                    m.of ((ModSource) s, StepLock::hold) = 0.2f;
            });
            pumpMessages (100);
            editor.createComponentSnapshot (editor.getLocalBounds());

            press ("Steps");
            expect (sequencer.isShowingAllPads() && ! page.isVisible());
            press ("Mod");
            press ("All pads");
            expect (! sequencer.isShowingAllPads() && ! page.isVisible() && sequencer.getModStrip().isVisible() && editor.getPadPanel().isVisible());
        }

        beginTest ("The recording's start and end: a line where they stand, and no second one beside the box's edge");
        {
            MainWaveformDisplay display;
            display.setBounds (0, 0, 1072, 96);
            auto sound = std::make_shared<SampleData>();
            sound->buffer.setSize (1, 48000);
            sound->buffer.clear(); // silent, so that nothing else is black
            display.setSample (sound);
            auto black = [&display] (int x) // from top to bottom, off the handle's rows
            {
                const auto picture = display.createComponentSnapshot (display.getLocalBounds());
                return picture.getPixelAt (x, 24).getBrightness() < 0.3f && picture.getPixelAt (x, 84).getBrightness() < 0.3f;
            };
            display.setSelectionRatios (0.0f, 1.0f);
            for (int x = 2; x < 12; ++x)
                expect (! black (x) && ! black (1071 - x), juce::String (x));
            expect (black (0) && black (1071)); // the box
            {
                // Half of each handle: its white by the edge, its outline 5 to 7 in, and then nothing
                const auto picture = display.createComponentSnapshot (display.getLocalBounds());
                for (int x : { 3, 1068 })
                    expect (picture.getPixelAt (x, 40).getBrightness() > 0.9f && picture.getPixelAt (x, 36).getBrightness() < 0.3f);
                for (int x : { 5, 6, 1065, 1066 })
                    expect (picture.getPixelAt (x, 44).getBrightness() < 0.3f, juce::String (x));
                for (int x : { 8, 1063 })
                    expect (picture.getPixelAt (x, 44).getBrightness() > 0.9f, juce::String (x));
            }
            {
                // The handles and the sound in the middle: the same upside down
                const auto picture = display.createComponentSnapshot (display.getLocalBounds());
                for (int x : { 3, 6, 11, 500, 1060, 1068 })
                    for (int y = 0; y < 48; ++y)
                        expectWithinAbsoluteError (picture.getPixelAt (x, y).getBrightness(), picture.getPixelAt (x, 95 - y).getBrightness(), 0.05f, juce::String (x) + ", " + juce::String (y));
            }
            display.setSelectionRatios (0.25f, 0.75f);
            expect (black (268) && black (804));
            expect (! black (3) && ! black (1068));

            // On the way to an end the line fades into the outline and the handle slides under it: from
            // one pixel to the next nothing appears, goes or leaps
            std::vector<float> dark;
            for (int x = 0; x <= 24; ++x)
            {
                display.setSelectionRatios ((float) x / 1072.0f, 1.0f - (float) x / 1072.0f);
                const auto picture = display.createComponentSnapshot (display.getLocalBounds());
                auto darkness = [&picture] (int at) { return 1.0f - picture.getPixelAt (at, 24).getBrightness(); };
                float most = 0.0f, mirrored = 0.0f;
                for (int at = 2; at < 40; ++at)
                {
                    most = juce::jmax (most, darkness (at));
                    mirrored = juce::jmax (mirrored, darkness (1071 - at));
                }
                expectWithinAbsoluteError (mirrored, most, 0.06f);
                if (! dark.empty())
                    expect (most >= dark.back() - 0.02f && most - dark.back() < 0.2f, juce::String (x) + ": " + juce::String (dark.back(), 2) + " to " + juce::String (most, 2));
                dark.push_back (most);
                if (x >= 9 && x < 24) // the handle is on its line wherever that stands
                {
                    auto edge = [&picture] (int at) { return picture.getPixelAt (at, 44).getBrightness() < 0.4f; };
                    expect (edge (x - 5) && edge (x + 5) && ! edge (x) && ! edge (x + 8), juce::String (x));
                }
            }
            expect (dark.front() < 0.15f && dark.back() > 0.8f, juce::String (dark.front(), 2) + " " + juce::String (dark.back(), 2));

            // Dragged in from the end by its handle, and back
            const auto event = [&display] (float x, float from)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, 48.0f }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &display, &display, now, { from, 48.0f }, now, 1, true);
            };
            std::pair<float, float> chosen;
            display.onSelectionFinished = [&chosen] (float start, float end) { chosen = { start, end }; };
            display.setSelectionRatios (0.0f, 1.0f);
            for (float to : { 536.0f, 8.0f, 536.0f, 3.0f, 536.0f, -20.0f })
            {
                // Held 4 px beside it, it stays 4 px beside the mouse and goes everywhere up to the end
                const float from = chosen.first * 1072.0f + 4.0f;
                display.mouseDown (event (from, from));
                display.mouseDrag (event (from, from));
                display.mouseDrag (event (to + 4.0f, from));
                display.mouseUp (event (to + 4.0f, from));
                expectWithinAbsoluteError (chosen.first * 1072.0f, juce::jmax (0.0f, to), 0.01f);
                expectEquals (chosen.second, 1.0f);
            }
            expect (! black (3));
        }

        beginTest ("A one-shot's start and end: the same, up to the box's edge without a leap");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            expect (rig.proc.loadPadSound (0, b).isEmpty());
            editor.tickForBench();
            juce::Component* box = nullptr;
            for (auto* c : editor.getPadPanel().getChildren())
                if (c->getTitle() == "Start and end of the file")
                    box = c;
            expect (box != nullptr && box->isVisible());
            const int w = box->getWidth(), middle = box->getHeight() / 2;

            float last = 0.0f;
            for (int x = 0; x <= 20; ++x)
            {
                rig.set ("sampleStart0", (float) x / (float) w);
                rig.set ("sampleEnd0", 1.0f - (float) x / (float) w);
                const auto picture = box->createComponentSnapshot (box->getLocalBounds());
                float most = 0.0f;
                for (int at = 1; at < 28; ++at)
                    most = juce::jmax (most, 1.0f - picture.getPixelAt (at, 4).getBrightness(), 1.0f - picture.getPixelAt (w - 1 - at, 4).getBrightness());
                if (x > 0)
                    expect (most >= last - 0.03f && most - last < 0.25f, juce::String (x) + ": " + juce::String (last, 2) + " to " + juce::String (most, 2));
                last = most;
                expect (picture.getPixelAt (juce::jmax (1, x), middle).getBrightness() > 0.9f, "the handle is on its point at " + juce::String (x));
            }
            expect (last > 0.8f);

            const auto event = [&] (float x, float from)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), { x, (float) middle }, juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, box, box, now, { from, (float) middle }, now, 1, true);
            };
            rig.set ("sampleStart0", 0.0f);
            for (float to : { 40.0f, 3.0f, 1.0f, 30.0f, -10.0f })
            {
                const float from = rig.get ("sampleStart0") * (float) w + 4.0f;
                box->mouseDown (event (from, from));
                box->mouseDrag (event (to + 4.0f, from));
                box->mouseUp (event (to + 4.0f, from));
                expectWithinAbsoluteError (rig.get ("sampleStart0") * (float) w, juce::jmax (0.0f, to), 0.05f);
            }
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

        beginTest ("A one-shot's folded corner is cut out of the pad: what it is carried over shows there");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            expect (rig.proc.loadPadSound (5, a).isEmpty());
            editor.tickForBench();
            for (float scale : { 1.0f, 2.0f })
            {
                const auto picture = editor.getPadGrid().padPicture (5, 5, scale);
                const int right = picture.getWidth() - 1, fold = juce::roundToInt (19.0f * scale);
                for (int i = 0; i < fold - juce::roundToInt (3.0f * scale); ++i) // along the top and down the side, up to the flap
                {
                    expectEquals ((int) picture.getPixelAt (right - i, 0).getAlpha(), 0);
                    expectEquals ((int) picture.getPixelAt (right, i).getAlpha(), 0);
                }
                expect (picture.getPixelAt (right - fold / 2 - 4, fold / 2 + 4).getAlpha() == 255); // the flap
            }
        }

        beginTest ("Beside the steps the sound has the chosen pad's colour, also after two pads were swapped");
        {
            Rig rig (sr, 512);
            expectEquals (rig.proc.loadKit (kitsAfterInit()[0], true), juce::String());
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& steps = editor.getSequencer();
            const auto coloured = [&] (juce::Colour colour) // pixels of the colour under the name
            {
                const auto picture = steps.createComponentSnapshot (steps.getLocalBounds());
                int count = 0;
                for (int y = steps.getRowBounds (0).getY() + 26; y < steps.getHeight() - 4; ++y)
                    for (int x = 4; x < steps.getCellBounds (0, 0).getX() - 4; ++x)
                        count += picture.getPixelAt (x, y) == colour ? 1 : 0;
                return count;
            };
            for (int pad : { 0, 4, 8, 12 })
            {
                rig.proc.loadPadSound (pad, a); // loud from start to end, so that there is enough to see
                editor.selectPad (pad);
                editor.tickForBench();
                for (int other : { 0, 4, 8, 12 })
                    expect (pad == other ? coloured (roleColour (other)) > 100 : coloured (roleColour (other)) == 0, juce::String (pad) + " " + juce::String (other));
            }
            editor.selectPad (0);
            rig.proc.swapPads (0, 8);
            editor.tickForBench();
            expect (coloured (roleColour (8)) > 100 && coloured (roleColour (0)) == 0);
        }

        beginTest ("The chosen one-shot's ring goes around the fold, also in white while it plays");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            expect (rig.proc.loadPadSound (5, a).isEmpty());
            editor.selectPad (5);
            rig.proc.triggerPad (5);
            rig.render (512);
            editor.tickForBench();
            const auto place = editor.getPadGrid().padBounds (5);
            const auto picture = editor.getPadGrid().createComponentSnapshot (place, true, 2.0f);
            const auto white = [&] (float fromRight, float fromTop) { return picture.getPixelAt (juce::roundToInt ((float) picture.getWidth() - fromRight * 2.0f), juce::roundToInt (fromTop * 2.0f)).getBrightness() > 0.9f; };
            for (float at = 4.0f; at < 16.0f; at += 1.0f)
                expect (white (21.5f, at) && white (at, 21.5f), juce::String (at));
            expect (white (40.0f, 3.5f) && white (3.5f, 40.0f) && ! white (10.0f, 15.0f));
        }

        beginTest ("The sound behind the filter goes from edge to edge, wherever the pitch moves it");
        {
            Rig rig (sr, 512);
            expectEquals (rig.proc.loadKit (kitsAfterInit()[0], true), juce::String());
            rig.set ("character", 1.0f);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            editor.selectPad (8); // a hat: its high-pass leaves the left of the graph free
            rig.set ("cutoff8", 20000.0f);
            auto& panel = editor.getPadPanel();
            const juce::Colour sound (0xffa9b2be);
            int edge = 0;
            for (float pitch : { -24.0f, -7.0f, 0.0f, 7.0f, 24.0f })
            {
                rig.set ("pitch8", pitch);
                editor.tickForBench();
                const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
                int left = -1, right = -1, holes = 0;
                for (int x = 0; x < picture.getWidth(); ++x)
                    for (int y = 0; y < picture.getHeight(); ++y)
                        if (picture.getPixelAt (x, y) == sound)
                        {
                            holes += right >= 0 ? juce::jmax (0, x - right - 1) : 0;
                            left = left < 0 ? x : left;
                            right = x;
                            break;
                        }
                if (edge == 0)
                    edge = left;
                expect (left > 0 && left == edge && right > left + 100 && holes == 0,
                        "pitch " + juce::String (pitch) + ": " + juce::String (left) + " to " + juce::String (right) + ", " + juce::String (holes) + " empty");
            }
        }

        beginTest ("All pads in coloured lanes: only hits are boxes, a row's buttons are its own, and it can be turned off");
        {
            Rig rig (sr, 512);
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            auto& steps = editor.getSequencer();
            rig.proc.clearPattern();
            juce::TextButton *lanes = nullptr, *all = nullptr;
            for (auto* child : steps.getChildren())
                if (auto* b = dynamic_cast<juce::TextButton*> (child))
                {
                    if (b->getButtonText() == "Lanes") lanes = b;
                    if (b->getButtonText() == "All pads") all = b;
                }
            expect (lanes != nullptr && all != nullptr && ! lanes->isVisible());
            if (lanes == nullptr || all == nullptr)
                return;
            steps.setLanes (true);
            all->onClick();
            editor.selectPad (0);
            editor.tickForBench();
            expect (lanes->isVisible() && lanes->getToggleState() && lanes->getX() < all->getRight() && lanes->getRight() > all->getRight() + 20);
            for (auto* child : steps.getChildren())
                expect (child == lanes || child == all || ! child->isVisible() || ! child->getBounds().intersects (lanes->getBounds()), child->getName());

            const auto shot = [&] (int row) { return steps.createComponentSnapshot (steps.getRowBounds (row)); };
            const auto countOf = [] (const juce::Image& picture, int fromX, juce::Colour colour)
            {
                int count = 0;
                for (int y = 0; y < picture.getHeight(); ++y)
                    for (int x = fromX; x < picture.getWidth(); ++x)
                        count += picture.getPixelAt (x, y) == colour ? 1 : 0;
                return count;
            };
            const int first = steps.getCellBounds (0, 0).getX() - steps.getRowBounds (0).getX();
            for (int row : { 0, 5, 9, 15 })
            {
                expectEquals (countOf (shot (row), first, theme::ink), 0); // no boxes without a hit
                expect (countOf (shot (row), first, roleColour (row).interpolatedWith (theme::panel, 0.72f)) > 5000);
            }

            // The dice, M and S: where they can't be seen they can't be pressed
            const auto at = [&] (int row, int fromRight) { return juce::Point<float> ((float) steps.getCellBounds (row, 0).getX() - 3.0f - (float) fromRight, (float) steps.getRowBounds (row).getCentreY()); };
            const auto mouse = [&] (juce::Point<float> p)
            {
                const auto now = juce::Time::getCurrentTime();
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &steps, &steps, now, p, now, 1, false);
            };
            const auto plain = shot (5);
            steps.mouseDown (mouse (at (5, 12)));
            steps.mouseUp (mouse (at (5, 12)));
            expect (! rig.proc.isPadSoloed (5) && ! rig.proc.isPadMuted (5));
            editor.selectPad (0);
            steps.mouseMove (mouse (at (5, 12)));
            expect (countOf (shot (5), 0, theme::panel) > countOf (plain, 0, theme::panel) + 200, "they show under the mouse");
            steps.mouseDown (mouse (at (5, 12)));
            steps.mouseUp (mouse (at (5, 12)));
            expect (rig.proc.isPadSoloed (5));
            steps.mouseExit (mouse (at (5, 12)));
            expect (countOf (shot (5), 0, theme::solo) > 50, "an S that is on stays");
            rig.proc.setPadSoloed (5, false);

            // The names: a band in the pad's colour up to the lane, an outline for the chosen pad only
            const auto inkAtEdge = [&] (int row)
            {
                const auto picture = shot (row);
                int count = 0;
                for (int x = 10; x < first - 10; ++x)
                    count += picture.getPixelAt (x, 0) == theme::ink ? 1 : 0;
                return count;
            };
            for (int row = 0; row < numPads; ++row)
                expect (row == 0 ? inkAtEdge (row) > 100 : inkAtEdge (row) == 0, juce::String (row));
            // A short hit fills its place as a long one does
            juce::AudioBuffer<float> hit (2, 48000);
            hit.clear();
            for (int i = 0; i < 2400; ++i)
                hit.setSample (1, i, i % 2 == 0 ? 0.5f : -0.5f);
            expectEquals (WavePeaks::soundingLength (hit), 2400);
            hit.clear();
            expectEquals (WavePeaks::soundingLength (hit), 48000);

            // Off: a box for every step, and every row's buttons, as before
            lanes->onClick();
            expect (! steps.isShowingLanes() && ! lanes->getToggleState());
            for (int row : { 0, 5, 9, 15 })
                expect (countOf (shot (row), first, theme::well) > 3000);
            steps.mouseDown (mouse (at (9, 12)));
            steps.mouseUp (mouse (at (9, 12)));
            expect (rig.proc.isPadSoloed (9));
            rig.proc.setPadSoloed (9, false);
            lanes->onClick();
            expect (steps.isShowingLanes());

            steps.setEditMode (SequencerGridComponent::EditMode::mod);
            expect (! lanes->isVisible());
            steps.setEditMode (SequencerGridComponent::EditMode::steps);
            expect (lanes->isVisible());
            all->onClick();
            expect (! lanes->isVisible());
        }

        beginTest ("What is dragged moves: the mark glides from pad to pad without going out, and a drop fades in");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            editor.setSize (theme::width, theme::height);
            pumpMessages (300);
            auto& overlay = editor.getDragOverlay();
            overlay.setSteppedByHand();
            const auto picture = [&] { return editor.createComponentSnapshot (editor.getLocalBounds()); };
            // How much of the window differs, 0 to 1
            const auto difference = [] (const juce::Image& x, const juce::Image& y)
            {
                const juce::Image::BitmapData p (x, juce::Image::BitmapData::readOnly), q (y, juce::Image::BitmapData::readOnly);
                double sum = 0.0;
                for (int row = 0; row < p.height; row += 2)
                    for (int column = 0; column < p.width; column += 2)
                        sum += std::abs (p.getPixelColour (column, row).getBrightness() - q.getPixelColour (column, row).getBrightness());
                return sum / (p.width * p.height / 4);
            };
            const auto blueAt = [&] (const juce::Image& image)
            {
                juce::Rectangle<int> area;
                for (int y = 0; y < image.getHeight(); y += 2)
                    for (int x = 0; x < image.getWidth(); x += 2)
                        if (const auto c = image.getPixelAt (x, y); c.getBlue() > c.getRed() + 90 && c.getBlue() > c.getGreen() + 60)
                            area = area.isEmpty() ? juce::Rectangle<int> (x, y, 1, 1) : area.getUnion ({ x, y, 1, 1 });
                return area;
            };
            const auto rest = picture();
            const auto centre = [&] (int pad) { return editor.getLocalArea (&editor.getPadGrid(), editor.getPadGrid().padBounds (pad)).getCentre(); };
            const juce::StringArray files { b.getFullPathName() };

            // From pad 5 over the gap to pad 6 and on to the panel: always one mark, and never a leap
            editor.fileDragEnter (files, centre (4).x, centre (4).y);
            for (int i = 0; i < 40; ++i)
                overlay.advance (1.0 / 60.0);
            auto last = blueAt (picture());
            expect (! last.isEmpty());
            for (int x = centre (4).x; x <= 460; x += 6)
            {
                editor.fileDragMove (files, x, centre (4).y);
                overlay.advance (1.0 / 60.0);
                const auto now = blueAt (picture());
                expect (! now.isEmpty() && now.getY() > 280, "the mark went out at " + juce::String (x));
                expect (std::abs (now.getCentreX() - last.getCentreX()) < 170, juce::String (x) + ": " + last.toString() + " to " + now.toString());
                last = now;
            }

            // Gone without a trace, but not at once
            editor.fileDragExit (files);
            overlay.advance (1.0 / 60.0);
            expect (! blueAt (picture()).isEmpty());
            for (int i = 0; i < 40; ++i)
                overlay.advance (1.0 / 60.0);
            expect (! overlay.isMoving() && difference (rest, picture()) == 0.0);

            // Dropped: the first picture is nearly the one before, and each is a small step to the last
            editor.fileDragEnter (files, centre (6).x, centre (6).y);
            for (int i = 0; i < 40; ++i)
                overlay.advance (1.0 / 60.0);
            std::vector<juce::Image> film { picture() };
            editor.filesDropped (files, centre (6).x, centre (6).y);
            film.push_back (picture());
            for (int i = 0; i < 30; ++i)
            {
                overlay.advance (1.0 / 60.0);
                editor.tickForBench();
                film.push_back (picture());
            }
            expectEquals (rig.proc.getOwnSoundName (6), juce::String ("b"));
            expect (! overlay.isMoving());
            const double whole = difference (film.front(), film.back());
            double most = 0.0;
            for (size_t i = 1; i < film.size(); ++i)
                most = juce::jmax (most, difference (film[i - 1], film[i]));
            expect (whole > 0.002 && most < whole * 0.45, "the largest step is " + juce::String (most / whole, 2) + " of the way");

            // Only the pad with the new sound was drawn anew: quick enough for the picture that follows
            const auto start = juce::Time::getMillisecondCounterHiRes();
            editor.filesDropped (files, centre (7).x, centre (7).y);
            const auto ms = juce::Time::getMillisecondCounterHiRes() - start;
            logMessage ("a drop: " + juce::String (ms, 1) + " ms");
            expect (ms < 150.0, juce::String (ms));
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
