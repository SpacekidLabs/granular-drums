#include "TestHelpers.h"
#include "../Source/PluginEditor.h"

using namespace gdtest;

class SourceCharacterTests : public juce::UnitTest
{
public:
    SourceCharacterTests() : UnitTest ("Source character") {}

    static bool same (const Buffer& a, const Buffer& b)
    {
        if (a.getNumSamples() != b.getNumSamples() || a.getNumChannels() != b.getNumChannels())
            return false;
        for (int ch = 0; ch < a.getNumChannels(); ++ch)
            for (int i = 0; i < a.getNumSamples(); ++i)
                if (a.getSample (ch, i) != b.getSample (ch, i))
                    return false;
        return true;
    }

    static std::vector<int> starts (Rig& rig)
    {
        std::vector<int> s;
        for (int p = 0; p < numPads; ++p)
            s.push_back (rig.proc.getPadRegion (p).sampleIndex);
        return s;
    }

    static std::vector<MidiHit> everyPad (int apart)
    {
        std::vector<MidiHit> hits;
        for (int p = 0; p < numPads; ++p)
            hits.push_back (Rig::on (p, p * apart));
        return hits;
    }

    static bool finite (const Buffer& b)
    {
        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            for (int i = 0; i < b.getNumSamples(); ++i)
                if (! std::isfinite (b.getSample (ch, i)))
                    return false;
        return true;
    }

    // How a whole kit is spread over the spectrum: the pads' hits in thirds of an octave, dB,
    // level taken out, nothing further than 50 dB below the strongest
    static std::vector<float> kitColour (Rig& rig)
    {
        std::vector<double> power;
        for (int pad = 0; pad < numPads; ++pad)
        {
            const auto hit = rig.proc.renderPad (pad);
            const Spectrum s (hit, 0, 14, 48000.0);
            const double whole = s.band (40.0, 16000.0) + 1.0e-20;
            size_t i = 0;
            for (double f = 50.0; f < 12000.0; f *= std::pow (2.0, 1.0 / 3.0), ++i)
            {
                if (power.size() <= i)
                    power.push_back (0.0);
                power[i] += s.band (f, f * std::pow (2.0, 1.0 / 3.0)) / whole;
            }
        }
        const double strongest = *std::max_element (power.begin(), power.end());
        std::vector<float> bands;
        float mean = 0.0f;
        for (const double p : power)
        {
            bands.push_back ((float) (10.0 * std::log10 (juce::jmax (p / strongest, 1.0e-5))));
            mean += bands.back() / (float) power.size();
        }
        for (auto& b : bands)
            b -= mean;
        return bands;
    }

    static float distance (const std::vector<float>& a, const std::vector<float>& b)
    {
        float sum = 0.0f;
        for (size_t i = 0; i < a.size(); ++i)
            sum += (a[i] - b[i]) * (a[i] - b[i]);
        return std::sqrt (sum / (float) a.size());
    }

