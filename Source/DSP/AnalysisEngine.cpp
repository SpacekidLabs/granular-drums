#include "AnalysisEngine.h"
#include <cmath>

AnalysisEngine::AnalysisEngine()
    : Thread ("Granular Drums analysis")
{
    formatManager.registerBasicFormats();
}

AnalysisEngine::~AnalysisEngine()
{
    cancel();
    stopThread (-1);
}

void AnalysisEngine::startAnalysis (const juce::File& audioFile)
{
    {
        const juce::ScopedLock sl (lock);
        requestedFile = audioFile;
        hasRequest = true;
        ++request;
        result.reset();
        analyzing = true;
        progress = 0.0f;
    }

    if (! isThreadRunning())
        startThread();
    notify();
}

void AnalysisEngine::cancel()
{
    const juce::ScopedLock sl (lock);
    hasRequest = false;
    ++request;
    result.reset();
    analyzing = false;
}

bool AnalysisEngine::takeResult (Result& destination)
{
    const juce::ScopedLock sl (lock);
    if (result == nullptr)
        return false;

    destination = std::move (*result);
    result.reset();
    analyzing = hasRequest;
    return true;
}

juce::String AnalysisEngine::readFile (const juce::File& file, SampleData& sample, const std::function<bool (float)>& keepGoing)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr || reader->numChannels == 0 || ! (reader->sampleRate > 0.0))
        return "Can't read " + file.getFileName();
    if (reader->lengthInSamples <= 1)
        return file.getFileName() + " is empty";
    if ((double) reader->lengthInSamples > maxSeconds * reader->sampleRate)
        return file.getFileName() + " is too long (" + juce::String (juce::roundToInt (maxSeconds / 60.0)) + " minutes at most)";

    const int numSamples = (int) reader->lengthInSamples;
    const int channels = (int) juce::jmin (2u, reader->numChannels);
    sample.sampleRate = reader->sampleRate;
    sample.name = file.getFileName();
    sample.buffer.setSize (channels, numSamples);

    constexpr int chunk = 1 << 18;
    for (int pos = 0; pos < numSamples; pos += chunk)
    {
        if (! keepGoing ((float) pos / (float) numSamples))
            return "Cancelled";
        if (! reader->read (&sample.buffer, pos, juce::jmin (chunk, numSamples - pos), pos, true, true))
            return "Can't read " + file.getFileName();
    }

    for (int ch = 0; ch < channels; ++ch)
    {
        auto* data = sample.buffer.getWritePointer (ch);
        for (int i = 0; i < numSamples; ++i)
            if (! std::isfinite (data[i]))
                data[i] = 0.0f;
    }
    return {};
}

void AnalysisEngine::run()
{
    while (! threadShouldExit())
    {
        juce::File file;
        int current = 0;
        {
            const juce::ScopedLock sl (lock);
            if (hasRequest)
            {
                file = requestedFile;
                current = request;
                hasRequest = false;
            }
        }

        if (current == 0)
        {
            wait (-1);
            continue;
        }

        auto stillWanted = [this, current]
        {
            const juce::ScopedLock sl (lock);
            return request == current && ! threadShouldExit();
        };

        Result finished;
        try
        {
            auto sample = std::make_shared<SampleData>();
            finished.error = readFile (file, *sample, [&] (float p)
            {
                progress = p * 0.7f;
                return stillWanted();
            });

            if (finished.error.isEmpty() && stillWanted())
            {
                progress = 0.7f;
                sample->markers = regionEngine.findRegions (sample->buffer, sample->sampleRate);
                progress = 0.8f;
                sample->encoded = SampleCodec::encode (sample->buffer, sample->sampleRate);
                finished.sample = std::move (sample);
            }
        }
        catch (const std::bad_alloc&)
        {
            finished = {};
            finished.error = "Not enough memory for " + file.getFileName();
        }

        bool deliver = false;
        {
            const juce::ScopedLock sl (lock);
            if (request == current && ! threadShouldExit())
            {
                result = std::make_unique<Result> (std::move (finished));
                progress = 1.0f;
                deliver = true;
            }
        }
        if (deliver && onResultReady)
            onResultReady();
    }
}
