#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

class EditorTests : public juce::UnitTest
{
public:
    EditorTests() : UnitTest ("Editor") {}

    static juce::MouseEvent click (juce::Component& c, juce::Point<float> p)
    {
        const auto now = juce::Time::getCurrentTime();
        return { juce::Desktop::getInstance().getMainMouseSource(), p, juce::ModifierKeys::leftButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, p, now, 1, false };
    }

    template <typename T>
    static void collect (juce::Component& parent, juce::Array<T*>& found)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* t = dynamic_cast<T*> (child))
                found.add (t);
            collect (*child, found);
        }
    }

    static ValueSlider* sliderFor (juce::Component& parent, const juce::String& id)
    {
        juce::Array<ValueSlider*> all;
        collect (parent, all);
        for (auto* s : all)
            if (s->getParameter() == id)
                return s;
        return nullptr;
    }

    static juce::Slider& inner (ValueSlider& s)
    {
        juce::Array<juce::Slider*> found;
        collect (s, found);
        return *found[0];
    }

    void runTest() override
    {
        beginTest ("One row edits the selected pad");
        {
            Rig rig;
            SequencerGridComponent grid (rig.proc);
            grid.setSize (1072, 132);
            grid.setSelectedPad (5);
            grid.mouseDown (click (grid, grid.getCellBounds (0, 15).getCentre().toFloat()));
            expect (rig.proc.getSequencerStep (5, 15).on);
            for (int p = 0; p < numPads; ++p)
                expect (p == 5 || ! rig.proc.getSequencerStep (p, 15).on);
        }

        beginTest ("Random's right-click opens its menu and changes nothing; the menu decides about the pattern");
        {
            Rig rig;
            std::unique_ptr<juce::AudioProcessorEditor> made (rig.proc.createEditor());
            auto& editor = *dynamic_cast<GranularDrumsEditor*> (made.get());
            juce::Array<juce::TextButton*> buttons;
            collect (editor, buttons);
            juce::TextButton* dice = nullptr;
            for (auto* b : buttons)
                if (b->getButtonText() == "Random")
                    dice = b;
            expect (dice != nullptr);
            if (dice == nullptr)
                return;
            int clicks = 0;
            dice->onClick = [&clicks] { ++clicks; };
            const auto now = juce::Time::getCurrentTime();
            const juce::MouseEvent right { juce::Desktop::getInstance().getMainMouseSource(), { 5.0f, 5.0f }, juce::ModifierKeys::rightButtonModifier, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, dice, dice, now, { 5.0f, 5.0f }, now, 1, false };
            dynamic_cast<juce::Component*> (dice)->mouseDown (right);
            dynamic_cast<juce::Component*> (dice)->mouseUp (right);
            juce::PopupMenu::dismissAllActiveMenus();
            pumpMessages (100);
            expectEquals (clicks, 0);
            editor.setPatternRandomToo (false);
            expect (! editor.isPatternRandomToo() && dice->getTooltip().contains ("the pattern stays"));
            editor.setPatternRandomToo (true);
            expect (editor.isPatternRandomToo() && dice->getTooltip().contains ("a new pattern"));
        }

        beginTest ("Every step can be hit, in one row and in sixteen");
        {
            Rig rig;
            SequencerGridComponent grid (rig.proc);
            for (bool all : { false, true })
            {
                grid.setAllPads (all);
                grid.setSize (1072, all ? 496 : 132);
                rig.proc.clearPattern();
                for (int row = 0; row < (all ? numPads : 1); ++row)
                    for (int s = 0; s < numSteps; ++s)
                        for (auto p : { grid.getCellBounds (row, s).getTopLeft(), grid.getCellBounds (row, s).getBottomRight() - juce::Point<int> (1, 1) })
                        {
                            rig.proc.clearPattern();
                            grid.mouseDown (click (grid, p.toFloat()));
                            expect (rig.proc.getSequencerStep (row, s).on, juce::String (row) + " " + juce::String (s));
                        }
            }
        }

        beginTest ("The panel shows every setting of a pad, for each pad");
        {
            Rig rig;
            PadPanel panel (rig.proc);
            panel.setSize (662, 354);
            for (auto* id : { "pitch", "attack", "hold", "decay", "body", "level", "pan", "cutoff", "resonance", "drive", "grainSize", "grainSpray", "grainDensity", "grainReverse" })
            {
                auto* s = sliderFor (panel, id);
                expect (s != nullptr && ! s->getBounds().isEmpty() && panel.getLocalBounds().contains (s->getBounds()), id);
                if (s == nullptr)
                    continue;
                const auto before = rig.get (id + juce::String (3));
                panel.showPad (9);
                auto& slider = inner (*s);
                const double target = slider.proportionOfLengthToValue (0.8);
                slider.setValue (target, juce::sendNotificationSync);
                expectWithinAbsoluteError ((double) rig.get (id + juce::String (9)), target, juce::jmax (0.11, std::abs (target) * 0.01), id);
                expectEquals (rig.get (id + juce::String (3)), before);
            }
        }

        beginTest ("Locking writes the step, not the pad, and only what a step can lock");
        {
            Rig rig;
            PadPanel panel (rig.proc);
            panel.setSize (662, 354);
            rig.proc.setSequencerStep (6, 2, { true });
            const float before = rig.get ("grainSize6");
            panel.showPad (6, 2);
            inner (*sliderFor (panel, "grainSize")).setValue (77.0, juce::sendNotificationSync);
            expectWithinAbsoluteError (rig.proc.getSequencerStep (6, 2).locks[StepLock::grainSize], 77.0f, 0.1f);
            expectEquals (rig.get ("grainSize6"), before);
            expect (! rig.proc.getSequencerStep (6, 2).locks.isLocked (StepLock::pitch), "showing a step locks nothing");
            expect (inner (*sliderFor (panel, "cutoff")).isEnabled(), "every knob can be locked (#41)");
            expect (inner (*sliderFor (panel, "pitch")).isEnabled());

            // Back to the pad: its own value is shown and edited again
            panel.showPad (6);
            expectWithinAbsoluteError (inner (*sliderFor (panel, "grainSize")).getValue(), (double) before, 0.1);
            inner (*sliderFor (panel, "grainSize")).setValue (20.0, juce::sendNotificationSync);
            expectWithinAbsoluteError (rig.get ("grainSize6"), 20.0f, 0.1f);
            expectWithinAbsoluteError (rig.proc.getSequencerStep (6, 2).locks[StepLock::grainSize], 77.0f, 0.1f);
        }

        beginTest ("Opening the editor and looking around changes nothing");
        {
            Rig rig;
            rig.load (hitLoop (24, 0.5, 48000.0), 48000.0);
            rig.proc.randomizePattern();
            juce::MemoryBlock before, after;
            rig.proc.getStateInformation (before);
            {
                std::unique_ptr<juce::AudioProcessorEditor> base (rig.proc.createEditor());
                auto& editor = dynamic_cast<GranularDrumsEditor&> (*base);
                for (int mode = 0; mode < 5; ++mode)
                    for (bool all : { false, true })
                    {
                        editor.getSequencer().setEditMode ((SequencerGridComponent::EditMode) mode);
                        editor.getSequencer().setAllPads (all);
                        for (int pad = 0; pad < numPads; ++pad)
                            editor.selectPad (pad);
                        pumpMessages (40);
                    }
            }
            rig.proc.getStateInformation (after);
            expect (before == after);
        }

        beginTest ("A kit loads when it's dropped, not when it's dragged over");
        {
            Rig rig;
            rig.load (hitLoop (24, 0.5, 48000.0), 48000.0);
            const auto file = juce::File::createTempFile (GranularDrumsProcessor::kitExtension);
            expect (rig.proc.saveKit (file).isEmpty());
            std::unique_ptr<juce::AudioProcessorEditor> base (rig.proc.createEditor());
            auto& editor = dynamic_cast<GranularDrumsEditor&> (*base);
            rig.set ("pitch0", 7.0f);
            editor.fileDragEnter ({ file.getFullPathName() }, 10, 10);
            pumpMessages (40);
            expectWithinAbsoluteError (rig.get ("pitch0"), 7.0f, 0.01f);
            editor.filesDropped ({ file.getFullPathName() }, 10, 10);
            pumpMessages (40);
            expectWithinAbsoluteError (rig.get ("pitch0"), 0.0f, 0.01f);
            file.deleteFile();
        }

        beginTest ("A new window opens at the size you last used; a session at its own");
        {
            const auto file = GranularDrumsEditor::windowSizeFile();
            const bool had = file.existsAsFile();
            const auto before = file.loadFileAsString();
            file.getParentDirectory().createDirectory();
            file.replaceWithText ("1320");
            {
                Rig rig (48000.0, 512);
                std::unique_ptr<juce::AudioProcessorEditor> editor (rig.proc.createEditor());
                expectEquals (editor->getWidth(), 1320);
            }
            {
                Rig rig (48000.0, 512);
                rig.proc.getAPVTS().state.setProperty ("winWidth", 990, nullptr);
                std::unique_ptr<juce::AudioProcessorEditor> editor (rig.proc.createEditor());
                expectEquals (editor->getWidth(), 990);
            }
            if (had)
                file.replaceWithText (before);
            else
                file.deleteFile();
        }
    }
};

static EditorTests editorTests;
