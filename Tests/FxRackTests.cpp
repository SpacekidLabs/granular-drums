#include "TestHelpers.h"

using namespace gdtest;

// The kit effects (DSP/FxRack): the four free signature effects in five slots after Out
class FxRackTests : public juce::UnitTest
{
public:
    FxRackTests() : UnitTest ("Kit effects") {}

    static constexpr double sr = 48000.0;

    // Puts an effect in a slot at its defaults, as the Effects page does
    static void put (Rig& rig, int slot, int type, bool on = true)
    {
        const auto& info = fx::info (type);
        rig.set (fx::paramId ("fxType", slot), (float) type);
        rig.set (fx::paramId ("fxOn", slot), on ? 1.0f : 0.0f);
        rig.set (fx::paramId ("fxMode", slot), (float) info.defaultMode);
        const char* ids[] = { "fxA", "fxB", "fxC", "fxD" };
        for (int k = 0; k < fx::numKnobs; ++k)
            rig.set (fx::paramId (ids[k], slot), info.defaults[(size_t) k]);
        rig.set (fx::paramId ("fxMix", slot), info.mix);
    }

    static Buffer run (Rig& rig, const Buffer& in, int* latency = nullptr)
    {
        fx::Rack rack;
        rack.connect (rig.proc.getAPVTS());
        rack.prepare (sr);
        Buffer out (in);
        double beat = 0.0;
        for (int pos = 0; pos < out.getNumSamples(); pos += 512)
        {
            const int n = juce::jmin (512, out.getNumSamples() - pos);
            Buffer view (out.getArrayOfWritePointers(), 2, pos, n);
            rack.process (view, { 120.0, beat, true });
            beat += n * 2.0 / sr;
        }
        if (latency != nullptr)
            *latency = rack.getLatency();
        return out;
    }

    static Buffer drums()
    {
        auto mono = hitLoop (8, 0.5, sr, 0.05, 1);
        Buffer b (2, mono.getNumSamples());
        b.copyFrom (0, 0, mono, 0, 0, mono.getNumSamples());
        b.copyFrom (1, 0, mono, 0, 0, mono.getNumSamples());
        return b;
    }

