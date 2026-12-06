#include "FactoryKitRecipes.h"
#include "TestHelpers.h"

// The factory kits, each made from one factory sound. Run GranularDrumsTests --make-factory-kits Kits
// to write them, then --render-kits <folder> to hear them.

namespace
{
using namespace gdtest;

struct Recipe
{
    const char* file;  // in Kits/, the number orders them
    const char* sound; // a factory sound
    double bpm;
    float selectionStart, selectionEnd;
    // One row per pad, 16 steps: . off, X accent, x hit, o soft, g ghost, 2 3 4 ratchets, ? half the time, % a quarter of the time
    // Pads 1-4 are kicks, 5-8 snares, 9-12 hats (9 and 10 short, 12 open), 13-16 toms and percussion.
    std::array<const char*, numPads> rows;
    std::vector<std::pair<const char*, float>> settings;
};

const std::vector<Recipe>& recipes()
{
    static const std::vector<Recipe> all {
        { "01 Boom Bap.gdkit", "Drum Loop 2", 88.0, 0.0f, 1.0f,
          { "X.........x.....", "......o......o..", "", "",
            "....X.......X...", ".......g.g....o.", "", "",
            "x.o.x.o.x.o.x.o.", "", "", "..............?.",
            "", "", "...........o....", "" },
          { { "variation", 0.35f }, { "distortionDrive", 0.25f } } },

        { "02 Four on the Floor.gdkit", "Drum Loop 3", 124.0, 0.0f, 1.0f,
          { "X...X...X...X...", "", "", "",
            "....x.......x...", "", "....o.......o..g", "",
            "o.o.o.o.o.o.o.o.", "", "", "..X...X...X...X.",
            "......x.......?.", "", "", "...?.......?...." },
          { { "variation", 0.3f } } },

        { "03 Trap Glass.gdkit", "Trap Loop 2", 140.0, 0.0f, 1.0f,
          { "X......x..x.....", "...........?....", "", "",
            "........X.......", "", "", "",
            "x.x.x.x2x.x.3.x.", "", "......?.........", "",
            "", "", "..............o.", "" },
          { { "pitch0", -5.0f }, { "decay0", 0.45f } } },

        { "04 Junkyard.gdkit", "Junk 17", 100.0, 0.0f, 1.0f,
          { "X..x......X.?...", "", "", "",
            "....X.......X...", "..g....o.g....g.", "", "",
            "x.o.xo.ox.o.xo.o", "", "....?.......?...", "",
            ".......x......x.", ".x.........x....", "", "...o.....o......" },
          { { "distortionDrive", 0.4f }, { "variation", 0.5f } } },

        { "05 Found Objects.gdkit", "Object 1", 96.0, 0.0f, 1.0f,
          { "X.....x...x.....", "", "", "",
            "....x.......x...", "", "", "",
            "o.o.o.o.o.o.o.o.", "", "", "",
            "..x......x......", ".....o.....o..x.", "x..o..x..o..x...", "...........?..?." },
          { { "variation", 0.6f } } },

        { "06 Perc Ritual.gdkit", "Perc Loop 2", 112.0, 0.0f, 1.0f,
          { "X.....x...X.....", "", "", "",
            "....x.......x...", "", "", "",
            "x.x.x.x.x.x.x.x.", ".?.?.?.?.?.?.?.?", "", "",
            "x..o..x..o..x.o.", "..x..x....x..x..", "o.oo.o.oo.o.o.oo", "....x.......x.?." },
          { { "variation", 0.45f } } },

        { "07 Tape Haze.gdkit", "Tape Melodic Loop 1", 82.0, 0.0f, 1.0f,
          { "X......x..X.....", "", "", "",
            "....X.......X...", "...........g...o", "", "",
            "x.o.x.o.x.o.x.oo", "", "", "",
            "......x.........", "", "..o.......o.....", "x..............." },
          { { "directToGrains", 0.7f }, { "globalDecay", 2.5f }, { "variation", 0.6f } } },

        { "08 Noise Forge.gdkit", "Noise Forge 1", 132.0, 0.0f, 1.0f,
          { "X...X...X..xX...", "..?.......?.....", "", "",
            "....X.......X...", "", "", "...x..2....x..x.",
            "x.x.x.x.x.x.x.x3", "", "", "..o...o...o...o.",
            "...........x.x..", "", "", "x......x......2." },
          { { "distortionDrive", 0.6f }, { "distortionOutput", 0.6f } } },
    };
    return all;
}

Pattern patternFrom (const Recipe& recipe)
{
    Pattern pattern {};
    for (int pad = 0; pad < numPads; ++pad)
    {
        const juce::String row (recipe.rows[(size_t) pad]);
        jassert (row.isEmpty() || row.length() == numSteps);
        for (int i = 0; i < juce::jmin (numSteps, row.length()); ++i)
        {
            auto& step = pattern[(size_t) pad][(size_t) i];
            const auto c = row[i];
            step.on = c != '.';
            step.velocity = c == 'X' ? 127 : c == 'o' ? 72 : c == 'g' ? 45 : 104;
            step.chance = c == '?' ? 50 : c == '%' ? 25 : 100;
            step.ratchet = c >= '2' && c <= '4' ? c - '0' : 1;
        }
    }
    return pattern;
}

// Where in the spectrum a region sits, from its first 40 ms
double brightness (const SampleData& sample, const RegionMarker& region)
{
    const int length = juce::jmin (region.lengthInSamples, juce::roundToInt (0.04 * sample.sampleRate), 2048);
    if (length < 64)
        return 0.0;
    Buffer mono (1, 2048);
    mono.clear();
    for (int ch = 0; ch < sample.buffer.getNumChannels(); ++ch)
        mono.addFrom (0, 0, sample.buffer, ch, region.sampleIndex, length);
    return Spectrum (mono, 0, 11, sample.sampleRate).centroid();
}

// The darkest regions go to the kicks, the brightest to the hats, the next brightest to the snares, the rest to the toms
void givePadsTheirRegions (GranularDrumsProcessor& proc)
{
    const auto sample = proc.getSample();
    auto& state = proc.getAPVTS();
    const auto total = (float) sample->buffer.getNumSamples();
    const int start = juce::roundToInt (state.getRawParameterValue ("selectionStart")->load() * total);
    const int end = juce::roundToInt (state.getRawParameterValue ("selectionEnd")->load() * total);

    std::vector<std::pair<double, RegionMarker>> regions;
    for (const auto& marker : sample->markers)
        if (marker.sampleIndex < end && marker.sampleIndex + marker.lengthInSamples > start)
            regions.push_back ({ brightness (*sample, marker), marker });
    if (regions.empty())
        return;
    std::sort (regions.begin(), regions.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });

    const int n = (int) regions.size();
    auto at = [&] (double position) { return regions[(size_t) juce::jlimit (0, n - 1, juce::roundToInt (position * (n - 1)))].second; };
    for (int i = 0; i < 4; ++i)
    {
        proc.setPadRegion (i, at (0.0 + 0.06 * i));       // kicks
        proc.setPadRegion (4 + i, at (0.62 + 0.06 * i));  // snares
        proc.setPadRegion (8 + i, at (1.0 - 0.05 * i));   // hats
        proc.setPadRegion (12 + i, at (0.22 + 0.1 * i));  // toms and percussion
    }
}

void setParameter (GranularDrumsProcessor& proc, const juce::String& id, float value)
{
    auto* p = proc.getAPVTS().getParameter (id);
    jassert (p != nullptr);
    if (p != nullptr)
        p->setValueNotifyingHost (p->convertTo0to1 (value));
}

constexpr double renderRate = 48000.0;
constexpr int renderBlock = 512;

Buffer renderBars (GranularDrumsProcessor& proc, int bars)
{
    proc.setPlayConfigDetails (0, 2, renderRate, renderBlock);
    proc.prepareToPlay (renderRate, renderBlock);
    proc.setSequencerPlaying (true);
    const int numSamples = juce::roundToInt ((bars * 4 * 60.0 / proc.getSequencerBpm() + 1.0) * renderRate);
    Buffer out (2, numSamples);
    juce::MidiBuffer midi;
    for (int pos = 0; pos < numSamples; pos += renderBlock)
    {
        const int n = juce::jmin (renderBlock, numSamples - pos);
        Buffer block (2, n);
        block.clear();
        proc.processBlock (block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom (ch, pos, block, ch, 0, n);
    }
    proc.setSequencerPlaying (false);
    return out;
}

// All pads move together so the kits come out about as loud as each other, peaks under -1 dB
void levelKit (GranularDrumsProcessor& proc)
{
    constexpr float targetRmsDb = -17.0f, ceilingDb = -1.5f;
    for (int pass = 0; pass < 4; ++pass)
    {
        proc.setRandomSeed (5);
        const auto bars = renderBars (proc, 2);
        const float rmsDb = db (0.5f * (bars.getRMSLevel (0, 0, bars.getNumSamples()) + bars.getRMSLevel (1, 0, bars.getNumSamples())));
        const float peakDb = db (bars.getMagnitude (0, bars.getNumSamples()));
        const float change = juce::jlimit (-12.0f, 12.0f, juce::jmin (targetRmsDb - rmsDb, ceilingDb - peakDb));
        if (std::abs (change) < 0.3f)
            return;
        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto id = "level" + juce::String (pad);
            setParameter (proc, id, juce::jlimit (-24.0f, 6.0f, proc.getAPVTS().getRawParameterValue (id)->load() + change));
        }
    }
}
}

