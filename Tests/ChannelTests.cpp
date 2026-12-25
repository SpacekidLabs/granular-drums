#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

// The pads on DAW channels of their own (the Mixer's Channel menus) and dragged out as Tracks, 2026-12-25
class ChannelTests : public juce::UnitTest
{
public:
    ChannelTests() : UnitTest ("DAW channels") {}

    static constexpr double sr = 48000.0;
    static constexpr int length = 96000;

    // Nothing after the pads, so that sums can be compared
    static void prepare (Rig& rig)
    {
        rig.set ("variation", 0.0f);
        rig.set ("distortionOutput", 1.0f);
        rig.load (hitLoop (16, 0.25, sr, 0.05, 2), sr);
    }

    static bool open (Rig& rig, bool all)
    {
        auto layout = rig.proc.getBusesLayout();
        for (int i = 1; i < layout.outputBuses.size(); ++i)
            layout.outputBuses.getReference (i) = all ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled();
        return rig.proc.setBusesLayout (layout);
    }

    // Everything the plug-in gives the host, two channels for each open output
    static Buffer play (Rig& rig, std::vector<MidiHit> hits, int samples = length, std::function<void (int)> before = {})
    {
        rig.proc.prepareToPlay (rig.sampleRate, rig.blockSize);
        Buffer out (rig.proc.getTotalNumOutputChannels(), samples);
        for (int pos = 0; pos < samples; pos += rig.blockSize)
        {
            const int n = juce::jmin (rig.blockSize, samples - pos);
            Buffer block (out.getArrayOfWritePointers(), out.getNumChannels(), pos, n);
            for (int ch = 0; ch < block.getNumChannels(); ++ch) // a host may hand over anything
                juce::FloatVectorOperations::fill (block.getWritePointer (ch), 0.7f, n);
            juce::MidiBuffer midi;
            for (auto& h : hits)
                if (h.sample >= pos && h.sample < pos + n)
                    midi.addEvent (h.message, h.sample - pos);
            if (before)
                before (pos);
            rig.proc.processBlock (block, midi);
        }
        return out;
    }

    static Buffer pair (const Buffer& all, int place)
    {
        Buffer b (2, all.getNumSamples());
        for (int ch = 0; ch < 2; ++ch)
            b.copyFrom (ch, 0, all, 2 * place + ch, 0, all.getNumSamples());
        return b;
    }

    static Buffer sum (const Buffer& all)
    {
        auto b = pair (all, 0);
        for (int place = 1; place < all.getNumChannels() / 2; ++place)
            for (int ch = 0; ch < 2; ++ch)
                b.addFrom (ch, 0, all, 2 * place + ch, 0, all.getNumSamples());
        return b;
    }

    static float difference (const Buffer& a, const Buffer& b)
    {
        if (a.getNumSamples() != b.getNumSamples())
            return 99.0f;
        float worst = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                worst = juce::jmax (worst, std::abs (a.getSample (ch, i) - b.getSample (ch, i)));
        return worst;
    }

    static float peak (const Buffer& b) { return b.getMagnitude (0, b.getNumSamples()); }

    static juce::StringArray texts (const juce::PopupMenu& menu)
    {
        juce::StringArray lines;
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (const auto& item = it.getItem(); ! item.isSeparator)
                lines.add ((item.isTicked ? "*" : "") + item.text + (item.shortcutKeyDescription.isEmpty() ? juce::String() : ": " + item.shortcutKeyDescription));
        return lines;
    }

    static void choose (const juce::PopupMenu& menu, const juce::String& text)
    {
        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
            if (it.getItem().text == text)
                it.getItem().action();
    }

