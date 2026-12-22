#pragma once

#include <JuceHeader.h>
#include "RegionAnalysisEngine.h"
#include "SampleCodec.h"
#include "SourceCharacter.h"

// A loaded file and what the analysis found in it. Never changes once made, so any
// thread may keep a pointer to it.
struct SampleData
{
    using Ptr = std::shared_ptr<const SampleData>;

    juce::AudioBuffer<float> buffer;
    double sampleRate = 44100.0;
    juce::String name;
    std::vector<RegionMarker> markers;
    SourceProfile profile; // for Character: Source
    SampleCodec::Encoded encoded; // for the session; made once, since hosts save often
};
