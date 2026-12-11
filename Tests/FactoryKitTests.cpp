#include "TestHelpers.h"

using namespace gdtest;

class FactoryKitTests : public juce::UnitTest
{
public:
    FactoryKitTests() : UnitTest ("Factory kits") {}

    static double centroid (const Buffer& hit, double sampleRate)
    {
        return hit.getNumSamples() > 0 ? Spectrum (hit, 0, 12, sampleRate).centroid() : 0.0;
    }

    void runTest() override
    {
        const auto kits = kitsAfterInit();
        const auto sounds = GranularDrumsProcessor::getFactorySounds();
        const juce::StringArray names { "Boom Bap", "Four on the Floor", "Trap Glass", "Junkyard", "Found Objects", "Perc Ritual", "Tape Haze", "Noise Forge" };

        beginTest ("The factory kits come first, in order, by name");
        expectEquals (GranularDrumsProcessor::getNumFactoryKits(), names.size());
        for (int i = 0; i < names.size() && i < (int) kits.size(); ++i)
        {
            expectEquals (kits[(size_t) i].name, names[i]);
            expectEquals (kits[(size_t) i].factoryIndex, i);
        }

        beginTest ("Init is first: no sound, every control at its default, no steps; Undo brings the pattern back");
        {
            const auto all = GranularDrumsProcessor::getKits();
            expect (all.front().isInit() && all.front().name == "Init");
            Rig rig (48000.0, 512);
            expect (rig.proc.loadKit (kits[2], true).isEmpty());
            pumpMessages (3000);
            expect (rig.proc.getSample() != nullptr);
            rig.proc.setOwnClock (true);
            expect (rig.proc.loadKit (all.front()).isEmpty());
            pumpMessages (500);
            expect (rig.proc.getSample() == nullptr, "no sound");
            expectEquals (rig.proc.getKitName(), juce::String ("Init"));
            expect (rig.proc.isOwnClock(), "the clock choice stays");
            int steps = 0;
            for (int pad = 0; pad < numPads; ++pad)
                for (int step = 0; step < numSteps; ++step)
                    steps += rig.proc.getSequencerStep (pad, step).on ? 1 : 0;
            expectEquals (steps, 0);
            GranularDrumsProcessor fresh;
            for (auto* param : rig.proc.getParameters())
                if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (param))
                    if (auto* f = fresh.getParameters()[param->getParameterIndex()])
                        expectWithinAbsoluteError (p->getValue(), f->getValue(), 1.0e-6f, p->getName (40) + " is at its default");
            rig.proc.undo();
            int back = 0;
            for (int pad = 0; pad < numPads; ++pad)
                for (int step = 0; step < numSteps; ++step)
                    back += rig.proc.getSequencerStep (pad, step).on ? 1 : 0;
            expect (back > 0, "Undo brings the pattern back");
        }

