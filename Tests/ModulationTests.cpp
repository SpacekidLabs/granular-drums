#include "TestHelpers.h"

using namespace gdtest;

class ModulationTests : public juce::UnitTest
{
public:
    ModulationTests() : UnitTest ("Modulation") {}

    static void route (Rig& rig, int pad, ModSource s, StepLock t, float amount)
    {
        rig.proc.changeModulation (pad, [&] (PadModulation& m) { m.of (s, t) = amount; });
    }

    static void turn (Rig& rig, int pad, ModKnob k, float value)
    {
        rig.proc.changeModulation (pad, [&] (PadModulation& m) { m.knob[(size_t) k] = value; });
    }

    // A two-second tone on pad 1, clean
    static void tone (Rig& rig)
    {
        rig.set ("variation", 0.0f);
        rig.set ("analogDrift", 0.0f);
        rig.proc.loadPadSound (0, writeWav ("mod tone.wav", sine (440.0, 2.0, 48000.0), 48000.0, 32));
        rig.proc.prepareToPlay (rig.sampleRate, rig.blockSize);
    }

    static float worst (const Buffer& a, const Buffer& b)
    {
        float d = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < juce::jmin (a.getNumSamples(), b.getNumSamples()); ++i)
                d = juce::jmax (d, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return d;
    }

    void runTest() override
    {
        const double sr = 48000.0;

        beginTest ("A target's travel is its parameter's own");
        {
            Rig rig;
            const char* ids[] = { "pitch", "grainSize", "grainSpray", "grainDensity", "grainReverse", "attack", "hold", "decay", "body", "cutoff", "resonance", "drive", "level", "pan" };
            for (int t = 0; t < numModTargets; ++t)
            {
                auto* p = rig.proc.getAPVTS().getParameter (juce::String (ids[t]) + "0");
                expect (p != nullptr, ids[t]);
                if (p == nullptr)
                    continue;
                for (float position : { 0.0f, 0.1f, 0.35f, 0.5f, 0.8f, 1.0f })
                {
                    const float value = modFromKnob ((StepLock) t, position);
                    expectWithinAbsoluteError (p->convertTo0to1 (value), position, 0.02f, juce::String (ids[t]) + " at " + juce::String (position) + ": " + juce::String (value));
                    expectWithinAbsoluteError (modToKnob ((StepLock) t, value), position, 0.001f, ids[t]);
                }
            }
        }

        beginTest ("The sources give what they show");
        {
            for (int shape = 0; shape < numLfoShapes; ++shape)
                for (float smooth : { 0.0f, 0.5f, 1.0f })
                    for (int i = -400; i < 4000; ++i)
                    {
                        const float v = lfoValue ((LfoShape) shape, i * 0.01, smooth, 2);
                        if (! (std::abs (v) <= 1.0001f))
                            expect (false, "LFO out of range");
                    }
            for (int i = 0; i < 1000; ++i) // smoothed, nothing jumps
                for (int shape = 0; shape < numLfoShapes; ++shape)
                    if (std::abs (lfoValue ((LfoShape) shape, i * 0.002, 1.0f, 2) - lfoValue ((LfoShape) shape, (i + 1) * 0.002, 1.0f, 2)) > 0.05f)
                        expect (false, juce::String ("a jump in ") + lfoShapeName (shape));
            expectEquals (modEnvelope (false, 0.0, 0.5f, 0.5f), 1.0f);
            expectEquals (modEnvelope (false, 10.0, 0.5f, 0.5f), 0.0f);
            expectEquals (modEnvelope (true, 10.0, 0.5f, 0.5f), 1.0f);
            expectEquals (modVelocity (1.0f, 0.2f, 0.0f), 1.0f);
            expectWithinAbsoluteError (modVelocity (0.5f, 0.5f, 0.0f), 0.5f, 0.001f);
            expectEquals (modVelocity (0.0f, 0.5f, 0.3f), 0.3f);
        }

        beginTest ("With nothing connected the sources' controls change nothing");
        {
            Buffer out[2];
            for (int i = 0; i < 2; ++i)
            {
                Rig rig (sr, 256);
                rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0);
                if (i == 1)
                    for (int pad = 0; pad < numPads; ++pad)
                        for (int k = 0; k < numModKnobs; ++k)
                            turn (rig, pad, (ModKnob) k, 1.0f);
                rig.proc.prepareToPlay (sr, 256);
                out[i] = rig.render (96000, { Rig::on (0), Rig::on (4, 20000), Rig::on (9, 40000, 0.4f) });
            }
            expectEquals (worst (out[0], out[1]), 0.0f);
        }

