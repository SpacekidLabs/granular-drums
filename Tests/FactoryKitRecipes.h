#pragma once

#include <JuceHeader.h>

// Writes the factory kits into a folder (Kits/ in the source tree)
int makeFactoryKits (const juce::File& folder);

// Plays each factory kit for four bars into a WAV, and prints how loud it is
int renderFactoryKits (const juce::File& folder);
