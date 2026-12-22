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

void AnalysisEngine::startAnalysis (const juce::File& audioFile) { start ({ audioFile, nullptr, 0, audioFile.getFileName() }); }
void AnalysisEngine::startAnalysis (const juce::File& audioFile, const juce::String& name) { start ({ audioFile, nullptr, 0, name }); }
void AnalysisEngine::startAnalysis (const void* data, size_t size, const juce::String& name) { start ({ {}, data, size, name }); }

void AnalysisEngine::start (Request newRequest)
{
    {
        const juce::ScopedLock sl (lock);
        requested = std::move (newRequest);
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
    return read (std::unique_ptr<juce::AudioFormatReader> (formatManager.createReaderFor (file)), file.getFileName(), sample, keepGoing);
}

juce::String AnalysisEngine::read (std::unique_ptr<juce::AudioFormatReader> reader, const juce::String& name, SampleData& sample, const std::function<bool (float)>& keepGoing)
{
    if (reader == nullptr || reader->numChannels == 0 || ! (reader->sampleRate > 0.0))
        return "Can't read " + name;
    if (reader->lengthInSamples <= 1)
        return name + " is empty";
    if ((double) reader->lengthInSamples > maxSeconds * reader->sampleRate)
        return name + " is too long (" + juce::String (juce::roundToInt (maxSeconds / 60.0)) + " minutes at most)";

    const int numSamples = (int) reader->lengthInSamples;
    const int channels = (int) juce::jmin (2u, reader->numChannels);
    sample.sampleRate = reader->sampleRate;
    sample.name = name;
    sample.buffer.setSize (channels, numSamples);

    constexpr int chunk = 1 << 18;
    for (int pos = 0; pos < numSamples; pos += chunk)
    {
        if (! keepGoing ((float) pos / (float) numSamples))
            return "Cancelled";
        if (! reader->read (&sample.buffer, pos, juce::jmin (chunk, numSamples - pos), pos, true, true))
            return "Can't read " + name;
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
        Request wanted;
        int current = 0;
        {
            const juce::ScopedLock sl (lock);
            if (hasRequest)
            {
                wanted = requested;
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
            auto keepGoing = [&] (float p)
            {
                progress = p * 0.7f;
                return stillWanted();
            };
            finished.error = wanted.data == nullptr
                ? read (std::unique_ptr<juce::AudioFormatReader> (formatManager.createReaderFor (wanted.file)), wanted.name, *sample, keepGoing)
                : read (std::unique_ptr<juce::AudioFormatReader> (formatManager.createReaderFor (std::make_unique<juce::MemoryInputStream> (wanted.data, wanted.size, false))),
                        wanted.name, *sample, keepGoing);

            if (finished.error.isEmpty() && stillWanted())
            {
                progress = 0.7f;
                sample->markers = regionEngine.findRegions (sample->buffer, sample->sampleRate);
                sample->profile = SourceProfile (sample->buffer, sample->sampleRate);
                progress = 0.8f;
                sample->encoded = SampleCodec::encode (sample->buffer, sample->sampleRate);
                finished.sample = std::move (sample);
            }
        }
        catch (const std::bad_alloc&)
        {
            finished = {};
            finished.error = "Not enough memory for " + wanted.name;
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
