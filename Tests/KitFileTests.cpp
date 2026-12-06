#include "TestHelpers.h"

using namespace gdtest;

class KitFileTests : public juce::UnitTest
{
public:
    KitFileTests() : UnitTest ("Kit files") {}

    void runTest() override
    {
        const auto file = tempDir().getChildFile ("test.gdkit");
        file.deleteFile();
        const double sr = 48000.0;

        beginTest ("A kit opens in a fresh instance and sounds the same");
        Rig rig (sr, 512);
        expect (rig.proc.saveKit (file).isNotEmpty() && ! file.existsAsFile());
        const auto wav = writeWav ("kit source.wav", hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0, 24);
        expect (rig.load (wav));
        rig.proc.randomizeAllPads();
        rig.proc.randomizePattern();
        auto step = rig.proc.getSequencerStep (3, 5);
        step = { true, 77, 50, 3 };
        step.locks[StepLock::pitch] = 7.0f;
        rig.proc.setSequencerStep (3, 5, step);
        rig.proc.setSequencerBpm (97.0);
        rig.set ("drive3", 0.6f);
        rig.set ("variation", 0.0f);
        rig.set ("selectionEnd", 0.8f);
        rig.proc.getAPVTS().state.setProperty ("winWidth", 1234, nullptr);
        expectEquals (rig.proc.saveKit (file), juce::String());
        const auto source = rig.proc.getSample();
        wav.deleteFile();

        juce::MemoryBlock contents;
        file.loadFileAsData (contents);
        auto contains = [&contents] (const char* text)
        {
            const auto* start = static_cast<const char*> (contents.getData());
            return std::search (start, start + contents.getSize(), text, text + std::strlen (text)) != start + contents.getSize();
        };
        expect (! contains (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName().toRawUTF8()));
        expect (! contains (tempDir().getFullPathName().toRawUTF8()));
        expect (! contains ("winWidth") && ! contains ("playState"));

        {
            Rig other (sr, 512);
            other.proc.getAPVTS().state.setProperty ("winWidth", 800, nullptr);
            other.proc.setSequencerPlaying (true);
            expectEquals (other.proc.loadKit (file, true), juce::String());
            expect (other.proc.getPattern() == rig.proc.getPattern());
            expectEquals (other.proc.getSequencerBpm(), 97.0);
            expect (other.proc.isSequencerPlaying());
            expectEquals ((int) other.proc.getAPVTS().state.getProperty ("winWidth"), 800);
            expectEquals (other.proc.getSample()->name, source->name);
            for (auto* p : rig.proc.getParameters())
                if (auto* a = dynamic_cast<juce::RangedAudioParameter*> (p))
                    expectWithinAbsoluteError (other.get (a->getParameterID()), rig.get (a->getParameterID()), 1.0e-4f);
            for (int ch = 0; ch < 2; ++ch)
                expect (std::memcmp (other.proc.getSample()->buffer.getReadPointer (ch), source->buffer.getReadPointer (ch), sizeof (float) * (size_t) source->buffer.getNumSamples()) == 0);

            other.proc.setSequencerPlaying (false);
            for (int pad = 0; pad < numPads; ++pad)
            {
                other.proc.prepareToPlay (sr, 512);
                rig.proc.prepareToPlay (sr, 512);
                const auto a = rig.render (24000, { Rig::on (pad) }), b = other.render (24000, { Rig::on (pad) });
                float worst = 0.0f;
                for (int i = 0; i < 24000; ++i)
                    worst = juce::jmax (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));
                expect (worst < 1.0e-6f && a.getMagnitude (0, 24000) > 1.0e-4f, "pad " + juce::String (pad + 1));
            }
        }

        beginTest ("A bad file says so and changes nothing");
        {
            juce::MemoryBlock flipped (contents), shorter (contents);
            static_cast<char*> (flipped.getData())[contents.getSize() / 2] ^= 1;
            shorter.setSize (contents.getSize() / 2);
            juce::MemoryBlock text ("not a kit", 9), empty;
            const auto before = rig.proc.getPattern();
            for (auto* bad : { &flipped, &shorter, &text, &empty })
            {
                const auto badFile = tempDir().getChildFile ("bad.gdkit");
                badFile.replaceWithData (bad->getData(), bad->getSize());
                expect (rig.proc.loadKit (badFile).isNotEmpty());
            }
            expect (rig.proc.loadKit (tempDir().getChildFile ("missing.gdkit")).isNotEmpty());
            expect (rig.proc.getSample() == source && rig.proc.getPattern() == before);
            expect (rig.proc.saveKit (juce::File ("/nowhere/at/all.gdkit")).isNotEmpty());
        }
    }
};

static KitFileTests kitFileTests;