    void runTest() override
    {
        const std::vector<MidiHit> hits { Rig::on (0), Rig::on (4, 12000), Rig::on (8, 20000), Rig::on (0, 30000), Rig::on (12, 41000) };

        beginTest ("A new instance has Main alone turned on, and every strip in it");
        {
            GranularDrumsProcessor proc;
            expectEquals (proc.getBusCount (false), 1 + numDawChannels);
            expectEquals (proc.getTotalNumOutputChannels(), 2);
            expectEquals (proc.getBus (false, 0)->getName(), juce::String ("Main"));
            expectEquals (proc.getBus (false, 1)->getName(), juce::String ("1 kick (Ch 1)"));
            expectEquals (proc.getBus (false, 18)->getName(), juce::String ("Send B (Ch 18)"));
            for (int strip = 0; strip < numPads + fx::numSends; ++strip)
            {
                expectEquals (proc.getChannel (strip), 0);
                expect (! proc.getAPVTS().getParameter (GranularDrumsProcessor::channelParameter (strip))->isAutomatable());
            }
            auto layout = proc.getBusesLayout();
            layout.outputBuses.getReference (3) = juce::AudioChannelSet::stereo();
            expect (proc.checkBusesLayoutSupported (layout), "one of them alone");
            layout.outputBuses.getReference (3) = juce::AudioChannelSet::mono();
            expect (! proc.checkBusesLayoutSupported (layout), "a mono one");
        }

        Rig rig;
        prepare (rig);
        const auto before = play (rig, hits);
        expect (peak (before) > 0.05f);

        beginTest ("With the channels on and every pad in Main, Main is the same bit for bit");
        {
            expect (open (rig, true));
            expectEquals (rig.proc.getTotalNumOutputChannels(), 2 + 2 * numDawChannels);
            const auto all = play (rig, hits);
            expectEquals (difference (pair (all, 0), before), 0.0f);
            for (int place = 1; place <= numDawChannels; ++place)
                expectEquals (peak (pair (all, place)), 0.0f);
        }

        beginTest ("A pad on a channel plays there and only there, as it sounds alone");
        {
            const auto alone = play (rig, { hits[1] });
            rig.proc.setChannel (4, 3);
            rig.proc.setChannel (8, 16);
            const auto all = play (rig, hits);
            expectEquals (difference (pair (all, 3), pair (alone, 0)), 0.0f);
            expect (peak (pair (all, 16)) > 0.001f);
            for (int place : { 1, 2, 4, 9, 15 })
                expectEquals (peak (pair (all, place)), 0.0f);
            const float worst = difference (sum (all), before);
            expect (worst < 1.0e-5f, "Main and the channels together differ from all in Main by " + juce::String (worst));

            // Drive and Out's Level are Main's alone
            rig.proc.setMasterBypassForTests (false);
            rig.set ("distortionDrive", 1.0f);
            rig.set ("distortionOutput", 0.3f);
            const auto driven = play (rig, hits);
            expectEquals (difference (pair (driven, 3), pair (alone, 0)), 0.0f);
            expect (difference (pair (driven, 0), pair (all, 0)) > 0.01f);
            rig.proc.setMasterBypassForTests (true);
            rig.set ("distortionOutput", 1.0f);
        }

        beginTest ("In a host that hasn't turned the channel on, the pad still plays in Main");
        {
            expect (open (rig, false));
            expect (! rig.proc.isChannelOpen (3) && rig.proc.isChannelOpen (0));
            expectEquals (difference (play (rig, hits), before), 0.0f);

            // Only Ch 16 on: it comes right after Main in the host's block
            auto layout = rig.proc.getBusesLayout();
            layout.outputBuses.getReference (16) = juce::AudioChannelSet::stereo();
            expect (rig.proc.setBusesLayout (layout));
            const auto two = play (rig, hits);
            expectEquals (two.getNumChannels(), 4);
            expect (peak (pair (two, 1)) > 0.001f);
            expect (difference (sum (two), before) < 1.0e-5f);
            expect (open (rig, true));
        }

        beginTest ("A channel changed while a pad sounds: that hit ends where it began, without a step");
        {
            rig.proc.setAllChannels ([] (int) { return 0; });
            const std::vector<MidiHit> twice { Rig::on (0), Rig::on (0, 48000) };
            const auto still = play (rig, twice);
            const auto moved = play (rig, twice, length, [&] (int pos) { if (pos == 2048) rig.proc.setChannel (0, 1); });
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < 47000; i += 7)
                    if (moved.getSample (ch, i) != still.getSample (ch, i))
                    {
                        expect (false, "the first hit changed at " + juce::String (i));
                        break;
                    }
            expectEquals (pair (moved, 1).getMagnitude (0, 48000), 0.0f);
            expect (pair (moved, 1).getMagnitude (48000, 48000) > 0.05f);
        }

        beginTest ("More hits than voices: nothing of a pad on a channel leaks into Main");
        {
            rig.proc.setAllChannels ([] (int strip) { return 1 + strip; });
            std::vector<MidiHit> many;
            for (int k = 0; k < 40; ++k)
                for (int pad = 0; pad < numPads; ++pad)
                    many.push_back (Rig::on (pad, k * 100 + pad));
            const auto all = play (rig, many, 24000);
            expectEquals (peak (pair (all, 0)), 0.0f);
            for (int place = 1; place <= numPads; ++place)
                expect (peak (pair (all, place)) > 0.001f);
            rig.proc.setAllChannels ([] (int) { return 0; });
            const auto together = play (rig, many, 24000);
            expect (difference (sum (all), pair (together, 0)) < 1.0e-4f);
        }

