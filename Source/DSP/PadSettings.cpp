#include "PadSettings.h"

KitSettingsReader::KitSettingsReader (juce::AudioProcessorValueTreeState& state)
{
    auto param = [&state] (const juce::String& id)
    {
        auto* p = state.getRawParameterValue (id);
        jassert (p != nullptr);
        return p;
    };

    for (int i = 0; i < numPads; ++i)
    {
        const juce::String n (i);
        auto& p = pads[(size_t) i];
        p.pitch = param ("pitch" + n);
        p.attack = param ("attack" + n);
        p.hold = param ("hold" + n);
        p.decay = param ("decay" + n);
        p.mono = param ("mono" + n);
        p.body = param ("body" + n);
        p.level = param ("level" + n);
        p.pan = param ("pan" + n);
        p.choke = param ("choke" + n);
        p.send = { param ("sendA" + n), param ("sendB" + n) };
        p.channel = param ("channel" + n);
        p.grainSize = param ("grainSize" + n);
        p.grainSpray = param ("grainSpray" + n);
        p.grainDensity = param ("grainDensity" + n);
        p.grainReverse = param ("grainReverse" + n);
        p.cutoff = param ("cutoff" + n);
        p.resonance = param ("resonance" + n);
        p.drive = param ("drive" + n);
        p.sampleStart = param ("sampleStart" + n);
        p.sampleEnd = param ("sampleEnd" + n);
        p.sampleFade = param ("sampleFade" + n);
        p.sampleGrains = param ("sampleGrains" + n);
    }

    globalPitch = param ("globalPitch");
    globalDecay = param ("globalDecay");
    variation = param ("variation");
    directToGrains = param ("directToGrains");
    filterSweepTime = param ("globalFilterSweepTime");
    pitchSweepDepth = param ("globalPitchSweepDepth");
    character = param ("character");
}

KitSettings KitSettingsReader::read() const
{
    KitSettings kit;
    for (size_t i = 0; i < kit.size(); ++i)
    {
        auto& s = kit[i];
        s.pitch = pads[i].pitch->load();
        s.pitchMacro = globalPitch->load();
        s.attackMs = pads[i].attack->load();
        s.holdMs = pads[i].hold->load();
        s.decayMacro = globalDecay->load();
        s.decay = pads[i].decay->load() * s.decayMacro;
        s.mono = pads[i].mono->load() > 0.5f;
        s.body = pads[i].body->load();
        s.level = juce::Decibels::decibelsToGain (pads[i].level->load(), silentLevelDb);
        s.pan = pads[i].pan->load();
        s.choke = juce::roundToInt (pads[i].choke->load());
        s.send = { pads[i].send[0]->load(), pads[i].send[1]->load() };
        s.channel = juce::roundToInt (pads[i].channel->load());
        s.grainSizeMs = pads[i].grainSize->load();
        s.grainSprayMs = pads[i].grainSpray->load();
        s.grainDensity = pads[i].grainDensity->load();
        s.cutoff = pads[i].cutoff->load();
        s.resonance = pads[i].resonance->load();
        s.drive = pads[i].drive->load();
        s.reverse = pads[i].grainReverse->load();
        s.variation = variation->load();
        s.directToGrains = directToGrains->load();
        s.filterSweepTime = filterSweepTime->load();
        s.pitchSweepDepth = pitchSweepDepth->load();
        s.source = character->load() > 0.5f;
        s.sampleStart = pads[i].sampleStart->load();
        s.sampleEnd = pads[i].sampleEnd->load();
        s.sampleFadeMs = pads[i].sampleFade->load();
        s.sampleGrains = pads[i].sampleGrains->load();
    }
    return kit;
}
