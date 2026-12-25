#include "TestHelpers.h"
#include "../Source/PluginEditor.h"
#if JUCE_MAC
 #include <libproc.h>
 #include <unistd.h>
#endif

using namespace gdtest;

// So that two builds can be compared, in cost and bit for bit:
// --speed [--only=text] [--quick] [--seconds=n]   every scenario's cost and a fingerprint of every sample it played
// --speed --fuzz=0 --to=90          the fingerprints of random kits, knobs, effects, block sizes and rates
// --speed --window, --speed --memory
namespace
{
struct Usage { double cycles, instructions, footprint; };
Usage usage()
{
   #if JUCE_MAC
    rusage_info_v4 r {};
    proc_pid_rusage (getpid(), RUSAGE_INFO_V4, (rusage_info_t*) &r);
    return { (double) r.ri_cycles, (double) r.ri_instructions, (double) r.ri_phys_footprint };
   #else
    return { juce::Time::getMillisecondCounterHiRes() * 3.2e6, 0.0, 0.0 }; // the time, as cycles
   #endif
}

struct Hash
{
    juce::uint64 h = 1469598103934665603ull;
    void add (const Buffer& b)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
            {
                juce::uint32 bits;
                const float v = b.getSample (ch, i);
                std::memcpy (&bits, &v, 4);
                h = (h ^ bits) * 1099511628211ull;
            }
    }
};

struct Scenario
{
    juce::String name;
    std::function<void (Rig&)> setUp;
    double sr = 48000.0;
    int block = 512;
    std::function<void (Rig&, int)> each; // before every block, by its number
    bool hits = true;
};

void put (Rig& rig, int slot, int type, int mode = -1)
{
    FxSlot::setEffect (rig.proc, slot, type);
    if (mode >= 0)
        rig.set (fx::paramId ("fxMode", slot), (float) mode);
}

// A one-shot of its own on every nth pad, as long as a real one
void giveOneShots (Rig& rig, int every, float grains)
{
    auto hit = noise (1.5, 44100.0, 0.5f, 2, 3);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < hit.getNumSamples(); ++i)
            hit.setSample (ch, i, hit.getSample (ch, i) * std::exp (-3.0f * (float) i / 44100.0f));
    const auto file = writeWav ("speed-hit.wav", hit, 44100.0, 24);
    for (int p = 0; p < numPads; p += every)
    {
        rig.proc.loadPadSound (p, file);
        rig.set ("sampleGrains" + juce::String (p), grains);
    }
    pumpMessages (50);
}

// Every source on some knobs, or on all of them
void modulate (Rig& rig, bool everything)
{
    for (int p = 0; p < numPads; ++p)
        rig.proc.changeModulation (p, [&] (PadModulation& m)
        {
            m.of (ModSource::lfo1, StepLock::cutoff) = 0.3f;
            m.of (ModSource::envelope, StepLock::pitch) = 0.1f;
            m.of (ModSource::random, StepLock::pan) = 0.4f;
            if (everything)
                for (int s = 0; s < numModSources; ++s)
                    for (int t = 0; t < numModTargets; ++t)
                        m.of ((ModSource) s, (StepLock) t) = 0.07f * (float) ((s * 5 + t * 3 + p) % 7 - 3);
        });
}

void openChannels (Rig& rig)
{
    auto layout = rig.proc.getBusesLayout();
    for (int i = 1; i < layout.outputBuses.size(); ++i)
        layout.outputBuses.getReference (i) = juce::AudioChannelSet::stereo();
    rig.proc.setBusesLayout (layout);
    rig.proc.prepareToPlay (rig.sampleRate, rig.blockSize);
    rig.everyOutput = true;
    for (int p = 0; p < numPads; ++p)
        rig.set (GranularDrumsProcessor::channelParameter (p), (float) (p % 5 == 0 ? 0 : p + 1));
}

