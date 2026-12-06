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
    void startAnalysis (const juce::File& audioFile, const juce::String& name);
    void startAnalysis (const void* audioFile, size_t size, const juce::String& name); // the data must outlive the engine
    void cancel();

    // True until the result has been taken
    bool isAnalyzing() const { return analyzing.load(); }
    float getProgress() const { return progress.load(); }

    // Called on the analysis thread when a result is waiting
    std::function<void()> onResultReady;
    bool takeResult (Result&);

    // Reads a whole file; returns an empty error on success
    juce::String readFile (const juce::File&, SampleData&, const std::function<bool (float)>& keepGoing);
    static juce::String read (std::unique_ptr<juce::AudioFormatReader>, const juce::String& name, SampleData&, const std::function<bool (float)>& keepGoing);

private:
    struct Request
    {
        juce::File file;
        const void* data = nullptr; // a file in memory, if it isn't null
        size_t size = 0;
        juce::String name;
    };
    void start (Request);
    void run() override;

    std::atomic<bool> analyzing { false };
    std::atomic<float> progress { 0.0f };

    juce::CriticalSection lock;
    Request requested;
    bool hasRequest = false;
    int request = 0; // counts up; results of older ones are dropped
    std::unique_ptr<Result> result;

    juce::AudioFormatManager formatManager;
    RegionAnalysisEngine regionEngine;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AnalysisEngine)
};
