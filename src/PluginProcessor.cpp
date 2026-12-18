#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
const juce::Identifier sampleNode { "Sample" };
const juce::Identifier propSelectedBite { "selectedBite" };
const juce::Identifier propName { "name" };
const juce::Identifier propPath { "path" };
const juce::Identifier propFlac { "flac" };
} // namespace

ChompProcessor::ChompProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "ChompState", chomp::param::createLayout())
{
    using namespace chomp::param;
    raw.coarse       = apvts.getRawParameterValue (coarse);
    raw.fine         = apvts.getRawParameterValue (fine);
    raw.gain         = apvts.getRawParameterValue (gain);
    raw.velocity     = apvts.getRawParameterValue (velocity);
    raw.voices       = apvts.getRawParameterValue (voices);
    raw.trigger      = apvts.getRawParameterValue (trigger);
    raw.release      = apvts.getRawParameterValue (release);
    raw.keys         = apvts.getRawParameterValue (keys);
    raw.rootNote     = apvts.getRawParameterValue (rootNote);
    raw.decayOn       = apvts.getRawParameterValue (decayOn);
    raw.decayShortest = apvts.getRawParameterValue (decayShortest);
    raw.decayLongest  = apvts.getRawParameterValue (decayLongest);
    raw.decayAmount   = apvts.getRawParameterValue (decayAmount);
    raw.pan           = apvts.getRawParameterValue (pan);

    for (int bite = 0; bite < numBites; ++bite)
        for (int field = 0; field < numBiteFields; ++field)
            raw.bites[(size_t) bite][(size_t) field] = apvts.getRawParameterValue (biteId (bite, (BiteField) field));

    formatManager.registerBasicFormats();
    startTimer (1000); // frees samples no longer used by any voice
}

ChompProcessor::~ChompProcessor()
{
    stopTimer();
}

bool ChompProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void ChompProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock);
}

EngineParams ChompProcessor::readParams() const noexcept
{
    EngineParams p;
    p.coarse       = juce::roundToInt (raw.coarse->load());
    p.fineCents    = raw.fine->load();
    p.gainDb       = raw.gain->load();
    p.pan          = raw.pan->load();
    p.velocitySens = raw.velocity->load();
    p.maxVoices    = juce::roundToInt (raw.voices->load());
    p.trigger      = raw.trigger->load() >= 0.5f ? chomp::param::TriggerMode::gate : chomp::param::TriggerMode::oneShot;
    p.releaseMs    = raw.release->load();
    p.keys         = (chomp::param::KeysMode) juce::roundToInt (raw.keys->load());
    p.rootNote     = juce::roundToInt (raw.rootNote->load());
    p.decayOn      = raw.decayOn->load() >= 0.5f;
    p.decayMs      = chomp::param::decayTimeMs (raw.decayShortest->load(), raw.decayLongest->load(),
                                                raw.decayAmount->load());

    using chomp::param::BiteField;
    for (size_t i = 0; i < p.bites.size(); ++i)
    {
        auto value = [&] (BiteField f) { return raw.bites[i][(size_t) f]->load(); };
        auto& b = p.bites[i];
        b.startNorm    = value (BiteField::start);
        b.endNorm      = value (BiteField::end);
        b.fadeInMs     = value (BiteField::fadeIn);
        b.fadeInCurve  = value (BiteField::fadeInCurve);
        b.fadeOutMs    = value (BiteField::fadeOut);
        b.fadeOutCurve = value (BiteField::fadeOutCurve);
        b.gainDb       = value (BiteField::gain);
        b.tune         = value (BiteField::tune);
        b.startRangeNorm = value (BiteField::startRange);
    }
    return p;
}

void ChompProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    // Pick up a newly loaded sample if the message thread isn't mid-swap.
    // Never block here: on contention, keep using the previous one for this block.
    {
        const juce::SpinLock::ScopedTryLockType lock (sampleLock);
        if (lock.isLocked() && audioThreadSample != currentSample)
            audioThreadSample = currentSample; // old one is still held by the pool
    }

    // Where the song is, so that random starts come out the same in every playback
    TransportInfo transport;
    if (auto* playHead = getPlayHead())
        if (const auto position = playHead->getPosition())
        {
            transport.playing = position->getIsPlaying();
            transport.bpm = position->getBpm().orFallback (120.0);
            if (const auto ppq = position->getPpqPosition())
                transport.ppq = *ppq;
            if (const auto samples = position->getTimeInSamples())
                transport.samples = *samples;
        }

    engine.process (buffer, midi, readParams(), audioThreadSample, transport);
}

// ---------------------------------------------------------------------------
// Sample management (message thread)
// ---------------------------------------------------------------------------

void ChompProcessor::setSample (SampleData::Ptr newSample)
{
    if (newSample != nullptr)
        samplePool.add (newSample);

    const juce::SpinLock::ScopedLockType lock (sampleLock);
    currentSample = std::move (newSample);
}

bool ChompProcessor::loadSampleFromFile (const juce::File& file)
{
    if (auto s = SampleData::fromFile (formatManager, file))
    {
        setSample (std::move (s));
        return true;
    }
    return false;
}

SampleData::Ptr ChompProcessor::getSample() const
{
    const juce::SpinLock::ScopedLockType lock (sampleLock);
    return currentSample;
}

int ChompProcessor::getSelectedBite() const
{
    return juce::jlimit (0, chomp::param::numBites - 1, (int) apvts.state.getProperty (propSelectedBite, 0));
}

void ChompProcessor::setSelectedBite (int bite)
{
    apvts.state.setProperty (propSelectedBite, bite, nullptr);
}

void ChompProcessor::timerCallback()
{
    const auto current = getSample();

    // Refcount 1 = only the pool holds it: no voice, no audio-thread pointer.
    for (int i = samplePool.size(); --i >= 0;)
    {
        auto* s = samplePool.getObjectPointerUnchecked (i); // raw pointer: must not bump the count
        if (s != current.get() && s->getReferenceCount() == 1)
            samplePool.remove (i);
    }
}

// ---------------------------------------------------------------------------
// State: parameters plus the sample itself (FLAC, 24-bit) so projects reopen
// even if the original file has moved. Binary ValueTree, not XML, because
// it stores the audio blob natively.
// ---------------------------------------------------------------------------

void ChompProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();

    if (const auto s = getSample())
    {
        juce::ValueTree node (sampleNode);
        node.setProperty (propName, s->name, nullptr);
        node.setProperty (propPath, s->sourcePath, nullptr);
        node.setProperty (propFlac, s->toFlacBlock(), nullptr);
        state.appendChild (node, nullptr);
    }

    juce::MemoryOutputStream out (destData, false);
    state.writeToStream (out);
}

void ChompProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto state = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! state.isValid() || ! state.hasType (apvts.state.getType()))
        return;

    SampleData::Ptr restored;
    if (auto node = state.getChildWithName (sampleNode); node.isValid())
    {
        const auto name = node[propName].toString();
        const auto path = node[propPath].toString();

        if (const auto* flac = node[propFlac].getBinaryData())
            restored = SampleData::fromFlacBlock (*flac, name, path);

        if (restored == nullptr && path.isNotEmpty()) // fall back to the original file
            restored = SampleData::fromFile (formatManager, juce::File (path));

        state.removeChild (node, nullptr);
    }

    apvts.replaceState (state);
    setSample (std::move (restored));
}

juce::AudioProcessorEditor* ChompProcessor::createEditor()
{
    return new ChompEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChompProcessor();
}
