#include "TestHelpers.h"

using namespace gdtest;

// A pad's own one-shot, in place of its slice of the recording
class OwnSoundTests : public juce::UnitTest
{
public:
    OwnSoundTests() : UnitTest ("One-shots") {}

    static void still (Rig& rig)
    {
        rig.set ("variation", 0.0f);
        rig.set ("analogDrift", 0.0f);
    }

    static juce::String errorOf (Rig& rig, int pad, const juce::File& file) { return rig.proc.loadPadSound (pad, file); }

    // The same sound, but for its level: the largest difference as a share of the peak
    static float difference (const Buffer& a, int startA, const Buffer& b, int startB, int length, int channel = 0)
    {
        double ab = 0.0, bb = 0.0;
        for (int i = 0; i < length; ++i)
        {
            ab += (double) a.getSample (channel, startA + i) * b.getSample (channel, startB + i);
            bb += (double) b.getSample (channel, startB + i) * b.getSample (channel, startB + i);
        }
        const double gain = bb > 0.0 ? ab / bb : 0.0;
        double worst = 0.0;
        for (int i = 0; i < length; ++i)
            worst = juce::jmax (worst, std::abs (a.getSample (channel, startA + i) - gain * b.getSample (channel, startB + i)));
        return (float) (worst / juce::jmax (1.0e-9, (double) a.getMagnitude (channel, startA, length)));
    }

    void runTest() override
    {
        const double sr = 48000.0;
        const auto folder = tempDir().getChildFile ("one-shots");
        folder.deleteRecursively();
        folder.createDirectory();
        auto hit = noise (1.2, sr, 0.5f, 2, 3);
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < hit.getNumSamples(); ++i)
                hit.setSample (ch, i, hit.getSample (ch, i) * std::exp (-3.0f * (float) i / (float) sr));
        const auto a = folder.getChildFile ("a hit.wav"), b = folder.getChildFile ("b tone.wav"), c = folder.getChildFile ("c short.wav");
        writeWav ("one-shots/a hit.wav", hit, sr, 32);
        const auto tone = sine (440.0, 2.0, sr);
        writeWav ("one-shots/b tone.wav", tone, sr, 32);
        writeWav ("one-shots/c short.wav", sine (300.0, 0.05, 44100.0), 44100.0);
        folder.getChildFile ("notes.txt").replaceWithText ("nothing to hear");

        beginTest ("It plays without any recording, as it was recorded and to its end");
        for (int pad : { 0, 8, 12 }) // a low-pass, a high-pass and a band-pass role
        {
            Rig rig (sr, 256);
            still (rig);
            expect (! rig.proc.hasPadSound (pad));
            expectEquals (errorOf (rig, pad, a), juce::String());
            expect (rig.proc.hasPadSound (pad) && rig.proc.hasOwnSounds() && rig.proc.getSample() == nullptr);
            expectEquals (rig.proc.getOwnSoundName (pad), juce::String ("a hit"));
            const auto out = rig.render ((int) sr * 2, { Rig::on (pad) });
            const int start = 480, length = (int) sr;
            for (int ch = 0; ch < 2; ++ch)
                for (double at : { 50.0, 200.0, 800.0, 3200.0, 12000.0 }) // the open filter takes a little off the very top and bottom
                {
                    const auto played = [&] (const Buffer& x) { return Spectrum (x, start, 15, sr, ch).band (at, at * 1.4); };
                    const auto level = [&] (const Buffer& x) { return Spectrum (x, start, 15, sr, ch).band (300.0, 6000.0); };
                    const double change = 10.0 * std::log10 (played (out) / level (out) * level (hit) / played (hit));
                    expect (std::abs (change) < 0.7, "pad " + juce::String (pad) + " at " + juce::String (at) + " Hz: " + juce::String (change) + " dB");
                }
            juce::ignoreUnused (length);
            expect (rms (out, 52000, 4000) > 0.001f, "to its end");
            expectEquals (rms (out, (int) (1.25 * sr), 20000), 0.0f);
        }

