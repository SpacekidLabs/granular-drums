#include "TestHelpers.h"

using namespace gdtest;

class FactorySoundTests : public juce::UnitTest
{
public:
    FactorySoundTests() : UnitTest ("Factory sounds") {}

    static void wait (GranularDrumsProcessor& proc)
    {
        for (int i = 0; i < 10000 && proc.isAnalyzing(); ++i)
            pumpMessages (2);
    }

    void runTest() override
    {
        const auto names = GranularDrumsProcessor::getFactorySounds();
        beginTest ("Every sound loads and gives all pads a hit");
        expectEquals (names.size(), 40);
        expectEquals (names[0], juce::String ("Drum Loop 2"));
        for (int i = 0; i < names.size(); ++i)
        {
            GranularDrumsProcessor proc;
            proc.setPlayConfigDetails (0, 2, 48000.0, 256);
            proc.prepareToPlay (48000.0, 256);
            proc.loadFactorySound (i);
            wait (proc);
            auto sample = proc.getSample();
            expect (sample != nullptr, names[i]);
            if (sample == nullptr)
                continue;
            expectEquals (sample->name, names[i]);
            for (int pad = 0; pad < numPads; ++pad)
            {
                const auto hit = proc.renderPad (pad);
                expect (hit.getNumSamples() > 0 && hit.getMagnitude (0, hit.getNumSamples()) > 0.01f, names[i] + " pad " + juce::String (pad + 1));
            }
        }

        beginTest ("A new instance opens empty, so you see where to drop a sound; a restored one keeps its sound");
        {
            GranularDrumsProcessor proc;
            juce::MemoryBlock empty;
            proc.getStateInformation (empty);
            std::unique_ptr<juce::AudioProcessorEditor> editor (proc.createEditor());
            wait (proc);
            expect (proc.getSample() == nullptr);

            proc.loadFactorySound (0);
            wait (proc);
            expect (proc.getSample() != nullptr && proc.getSample()->name == names[0]);
            juce::MemoryBlock withSound;
            proc.getStateInformation (withSound);
            GranularDrumsProcessor reopened;
            reopened.setStateInformation (withSound.getData(), (int) withSound.getSize());
            std::unique_ptr<juce::AudioProcessorEditor> third (reopened.createEditor());
            wait (reopened);
            expect (reopened.getSample() != nullptr && reopened.getSample()->name == names[0]);

            GranularDrumsProcessor restored;
            restored.setStateInformation (empty.getData(), (int) empty.getSize());
            std::unique_ptr<juce::AudioProcessorEditor> second (restored.createEditor());
            wait (restored);
            expect (restored.getSample() == nullptr);
        }
    }
};

static FactorySoundTests factorySoundTests;
