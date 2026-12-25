#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

//==============================================================================
// KickBassPhaseAlign
//
// Plugin di allineamento di fase tra due tracce (tipicamente kick e basso).
//
// Routing previsto:
//   - Input principale ("Input")   -> la traccia che vuoi correggere (es. il basso)
//   - Input secondario ("Sidechain") -> la traccia di riferimento (es. il kick)
//   - Output -> la traccia principale corretta in fase
//
// In Ableton Live si collega come sidechain: metti il plugin sulla traccia del
// basso e instrada l'uscita della traccia kick come sidechain input.
//
// Controlli:
//   - Delay (ms): sposta la traccia principale avanti/indietro nel tempo con
//     interpolazione frazionaria (sub-sample).
//   - Polarity Invert: inverte la polarità (180°) della traccia principale.
//   - All-Pass Frequency: ruota la fase in modo continuo attorno a una
//     frequenza, senza alterare l'ampiezza (utile per allineamenti fini che un
//     delay intero non risolve).
//   - Auto-Align: analizza un blocco audio e calcola automaticamente il delay
//     che massimizza la cross-correlazione tra le due tracce.
//==============================================================================
class KickBassPhaseAlignAudioProcessor : public juce::AudioProcessor
{
public:
    KickBassPhaseAlignAudioProcessor();
    ~KickBassPhaseAlignAudioProcessor() override;

    //==== AudioProcessor overrides ====
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    //==== Parametri (esposti all'host / all'editor) ====
    juce::AudioProcessorValueTreeState apvts;

    // Chiamata dalla UI quando l'utente preme "Auto-Align".
    void requestAutoAlign() { autoAlignRequested = true; }

    // Ultimo offset rilevato dall'analisi automatica (per mostrarlo in UI).
    std::atomic<float> lastDetectedOffsetMs { 0.0f };
    std::atomic<bool> autoAlignInProgress { false };

private:
    juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Linea di delay frazionaria per l'allineamento temporale fine.
    juce::dsp::DelayLine<float, juce::dsp::DelayLineInterpolationTypes::Lagrange3rd> delayLine { 48000 };

    // Filtro all-pass per la rotazione di fase continua (uno per canale).
    std::vector<juce::dsp::IIR::Filter<float>> allpassFilters;
    juce::dsp::IIR::Coefficients<float>::Ptr allpassCoefficients;

    double currentSampleRate = 44100.0;

    // --- Buffer di analisi per la cross-correlation (Auto-Align) ---
    static constexpr int analysisBlockSize = 8192;   // campioni da catturare per l'analisi
    static constexpr double maxLagMs = 50.0;         // range di ricerca: +/- 50 ms

    std::vector<float> analysisMain;       // buffer traccia principale (mono sum)
    std::vector<float> analysisSidechain;  // buffer traccia di riferimento (mono sum)
    int analysisSamplesCollected = 0;
    bool autoAlignRequested = false;

    void collectAnalysisSamples (const juce::AudioBuffer<float>& mainBuf,
                                  const juce::AudioBuffer<float>& scBuf);
    void runCrossCorrelationAndApply();

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassPhaseAlignAudioProcessor)
};