        beginTest ("Start and End play a part of it, Fade takes its end out gently, and none of them click");
        {
            Rig rig (sr, 256);
            still (rig);
            expectEquals (errorOf (rig, 0, b), juce::String());
            rig.set ("sampleStart0", 0.25f);
            rig.set ("sampleEnd0", 0.5f);
            auto out = rig.render ((int) sr, { Rig::on (0) });
            expect (rms (out, (int) (0.45 * sr), 1000) > 0.05f && rms (out, (int) (0.52 * sr), 10000) < 1.0e-6f);
            const float smooth = maxStep (out, 4800, 14400);
            expect (maxStep (out, 1, (int) sr) < 1.3f * smooth, "a click of " + juce::String (maxStep (out, 1, (int) sr) / smooth));
            rig.set ("sampleFade0", 400.0f);
            out = rig.render ((int) sr, { Rig::on (0) });
            const float early = rms (out, 2400, 2000), late = rms (out, (int) (0.4 * sr), 2000);
            expect (late < 0.35f * early && late > 0.1f * early, juce::String (late / early));
            // Nothing left between them still makes a hit, not a crash
            rig.set ("sampleStart0", 1.0f);
            rig.set ("sampleEnd0", 0.0f);
            out = rig.render ((int) sr, { Rig::on (0) });
            expect (std::isfinite (out.getMagnitude (0, (int) sr)));
        }

        beginTest ("The knobs work on it: Pitch, Hold and Decay, and its grains");
        {
            Rig rig (sr, 256);
            still (rig);
            expectEquals (errorOf (rig, 0, b), juce::String());
            rig.set ("pitch0", 12.0f);
            auto out = rig.render ((int) sr * 2, { Rig::on (0) });
            expectWithinAbsoluteError (Spectrum (out, 4800, 14, sr).peakFrequency(), 880.0, 5.0);
            expect (rms (out, (int) (1.05 * sr), 10000) < 1.0e-6f, "twice as fast, half as long");
            rig.set ("pitch0", 0.0f);
            rig.set ("hold0", 50.0f);
            rig.set ("decay0", 0.1f);
            out = rig.render ((int) sr, { Rig::on (0) });
            expect (rms (out, (int) (0.33 * sr), 10000) < 1.0e-6f); // the kit's own Decay doubles the pad's
            rig.set ("hold0", longestHoldMs);
            rig.set ("sampleGrains0", 1.0f);
            out = rig.render ((int) sr * 3, { Rig::on (0) });
            expect (rms (out, (int) sr, 9600) > 0.02f && rms (out, (int) (2.3 * sr), 9600) < 1.0e-6f, "grains as long as the file");
        }

        beginTest ("The first file opens the knobs, the next keeps them, and removing it gives back the slice and its knobs");
        {
            Rig rig (sr, 256);
            still (rig);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            rig.set ("hold2", 33.0f);
            rig.set ("cutoff2", 3000.0f);
            rig.set ("drive2", 0.4f);
            const auto region = rig.proc.getPadRegion (2);
            const auto before = rig.render (24000, { Rig::on (2) });
            expectEquals (errorOf (rig, 2, a), juce::String());
            expectEquals (rig.proc.getPadRegion (2).lengthInSamples, 0);
            expectWithinAbsoluteError (rig.get ("hold2"), longestHoldMs, 0.01f);
            expectEquals (rig.get ("drive2"), 0.0f);
            rig.set ("drive2", 0.7f);
            rig.set ("sampleEnd2", 0.6f);
            expectEquals (rig.proc.stepPadSound (2, 1), juce::String());
            expectEquals (rig.proc.getOwnSoundName (2), juce::String ("b tone"));
            expectWithinAbsoluteError (rig.get ("drive2"), 0.7f, 0.001f);
            expectEquals (rig.get ("sampleEnd2"), 1.0f);
            expectEquals (rig.proc.stepPadSound (2, -2), juce::String());
            expectEquals (rig.proc.getOwnSoundName (2), juce::String ("c short"));
            rig.proc.removePadSound (2);
            expect (rig.proc.getOwnSound (2) == nullptr && ! rig.proc.hasOwnSounds());
            expectWithinAbsoluteError (rig.get ("hold2"), 33.0f, 0.01f);
            expectWithinAbsoluteError (rig.get ("cutoff2"), 3000.0f, 1.0f);
            expectWithinAbsoluteError (rig.get ("drive2"), 0.4f, 0.001f);
            expectEquals (rig.proc.getPadRegion (2).sampleIndex, region.sampleIndex);
            rig.proc.prepareToPlay (sr, 256);
            const auto after = rig.render (24000, { Rig::on (2) });
            expect (difference (after, 0, before, 0, 20000) < 0.0001f);
        }

        beginTest ("One undo takes a file away, with its knobs; another brings it back");
        {
            Rig rig (sr, 256);
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            pumpMessages (700);
            rig.set ("hold1", 21.0f);
            pumpMessages (700);
            expectEquals (errorOf (rig, 1, a), juce::String());
            expect (rig.proc.canUndo());
            rig.proc.undo();
            expect (rig.proc.getOwnSound (1) == nullptr);
            expectWithinAbsoluteError (rig.get ("hold1"), 21.0f, 0.01f);
            expect (rig.proc.getPadRegion (1).lengthInSamples > 0);
        }

