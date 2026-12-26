#pragma once
#include <juce_audio_utils/juce_audio_utils.h>
#include "VoiceEngine.h"
#include "Voices.h"
#include "RadioFx.h"

// Effetti aggiunti dopo il motore, usati dai robot.
class RobotFx
{
public:
    struct Amounts { float metal = 0, ring = 0, ringHz = 60, digital = 0, chorus = 0, grit = 0, echo = 0, echoSeconds = 0.375f; };
    void prepare (double sampleRate);
    void reset();
    void process (const float* in, float* left, float* right, int n, const Amounts&);
private:
    double sr = 44100, ringPhase = 0, lfo = 0;
    std::vector<float> combs[3], chorusBuf, echoBuf;
    float combLp[3] {};
    int combPos[3] {}, chorusPos = 0, echoPos = 0;
    float echoLp = 0, echoHp = 0;
    float held = 0, holdCount = 0;
    Amounts now;
};

class AltraVoceProcessor : public juce::AudioProcessor,
                           private juce::AsyncUpdater
{
public:
    AltraVoceProcessor();
    ~AltraVoceProcessor() override { cancelPendingUpdate(); }

    void prepareToPlay (double, int) override;
    void releaseResources() override {}
    using juce::AudioProcessor::processBlock;
    using juce::AudioProcessor::processBlockBypassed;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }
    const juce::String getName() const override             { return "Altra Voce"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 4.0; }   // coda della radio
    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

    juce::AudioProcessorValueTreeState apvts;

    // Dati per il disegno: ultimi campioni (originale gia' ritardato, e nuovo).
    static constexpr int scopeSize = 1 << 13, historySize = 512;
    struct Column { float inPeak = 0, outPeak = 0, inHz = 0, outHz = 0; };
    std::array<std::atomic<float>, scopeSize> scopeIn {}, scopeOut {};
    std::array<std::atomic<float>, historySize * 4> history {};
    std::atomic<juce::uint32> scopePos { 0 }, historyPos { 0 };
    const VoiceEngine& getEngine() const { return engine; }

private:
    void run (juce::AudioBuffer<float>&, bool bypassed);
    VoiceSettings readSettings (RobotFx::Amounts&) const;
    void handleAsyncUpdate() override { setLatencySamples (engine.getLatency()); }
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    VoiceEngine engine;
    RobotFx fx;
    RadioFx radio;
    float echoBeat = 0.375f;
    std::atomic<float>* pRadio;
    std::array<std::atomic<float>*, RadioFx::numKnobs> radioParams {};
    std::vector<std::array<std::atomic<float>*, Voices::numKnobs>> voiceParams;
    std::atomic<float> *pVoice, *pSource, *pSing, *pKeyOn, *pRoot, *pScale, *pKeyAmount, *pMix, *pGain, *pBypass, *pLive;

    juce::AudioBuffer<float> dry;
    int dryPos = 0;
    std::vector<float> mono, wet, wetL, wetR;
    juce::SmoothedValue<float> mix, gain;
    Column column; int columnCount = 0, columnSize = 512;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AltraVoceProcessor)
};
