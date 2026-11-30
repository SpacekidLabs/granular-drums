#include "TestHelpers.h"

using namespace gdtest;

class KitTests : public juce::UnitTest
{
public:
    KitTests() : UnitTest ("Kit") {}

    static std::vector<int> regionsOf (Rig& rig)
    {
        std::vector<int> r;
        for (int p = 0; p < 16; ++p)
            r.push_back (rig.proc.getPadRegion (p).sampleIndex);
        return r;
    }

    static void select (Rig& rig, float start, float end)
    {
        rig.set ("selectionStart", start);
        rig.set ("selectionEnd", end);
        rig.proc.updateActiveSlices();
    }

    void runTest() override
    {
        beginTest ("Moving the selection changes only the pads it has to");
        {
            Rig rig;
            expect (rig.load (hitLoop (24, 0.5, 48000.0), 48000.0));
            const int numSamples = rig.proc.getSample()->buffer.getNumSamples();
            rig.proc.randomizeAllPads();
            const auto kit = regionsOf (rig);

            for (auto range : { std::pair<float, float> (0.1f, 1.0f), { 0.4f, 1.0f }, { 0.4f, 0.6f }, { 0.0f, 0.3f }, { 0.97f, 1.0f } })
            {
                select (rig, range.first, range.second);
                const auto now = regionsOf (rig);
                int kept = 0, shouldKeep = 0;
                for (int p = 0; p < 16; ++p)
                {
                    const auto region = rig.proc.getPadRegion (p);
                    expect (region.lengthInSamples > 0);
                    const int start = (int) (range.first * (float) numSamples), end = (int) (range.second * (float) numSamples);
                    expect (region.sampleIndex < end && region.sampleIndex + region.lengthInSamples > start - 64);
                    const bool inside = kit[(size_t) p] < end && kit[(size_t) p] + rig.proc.getSample()->markers.front().lengthInSamples > start;
                    shouldKeep += inside;
                    kept += now[(size_t) p] == kit[(size_t) p];
                }
                logMessage (juce::String (range.first, 2) + " to " + juce::String (range.second, 2) + ": kept " + juce::String (kept) + ", inside " + juce::String (shouldKeep));
                expect (kept >= shouldKeep);
            }

            select (rig, 0.0f, 1.0f);
            expect (regionsOf (rig) == kit, "the kit comes back with the selection");
        }

        beginTest ("The kit survives a save while part of it is out of the selection");
        {
            Rig rig;
            expect (rig.load (hitLoop (24, 0.5, 48000.0), 48000.0));
            rig.proc.randomizeAllPads();
            const auto kit = regionsOf (rig);
            select (rig, 0.4f, 0.6f);
            const auto narrowed = regionsOf (rig);
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);

            Rig other;
            other.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (regionsOf (other) == narrowed);
            select (other, 0.0f, 1.0f);
            expect (regionsOf (other) == kit);
        }
    }
};

static KitTests kitTests;
