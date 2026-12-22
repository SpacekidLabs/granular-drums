#include "TestHelpers.h"

using namespace gdtest;

// The same beat with every sound, as WAVs, for ear tests:
// --render-beat=<folder> [--source] [--sounds="Water 1;Synth 49"]
int renderBeats (const juce::ArgumentList& args)
{
    const auto folder = juce::File::getCurrentWorkingDirectory().getChildFile (args.getValueForOption ("--render-beat"));
    folder.createDirectory();
    const auto factory = GranularDrumsProcessor::getFactorySounds();
    auto sounds = juce::StringArray::fromTokens (args.getValueForOption ("--sounds"), ";", "");
    if (sounds.isEmpty())
        sounds = factory;

    // Kick, snare, both hats, toms and percussion
    const juce::String rows[numPads] = { "X.....x...x.....", "", "", "...........o....", "....X.......X...", "", ".......g.g.....o", "",
                                         "x.o.x.o.x.o.x.o.", "", "", "..............x.", "...x.........x..", "......o.........", "..o....x..o.....", ".........o.....o" };
    for (const auto& sound : sounds)
    {
        Rig rig (48000.0, 512);
        rig.proc.setMasterBypassForTests (false);
        rig.proc.loadFactorySound (factory.indexOf (sound));
        for (int i = 0; i < 20000 && rig.proc.isAnalyzing(); ++i)
            pumpMessages (2);
        pumpMessages (20);
        if (rig.proc.getSample() == nullptr || rig.proc.getSample()->name != sound)
        {
            std::cerr << "can't load " << sound << std::endl;
            return 1;
        }
        rig.set ("character", args.containsOption ("--source") ? 1.0f : 0.0f);
        for (int p = 0; p < numPads; ++p)
            for (int s = 0; s < numSteps; ++s)
            {
                const auto c = rows[p].isEmpty() ? '.' : (char) rows[p][s];
                Step step;
                step.on = c != '.';
                step.velocity = c == 'X' ? 127 : c == 'o' ? 72 : c == 'g' ? 45 : 104;
                rig.proc.setSequencerStep (p, s, step);
            }
        rig.proc.setSequencerBpm (100.0);
        rig.proc.setSequencerPlaying (true);
        const auto out = rig.render (juce::roundToInt (2 * 2.4 * 48000)); // two bars
        const auto file = folder.getChildFile (sound + ".wav");
        file.deleteFile();
        writeWav (sound + ".wav", out, 48000.0, 32).moveFileTo (file);
    }
    return 0;
}
