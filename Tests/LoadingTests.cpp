#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

class LoadingTests : public juce::UnitTest
{
public:
    LoadingTests() : UnitTest ("Loading") {}

    static void waitForAnalysis (GranularDrumsProcessor& proc)
    {
        for (int i = 0; i < 4000 && proc.isAnalyzing(); ++i)
            pumpMessages (2);
    }

    void runTest() override
    {
        juce::Array<juce::File> files;
        for (int i = 0; i < 6; ++i)
            files.add (writeWav ("stress" + juce::String (i) + ".wav", hitLoop (8, 0.2 + 0.05 * i, 44100.0), 44100.0));
        const auto bad = tempDir().getChildFile ("bad.wav");
        bad.replaceWithText ("this is not audio");

        beginTest ("Files dropped one after another end with the last one");
        {
            auto proc = std::make_unique<GranularDrumsProcessor>();
            proc->setPlayConfigDetails (0, 2, 48000.0, 256);
            proc->prepareToPlay (48000.0, 256);
            std::unique_ptr<juce::AudioProcessorEditor> editor (proc->createEditor());

            // The audio thread plays every pad while files come and go
            std::atomic<bool> stop { false };
            std::atomic<int> blocks { 0 };
            std::thread audio ([&]
            {
                Buffer block (2, 256);
                while (! stop)
                {
                    juce::MidiBuffer midi;
                    midi.addEvent (juce::MidiMessage::noteOn (1, 36 + blocks % 16, 0.8f), 10);
                    proc->processBlock (block, midi);
                    ++blocks;
                }
            });

            juce::Random r (11);
            for (int round = 0; round < 30; ++round)
            {
                for (int k = 0; k < 1 + r.nextInt (5); ++k)
                {
                    proc->startAnalysis (r.nextInt (8) == 0 ? bad : files[r.nextInt (files.size())]);
                    if (r.nextBool())
                        pumpMessages (r.nextInt (8));
                }
                const auto last = files[r.nextInt (files.size())];
                proc->startAnalysis (last);
                juce::Image shot = editor->createComponentSnapshot (editor->getLocalBounds());
                proc->setSequencerStep (r.nextInt (16), r.nextInt (16), { r.nextBool() });
                if (round % 5 == 0)
                    proc->randomizeAllPads();
                if (round % 7 == 0)
                {
                    juce::MemoryBlock state;
                    proc->getStateInformation (state);
                }
                waitForAnalysis (*proc);
                expect (proc->getSample() != nullptr && proc->getSample()->name == last.getFileName());
                pumpMessages (40);
            }
            stop = true;
            audio.join();
            expect (blocks > 100);
        }

        beginTest ("Closing during analysis is safe");
        for (int i = 0; i < 40; ++i)
        {
            auto proc = std::make_unique<GranularDrumsProcessor>();
            std::unique_ptr<juce::AudioProcessorEditor> editor (i % 2 ? proc->createEditor() : nullptr);
            proc->startAnalysis (files[i % files.size()]);
            pumpMessages (i % 12);
            editor.reset();
            proc.reset();
            pumpMessages (3);
        }

        beginTest ("A session loaded while a file is analysed wins");
        {
            GranularDrumsProcessor proc;
            juce::MemoryBlock state;
            expect (juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").loadFileAsData (state));
            proc.startAnalysis (files[0]);
            proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (! proc.isAnalyzing());
            pumpMessages (200);
            expectEquals (proc.getSample()->buffer.getNumSamples(), 68355);
        }

        beginTest ("A bad, empty or too long file gives a message and keeps the kit");
        {
            Rig rig;
            expect (rig.load (files[0]));
            const auto kept = rig.proc.getSample();

            auto failsWith = [&] (const juce::File& file, const juce::String& text)
            {
                expect (! rig.load (file));
                logMessage (rig.proc.getLoadError());
                expect (rig.proc.getLoadError().contains (text));
                expect (rig.proc.getSample() == kept);
            };
            failsWith (bad, "Can't read");
            failsWith (tempDir().getChildFile ("missing.wav"), "Can't read");
            failsWith (writeWav ("empty.wav", Buffer (1, 0), 44100.0), "empty");
            failsWith (writeWav ("long.wav", Buffer (1, 8000 * 601), 8000.0, 16), "too long");
            expect (rig.load (files[1]));
        }
    }
};

static LoadingTests loadingTests;