        beginTest ("The returns: in Main, or on a channel of their own; a return's solo silences the pads' channels");
        {
            // DELAY wobbles differently in every render; DIODE is the same every time
            FxSlot::setEffect (rig.proc, fx::sendSlot (0, 0), fx::diode);
            rig.set (Sends::padParameter (0, 0), 1.0f);
            const auto inMain = play (rig, hits);
            rig.proc.setChannel (0, 1);
            const auto dryOut = play (rig, hits);
            expect (difference (sum (dryOut), pair (inMain, 0)) < 1.0e-5f);
            rig.proc.setChannel (numPads, 5);
            const auto wetOut = play (rig, hits);
            expect (peak (pair (wetOut, 5)) > 0.001f);
            expect (difference (sum (wetOut), pair (inMain, 0)) < 1.0e-5f);

            rig.proc.setReturnSoloed (0, true);
            const auto solo = play (rig, hits);
            expectEquals (peak (pair (solo, 0)), 0.0f);
            expectEquals (peak (pair (solo, 1)), 0.0f);
            expect (difference (pair (solo, 5), pair (wetOut, 5)) < 1.0e-6f);
            rig.proc.setReturnSoloed (0, false);

            FxSlot::setEffect (rig.proc, fx::sendSlot (0, 0), fx::delay);
            const auto echo = play (rig, hits);
            // Moved while it echoes: it fades here and comes up there
            const auto moving = play (rig, hits, length, [&] (int pos) { if (pos == 36864) rig.proc.setChannel (numPads, 6); });
            float step = 0.0f, usual = 0.0f;
            for (int place : { 5, 6 })
                step = juce::jmax (step, maxStep (pair (moving, place), 30000, 60000));
            usual = maxStep (pair (echo, 5), 0, length);
            expect (step <= usual * 1.05f, "a step of " + juce::String (step) + " where the echo's own are " + juce::String (usual));
            expect (peak (pair (moving, 6)) > 0.0005f);
            expectEquals (pair (moving, 5).getMagnitude (60000, length - 60000), 0.0f);
        }

        beginTest ("Saved with the session; a kit, Init too, leaves them; an older session is all Main");
        {
            Rig a;
            juce::MemoryBlock old, now;
            a.proc.getStateInformation (old);
            {
                // As it was before there were channels
                auto tree = juce::ValueTree::readFromData (old.getData(), old.getSize());
                expect (tree.isValid());
                for (int i = tree.getNumChildren(); --i >= 0;)
                    if (tree.getChild (i).getProperty ("id").toString().containsIgnoreCase ("channel"))
                        tree.removeChild (i, nullptr);
                old.reset();
                juce::MemoryOutputStream out (old, false);
                tree.writeToStream (out);
            }
            a.proc.setChannel (2, 7);
            a.proc.setChannel (numPads + 1, 9);
            a.proc.getStateInformation (now);
            Rig b;
            b.proc.setStateInformation (now.getData(), (int) now.getSize());
            expectEquals (b.proc.getChannel (2), 7);
            expectEquals (b.proc.getChannel (numPads + 1), 9);
            expect (b.proc.loadKit (kitsAfterInit()[2], true).isEmpty());
            expectEquals (b.proc.getChannel (2), 7);
            expect (b.proc.loadKit (GranularDrumsProcessor::getKits()[0], true).isEmpty());
            expectEquals (b.proc.getChannel (2), 7);
            expectEquals (b.proc.getChannel (numPads + 1), 9);
            b.proc.setStateInformation (old.getData(), (int) old.getSize());
            expectEquals (b.proc.getChannel (2), 0);
            expectEquals (b.proc.getChannel (numPads + 1), 0);
        }

        beginTest ("The menu lists what is in use and one free channel; all pads at once is one undo step");
        {
            Rig a;
            MixerPage page (a.proc);
            const juce::String all ("|All: Main|All: 4 groups|All: a channel each");
            expectEquals (texts (page.makeChannelMenu (0)).joinIntoString ("|"), "*Main|Ch 1: new" + all);
            expectEquals (texts (page.makeChannelMenu (4)).joinIntoString ("|"), "*Main|Ch 5: new" + all, "its own number first");
            expectEquals (texts (page.makeChannelMenu (numPads)).joinIntoString ("|"), "*Main|Ch 17: new" + all);
            const int steps = a.proc.getUndoSteps();
            choose (page.makeChannelMenu (3), "All: 4 groups");
            expectEquals (a.proc.getUndoSteps(), steps + 1);
            expectEquals (texts (page.makeChannelMenu (9)).joinIntoString ("|"),
                          "Main|Ch 1: 1 kick, 2 kick, 3 kick, 4 kick|Ch 5: 5 snare, 6 snare, 7 snare, 8 snare|*Ch 9: 9 hat, 10 hat, 11 hat, 12 hat|"
                          "Ch 10: new|Ch 13: 13 tom, 14 tom, 15 perc, 16 perc" + all);
            expectEquals (texts (page.makeChannelMenu (0)).joinIntoString ("|").fromFirstOccurrenceOf ("Ch 2", true, false).substring (0, 9), juce::String ("Ch 2: new"));
            choose (page.makeChannelMenu (9), "Ch 10");
            expectEquals (a.proc.getChannel (9), 10);
            choose (page.makeChannelMenu (numPads), "All: a channel each");
            for (int strip = 0; strip < numPads + fx::numSends; ++strip)
                expectEquals (a.proc.getChannel (strip), strip + 1);
            a.proc.undo();
            expectEquals (a.proc.getChannel (9), 10);
            expectEquals (a.proc.getChannel (numPads), 0);
            a.proc.undo();
            a.proc.undo();
            for (int strip = 0; strip < numPads + fx::numSends; ++strip)
                expectEquals (a.proc.getChannel (strip), 0);
        }