    static bool finite (const Buffer& b)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (ch, i)))
                    return false;
        return true;
    }

    void runTest() override
    {
        const auto in = drums();

        beginTest ("An empty rack leaves the sound alone");
        {
            Rig rig;
            const auto out = run (rig, in);
            float diff = 0.0f;
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < in.getNumSamples(); ++i)
                    diff = juce::jmax (diff, std::abs (out.getSample (ch, i) - in.getSample (ch, i)));
            expectEquals (diff, 0.0f);
        }

        beginTest ("Effects are saved by number: the first four keep theirs, PHASER came after them");
        {
            const auto names = fx::typeNames();
            expect (names == juce::StringArray ({ "Empty", "DIODE", "CHORUS", "DELAY", "REVERB", "PHASER" }), names.joinIntoString (","));
            int listed = 0;
            for (int t : fx::menuOrder)
                listed += t > fx::none && t < fx::numTypes ? 1 : 0;
            expectEquals (listed, fx::numTypes - 1, "every effect is in the add menu");
        }

        beginTest ("Every effect at its defaults: changes the sound, keeps about its level, stays finite");
        for (int type = 1; type < fx::numTypes; ++type)
        {
            Rig rig;
            put (rig, 0, type);
            int latency = 0;
            const auto out = run (rig, in, &latency);
            const auto name = juce::String (fx::info (type).name);
            expect (finite (out), name + " is not finite");
            const float dry = rms (in, 0, in.getNumSamples()), wet = rms (out, 0, out.getNumSamples());
            float diff = 0.0f;
            for (int i = 0; i < in.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (out.getSample (0, i) - in.getSample (0, i)));
            logMessage (name + ": " + juce::String (db (wet) - db (dry), 1) + " dB, peak " + juce::String (db (out.getMagnitude (0, out.getNumSamples())), 1)
                        + " dBFS, latency " + juce::String (latency));
            expect (diff > 1.0e-3f, name + " did nothing");
            expect (std::abs (db (wet) - db (dry)) < 12.0f, name + " level " + juce::String (db (wet) - db (dry), 1) + " dB");
            expect (out.getMagnitude (0, out.getNumSamples()) < 4.0f, name + " blew up");
            expectEquals (latency, 0, name + " latency");
        }

        beginTest ("Silence in, silence out: every effect's tail ends");
        for (int type = 1; type < fx::numTypes; ++type)
        {
            Rig rig;
            put (rig, 0, type);
            Buffer withTail (2, in.getNumSamples() + (int) (sr * 12.0));
            withTail.clear();
            for (int ch = 0; ch < 2; ++ch)
                withTail.copyFrom (ch, 0, in, ch, 0, in.getNumSamples());
            const auto out = run (rig, withTail);
            const float last = out.getMagnitude (out.getNumSamples() - (int) sr, (int) sr);
            expect (db (last) < -90.0f, juce::String (fx::info (type).name) + " still at " + juce::String (db (last), 1) + " dB after 12 s");
        }

        beginTest ("An effect is in the rack once: a second slot with it does nothing");
        {
            Rig one, two;
            put (one, 0, fx::delay);
            put (two, 0, fx::delay);
            put (two, 3, fx::delay);
            const auto a = run (one, in), b = run (two, in);
            float diff = 0.0f;
            for (int i = 0; i < in.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (a.getSample (0, i) - b.getSample (0, i)));
            expectEquals (diff, 0.0f);
        }

        beginTest ("A slot that is off is the dry sound");
        {
            Rig rig;
            put (rig, 0, fx::diode, false);
            const auto out = run (rig, in);
            float diff = 0.0f;
            for (int i = 0; i < in.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (out.getSample (0, i) - in.getSample (0, i)));
            expectEquals (diff, 0.0f);
        }

        beginTest ("The rack is saved with the session; older sessions open with it empty");
        {
            Rig rig;
            put (rig, 2, fx::reverb);
            rig.set ("fxB2", 0.7f);
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            Rig back;
            back.proc.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (juce::roundToInt (back.get ("fxType2")), (int) fx::reverb);
            expectWithinAbsoluteError (back.get ("fxB2"), 0.7f, 1.0e-6f);

            // A state with no fx parameters at all (as every kit and session before)
            auto tree = juce::ValueTree::readFromData (static_cast<const char*> (state.getData()) + 8, state.getSize() - 8);
            for (int i = tree.getNumChildren(); --i >= 0;)
                if (tree.getChild (i).getProperty ("id").toString().startsWith ("fx"))
                    tree.removeChild (i, nullptr);
            juce::MemoryOutputStream old;
            old.write ("GDSESS01", 8);
            tree.writeToStream (old);
            Rig playing;
            put (playing, 0, fx::delay);
            playing.proc.setStateInformation (old.getData(), (int) old.getDataSize());
            expectEquals (juce::roundToInt (playing.get ("fxType0")), 0);
            expectEquals (juce::roundToInt (playing.get ("fxType2")), 0);
        }

        beginTest ("The dragged-out loop goes through the kit effects");
        {
            Rig rig;
            rig.load (hitLoop (8, 0.25, sr, 0.05, 1), sr);
            rig.proc.randomizePattern();
            rig.proc.setSequencerBpm (120.0);
            const auto dry = rig.proc.renderLoop();
            put (rig, 0, fx::diode);
            rig.set ("fxA0", 0.9f);
            const auto wet = rig.proc.renderLoop();
            expectEquals (wet.getNumSamples(), dry.getNumSamples());
            float diff = 0.0f;
            for (int i = 0; i < dry.getNumSamples(); ++i)
                diff = juce::jmax (diff, std::abs (wet.getSample (0, i) - dry.getSample (0, i)));
            expect (diff > 1.0e-3f);
        }
    }
};

static FxRackTests fxRackTests;