std::vector<Scenario> scenarios()
{
    std::vector<Scenario> s;
    s.push_back ({ "nothing playing", {}, 48000.0, 512, {}, false });
    s.push_back ({ "nothing playing, five kit effects", [] (Rig& r) { for (int t = 1; t < fx::numTypes; ++t) put (r, t - 1, t); }, 48000.0, 512, {}, false });
    s.push_back ({ "pads", {} });
    s.push_back ({ "pads, block 64", {}, 48000.0, 64 });
    s.push_back ({ "pads, 44.1 kHz block 333", {}, 44100.0, 333 });
    s.push_back ({ "pads, 96 kHz", {}, 96000.0, 512 });
    s.push_back ({ "pads, Source", [] (Rig& r) { r.set ("character", 1.0f); } });
    s.push_back ({ "pads, mono + reverse + drive + dense", [] (Rig& r)
    {
        for (int p = 0; p < numPads; ++p)
        {
            const juce::String n (p);
            r.set ("mono" + n, p % 2 == 0 ? 1.0f : 0.0f);
            r.set ("grainReverse" + n, 0.5f);
            r.set ("drive" + n, 0.4f);
            r.set ("grainDensity" + n, 200.0f);
            r.set ("grainSize" + n, 80.0f);
        }
    } });
    s.push_back ({ "one-shots", [] (Rig& r) { giveOneShots (r, 1, 0.0f); } });
    s.push_back ({ "one-shots with grains", [] (Rig& r) { giveOneShots (r, 1, 0.5f); } });
    s.push_back ({ "modulation, three knobs", [] (Rig& r) { modulate (r, false); } });
    s.push_back ({ "modulation, every knob", [] (Rig& r) { modulate (r, true); } });
    s.push_back ({ "modulation, one-shots, block 64", [] (Rig& r) { giveOneShots (r, 2, 0.3f); modulate (r, true); }, 48000.0, 64 });
    s.push_back ({ "pads on DAW channels", [] (Rig& r) { openChannels (r); } });
    s.push_back ({ "pads, knobs moving", {}, 48000.0, 256, [] (Rig& r, int b)
    {
        const float x = (float) (b % 64) / 64.0f;
        r.set ("cutoff" + juce::String (b % 16), 200.0f + 12000.0f * x);
        r.set ("drive" + juce::String ((b + 3) % 16), x);
        r.set ("pan" + juce::String ((b + 5) % 16), x * 2.0f - 1.0f);
        r.set ("directToGrains", x);
        r.set ("distortionDrive", x);
    } });
    static const int modes[] = { 0, 3, 2, 5, 3, 3 };
    for (int t = 1; t < fx::numTypes; ++t)
        for (int m = 0; m < modes[t]; ++m)
            s.push_back ({ juce::String (fx::info (t).name) + " mode " + juce::String (m), [t, m] (Rig& r) { put (r, 0, t, m); } });
    s.push_back ({ "effects moving and switching", [] (Rig& r)
    {
        for (int t = 1; t < fx::numTypes; ++t) put (r, t - 1, t);
        for (int p = 0; p < numPads; ++p) { r.set (Sends::padParameter (0, p), 0.5f); r.set (Sends::padParameter (1, p), 0.3f); }
        put (r, fx::sendSlot (0, 0), fx::delay); put (r, fx::sendSlot (0, 1), fx::diode); put (r, fx::sendSlot (1, 0), fx::reverb);
    }, 48000.0, 300, [] (Rig& r, int b)
    {
        const float x = (float) (b % 50) / 50.0f;
        const int slot = b / 7 % fx::numAllSlots;
        const char* ids[] = { "fxA", "fxB", "fxC", "fxD", "fxMix" };
        r.set (fx::paramId (ids[b % 5], slot), x);
        if (b % 40 == 0) r.set (fx::paramId ("fxOn", slot), r.get (fx::paramId ("fxOn", slot)) > 0.5f ? 0.0f : 1.0f);
        if (b % 70 == 0) r.set (fx::paramId ("fxMode", slot), (float) (b / 70 % 5));
        if (b % 210 == 0) r.set (fx::paramId ("fxType", slot), (float) (b / 210 % 6));
        if (b % 90 == 0) r.set ("returnSoloA", r.get ("returnSoloA") > 0.5f ? 0.0f : 1.0f);
        if (b % 130 == 0) r.set ("returnMuteB", r.get ("returnMuteB") > 0.5f ? 0.0f : 1.0f);
    } });
    s.push_back ({ "sends, six effects", [] (Rig& r)
    {
        const int types[] = { fx::delay, fx::phaser, fx::diode, fx::reverb, fx::chorus, fx::diode };
        for (int i = 0; i < 6; ++i) put (r, fx::numSlots + i, types[i]);
        for (int p = 0; p < numPads; ++p) for (int k = 0; k < 2; ++k) r.set (Sends::padParameter (k, p), 0.5f);
    } });
    return s;
}

