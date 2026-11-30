#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

int main (int argc, char* argv[])
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::ArgumentList args (argc, argv);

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
        rig.set ("distortionEnable", 1.0f);
        rig.set ("distortionDrive", 0.35f);
        rig.set ("distortionOutput", 0.6f);
        rig.set ("selectionEnd", 0.9f);
        rig.proc.setSequencerBpm (133.0);
        juce::MemoryBlock state;
        rig.proc.getStateInformation (state);
        return juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").replaceWithData (state.getData(), state.getSize()) ? 0 : 1;
    }

    if (args.containsOption ("--cpu"))
    {
        // Every pad hit four times a second for 20 seconds, as a share of one core
        gdtest::Rig rig (48000.0, 512);
        rig.load (gdtest::hitLoop (24, 0.4, 48000.0, 0.05, 2), 48000.0);
        for (int p = 0; p < 16; ++p)
            rig.set ("decay" + juce::String (p), 0.5f);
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
                rig.proc.setSequencerStep (p, s, step);
            }
        for (auto size : { juce::Point<int> (1000, 700), juce::Point<int> (600, 420) })
        {
            std::unique_ptr<juce::AudioProcessorEditor> base (rig.proc.createEditor());
            auto* editor = dynamic_cast<GranularDrumsEditor*> (base.get());
            editor->setSize (size.x, size.y);
            for (int tab = 0; tab < 3; ++tab)
            {
                editor->setTabActive ((GranularDrumsEditor::Tab) tab);
                gdtest::pumpMessages (100);
                if (tab == 1)
                    for (auto* child : editor->getChildren())
                        if (auto* grid = dynamic_cast<SequencerGridComponent*> (child))
                            grid->setEditMode ((SequencerGridComponent::EditMode) sequencerMode);
                auto image = editor->createComponentSnapshot (editor->getLocalBounds());
                auto file = juce::File (args.getValueForOption ("--screenshots"))
                                .getChildFile ("ui-" + juce::String (size.x) + "-" + juce::String (tab) + ".png");
                file.deleteFile();
                juce::FileOutputStream out (file);
                juce::PNGImageFormat().writeImageToStream (image, out);
            }
        }
        return 0;
    }

    juce::Random::getSystemRandom().setSeed (1);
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