        beginTest ("The DAW's list names each output after what plays on it, and hears when that changes");
        {
            struct Listener : juce::AudioProcessorListener
            {
                void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
                void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override { told += details.busNamesChanged ? 1 : 0; }
                int told = 0;
            } listener;
            Rig a;
            auto name = [] (Rig& r, int channel) { return r.proc.getBus (false, channel)->getName(); };
            a.proc.addListener (&listener);
            a.proc.setAllChannels ([] (int strip) { return 1 + strip; });
            pumpMessages (50);
            expectEquals (listener.told, 0, "a channel each: they had these names already");
            expectEquals (name (a, 16), juce::String ("16 perc (Ch 16)"));
            expectEquals (name (a, 17), juce::String ("Send A (Ch 17)"));

            a.proc.setAllChannels ([] (int strip) { return strip < numPads ? 1 + strip / 4 * 4 : 0; });
            pumpMessages (50);
            expectEquals (listener.told, 1);
            expectEquals (name (a, 1), juce::String ("1-4 kick (Ch 1)"));
            expectEquals (name (a, 13), juce::String ("13-16 tom, perc (Ch 13)"));
            expectEquals (name (a, 2), juce::String ("Ch 2"));
            a.proc.setChannel (1, 0);
            a.proc.setChannel (numPads, 1);
            pumpMessages (50);
            expectEquals (name (a, 1), juce::String ("1, 3-4 kick, Send A (Ch 1)"));
            expectEquals (name (a, 2), juce::String ("2 kick (Ch 2)"));

            juce::MemoryBlock state;
            a.proc.getStateInformation (state);
            Rig b;
            Listener other;
            b.proc.addListener (&other);
            b.proc.setStateInformation (state.getData(), (int) state.getSize());
            expectEquals (name (b, 1), name (a, 1), "at once with a session");
            pumpMessages (50);
            expect (other.told > 0);
            a.proc.removeListener (&listener);
            b.proc.removeListener (&other);
        }

        beginTest ("Tracks: a file for each pad that plays, all as long as the Loop, and together the same");
        {
            Rig a;
            prepare (a);
            a.set ("variation", 0.5f);
            for (int pad : { 0, 4, 8, 9, 15 })
                for (int step = pad % 3; step < numSteps; step += 3)
                {
                    Step s;
                    s.on = true;
                    s.chance = pad == 9 ? 60 : 100;
                    a.proc.setSequencerStep (pad, step, s);
                }
            a.proc.setPadMuted (15, true);
            a.proc.setChannel (4, 2); // the menus don't matter here
            FxSlot::setEffect (a.proc, fx::sendSlot (1, 0), fx::reverb);
            a.set (Sends::padParameter (1, 4), 0.7f);

            const auto loop = a.proc.renderLoop();
            const auto start = juce::Time::getMillisecondCounterHiRes();
            const auto tracks = a.proc.renderTracks();
            logMessage ("made in " + juce::String (juce::Time::getMillisecondCounterHiRes() - start, 0) + " ms");
            expectEquals (tracks.getNumChannels(), 36);
            const float worst = difference (sum (tracks), loop);
            expect (worst < 1.0e-4f, "together they differ from the loop by " + juce::String (worst));

            const auto folder = tempDir().getChildFile ("tracks");
            folder.deleteRecursively();
            juce::StringArray names;
            juce::WavAudioFormat wav;
            for (const auto& file : a.proc.exportTracks (folder))
            {
                names.add (file.getFileName());
                std::unique_ptr<juce::AudioFormatReader> reader (wav.createReaderFor (new juce::FileInputStream (file), true));
                expect (reader != nullptr && reader->lengthInSamples == loop.getNumSamples() && reader->numChannels == 2);
            }
            expectEquals (names.joinIntoString ("|"), juce::String ("01 kick.wav|05 snare.wav|09 hat.wav|10 hat.wav|Send B.wav"));

            Rig empty;
            expect (empty.proc.exportTracks (folder).isEmpty());
        }
    }
};

static ChannelTests channelTests;