    void runTest() override
    {
        const auto kits = kitsAfterInit();
        const auto loop = hitLoop (24, 0.4, 48000.0, 0.05, 2);

        beginTest ("A new instance is Classic, and Character comes after all the older parameters");
        {
            Rig rig;
            expectEquals (rig.get ("character"), 0.0f);
            expect (! rig.proc.isSourceCharacter());
            // Newer: the mixer's sends (a level for each pad, four controls and three slots each) and the pads' own one-shots
            const int newer = fx::numSends * (numPads + 4 + fx::numSendSlots * 8) + numPads * 4 + numPads + fx::numSends;
            auto* last = dynamic_cast<juce::AudioProcessorParameterWithID*> (rig.proc.getParameters()[rig.proc.getParameters().size() - 1 - newer]);
            expect (last != nullptr && last->paramID == "character");
            expectEquals (last->getText (0.0f, 0), juce::String ("Classic"));
            expectEquals (last->getText (1.0f, 0), juce::String ("Source"));
        }

        beginTest ("Your own sound: Source moves the pads to slices that suit them, Classic puts them back exactly");
        {
            Rig rig, never;
            expect (rig.load (loop, 48000.0));
            expect (never.load (loop, 48000.0));
            const auto classic = starts (rig);

            rig.set ("character", 1.0f);
            const auto source = starts (rig);
            expect (source != classic);
            auto brightness = [&] (int pad)
            {
                const auto sound = rig.proc.getPlayedSound (pad);
                Buffer start (1, 2048);
                start.clear();
                start.addFrom (0, 0, sound->audio(), 0, 0, juce::jmin (1920, sound->audio().getNumSamples()));
                return Spectrum (start, 0, 11, 48000.0).centroid();
            };
            for (int i = 0; i < 4; ++i)
                expect (brightness (i) < brightness (8 + i), "kick " + juce::String (i + 1) + " darker than hat " + juce::String (i + 1));

            rig.set ("character", 0.0f);
            expect (starts (rig) == classic);
            expect (same (rig.render (16 * 9600, everyPad (9600)), never.render (16 * 9600, everyPad (9600))), "as if never switched");
        }

        beginTest ("Kits and rolled pads keep their slices in both");
        {
            Rig rig;
            for (const auto& kit : kits)
            {
                expect (rig.proc.loadKit (kit, true).isEmpty());
                const auto classic = starts (rig);
                rig.set ("character", 1.0f);
                expect (starts (rig) == classic, kit.name);
                rig.set ("character", 0.0f);
            }
            expect (rig.load (loop, 48000.0));
            rig.set ("character", 1.0f);
            rig.proc.randomizeAllPads();
            const auto rolled = starts (rig);
            rig.set ("character", 0.0f);
            expect (starts (rig) == rolled);
        }

        beginTest ("A new selection moves the slices of both");
        {
            Rig rig;
            expect (rig.load (loop, 48000.0));
            rig.set ("character", 1.0f);
            const auto whole = starts (rig);
            rig.set ("selectionStart", 0.5f);
            rig.proc.updateActiveSlices();
            const int half = rig.proc.getSample()->buffer.getNumSamples() / 2;
            for (int p = 0; p < numPads; ++p)
                expect (rig.proc.getPadRegion (p).sampleIndex + rig.proc.getPadRegion (p).lengthInSamples > half);
            rig.set ("character", 0.0f);
            for (int p = 0; p < numPads; ++p)
                expect (rig.proc.getPadRegion (p).sampleIndex + rig.proc.getPadRegion (p).lengthInSamples > half);
            rig.set ("selectionStart", 0.0f);
            rig.proc.updateActiveSlices();
            rig.set ("character", 1.0f);
            expect (starts (rig) == whole);
        }

        beginTest ("Sessions and kits from before open as Classic, whatever was chosen");
        {
            Rig rig;
            rig.set ("character", 1.0f);
            juce::MemoryBlock old;
            expect (juce::File (GD_TEST_DATA).getChildFile ("state-0836c64.bin").loadFileAsData (old));
            rig.proc.setStateInformation (old.getData(), (int) old.getSize());
            expectEquals (rig.get ("character"), 0.0f);

            rig.set ("character", 1.0f);
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            expectEquals (rig.get ("character"), 0.0f);
        }

        beginTest ("A session and a kit bring Source and its slices back");
        {
            Rig rig;
            expect (rig.load (writeWav ("loop24.wav", loop, 48000.0, 24))); // sessions keep 24 bits
            rig.set ("character", 1.0f);
            rig.proc.randomizePad (3); // one pad by hand, the others from the file
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            const auto file = tempDir().getChildFile (juce::String ("source") + GranularDrumsProcessor::kitExtension);
            expect (rig.proc.saveKit (file).isEmpty());

            Rig session, kit;
            session.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (kit.proc.loadKit (file, true).isEmpty());
            const auto here = rig.render (16 * 9600, everyPad (9600));
            for (auto* other : { &session, &kit })
            {
                expectEquals (other->get ("character"), 1.0f);
                expect (starts (*other) == starts (rig));
                // A saved knob loses its last digit, in Classic as well: far below hearing
                auto difference = other->render (16 * 9600, everyPad (9600));
                for (int ch = 0; ch < 2; ++ch)
                    difference.addFrom (ch, 0, here, ch, 0, here.getNumSamples(), -1.0f);
                expect (db (difference.getMagnitude (0, difference.getNumSamples())) < -120.0f);
            }
            rig.set ("character", 0.0f);
            session.set ("character", 0.0f);
            expect (starts (session) == starts (rig));
            file.deleteFile();
        }

        beginTest ("Slices that are nearly the same don't swap when a session opens");
        {
            Rig rig, session;
            expect (rig.load (loop, 48000.0)); // 32-bit float, which the session rounds
            rig.set ("character", 1.0f);
            juce::MemoryBlock state;
            rig.proc.getStateInformation (state);
            session.proc.setStateInformation (state.getData(), (int) state.getSize());
            expect (starts (session) == starts (rig));
        }

        beginTest ("Undo takes back the switch");
        {
            Rig rig;
            expect (rig.load (loop, 48000.0));
            const auto classic = starts (rig);
            auto* p = rig.proc.getAPVTS().getParameter ("character");
            p->beginChangeGesture();
            p->setValueNotifyingHost (1.0f);
            p->endChangeGesture();
            expect (starts (rig) != classic);
            rig.proc.undo();
            expectEquals (rig.get ("character"), 0.0f);
            expect (starts (rig) == classic);
        }

        beginTest ("Switching leaves the hits that are ringing alone");
        {
            Rig stays, switches;
            for (auto* rig : { &stays, &switches })
            {
                expect (rig->proc.loadKit (kits[0], true).isEmpty());
                rig->proc.setSequencerPlaying (false);
            }
            switches.beforeBlock = [&] (int pos, int) { if (pos >= 2048) switches.set ("character", 1.0f); };
            const std::vector<MidiHit> hits { Rig::on (0, 0), Rig::on (4, 700), Rig::on (12, 1500) };
            expect (same (stays.render (24000, hits), switches.render (24000, hits)));
            expect (switches.proc.isSourceCharacter());
        }

        beginTest ("Kits made of different sounds are further apart in Source than in Classic");
        {
            const auto names = GranularDrumsProcessor::getFactorySounds();
            const juce::StringArray sounds { "Water 1", "Synth 49", "Drum Loop 2", "Object 1", "Melodic Loop 3" };
            std::vector<std::vector<float>> kitColours[2];
            for (const auto& sound : sounds)
            {
                Rig rig;
                rig.proc.loadFactorySound (names.indexOf (sound));
                for (int i = 0; i < 10000 && rig.proc.isAnalyzing(); ++i)
                    pumpMessages (2);
                pumpMessages (20);
                rig.set ("variation", 0.0f);
                for (int c = 0; c < 2; ++c)
                {
                    rig.set ("character", (float) c);
                    kitColours[c].push_back (kitColour (rig));
                }
            }
            float apart[2] = {};
            for (int c = 0; c < 2; ++c)
                for (size_t a = 0; a < 5; ++a)
                    for (size_t b = 0; b < a; ++b)
                        apart[c] += distance (kitColours[c][a], kitColours[c][b]) / 10.0f;
            logMessage ("Classic " + juce::String (apart[0], 1) + " dB, Source " + juce::String (apart[1], 1) + " dB");
            expect (apart[1] > apart[0] * 1.15f);
        }

        beginTest ("Source is as loud as Classic, with every factory kit");
        {
            Rig rig;
            for (const auto& kit : kits)
            {
                expect (rig.proc.loadKit (kit, true).isEmpty());
                float level[2] = {};
                for (int c = 0; c < 2; ++c)
                {
                    rig.set ("character", (float) c);
                    const auto audio = rig.proc.renderLoop();
                    expect (finite (audio));
                    level[c] = db (rms (audio, 0, audio.getNumSamples()));
                }
                logMessage (kit.name + ": " + juce::String (level[1] - level[0], 1) + " dB");
                expectWithinAbsoluteError (level[1], level[0], 4.0f);
            }
        }

        beginTest ("Any sound is safe: silence, a click, very short, hot, 44.1 and 96 kHz");
        {
            Buffer silence (1, 48000), clickOnly (2, 48000), brief (1, 300);
            silence.clear();
            clickOnly.clear();
            clickOnly.setSample (0, 100, 1.0f);
            for (int i = 0; i < 300; ++i)
                brief.setSample (0, i, (float) std::sin (i * 0.3));
            for (const auto& [audio, rate] : { std::pair { silence, 48000.0 }, { clickOnly, 48000.0 }, { brief, 48000.0 }, { noise (2.0, 44100.0, 4.0f), 44100.0 },
                                               { sine (60.0, 2.0, 96000.0, 0.9f, 2), 96000.0 }, { sine (9000.0, 2.0, 96000.0), 96000.0 } })
            {
                Rig rig (rate, 256);
                rig.load (audio, rate, "odd.wav");
                rig.set ("character", 1.0f);
                for (int pad = 0; pad < numPads; ++pad)
                    rig.set ("body" + juce::String (pad), 1.0f);
                const auto out = rig.render (16 * 4000, everyPad (4000));
                expect (finite (out));
                expect (out.getMagnitude (0, out.getNumSamples()) < 8.0f, "peak " + juce::String (out.getMagnitude (0, out.getNumSamples())));
            }
        }

        beginTest ("The body plays the slice's own notes");
        {
            // A chord of 100, 150 and 330 Hz: the kick's body keeps its intervals
            Buffer chord (1, 24000);
            for (int i = 0; i < chord.getNumSamples(); ++i)
                chord.setSample (0, i, (float) (0.2 * (std::sin (0.0130899694 * i) + std::sin (0.0196349541 * i) + std::sin (0.0431968990 * i))));
            const auto body = SourceCharacter::findBody (chord, 48000.0, 50.0);
            expectEquals (body.size, 3);
            expectWithinAbsoluteError (body.ratio[0], 1.0, 0.02);
            expectWithinAbsoluteError (body.ratio[1], 1.5, 0.03);
            expectWithinAbsoluteError (body.ratio[2], 3.3, 0.06);
            double energy = 0.0;
            for (const double l : body.level)
                energy += l * l;
            expectWithinAbsoluteError (energy, 1.0, 1.0e-6);
        }

        beginTest ("The window: the switch, the pad panel's cutoff and the slice numbers follow it");
        {
            Rig rig;
            expect (rig.proc.loadKit (kits[0], true).isEmpty());
            std::unique_ptr<juce::AudioProcessorEditor> editor (rig.proc.createEditor());
            pumpMessages (300);

            std::function<void (juce::Component&, std::vector<juce::Component*>&)> all = [&] (juce::Component& c, std::vector<juce::Component*>& found)
            {
                for (auto* child : c.getChildren())
                {
                    found.push_back (child);
                    all (*child, found);
                }
            };
            std::vector<juce::Component*> parts;
            all (*editor, parts);
            juce::Button* source = nullptr;
            juce::Slider* cutoff = nullptr;
            for (auto* c : parts)
            {
                if (auto* b = dynamic_cast<juce::Button*> (c); b != nullptr && b->getTitle() == "Character Source")
                    source = b;
                if (auto* s = dynamic_cast<juce::Slider*> (c); s != nullptr && s->getTitle() == "Cutoff" && cutoff == nullptr)
                    cutoff = s;
            }
            expect (source != nullptr && cutoff != nullptr);
            if (source == nullptr || cutoff == nullptr)
                return;

            const auto classicText = cutoff->getTextFromValue (cutoff->getValue());
            const double parameter = cutoff->getValue();
            source->triggerClick();
            pumpMessages (500);
            expect (rig.proc.isSourceCharacter());
            expect (source->getToggleState());
            const auto sourceText = cutoff->getTextFromValue (cutoff->getValue());
            logMessage ("Cutoff " + classicText + " -> " + sourceText);
            expect (sourceText != classicText);
            expectEquals (cutoff->getValue(), parameter, "the parameter itself stays");
            // What is typed is what is heard
            expectWithinAbsoluteError (cutoff->getValueFromText (sourceText) / parameter, 1.0, 0.02);
            expect (rig.proc.canUndo());
            rig.proc.undo();
            pumpMessages (500);
            expectEquals (cutoff->getTextFromValue (cutoff->getValue()), classicText);
        }
    }
};

static SourceCharacterTests sourceCharacterTests;
