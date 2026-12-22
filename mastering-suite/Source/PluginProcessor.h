#pragma once
#include "Parameters.h"
#include "Presets.h"

namespace kwad
{
/** The most recent audio, written by the audio thread and sampled by the editor. */
class RecentAudio
{
public:
    static constexpr uint32_t size = 8192;

    void push (float x) noexcept
    {
        const auto w = writePos.load (std::memory_order_relaxed);
        data[w % size].store (x, std::memory_order_relaxed);
        writePos.store (w + 1, std::memory_order_release);
    }

    /** Copies the latest n samples, oldest first. */
    void copyLatest (float* dest, uint32_t n) const noexcept
    {
        const auto end = writePos.load (std::memory_order_acquire);
        for (uint32_t i = 0; i < n; ++i)
            dest[i] = data[(end - n + i) % size].load (std::memory_order_relaxed);
    }

private:
    std::array<std::atomic<float>, size> data {};
    std::atomic<uint32_t> writePos { 0 };
};

class MasterProcessor final : public juce::AudioProcessor,
                              private dsp::Engine::Tap
{
public:
    MasterProcessor();

    void prepareToPlay (double sampleRate, int) override;
    void releaseResources() override {}
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                             { return true; }
    const juce::String getName() const override                 { return JucePlugin_Name; }
    bool acceptsMidi() const override                           { return false; }
    bool producesMidi() const override                          { return false; }
    double getTailLengthSeconds() const override                { return 0.0; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return state.getParameter (id::bypass); }

    // Presets live in the editor's menu. Exposing them as host programs would let
    // a host overwrite a saved project's settings when it restores "program 1".
    int getNumPrograms() override                               { return 1; }
    int getCurrentProgram() override                            { return 0; }
    void setCurrentProgram (int) override                       {}
    const juce::String getProgramName (int) override            { return "Default"; }
    void changeProgramName (int, const juce::String&) override  {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // Editor actions, message thread only
    void loadPreset (int index);
    juce::String getPresetName() const                          { return state.state.getProperty ("preset", "Default").toString(); }
    void switchComparison();
    bool isShowingB() const                                     { return showingB; }

    /** Loudness matching: measure the master for a while, then set the limiter gain
        so that it lands on the target. Running it again refines the result. */
    void startLearning();
    juce::String finishLearning();
    void cancelLearning()                                       { learning = false; }
    bool isLearning() const                                     { return learning; }

    void setSolo (int band)                                     { solo = band; }
    int getSolo() const                                         { return solo; }
    void resetMeters()                                          { engine.resetMeters(); }
    double getRate() const                                      { return rate; }
    dsp::EngineParams currentParams() const                     { return reader.read(); }
    dsp::Telemetry& telemetry()                                 { return engine.telemetry; }
    void changeParameter (const char* pid, float value);

    juce::AudioProcessorValueTreeState state;
    RecentAudio before, after, scopeLeft, scopeRight;

    static constexpr float minLearnSeconds = 3.0f;

private:
    void run (juce::AudioBuffer<float>&, bool forceBypass);
    void preChain (const float*, const float*, int) override;
    void postChain (const float*, const float*, int) override;

    dsp::Engine engine;
    ParameterReader reader { state };
    std::atomic<int> solo { -1 };
    std::atomic<double> rate { 44100.0 };
    bool wasPlaying = false, learning = false, showingB = false;
    juce::ValueTree otherSlot;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MasterProcessor)
};
} // namespace kwad