        beginTest ("It stays through a new recording and Random kit; Random sound takes another from its folder");
        {
            Rig rig (sr, 256);
            expectEquals (errorOf (rig, 5, a), juce::String());
            expect (rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2), 44100.0));
            expectEquals (rig.proc.getOwnSoundName (5), juce::String ("a hit"));
            expectWithinAbsoluteError (rig.get ("hold5"), longestHoldMs, 0.01f);
            rig.proc.randomizeAllPads();
            expectEquals (rig.proc.getOwnSoundName (5), juce::String ("a hit"));
            rig.proc.randomizePad (5);
            expect (rig.proc.getOwnSoundName (5) != "a hit" && rig.proc.getOwnSoundName (5).isNotEmpty());
        }

        beginTest ("Sessions and kits carry it, even a kit of nothing else, without where it was on the disk");
        {
            Rig rig (sr, 256);
            still (rig);
            expectEquals (errorOf (rig, 3, a), juce::String());
            rig.set ("sampleStart3", 0.1f);
            rig.set ("sampleGrains3", 0.3f);
            rig.proc.prepareToPlay (sr, 256);
            const auto sound = rig.render (48000, { Rig::on (3) });
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            const auto kit = tempDir().getChildFile ("one-shots.gdkit");
            expectEquals (rig.proc.saveKit (kit), juce::String());
            juce::MemoryBlock contents;
            kit.loadFileAsData (contents);
            const std::string bytes (static_cast<const char*> (contents.getData()), contents.getSize());
            expect (bytes.find (folder.getFullPathName().toStdString()) == std::string::npos);

            for (bool fromKit : { false, true })
            {
                Rig other (sr, 256);
                if (fromKit)
                    expectEquals (other.proc.loadKit (kit), juce::String());
                else
                    other.proc.setStateInformation (state.getData(), (int) state.getSize());
                pumpMessages (50);
                expectEquals (other.proc.getOwnSoundName (3), juce::String ("a hit"));
                expect (other.proc.getOwnSound (3)->path.isNotEmpty() != fromKit);
                still (other);
                other.proc.prepareToPlay (sr, 256);
                const auto again = other.render (48000, { Rig::on (3) });
                expect (difference (again, 0, sound, 0, 48000) < 0.0001f, fromKit ? "kit" : "session");
                other.proc.removePadSound (3);
                expect (std::abs (other.get ("hold3") - longestHoldMs) > 1.0f, "the knobs from before come along");
            }

            // An older session has none
            Rig old (sr, 256);
            expectEquals (errorOf (old, 3, a), juce::String());
            juce::MemoryBlock older;
            expect (juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").loadFileAsData (older));
            old.proc.setStateInformation (older.getData(), (int) older.getSize());
            expect (! old.proc.hasOwnSounds());
            expectEquals (old.get ("sampleEnd3"), 1.0f);
        }

        beginTest ("What can't be read says so and changes nothing");
        {
            Rig rig (sr, 256);
            expect (errorOf (rig, 0, folder.getChildFile ("notes.txt")).isNotEmpty());
            expect (errorOf (rig, 0, folder.getChildFile ("missing.wav")).isNotEmpty());
            Buffer nothing (1, 1000);
            nothing.clear();
            expect (errorOf (rig, 0, writeWav ("one-shots/silent.wav", nothing, sr)).isNotEmpty());
            expect (! rig.proc.hasOwnSounds() && ! rig.proc.canUndo());
        }

        beginTest ("The block size doesn't change it, and the pad's hit renders to its end");
        {
            Buffer first;
            for (int block : { 512, 64, 37 })
            {
                Rig rig (sr, block);
                expectEquals (errorOf (rig, 0, a), juce::String());
                rig.set ("sampleGrains0", 0.5f);
                rig.proc.prepareToPlay (sr, block);
                const auto out = rig.render (60000, { Rig::on (0) });
                if (first.getNumSamples() == 0)
                    first = out;
                else
                    expect (difference (out, 0, first, 0, 60000) < 0.0001f, juce::String (block));
                const auto pad = rig.proc.renderPad (0);
                expect (pad.getNumSamples() > (int) (1.15 * sr), juce::String (pad.getNumSamples() / sr));
            }
        }
    }
};

static OwnSoundTests ownSoundTests;
