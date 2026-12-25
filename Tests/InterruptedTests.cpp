#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

// What is cut short or comes at an odd moment: a window closed in the middle of a drag, two fingers
// at once, Undo under an open view... (found before 0.9.0, 2026-12-25)
class InterruptedTests : public juce::UnitTest
{
public:
    InterruptedTests() : UnitTest ("Interrupted") {}

    static juce::MouseEvent mouse (juce::Component& c, juce::Point<float> at, juce::Point<float> from, bool moved,
                                   int button = juce::ModifierKeys::leftButtonModifier, int clicks = 1)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, button, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, from, now, clicks, moved);
    }

    static juce::Component* childCalled (juce::Component& parent, const juce::String& title)
    {
        for (auto* c : parent.getChildren())
        {
            if (c->getTitle() == title)
                return c;
            if (auto* inside = childCalled (*c, title))
                return inside;
        }
        return nullptr;
    }

    struct Window
    {
        explicit Window (Rig& rig) : made (rig.proc.createEditor()), editor (*dynamic_cast<GranularDrumsEditor*> (made.get()))
        {
            editor.setSize (theme::width, theme::height);
        }
        std::unique_ptr<juce::AudioProcessorEditor> made;
        GranularDrumsEditor& editor;
    };

    void runTest() override
    {
        const double sr = 48000.0;
        const auto folder = tempDir().getChildFile ("interrupted");
        folder.createDirectory();
        const auto a = writeWav ("interrupted/a.wav", noise (0.3, sr), sr), b = writeWav ("interrupted/b.wav", sine (300.0, 0.4, sr), sr);

        beginTest ("AU: what 0.8.0 had keeps its place in Logic, since what is new has a higher version hint");
        {
            GranularDrumsProcessor proc;
            int old = 0, added = 0;
            for (auto* p : proc.getParameters())
            {
                auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (p);
                const auto& id = withId->paramID;
                const bool isNew = id.startsWith ("sampleStart") || id.startsWith ("sampleEnd") || id.startsWith ("sampleFade")
                                   || id.startsWith ("sampleGrains") || id.startsWith ("channel") || id.startsWith ("returnChannel");
                expectEquals (p->getVersionHint(), isNew ? 2 : 1, id);
                ++(isNew ? added : old);
            }
            expectEquals (added, 4 * numPads + numPads + fx::numSends);
            expectEquals (old, parametersIn080, "a new parameter needs a version hint of its own: 3, after 0.9.0");
        }

        beginTest ("One click goes from All pads with Mod to the Mixer and the effects");
        for (auto page : { GranularDrumsEditor::Page::mixer, GranularDrumsEditor::Page::effects })
        {
            Rig rig;
            Window w (rig);
            w.editor.getSequencer().setAllPads (true);
            w.editor.getSequencer().setEditMode (SequencerGridComponent::EditMode::mod);
            w.editor.showPage (page);
            expect (w.editor.getPage() == page && ! w.editor.getSequencer().isShowingAllPads());
        }

        beginTest ("A window closed in the middle of a drag: that edit can be undone, and so can the next ones");
        for (int what = 0; what < 2; ++what)
        {
            Rig rig;
            expect (rig.proc.loadPadSound (0, a).isEmpty());
            const int steps = rig.proc.getUndoSteps();
            {
                Window w (rig);
                w.editor.tickForBench();
                if (what == 0)
                {
                    auto* box = childCalled (w.editor.getPadPanel(), "Start and end of the file");
                    expect (box != nullptr);
                    box->mouseDown (mouse (*box, { 2.0f, 30.0f }, { 2.0f, 30.0f }, false));
                    box->mouseDrag (mouse (*box, { 60.0f, 30.0f }, { 2.0f, 30.0f }, true));
                }
                else
                {
                    auto* p = rig.proc.getAPVTS().getParameter ("pitch0");
                    p->beginChangeGesture();
                    p->setValueNotifyingHost (0.7f);
                }
            }
            expectEquals (rig.proc.getUndoSteps(), steps + 1);
            for (int more = 0; more < 2; ++more)
            {
                auto* p = rig.proc.getAPVTS().getParameter ("level0");
                p->beginChangeGesture();
                p->setValueNotifyingHost (0.2f + 0.1f * (float) more);
                p->endChangeGesture();
            }
            expectEquals (rig.proc.getUndoSteps(), steps + 3);
            for (int back = 0; back < 3; ++back)
                rig.proc.undo();
            expectEquals (rig.get ("sampleStart0"), 0.0f);
            expect (rig.proc.getOwnSound (0) != nullptr);
        }

        beginTest ("The die of a row is one undo step, by mouse and by itself");
        {
            Rig rig;
            const auto before = rig.proc.getPattern();
            const int steps = rig.proc.getUndoSteps();
            rig.proc.beginEdit();
            rig.proc.randomizeRow (3);
            rig.proc.endEdit();
            expectEquals (rig.proc.getUndoSteps(), steps + 1);
            rig.proc.undo();
            expect (rig.proc.getPattern() == before);
            rig.proc.randomizeRow (3);
            rig.proc.clearRow (3);
            expectEquals (rig.proc.getUndoSteps(), steps + 2);
        }

        beginTest ("Two pads in two fingers: one is carried, and letting go of either is safe");
        {
            Rig rig;
            Window w (rig);
            auto* first = w.editor.getPadGrid().getChildComponent (0);
            auto* second = w.editor.getPadGrid().getChildComponent (5);
            const juce::Point<float> from (20.0f, 20.0f);
            for (auto* c : { first, second })
                c->mouseDown (mouse (*c, from, from, false));
            first->mouseDrag (mouse (*first, { 120.0f, 20.0f }, from, true));
            second->mouseDrag (mouse (*second, { 160.0f, 20.0f }, from, true));
            first->mouseUp (mouse (*first, { 2000.0f, 20.0f }, from, true));
            second->mouseDrag (mouse (*second, { 60.0f, 90.0f }, from, true));
            second->mouseUp (mouse (*second, { 2000.0f, 20.0f }, from, true));
            w.editor.getDragOverlay().carryPad ({ 10.0f, 10.0f }, 3);
            w.editor.getDragOverlay().letGoOfPad();
            for (int pad = 0; pad < numPads; ++pad)
                expectEquals (rig.proc.getPadKind (pad), pad);
            pumpMessages (100);
        }

        beginTest ("The folder you looked into stays while you click the same pad, and follows a new sound");
        {
            const auto other = folder.getChildFile ("other");
            other.createDirectory();
            expect (b.copyFileTo (other.getChildFile ("c.wav")));
            Rig rig;
            expect (rig.proc.loadPadSound (0, a).isEmpty() && rig.proc.loadPadSound (1, b).isEmpty());
            Window w (rig);
            auto& panel = w.editor.getPadPanel();
            w.editor.selectPad (0);
            panel.showFiles (true);
            auto* list = dynamic_cast<juce::ListBox*> (childCalled (panel.getBrowser(), "Sounds"));
            expect (list != nullptr);
            const auto rows = [&] { return list->getListBoxModel()->getNumRows(); };
            expectEquals (rows(), 2);
            panel.getBrowser().openFolder (other);
            expectEquals (rows(), 1);
            w.editor.selectPad (0);
            expectEquals (rows(), 1, "still there");
            w.editor.selectPad (1);
            expectEquals (rows(), 2, "to the other pad's folder");
        }

        beginTest ("The handles of a one-shot on top of each other can be taken apart, at both ends");
        for (float at : { 0.0f, 0.5f, 1.0f })
        {
            Rig rig;
            expect (rig.proc.loadPadSound (0, a).isEmpty());
            rig.set ("sampleStart0", at);
            rig.set ("sampleEnd0", juce::jmax (0.0f, at - 0.2f)); // as automation could leave them
            Window w (rig);
            w.editor.tickForBench();
            auto* box = childCalled (w.editor.getPadPanel(), "Start and end of the file");
            const float x = at * (float) box->getWidth(), to = (float) box->getWidth() * (at > 0.6f ? 0.3f : 0.8f);
            box->mouseDown (mouse (*box, { x, 30.0f }, { x, 30.0f }, false));
            box->mouseDrag (mouse (*box, { to, 30.0f }, { x, 30.0f }, true));
            box->mouseUp (mouse (*box, { to, 30.0f }, { x, 30.0f }, true));
            if (at < 0.6f)
                expect (rig.get ("sampleEnd0") > rig.get ("sampleStart0"), "at " + juce::String (at));
            else
                expect (rig.get ("sampleStart0") < at, "at " + juce::String (at));
        }

        beginTest ("Two right clicks on a knob don't put it back");
        {
            Rig rig;
            ValueSlider knob (rig.proc, "pitch", "Pitch", " st", ValueSlider::Style::knob);
            knob.setBounds (0, 0, 80, 110);
            knob.showParameter (0);
            int asked = 0;
            knob.setRightClick ([&asked] { ++asked; });
            rig.set ("pitch0", 5.0f);
            juce::Slider* slider = nullptr;
            for (auto* c : knob.getChildren())
                if (auto* s = dynamic_cast<juce::Slider*> (c))
                    slider = s;
            const juce::Point<float> at (40.0f, 40.0f);
            for (int click : { 1, 2 })
                slider->mouseDown (mouse (*slider, at, at, false, juce::ModifierKeys::rightButtonModifier, click));
            slider->mouseDoubleClick (mouse (*slider, at, at, false, juce::ModifierKeys::rightButtonModifier, 2));
            expectEquals (asked, 2);
            expectWithinAbsoluteError (rig.get ("pitch0"), 5.0f, 0.001f);
            slider->mouseDown (mouse (*slider, at, at, false));
            slider->mouseUp (mouse (*slider, at, at, false));
            slider->mouseDoubleClick (mouse (*slider, at, at, false, juce::ModifierKeys::leftButtonModifier, 2));
            expectWithinAbsoluteError (rig.get ("pitch0"), 0.0f, 0.001f);
        }

        beginTest ("Undo moves the recording's points in the window too");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (6, 0.25, sr), sr));
            Window w (rig);
            w.editor.tickForBench();
            auto* wave = childCalled (w.editor, "Recording");
            if (wave == nullptr)
                for (auto* c : w.editor.getChildComponent (0)->getChildren())
                    if (dynamic_cast<MainWaveformDisplay*> (c) != nullptr)
                        wave = c;
            expect (wave != nullptr);
            const auto look = [&]
            {
                w.editor.tickForBench();
                return wave->createComponentSnapshot (wave->getLocalBounds());
            };
            const auto same = [] (const juce::Image& x, const juce::Image& y)
            {
                for (int i = 0; i < x.getWidth(); ++i)
                    for (int j = 0; j < x.getHeight(); j += 3)
                        if (x.getPixelAt (i, j) != y.getPixelAt (i, j))
                            return false;
                return true;
            };
            const auto before = look();
            rig.proc.beginEdit();
            rig.set ("selectionEnd", 0.97f);
            rig.proc.endEdit();
            expect (! same (before, look()));
            rig.proc.undo();
            expect (same (before, look()));
        }

        beginTest ("Grains turned to 50% while a long one-shot rings: it still ends");
        for (double rate : { 44100.0, 48000.0, 96000.0 })
        {
            Rig rig (rate, 256);
            const auto longOne = writeWav ("interrupted/long.wav", sine (200.0, 1.0, rate), rate);
            expect (rig.proc.loadPadSound (0, longOne).isEmpty());
            rig.set ("sampleGrains0", 0.3f);
            rig.render ((int) (rate * 0.1), { Rig::on (0) });
            rig.set ("sampleGrains0", 0.5f);
            rig.render ((int) (rate * 3.0));
            expect (! rig.proc.isPadPlaying (0), juce::String (rate));
        }

        beginTest ("A host that gives fewer channels than are turned on is no danger");
        {
            Rig rig;
            auto layout = rig.proc.getBusesLayout();
            for (int i = 1; i < layout.outputBuses.size(); ++i)
                layout.outputBuses.getReference (i) = juce::AudioChannelSet::stereo();
            expect (rig.proc.setBusesLayout (layout));
            rig.proc.prepareToPlay (sr, 512);
            Buffer two (2, 512);
            juce::MidiBuffer midi;
            rig.proc.processBlock (two, midi);
            expectEquals (two.getMagnitude (0, 512), 0.0f);
        }

        beginTest ("Moving the recording's points leaves the one-shots as they are");
        {
            Rig rig (sr, 512);
            expect (rig.load (hitLoop (8, 0.25, sr), sr));
            expect (rig.proc.loadPadSound (2, a).isEmpty());
            const auto played = rig.proc.getPlayedSound (2);
            rig.set ("selectionStart", 0.4f);
            rig.proc.updateActiveSlices();
            pumpMessages (50);
            expect (rig.proc.getPlayedSound (2) == played, "not made again");
            expectEquals (rig.proc.getOwnSoundName (2), juce::String ("a"));
            rig.proc.removePadSound (2);
            pumpMessages (50);
            const auto slice = rig.proc.getPlayedSound (2);
            expect (slice != nullptr && slice != played);
            const auto region = rig.proc.getPadRegion (2);
            const int from = (int) (0.4 * rig.proc.getSample()->buffer.getNumSamples());
            expect (region.sampleIndex + region.lengthInSamples > from, "without it, a slice of what is chosen now: " + juce::String (region.sampleIndex) + " + " + juce::String (region.lengthInSamples) + ", chosen from " + juce::String (from));
        }
    }

private:
    static constexpr int parametersIn080 = 427;
};

static InterruptedTests interruptedTests;