// What a component asks to have drawn again, as the window would
struct Watch : juce::CachedComponentImage
{
    explicit Watch (juce::Component& c) : owner (c) {}
    void paint (juce::Graphics&) override {}
    bool invalidateAll() override { dirty = owner.getLocalBounds(); return true; }
    bool invalidate (const juce::Rectangle<int>& area) override { dirty.add (area); return true; }
    void releaseResources() override {}
    juce::Component& owner;
    juce::RectangleList<int> dirty;
};
}

int runSpeed (const juce::ArgumentList& args)
{
    const auto only = args.getValueForOption ("--only");
    const double asked = args.getValueForOption ("--seconds").getDoubleValue(); // long enough for a profiler
    const double seconds = asked > 0.0 ? asked : args.containsOption ("--quick") ? 4.0 : 10.0;

    if (args.containsOption ("--window"))
    {
        Rig rig;
        rig.proc.loadKit (kitsAfterInit()[0]);
        for (int i = 0; i < 4000 && rig.proc.isAnalyzing(); ++i) pumpMessages (2);
        pumpMessages (100);
        for (int p = 0; p < numPads; ++p) for (int k = 0; k < 2; ++k) rig.set (Sends::padParameter (k, p), 0.3f);
        put (rig, fx::sendSlot (0, 0), fx::delay); put (rig, fx::sendSlot (1, 0), fx::reverb);
        rig.proc.setSequencerPlaying (true);
        std::unique_ptr<juce::AudioProcessorEditor> base (rig.proc.createEditor());
        auto& editor = dynamic_cast<GranularDrumsEditor&> (*base);
        editor.setVisible (true);
        using Page = GranularDrumsEditor::Page;
        juce::Image image (juce::Image::RGB, editor.getWidth() * 2, editor.getHeight() * 2, true);
        using Mode = SequencerGridComponent::EditMode;
        modulate (rig, false);
        for (const auto& [name, page, all, mode] : { std::tuple { "Pads", Page::pads, false, Mode::steps }, { "All pads", Page::pads, true, Mode::steps }, { "Velocity", Page::pads, false, Mode::velocity },
                                                     { "Locks", Page::pads, false, Mode::locks }, { "All locks", Page::pads, true, Mode::locks }, { "Mod", Page::pads, false, Mode::mod },
                                                     { "Mod, open", Page::pads, true, Mode::mod }, { "Mixer", Page::mixer, false, Mode::steps }, { "Effects", Page::effects, false, Mode::steps } })
        {
            editor.showPage (page);
            editor.getSequencer().setAllPads (all);
            editor.getSequencer().setEditMode (mode);
            pumpMessages (100);
            const auto draw = [&] (const juce::RectangleList<int>& area)
            {
                juce::Graphics g (image);
                g.addTransform (juce::AffineTransform::scale (2.0f));
                if (g.reduceClipRegion (area))
                    editor.paintEntireComponent (g, true);
            };
            auto before = usage();
            for (int i = 0; i < 20; ++i) draw (editor.getLocalBounds());
            const double whole = (usage().cycles - before.cycles) / 20.0;

            auto* watch = new Watch (editor);
            editor.setCachedComponentImage (watch);
            watch->dirty.clear();
            double drawing = 0.0, ticking = 0.0, share = 0.0;
            constexpr int frames = 90;
            for (int f = 0; f < frames; ++f)
            {
                rig.render (1600);
                before = usage();
                editor.tickForBench();
                const auto ticked = usage();
                auto area = watch->dirty;
                area.clipTo (editor.getLocalBounds());
                watch->dirty.clear();
                double pixels = 0.0;
                for (const auto& r : area) pixels += (double) r.getWidth() * r.getHeight();
                share += pixels / (editor.getWidth() * (double) editor.getHeight());
                const auto t2 = usage();
                editor.setCachedComponentImage (nullptr);
                if (! area.isEmpty()) draw (area);
                drawing += usage().cycles - t2.cycles;
                watch = new Watch (editor);
                editor.setCachedComponentImage (watch);
                watch->dirty.clear(); // attaching it asks for everything
                ticking += ticked.cycles - before.cycles;
            }
            editor.setCachedComponentImage (nullptr);
            // What was drawn piece by piece must look like the window drawn whole
            const auto pieces = image.createCopy();
            draw (editor.getLocalBounds());
            int wrong = 0;
            for (int y = 0; y < image.getHeight(); ++y)
                for (int x = 0; x < image.getWidth(); ++x)
                    wrong += pieces.getPixelAt (x, y) != image.getPixelAt (x, y);
            std::cout << "(" << wrong << " pixels stale) " << juce::String (name).paddedRight (' ', 10) << " whole window " << juce::String (whole / 3.2e6, 2) << " ms; 30 times a second: timer "
                      << juce::String (ticking / frames * 30 / 3.2e9 * 100, 2) << "%, drawing " << juce::String (drawing / frames * 30 / 3.2e9 * 100, 2)
                      << "%, redrawn " << juce::String (share / frames * 100, 1) << "% of the window" << std::endl;
        }
        return 0;
    }

    if (args.containsOption ("--memory"))
    {
        const double mb = 1024.0 * 1024.0;
        { Rig warm; }
        const auto a = usage();
        std::vector<std::unique_ptr<GranularDrumsProcessor>> many;
        for (int i = 0; i < 4; ++i)
        {
            many.push_back (std::make_unique<GranularDrumsProcessor>());
            many.back()->setPlayConfigDetails (0, 2, 48000.0, 512);
        }
        const auto b = usage();
        for (auto& p : many) p->prepareToPlay (48000.0, 512);
        const auto c = usage();
        std::cout << "An instance: " << juce::String ((b.footprint - a.footprint) / 4 / mb, 1) << " MB, made ready to play: +" << juce::String ((c.footprint - b.footprint) / 4 / mb, 1)
                  << " MB (" << juce::String ((c.cycles - b.cycles) / 4 / 3.2e6, 1) << " ms)" << std::endl;
        for (auto& p : many) { p->loadKit (kitsAfterInit()[0]); for (int i = 0; i < 4000 && p->isAnalyzing(); ++i) pumpMessages (2); pumpMessages (30); }
        const auto d = usage();
        std::cout << "With a kit: +" << juce::String ((d.footprint - c.footprint) / 4 / mb, 1) << " MB (" << juce::String ((d.cycles - c.cycles) / 4 / 3.2e6, 1) << " ms)" << std::endl;
        juce::MemoryBlock state;
        auto e = usage();
        for (int i = 0; i < 10; ++i) many[0]->getStateInformation (state);
        std::cout << "Saving: " << juce::String ((usage().cycles - e.cycles) / 10 / 3.2e6, 2) << " ms, " << juce::String (state.getSize() / 1024) << " KB" << std::endl;

        Rig big;
        const auto file = writeWav ("speed-song.wav", noise (180.0, 44100.0, 0.3f, 2, 5), 44100.0);
        e = usage();
        const auto wall = juce::Time::getMillisecondCounterHiRes();
        big.load (file);
        const auto f = usage();
        std::cout << "A 3-minute song: " << juce::String (juce::Time::getMillisecondCounterHiRes() - wall, 0) << " ms, " << juce::String ((f.cycles - e.cycles) / 3.2e6, 0) << " ms of work, +"
                  << juce::String ((f.footprint - e.footprint) / mb, 1) << " MB" << std::endl;
        file.deleteFile();
        return 0;
    }

    // Seed after seed: any kit, any knobs, effects, switches, block sizes and rate, all of it moving
    if (args.containsOption ("--fuzz"))
    {
        const int from = args.getValueForOption ("--fuzz").getIntValue(), upTo = args.getValueForOption ("--to").getIntValue();
        const auto kits = kitsAfterInit();
        for (int seed = from; seed < upTo; ++seed)
        {
            juce::Random random (seed * 7919 + 13);
            static constexpr double rates[] = { 44100.0, 48000.0, 88200.0, 96000.0 };
            static constexpr int sizes[] = { 1, 17, 32, 64, 100, 128, 333, 512, 1024 };
            const double sr = rates[random.nextInt (4)];
            const int block = sizes[random.nextInt (9)];
            Rig rig (sr, juce::jmax (block, 1));
            rig.proc.setMasterBypassForTests (false);
            if (random.nextBool())
                rig.load (hitLoop (24, 0.4, 44100.0, 0.05, 2 + seed % 3), 44100.0);
            else
            {
                rig.proc.loadKit (kits[(size_t) random.nextInt ((int) kits.size())]);
                for (int i = 0; i < 4000 && rig.proc.isAnalyzing(); ++i) pumpMessages (2);
                pumpMessages (30);
            }
            auto& all = rig.proc.getParameters();
            // The effects' own switches come up often enough to matter; volumes don't all go to nothing
            const auto turn = [&] (juce::AudioProcessorParameter* parameter) { parameter->setValueNotifyingHost (random.nextFloat()); };
            std::vector<juce::AudioProcessorParameter*> effects;
            for (auto* parameter : all)
            {
                if (auto* named = dynamic_cast<juce::AudioProcessorParameterWithID*> (parameter); named != nullptr && (named->paramID.startsWith ("fx") || named->paramID.startsWith ("return")))
                    effects.push_back (parameter);
                if (random.nextInt (3) == 0)
                    turn (parameter);
            }
            // From 1000 on with what came after 0.8.0: one-shots, modulation and the DAW channels
            if (seed >= 1000)
            {
                if (random.nextInt (3) == 0)
                    giveOneShots (rig, 1 + random.nextInt (4), random.nextFloat());
                if (random.nextInt (4) != 0)
                    for (int p = 0; p < numPads; ++p)
                        rig.proc.changeModulation (p, [&] (PadModulation& m)
                        {
                            for (auto& source : m.amount)
                                for (auto& a : source)
                                    if (random.nextInt (4) == 0)
                                        a = random.nextFloat() * 2.0f - 1.0f;
                            for (int k = 0; k < numModKnobs; ++k)
                                if (const int choices = modKnobInfo ((ModKnob) k).choices; random.nextBool())
                                    m.knob[(size_t) k] = choices > 0 ? (float) random.nextInt (choices) : random.nextFloat();
                        });
                if (random.nextBool())
                    openChannels (rig);
                if (random.nextBool())
                {
                    rig.proc.randomizePattern();
                    for (int k = 0; k < 40; ++k)
                    {
                        const int pad = random.nextInt (numPads), at = random.nextInt (numSteps);
                        auto step = rig.proc.getSequencerStep (pad, at);
                        const auto lock = (StepLock) random.nextInt (numStepLocks);
                        step.on = true;
                        step.locks[lock] = modFromKnob (lock, random.nextFloat());
                        rig.proc.setSequencerStep (pad, at, step);
                    }
                }
            }
            const int slots = random.nextInt (4) == 0 ? 0 : fx::numAllSlots;
            for (int i = 0; i < slots; ++i)
                if (random.nextInt (3) != 0)
                    put (rig, i, 1 + random.nextInt (fx::numTypes - 1), random.nextInt (5));
            rig.proc.setSequencerBpm (60.0 + random.nextInt (140));
            rig.proc.setSequencerPlaying (random.nextBool());
            const int every = juce::jmax (1, (int) (sr * (0.002 + 0.05 * random.nextDouble()) / block));
            int number = 0;
            rig.beforeBlock = [&] (int, int)
            {
                if (number++ % every != 0)
                    return;
                turn (random.nextInt (2) == 0 ? effects[(size_t) random.nextInt ((int) effects.size())] : all[random.nextInt (all.size())]);
            };
            std::vector<MidiHit> hits;
            const int length = (int) (2.0 * sr);
            for (int k = 0; k < 90; ++k)
                hits.push_back (Rig::on (random.nextInt (numPads), k * length / 90, 0.2f + 0.8f * random.nextFloat()));
            const auto out = rig.render (length, hits);
            Hash h;
            h.add (out);
            double power = 0.0;
            for (int i = 0; i < out.getNumSamples(); ++i)
                power += (double) out.getSample (0, i) * out.getSample (0, i);
            std::cout << "seed " << seed << " " << sr << " " << block << " " << juce::String::toHexString ((juce::int64) h.h) << " rms " << juce::String (std::sqrt (power / out.getNumSamples()), 4) << std::endl;
        }
        return 0;
    }

    double totalCycles = 0.0;
    for (const auto& s : scenarios())
    {
        if (only.isNotEmpty() && ! s.name.containsIgnoreCase (only))
            continue;
        double cycles = 1.0e18, instructions = 0.0;
        juce::uint64 print = 0;
        for (int pass = 0; pass < (args.containsOption ("--quick") ? 1 : 2); ++pass)
        {
            Rig rig (s.sr, s.block);
            rig.proc.setMasterBypassForTests (false);
            rig.load (hitLoop (24, 0.4, 48000.0, 0.05, 2), 48000.0);
            for (int p = 0; p < numPads; ++p)
                rig.set ("decay" + juce::String (p), 0.5f);
            if (s.setUp)
                s.setUp (rig);
            std::vector<MidiHit> hits;
            if (s.hits)
                for (int k = 0; k < (int) (seconds * 4); ++k)
                    for (int p = 0; p < numPads; ++p)
                        hits.push_back (Rig::on (p, k * (int) (s.sr / 4) + p * 37, 0.4f + 0.6f * (float) ((k + p) % 4) / 3.0f));
            int number = 0;
            if (s.each)
                rig.beforeBlock = [&] (int, int) { s.each (rig, number++); };
            rig.proc.setSequencerBpm (127.0);
            rig.render ((int) s.sr / 2, { Rig::on (0) });
            const auto a = usage();
            const auto out = rig.render ((int) (seconds * s.sr), hits);
            const auto b = usage();
            if (b.cycles - a.cycles < cycles)
            {
                cycles = b.cycles - a.cycles;
                instructions = b.instructions - a.instructions;
            }
            Hash h;
            h.add (out);
            if (pass > 0 && h.h != print)
                std::cout << "(not the same twice) ";
            print = h.h;
        }
        totalCycles += cycles;
        std::cout << s.name.paddedRight (' ', 38) << juce::String (cycles / seconds / 3.2e9 * 100.0, 2).paddedLeft (' ', 6) << "%  "
                  << juce::String (instructions / seconds / 1.0e6, 0).paddedLeft (' ', 5) << " M/s  " << juce::String::toHexString ((juce::int64) print) << std::endl;
    }
    return 0;
}
