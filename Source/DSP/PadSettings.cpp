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
        pads[(size_t) i] = { param ("pitch" + n), param ("decay" + n), param ("mono" + n) };
    }

    globalPitch = param ("globalPitch");
    globalDecay = param ("globalDecay");
    grainSize = param ("globalGrainSize");
    grainSpray = param ("globalGrainSpray");
    filterRes = param ("globalFilterRes");
    reverse = param ("globalReverse");
    variation = param ("variation");
    directToGrains = param ("directToGrains");
    filterSweepTime = param ("globalFilterSweepTime");
    pitchSweepDepth = param ("globalPitchSweepDepth");
}

KitSettings KitSettingsReader::read() const
{
    KitSettings kit;
    for (size_t i = 0; i < kit.size(); ++i)
    {
        auto& s = kit[i];
        s.pitch = pads[i].pitch->load() + globalPitch->load();
        s.decay = pads[i].decay->load() * globalDecay->load();
        s.mono = pads[i].mono->load() > 0.5f;
        s.grainSizeMs = grainSize->load();
        s.grainSprayMs = grainSpray->load();
        s.filterRes = filterRes->load();
        s.reverse = reverse->load();
        s.variation = variation->load();
        s.directToGrains = directToGrains->load();
        s.filterSweepTime = filterSweepTime->load();
        s.pitchSweepDepth = pitchSweepDepth->load();
    }
    return kit;
}