        beginTest ("Each loads, plays its pattern within bounds, and has its kicks darker than its hats");
        for (int i = 0; i < GranularDrumsProcessor::getNumFactoryKits(); ++i)
        {
            const auto& kit = kits[(size_t) i];
            Rig rig (48000.0, 512);
            rig.proc.setMasterBypassForTests (false); // as the plug-in plays: Mackity is always on
            rig.proc.getAPVTS().state.setProperty ("winWidth", 1300, nullptr);
            const auto start = juce::Time::getMillisecondCounterHiRes();
            expectEquals (rig.proc.loadKit (kit, true), juce::String(), kit.name);
            expect (juce::Time::getMillisecondCounterHiRes() - start < 2000.0, kit.name + " loads quickly");
            const auto sample = rig.proc.getSample();
            expect (sample != nullptr && sounds.contains (sample->name), kit.name);
            if (sample == nullptr)
                continue;
            expectEquals (rig.proc.getKitName(), kit.name);
            expectEquals ((int) rig.proc.getAPVTS().state.getProperty ("winWidth"), 1300);
            expect (! rig.proc.isSequencerPlaying());

            int steps = 0;
            for (const auto& row : rig.proc.getPattern())
                for (const auto& step : row)
                    steps += step.on ? 1 : 0;
            expect (steps >= 16, kit.name + " has a pattern");

            for (int pad = 0; pad < numPads; ++pad)
                expect (rig.proc.getPadRegion (pad).lengthInSamples > 0, kit.name + " pad " + juce::String (pad + 1));

            rig.proc.setSequencerPlaying (true);
            const int twoBars = juce::roundToInt (8 * 60.0 / rig.proc.getSequencerBpm() * 48000.0);
            const auto bars = rig.render (twoBars);
            expect (bars.getRMSLevel (0, 0, twoBars) > juce::Decibels::decibelsToGain (-26.0f), kit.name + " isn't quiet");
            expect (bars.getMagnitude (0, twoBars) < juce::Decibels::decibelsToGain (-0.5f), kit.name + " doesn't clip");

            rig.proc.setSequencerPlaying (false);
            const double kick = centroid (rig.proc.renderPad (0), 48000.0), hat = centroid (rig.proc.renderPad (8), 48000.0);
            expect (kick < hat, kit.name + ": kick " + juce::String (kick, 0) + " Hz, hat " + juce::String (hat, 0) + " Hz");
        }

        beginTest ("A session with a factory kit carries its sound and its name");
        {
            Rig rig (48000.0, 512);
            expect (rig.proc.loadKit (kits[2], true).isEmpty());
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            expect (state.getSize() > 100000);

            Rig other (48000.0, 512);
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (other.proc.getKitName(), names[2]);
            expectEquals (other.proc.getKitSource(), kits[2].source());
            expect (other.proc.getPattern() == rig.proc.getPattern());
            const auto a = rig.proc.renderPad (4), b = other.proc.renderPad (4);
            expect (a.getNumSamples() == b.getNumSamples() && a.getNumSamples() > 0);
            float worst = 0.0f;
            for (int s = 0; s < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++s)
                worst = juce::jmax (worst, std::abs (a.getSample (0, s) - b.getSample (0, s)));
            expect (worst < 1.0e-6f);
        }

        beginTest ("A new sound isn't the kit any more; saving names the kit after its file");
        {
            Rig rig (48000.0, 512);
            expect (rig.proc.loadKit (kits[0]).isEmpty());
            const auto file = tempDir().getChildFile ("My Kit.gdkit");
            file.deleteFile();
            expectEquals (rig.proc.saveKit (file), juce::String());
            expectEquals (rig.proc.getKitName(), juce::String ("My Kit"));
            expectEquals (rig.proc.getKitSource(), file.getFullPathName());
            expect (file.getSize() > 100000, "a user kit carries its sound");

            Rig other (48000.0, 512);
            expectEquals (other.proc.loadKit (file, true), juce::String());
            expectEquals (other.proc.getKitName(), juce::String ("My Kit"));
            expect (other.proc.getPattern() == rig.proc.getPattern());

            other.proc.loadFactorySound (5);
            for (int i = 0; i < 10000 && other.proc.isAnalyzing(); ++i)
                pumpMessages (2);
            pumpMessages (20);
            expectEquals (other.proc.getKitName(), juce::String());
            expectEquals (other.proc.getKitSource(), juce::String());
        }

        beginTest ("Only a factory sound can be referred to");
        {
            Rig rig (48000.0, 512);
            expect (rig.load (hitLoop (8, 0.3, 44100.0), 44100.0));
            const auto file = tempDir().getChildFile ("ref.gdkit");
            file.deleteFile();
            expect (rig.proc.saveKit (file, true).isNotEmpty() && ! file.existsAsFile());
        }

        beginTest ("The user kits folder is where the issue says");
       #if JUCE_MAC
        expect (GranularDrumsProcessor::getUserKitFolder().getFullPathName().endsWith ("Library/Application Support/SpaceKidLabs/Granular Drums/Kits"));
       #endif
    }
};

static FactoryKitTests factoryKitTests;
