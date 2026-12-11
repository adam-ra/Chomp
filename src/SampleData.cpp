#include "SampleData.h"

namespace
{
// Refuse absurdly long files rather than eating all the RAM. 20 minutes at 48 kHz.
constexpr juce::int64 maxFrames = 48000LL * 60 * 20;
} // namespace

SampleData::Ptr SampleData::fromReader (juce::AudioFormatReader& reader, const juce::String& name, const juce::String& path)
{
    if (reader.lengthInSamples <= 0 || reader.lengthInSamples > maxFrames || reader.sampleRate <= 0)
        return nullptr;

    Ptr s = new SampleData();
    const auto channels = (int) juce::jlimit (1u, 2u, reader.numChannels);
    s->audio.setSize (channels, (int) reader.lengthInSamples);
    reader.read (&s->audio, 0, (int) reader.lengthInSamples, 0, true, channels > 1);
    s->sampleRate = reader.sampleRate;
    s->name = name;
    s->sourcePath = path;
    s->computePeaks();
    return s;
}

SampleData::Ptr SampleData::fromFile (juce::AudioFormatManager& formats, const juce::File& file)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    if (reader == nullptr)
        return nullptr;
    return fromReader (*reader, file.getFileNameWithoutExtension(), file.getFullPathName());
}

SampleData::Ptr SampleData::fromFlacBlock (const juce::MemoryBlock& block, const juce::String& name, const juce::String& path)
{
    juce::FlacAudioFormat flac;
    auto* stream = new juce::MemoryInputStream (block, false);
    std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (stream, true));
    if (reader == nullptr)
        return nullptr;
    return fromReader (*reader, name, path);
}

juce::MemoryBlock SampleData::toFlacBlock() const
{
    juce::MemoryBlock block;
    juce::FlacAudioFormat flac;

    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
    const auto options = juce::AudioFormatWriterOptions{}
                             .withSampleRate (sampleRate)
                             .withNumChannels (audio.getNumChannels())
                             .withBitsPerSample (24);

    if (auto writer = flac.createWriterFor (stream, options))
    {
        writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
        writer.reset(); // flushes into block
    }

    return block;
}

void SampleData::computePeaks()
{
    const auto len = getLength();
    const auto numBlocks = (len + peakBlockSize - 1) / peakBlockSize;
    peakMin.assign ((size_t) numBlocks, 0.0f);
    peakMax.assign ((size_t) numBlocks, 0.0f);

    for (int b = 0; b < numBlocks; ++b)
    {
        const auto from = b * peakBlockSize;
        const auto num = juce::jmin (peakBlockSize, len - from);
        float lo = 0.0f, hi = 0.0f;

        for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            const auto range = juce::FloatVectorOperations::findMinAndMax (audio.getReadPointer (ch, from), num);
            lo = juce::jmin (lo, range.getStart());
            hi = juce::jmax (hi, range.getEnd());
        }

        peakMin[(size_t) b] = lo;
        peakMax[(size_t) b] = hi;
    }
}
