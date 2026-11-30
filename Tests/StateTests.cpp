#include "TestHelpers.h"

using namespace gdtest;

class StateTests : public juce::UnitTest
{
public:
    StateTests() : UnitTest ("State") {}

    static bool loadFixture (GranularDrumsProcessor& proc)
    {
        juce::MemoryBlock state;
        if (! juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").loadFileAsData (state))
            return false;
        proc.setStateInformation (state.getData(), (int) state.getSize());
        pumpMessages (30);
        return true;
    }

    void runTest() override
    {
        beginTest ("A session saved by 0836c64 opens");
        Rig rig;
        expect (loadFixture (rig.proc));
        expectEquals (rig.proc.getSample()->buffer.getNumSamples(), 68355);
        int sounding = 0;
        for (int p = 0; p < 16; ++p)
        {
            expectWithinAbsoluteError (rig.get ("pitch" + juce::String (p)), (float) (p - 8), 0.01f);
            expectWithinAbsoluteError (rig.get ("decay" + juce::String (p)), 0.1f + 0.05f * (float) p, 0.01f);
            expect ((rig.get ("mono" + juce::String (p)) > 0.5f) == (p % 2 == 1));
            for (int s = 0; s < 16; ++s)
                expect (rig.proc.getSequencerStep (p, s) == ((p + s) % 5 == 0));
            sounding += rms (rig.render (19200, { Rig::on (p) }), 0, 19200) > 0.001f;
        }
        expect (sounding >= 14, juce::String (sounding) + " of 16 pads sound");
        expectWithinAbsoluteError (rig.get ("distortionDrive"), 0.35f, 0.01f);
        expectEquals (rig.proc.getSequencerBpm(), 133.0);

        beginTest ("The mod slots, the LFO and the resonator are gone");
        for (auto* id : { "globalResonatorMix", "globalResonatorPitch", "globalResonatorFeedback", "globalLfoRate", "globalLfoShape",
                          "modSrc1", "modDst1", "modDepth1", "modSrc4", "modDst4", "modDepth4" })
            expect (rig.proc.getAPVTS().getParameter (id) == nullptr);
    }
};

static StateTests stateTests;
