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
        {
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
                    expect (rig.proc.getSequencerStep (p, s).on == ((p + s) % 5 == 0));
                sounding += rms (rig.render (19200, { Rig::on (p) }), 0, 19200) > 0.0001f;
            }
            expect (sounding >= 14, juce::String (sounding) + " of 16 pads sound");
            expectWithinAbsoluteError (rig.get ("distortionDrive"), 0.35f, 0.01f);
            expectEquals (rig.proc.getSequencerBpm(), 133.0);
            expectWithinAbsoluteError (rig.get ("variation"), 1.0f, 0.01f);
            expectWithinAbsoluteError (rig.get ("directToGrains"), 0.7f, 0.01f);
            for (auto* n : { "0", "7", "15" })
            {
                expectWithinAbsoluteError (rig.get (juce::String ("resonance") + n), 1.5f, 0.01f);
                expectWithinAbsoluteError (rig.get (juce::String ("grainSize") + n), 42.0f, 0.1f);
                expectWithinAbsoluteError (rig.get (juce::String ("grainSpray") + n), 20.0f, 0.1f);
                expectWithinAbsoluteError (rig.get (juce::String ("grainReverse") + n), 0.3f, 0.01f);
            }
        }

        beginTest ("The session's copy of the sample is exact, and of a float file within one 24-bit step (#48)");
        {
            auto roundTrip = [] (Rig& from)
            {
                juce::MemoryBlock state;
                from.proc.getStateInformation (state);
                GranularDrumsProcessor other;
                other.setStateInformation (state.getData(), (int) state.getSize());
                return std::make_pair (other.getSample(), state.getSize());
            };
            // Off by at most half a 24-bit step at the peak's scale
            auto same = [] (const Buffer& a, const Buffer& b, float step = 0.0f)
            {
                bool equal = a.getNumChannels() == b.getNumChannels() && a.getNumSamples() == b.getNumSamples();
                for (int ch = 0; equal && ch < a.getNumChannels(); ++ch)
                    for (int i = 0; equal && i < a.getNumSamples(); ++i)
                        equal = std::abs (a.getSample (ch, i) - b.getSample (ch, i)) <= step * 0.5f;
                return equal;
            };
            const float step24 = 1.0f / (float) (1 << 23);

            const auto loop = hitLoop (20, 0.5, 44100.0, 0.05, 2);
            for (int bits : { 16, 24, 32 })
            {
                Rig rig;
                expect (rig.load (writeWav ("exact.wav", loop, 44100.0, bits)));
                const auto [restored, size] = roundTrip (rig);
                expect (restored != nullptr && same (restored->buffer, rig.proc.getSample()->buffer, bits == 32 ? step24 : 0.0f));
                expectEquals (rig.proc.getSample()->encoded.format, bits == 32 ? juce::String ("flac24") : "flac" + juce::String (bits));
                logMessage ("10 s stereo at 44.1 kHz, " + juce::String (bits) + " bit: session " + juce::String ((double) size / 1.0e6, 2)
                            + " MB, file " + juce::String (tempDir().getChildFile ("exact.wav").getSize() / 1.0e6, 2) + " MB");
            }

            auto loud = sine (200.0, 1.0, 48000.0, 1.8f);
            Rig rig;
            expect (rig.load (writeWav ("loud.wav", loud, 48000.0, 32)));
            expect (rig.proc.getSample()->buffer.getMagnitude (0, 48000) > 1.7f);
            expectEquals (rig.proc.getSample()->encoded.format, juce::String ("flac24shift1"));
            const auto loudBack = roundTrip (rig).first;
            expect (loudBack->buffer.getMagnitude (0, 48000) > 1.7f, "peaks above 0 dB stay");
            expect (same (loudBack->buffer, rig.proc.getSample()->buffer, 2.0f * step24), "within a step of their scale");

            // A float session saved by 0.5.0 still opens
            Buffer raw (2, 1000);
            for (int i = 0; i < 1000; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    raw.setSample (ch, i, 1.3f * std::sin (0.01f * (float) (i + ch)));
            juce::MemoryBlock rawData;
            {
                juce::MemoryOutputStream out (rawData, false);
                for (int i = 0; i < 1000; ++i)
                    for (int ch = 0; ch < 2; ++ch)
                        out.writeFloat (raw.getSample (ch, i));
            }
            Buffer decoded;
            expect (SampleCodec::decode ("float32", rawData, 2, 1000, decoded) && same (decoded, raw), "float32 from 0.5.0");
        }

        beginTest ("A session sounds the same after its file is changed, moved or deleted");
        {
            auto file = writeWav ("source-file.wav", sine (300.0, 2.0, 48000.0), 48000.0);
            Rig rig;
            expect (rig.load (file));
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            const auto wanted = rig.proc.getSample()->buffer.getSample (0, 1000);

            writeWav ("source-file.wav", noise (2.0, 48000.0), 48000.0);
            for (int round = 0; round < 2; ++round)
            {
                GranularDrumsProcessor other;
                other.setStateInformation (state.getData(), (int) state.getSize());
                expectEquals (other.getSample()->buffer.getSample (0, 1000), wanted);
                file.deleteFile();
            }
        }

        beginTest ("The mod slots, the LFO and the resonator are gone");
        for (auto* id : { "globalResonatorMix", "globalResonatorPitch", "globalResonatorFeedback", "globalLfoRate", "globalLfoShape",
                          "modSrc1", "modDst1", "modDepth1", "modSrc4", "modDst4", "modDepth4" })
            expect (GranularDrumsProcessor().getAPVTS().getParameter (id) == nullptr);
    }
};

static StateTests stateTests;