        beginTest ("Each source moves the sound its own way");
        {
            Rig rig (sr, 256);
            tone (rig);
            auto frequency = [&] (const Buffer& b, double at) { return Spectrum (b, (int) (at * sr), 12, sr).peakFrequency(); };

            // An envelope on Pitch: an octave up at the hit, back at the end
            route (rig, 0, ModSource::envelope, StepLock::pitch, 0.25f);
            auto out = rig.render (72000, { Rig::on (0) });
            const double early = frequency (out, 0.0), late = frequency (out, 0.9);
            expect (early > 600.0 && std::abs (late - 440.0) < 5.0, juce::String (early) + " to " + juce::String (late));
            route (rig, 0, ModSource::envelope, StepLock::pitch, 0.0f);

            // Velocity on Pitch
            route (rig, 0, ModSource::velocity, StepLock::pitch, 0.25f);
            out = rig.render (48000, { Rig::on (0, 0, 1.0f) });
            expectWithinAbsoluteError (frequency (out, 0.2), 880.0, 6.0);
            out = rig.render (48000, { Rig::on (0, 0, 0.5f) });
            expectWithinAbsoluteError (frequency (out, 0.2), 440.0 * std::pow (2.0, 64.0 / 127.0), 8.0);
            route (rig, 0, ModSource::velocity, StepLock::pitch, 0.0f);

            // Random on Pitch: another throw for each hit
            route (rig, 0, ModSource::random, StepLock::pitch, 0.25f);
            std::vector<double> thrown;
            for (int i = 0; i < 6; ++i)
                thrown.push_back (frequency (rig.render (100000, { Rig::on (0) }), 0.1));
            const auto [low, high] = std::minmax_element (thrown.begin(), thrown.end());
            expect (*high / *low > 1.1 && *low > 215.0 && *high < 890.0, juce::String (*low) + " to " + juce::String (*high));
            route (rig, 0, ModSource::random, StepLock::pitch, 0.0f);

            // LFO 1 on Pan, a square of half a second each way at 120 BPM
            route (rig, 0, ModSource::lfo1, StepLock::pan, 0.5f);
            turn (rig, 0, ModKnob::lfo1Shape, (float) LfoShape::square);
            turn (rig, 0, ModKnob::lfo1Rate, 3.0f);
            rig.proc.prepareToPlay (sr, 256);
            out = rig.render (48000, { Rig::on (0) });
            const float left = rms (out, 6000, 12000, 0) / juce::jmax (1.0e-9f, rms (out, 6000, 12000, 1));
            const float right = rms (out, 30000, 12000, 1) / juce::jmax (1.0e-9f, rms (out, 30000, 12000, 0));
            expect (left < 0.1f && right < 0.1f, juce::String (left) + " " + juce::String (right));
        }

