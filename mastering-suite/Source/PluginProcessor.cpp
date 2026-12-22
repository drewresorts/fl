#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace kwad
{
using namespace juce;

MasterProcessor::MasterProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", AudioChannelSet::stereo())
                                       .withOutput ("Output", AudioChannelSet::stereo())),
      state (*this, nullptr, "KwadMaster", createParameterLayout())
{
    engine.tap = this;
}

bool MasterProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainInputChannelSet() == AudioChannelSet::stereo()
        && l.getMainOutputChannelSet() == AudioChannelSet::stereo();
}

void MasterProcessor::prepareToPlay (double sampleRate, int)
{
    rate = sampleRate;
    engine.prepare (sampleRate, reader.read());
    setLatencySamples (engine.getLatency());
    wasPlaying = false;
}

void MasterProcessor::reset()
{
    engine.reset (reader.read());
}

void MasterProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)         { run (buffer, false); }
void MasterProcessor::processBlockBypassed (AudioBuffer<float>& buffer, MidiBuffer&) { run (buffer, true); }

void MasterProcessor::run (AudioBuffer<float>& buffer, bool forceBypass)
{
    ScopedNoDenormals noDenormals;
    if (buffer.getNumChannels() < 2 || buffer.getNumSamples() == 0)
        return;

    auto p = reader.read();
    p.bypass = p.bypass || forceBypass;

    // Listening aids must never end up in an exported file.
    if (isNonRealtime())
        p.gainMatch = false;
    else
        p.multiband.solo = solo.load();

    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            const bool playing = pos->getIsPlaying();
            if (playing && ! wasPlaying)
                engine.resetMeters();       // integrated loudness starts with the song
            wasPlaying = playing;
        }

    engine.setParams (p);
    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), buffer.getNumSamples());
}

void MasterProcessor::preChain (const float* l, const float* r, int n)
{
    for (int i = 0; i < n; ++i)
        before.push (0.5f * (l[i] + r[i]));
}

void MasterProcessor::postChain (const float* l, const float* r, int n)
{
    for (int i = 0; i < n; ++i)
    {
        after.push (0.5f * (l[i] + r[i]));
        scopeLeft.push (l[i]);
        scopeRight.push (r[i]);
    }
}

//==============================================================================
void MasterProcessor::getStateInformation (MemoryBlock& dest)
{
    if (const auto xml = state.copyState().createXml())
        copyXmlToBinary (*xml, dest);
}

void MasterProcessor::setStateInformation (const void* data, int size)
{
    if (const auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
            state.replaceState (ValueTree::fromXml (*xml));
}

void MasterProcessor::changeParameter (const char* pid, float value)
{
    if (auto* p = state.getParameter (pid))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    }
}

void MasterProcessor::loadPreset (int index)
{
    const auto& all = factoryPresets();
    if (! isPositiveAndBelow (index, (int) all.size()))
        return;
    const auto& preset = all[(size_t) index];

    for (auto* base : getParameters())
    {
        auto* p = dynamic_cast<RangedAudioParameter*> (base);
        // Input trim suits the mix, and bypass and gain match are monitoring choices.
        if (p == nullptr || p->paramID == id::bypass || p->paramID == id::match || p->paramID == id::in_gain)
            continue;

        float target = p->getDefaultValue();
        for (const auto& v : preset.values)
            if (p->paramID == v.first)
                target = p->convertTo0to1 (v.second);

        if (! approximatelyEqual (p->getValue(), target))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (target);
            p->endChangeGesture();
        }
    }
    state.state.setProperty ("preset", preset.name, nullptr);
}

void MasterProcessor::switchComparison()
{
    const auto current = state.copyState();
    const float bypassed = *state.getRawParameterValue (id::bypass), matched = *state.getRawParameterValue (id::match);

    // The first switch starts B as a copy of A.
    if (otherSlot.isValid())
        state.replaceState (otherSlot.createCopy());
    otherSlot = current;
    showingB = ! showingB;

    changeParameter (id::bypass, bypassed);
    changeParameter (id::match, matched);
}

void MasterProcessor::startLearning()
{
    engine.restartLearn();
    engine.telemetry.learnSeconds = 0.0f;
    learning = true;
}

String MasterProcessor::finishLearning()
{
    learning = false;
    const float seconds = engine.telemetry.learnSeconds, measured = engine.telemetry.learnLufs;
    if (seconds < minLearnSeconds || measured < -60.0f)
        return "Not enough audio. Play the loudest part.";

    const float target = *state.getRawParameterValue (id::target), gain = *state.getRawParameterValue (id::lim_gain);
    const float wanted = gain + target - measured, applied = jlimit (0.0f, 24.0f, wanted);
    changeParameter (id::lim_gain, applied);
    changeParameter (id::lim_on, 1.0f);

    if (wanted < -0.1f) return "Already louder. Lower the input.";
    if (wanted > 24.1f) return "Mix is very quiet. Raise the input.";
    return "Limiter gain set to " + String (applied, 1) + " dB";
}

AudioProcessorEditor* MasterProcessor::createEditor() { return new MasterEditor (*this); }
} // namespace kwad

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new kwad::MasterProcessor(); }
