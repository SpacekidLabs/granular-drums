#pragma once

#include <JuceHeader.h>

#include "SampleData.h"

// Loads and analyses files on its own thread. The latest request wins.
class AnalysisEngine : private juce::Thread
{
public:
    AnalysisEngine();
    ~AnalysisEngine() override;

    struct Result
    {
        SampleData::Ptr sample;  // null if the file couldn't be loaded
        juce::String error;
    };

    static constexpr double maxSeconds = 600.0;

    void startAnalysis (const juce::File& audioFile);
    void cancel();

    // True until the result has been taken
    bool isAnalyzing() const { return analyzing.load(); }
    float getProgress() const { return progress.load(); }

    // Called on the analysis thread when a result is waiting
    std::function<void()> onResultReady;
    bool takeResult (Result&);

    // Reads a whole file; returns an empty error on success
    juce::String readFile (const juce::File&, SampleData&, const std::function<bool (float)>& keepGoing);

private:
    void run() override;

    std::atomic<bool> analyzing { false };
    std::atomic<float> progress { 0.0f };

    juce::CriticalSection lock;
    juce::File requestedFile;
    bool hasRequest = false;
    int request = 0; // counts up; results of older ones are dropped
    std::unique_ptr<Result> result;

    juce::AudioFormatManager formatManager;
    RegionAnalysisEngine regionEngine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnalysisEngine)
};