int makeFactoryKits (const juce::File& folder)
{
    folder.createDirectory();
    for (const auto& old : folder.findChildFiles (juce::File::findFiles, false, "*.gdkit"))
        old.deleteFile();

    const auto sounds = GranularDrumsProcessor::getFactorySounds();
    for (const auto& recipe : recipes())
    {
        GranularDrumsProcessor proc;
        proc.setRandomSeed (juce::String (recipe.file).hashCode());
        proc.setPlayConfigDetails (0, 2, renderRate, renderBlock);
        proc.prepareToPlay (renderRate, renderBlock);
        proc.loadFactorySound (sounds.indexOf (recipe.sound));
        for (int i = 0; i < 20000 && proc.isAnalyzing(); ++i)
            pumpMessages (2);
        pumpMessages (20);
        if (proc.getSample() == nullptr || proc.getSample()->name != recipe.sound)
        {
            std::cerr << "Can't load " << recipe.sound << std::endl;
            return 1;
        }

        setParameter (proc, "selectionStart", recipe.selectionStart);
        setParameter (proc, "selectionEnd", recipe.selectionEnd);
        givePadsTheirRegions (proc);
        for (const auto& [id, value] : recipe.settings)
            setParameter (proc, id, value);
        proc.setPattern (patternFrom (recipe));
        proc.setSequencerBpm (recipe.bpm);
        proc.setPatternDensity (0.5f);
        levelKit (proc);

        const auto file = folder.getChildFile (recipe.file);
        const auto error = proc.saveKit (file, true);
        if (error.isNotEmpty())
        {
            std::cerr << error << std::endl;
            return 1;
        }
        std::cout << file.getFileName() << ": " << file.getSize() << " bytes" << std::endl;
    }
    return 0;
}

int renderFactoryKits (const juce::File& folder)
{
    folder.createDirectory();
    const auto kits = GranularDrumsProcessor::getKits();
    Buffer all (2, 0);
    for (const auto& kit : kits)
    {
        if (kit.factoryIndex < 0)
            continue;
        GranularDrumsProcessor proc;
        proc.setRandomSeed (5);
        const auto error = proc.loadKit (kit, true);
        if (error.isNotEmpty())
        {
            std::cerr << error << std::endl;
            return 1;
        }
        const auto bars = renderBars (proc, 4);
        const float rmsDb = db (bars.getRMSLevel (0, 0, bars.getNumSamples()));
        const float peakDb = db (bars.getMagnitude (0, bars.getNumSamples()));
        std::cout << kit.name << " (" << proc.getSample()->name << ", " << proc.getSequencerBpm() << " BPM): RMS "
                  << juce::String (rmsDb, 1) << " dB, peak " << juce::String (peakDb, 1) << " dB" << std::endl;
        writeWav (kit.name + ".wav", bars, renderRate, 24).moveFileTo (folder.getChildFile (kit.name + ".wav"));

        const int at = all.getNumSamples();
        all.setSize (2, at + bars.getNumSamples(), true, true);
        for (int ch = 0; ch < 2; ++ch)
            all.copyFrom (ch, at, bars, ch, 0, bars.getNumSamples());
    }
    writeWav ("All kits.wav", all, renderRate, 24).moveFileTo (folder.getChildFile ("All kits.wav"));
    return 0;
}