        beginTest ("The block size doesn't change it");
        {
            Buffer first;
            for (int block : { 512, 64, 37, 1 })
            {
                Rig rig (sr, block);
                rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0);
                for (int t = 0; t < numModTargets; ++t)
                    for (int s = 0; s < numModSources; ++s)
                        route (rig, 2, (ModSource) s, (StepLock) t, 0.2f);
                rig.proc.prepareToPlay (sr, block);
                const auto out = rig.render (30000, { Rig::on (2, 100), Rig::on (2, 9001, 0.6f), Rig::on (2, 20003) });
                if (first.getNumSamples() == 0)
                    first = out;
                else
                    expect (worst (out, first) < 0.0001f, juce::String (block) + ": " + juce::String (worst (out, first)));
            }
        }

        beginTest ("Everything at its furthest stays finite and in bounds");
        {
            juce::Random random (5);
            Rig rig (sr, 256);
            rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0);
            rig.proc.loadPadSound (3, writeWav ("mod loud.wav", noise (1.0, sr, 0.9f, 2), sr));
            std::vector<MidiHit> hits;
            for (int i = 0; i < 60; ++i)
                hits.push_back (Rig::on (random.nextInt (numPads), i * 3000, random.nextFloat()));
            rig.beforeBlock = [&] (int position, int)
            {
                if (position % 4096 != 0)
                    return;
                const int pad = random.nextInt (numPads);
                route (rig, pad, (ModSource) random.nextInt (numModSources), (StepLock) random.nextInt (numModTargets), random.nextBool() ? 1.0f : -1.0f);
                turn (rig, pad, (ModKnob) random.nextInt (numModKnobs), random.nextFloat());
            };
            const auto out = rig.render (200000, hits);
            const float peak = out.getMagnitude (0, out.getNumSamples());
            expect (std::isfinite (peak) && peak < 60.0f, juce::String (peak));
        }

        beginTest ("One set of sources, amounts per pad; undo, sessions and kits");
        {
            Rig rig (sr, 256);
            rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0);
            pumpMessages (700);
            rig.proc.beginEdit();
            rig.proc.changeModulation (4, [] (PadModulation& m) { m.of (ModSource::lfo2, StepLock::cutoff) = -0.4f; m.knob[(size_t) ModKnob::lfo2Rate] = 2.0f; });
            rig.proc.endEdit();
            for (int pad = 0; pad < numPads; ++pad)
            {
                expectEquals (rig.proc.getModulation (pad).of (ModSource::lfo2, StepLock::cutoff), pad == 4 ? -0.4f : 0.0f);
                expectEquals (rig.proc.getModulation (pad)[ModKnob::lfo2Rate], 2.0f, "the same LFO on every pad");
            }
            rig.proc.copyModulation (StepLock::cutoff, 4);
            for (int pad = 0; pad < numPads; ++pad)
                expect (rig.proc.getModulation (pad) == rig.proc.getModulation (4), "the same on all pads");
            rig.proc.disconnectModulation (3);
            expect (! rig.proc.getModulation (3).any() && rig.proc.getModulation (4).any());
            rig.proc.disconnectModulation (-1);
            expect (! rig.proc.isAnythingModulated());
            expectEquals (rig.proc.getModulation (0)[ModKnob::lfo2Rate], 2.0f, "the sources stay as they are");
            for (int i = 0; i < 3; ++i)
                rig.proc.undo();
            expect (rig.proc.getModulation (4).any() && ! rig.proc.getModulation (7).any());
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            const auto kit = tempDir().getChildFile ("modulation.gdkit");
            expectEquals (rig.proc.saveKit (kit), juce::String());
            for (bool fromKit : { false, true })
            {
                Rig other (sr, 256);
                if (fromKit)
                    expectEquals (other.proc.loadKit (kit), juce::String());
                else
                    other.proc.setStateInformation (state.getData(), (int) state.getSize());
                pumpMessages (50);
                for (int pad : { 4, 7 })
                    expect (other.proc.getModulation (pad) == rig.proc.getModulation (pad));
            }
            rig.proc.undo();
            expect (rig.proc.getModulation (4) == PadModulation());
            juce::MemoryBlock older;
            expect (juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").loadFileAsData (older));
            route (rig, 1, ModSource::random, StepLock::pan, 1.0f);
            rig.proc.setStateInformation (older.getData(), (int) older.getSize());
            expect (rig.proc.getModulation (1) == PadModulation());
        }

        beginTest ("A set saved when every pad had its own sources opens with those of the first pad that uses them");
        {
            Rig rig (sr, 256);
            route (rig, 5, ModSource::lfo1, StepLock::pitch, 0.3f);
            route (rig, 9, ModSource::random, StepLock::pan, 0.2f);
            juce::MemoryBlock data;
            rig.proc.getStateInformation (data);
            auto tree = juce::ValueTree::readFromData (static_cast<const char*> (data.getData()) + 8, data.getSize() - 8);
            auto all = tree.getChildWithName ("MODULATION");
            expectEquals (all.getNumChildren(), 2);
            // As those builds wrote it: the knobs in each pad, none of them outside
            all.removeAllProperties (nullptr);
            for (auto pad : all)
                for (int k = 0; k < numModKnobs; ++k)
                    pad.setProperty (modKnobInfo ((ModKnob) k).id, modKnobInfo ((ModKnob) k).defaultValue, nullptr);
            all.getChild (0).setProperty (modKnobInfo (ModKnob::lfo1Rate).id, 3.0f, nullptr);
            all.getChild (1).setProperty (modKnobInfo (ModKnob::lfo1Rate).id, 7.0f, nullptr);
            juce::MemoryOutputStream old;
            old.write (data.getData(), 8);
            tree.writeToStream (old);
            Rig other (sr, 256);
            other.proc.setStateInformation (old.getData(), (int) old.getDataSize());
            pumpMessages (50);
            expectEquals (other.proc.getModulation (5).of (ModSource::lfo1, StepLock::pitch), 0.3f);
            expectEquals (other.proc.getModulation (9).of (ModSource::random, StepLock::pan), 0.2f);
            for (int pad = 0; pad < numPads; ++pad)
                expectEquals (other.proc.getModulation (pad)[ModKnob::lfo1Rate], 3.0f);
        }

        beginTest ("A pad's hit and the loop to drag out are as long as the modulation makes them");
        {
            Rig rig (sr, 256);
            tone (rig);
            rig.set ("hold0", 10.0f);
            rig.set ("decay0", 0.1f);
            const auto shorter = rig.proc.renderPad (0);
            route (rig, 0, ModSource::velocity, StepLock::decay, 0.5f);
            const auto longer = rig.proc.renderPad (0);
            expect (longer.getNumSamples() > shorter.getNumSamples() * 3 / 2, juce::String (longer.getNumSamples() / sr));
        }

        beginTest ("After a quiet moment it comes back as loud as it was, with anything modulated or turned");
        {
            juce::Random random (11);
            const auto file = writeWav ("comes back.wav", noise (0.3, sr), sr);
            float worst = -100.0f;
            for (int run = 0; run < 24; ++run)
            {
                Rig rig (sr, 512);
                expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
                expectEquals (rig.proc.loadPadSound (1, file), juce::String());
                for (int pad = 0; pad < 4; ++pad)
                    for (int i = 0; i < 5; ++i)
                        route (rig, pad, (ModSource) random.nextInt (numModSources), (StepLock) random.nextInt (numModTargets), random.nextFloat() * 2.0f - 1.0f);
                // Five seconds between, the first two with very soft hits, and an LFO's rate, an amount and a knob turned all along
                std::vector<MidiHit> hits;
                for (int i = 0; i < 16; ++i)
                {
                    hits.push_back (Rig::on (i % 4, (int) (sr * i / 8.0)));
                    hits.push_back (Rig::on (i % 4, (int) (sr * (2.0 + i / 8.0)), 0.04f));
                    hits.push_back (Rig::on (i % 4, (int) (sr * (7.0 + i / 8.0))));
                }
                const int turned = random.nextInt (4);
                rig.beforeBlock = [&] (int pos, int)
                {
                    const double t = pos / sr;
                    if (t < 2.0 || t >= 6.9 || run % 2 == 0)
                        return;
                    const float up = (float) (0.5 - 0.5 * std::cos ((t - 2.0) / 4.9 * juce::MathConstants<double>::twoPi)); // and back
                    rig.set ("resonance" + juce::String (turned), 0.71f + 5.0f * up);
                };
                const auto out = rig.render ((int) (9.0 * sr), hits);
                const float before = out.getMagnitude (0, (int) (2.0 * sr)), after = out.getMagnitude ((int) (7.0 * sr), (int) (2.0 * sr));
                expect (before > 0.001f && std::isfinite (after));
                expect (out.getMagnitude ((int) (6.5 * sr), (int) (0.4 * sr)) < 0.001f, "still sounding");
                worst = juce::jmax (worst, juce::Decibels::gainToDecibels (after / before));
            }
            logMessage ("Comes back at most " + juce::String (worst, 1) + " dB louder");
            expectLessThan (worst, 9.0f); // Random and the LFOs are elsewhere by then
        }
    }
};

static ModulationTests modulationTests;
