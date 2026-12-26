#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>

//==============================================================================
// KickBassPhaseAlign
//
//   - Input principale ("Input")     -> la traccia da correggere (il basso)
//   - Input secondario ("Sidechain") -> la traccia di riferimento (il kick)
//   - Output                         -> il basso corretto in fase
//
// Il plugin dichiara all'host una latenza fissa di maxShiftMs: e' il margine che
// permette di spostare il basso anche in ANTICIPO rispetto al kick. L'host
// compensa la latenza sulle altre tracce, quindi con Delay = 0 non cambia nulla.
//==============================================================================

// Un campione di cio' che si sente in uscita, per i visualizzatori.
// Kick e basso sono gia' sulla stessa linea temporale (latenza inclusa).
struct VisualFrame
{
    double beat = 0.0;    // posizione in beat (quarti)
    float kick = 0.0f;    // sidechain
    float bass = 0.0f;    // basso dopo la correzione
};

// La correzione applicata al basso.
struct Correction
{
    float delayMs = 0.0f;
    bool invert = false;
    bool allpass = false;
    float allpassFreq = 120.0f;

    bool operator== (const Correction& o) const
    {
        return juce::exactlyEqual (delayMs, o.delayMs) && invert == o.invert && allpass == o.allpass
            && (! allpass || juce::exactlyEqual (allpassFreq, o.allpassFreq));
    }
    bool operator!= (const Correction& o) const { return ! (*this == o); }
};

// Rotazione di fase del basso frequenza per frequenza, in radianti, su una griglia
// logaritmica. Fuori dalla griglia e' zero: gli acuti non vengono toccati.
struct PhaseCurve
{
    static constexpr int size = 48;
    static constexpr double lowHz = 25.0, highHz = 260.0;
    std::array<float, size> radians {};

    static double frequency (int i) { return lowHz * std::pow (highHz / lowHz, i / (size - 1.0)); }
    float at (double frequency) const;
    bool isFlat() const { return std::all_of (radians.begin(), radians.end(), [] (float r) { return juce::exactlyEqual (r, 0.0f); }); }
};

struct AlignResult
{
    enum class Status { ok, alreadyAligned, noKick, noBass, noOverlap };
    Status status = Status::noKick;
    Correction correction;
    PhaseCurve curve;
    float gainDb = 0.0f; // energia guadagnata sui bassi quando suona il kick
};

class KickBassPhaseAlignAudioProcessor : public juce::AudioProcessor,
                                         private juce::Thread
{
public:
    static constexpr double maxShiftMs = 25.0;
    static constexpr double curveHalfMs = 50.0; // meta' durata del filtro di fase

    KickBassPhaseAlignAudioProcessor();
    ~KickBassPhaseAlignAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using juce::AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void updateTrackProperties (const TrackProperties&) override;
    juce::String getTrackName() const; // nome della traccia del basso, se l'host lo comunica

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    juce::AudioProcessorParameter* getBypassParameter() const override { return apvts.getParameter ("bypass"); }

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

    juce::AudioProcessorValueTreeState apvts;

    //==== Dati per l'interfaccia (un solo lettore: il thread della UI) ====
    int readVisualFrames (std::vector<VisualFrame>& dest);
    std::atomic<double> visualSampleRate { 44100.0 };
    std::atomic<double> visualBpm { 120.0 };

    //==== Analisi (gira in un thread suo, anche a finestra chiusa) ====
    void requestAnalysis();                      // pulsante "Allinea ora"
    bool isAnalysisPending() const { return analysisRequested.load(); }
    bool takeAnalysisResult (AlignResult& dest); // risultato del pulsante, una volta sola
    AlignResult getLastAutoResult() const;       // ultimo ascolto della modalita' automatica
    Correction getActiveCorrection() const;      // manuale o automatica
    void setManualCorrection (const Correction&);
    PhaseCurve getPhaseCurve() const; // piatta se la correzione per frequenza e' spenta
    void setPhaseCurve (const PhaseCurve&);
    bool isSpectral() const { return apvts.getRawParameterValue ("spectral")->load() > 0.5f; }
    void startAutoFromManual() { storeAutoCorrection (getManualCorrection()); }
    bool isAutoMode() const { return apvts.getRawParameterValue ("autoMode")->load() > 0.5f; }

private:
    void run() override;
    Correction getManualCorrection() const;

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    // Una "strada" di correzione. A ogni cambio il suono passa in dissolvenza da
    // una all'altra, cosi' ritardo, polarita' e all-pass cambiano senza click.
    struct Path
    {
        Correction settings;
        double delay = 0.0;
        float b0 = 1.0f, b1 = 0.0f;
        float z1[2] {}, z2[2] {};

        void set (const Correction&, double sampleRate, int latency);
        float process (const std::vector<float>& ring, int writePos, int channel);
    };

    Path paths[2];
    int activePath = 0, fadeLeft = 0, fadeLength = 1;
    std::vector<float> inputRing[2]; // lunghezza potenza di 2
    int ringPos = 0;

    double currentSampleRate = 44100.0;
    int shiftLatency = 0, curveHalf = 0; // campioni
    int maxBlock = 512;

    // Filtri che applicano la PhaseCurve. Quello nuovo si prepara su quello a riposo,
    // ascolta il segnale finche' la sua memoria e' piena e solo allora entra in dissolvenza.
    juce::dsp::Convolution phaseFilters[2];
    std::atomic<int> activeFilter { 0 };
    std::atomic<bool> filterPending { false }; // true: anche il filtro a riposo e' del thread audio
    int pendingFilterSize = 0, filterWarmup = 0, filterFade = 0;
    juce::AudioBuffer<float> filterScratch;
    void applyPhaseFilter (juce::AudioBuffer<float>&);
    PhaseCurve loadedCurve;
    void loadCurve (const PhaseCurve&, int filter);
    PhaseCurve wantedCurve() const;

    // Ritardo fisso (= latenza) per il kick, solo per la visualizzazione.
    std::vector<float> kickDelay;
    int kickDelayPos = 0;

    juce::AbstractFifo visualFifo { 1 << 17 };
    std::vector<VisualFrame> visualFrames;
    double freeRunningBeat = 0.0;

    // Audio thread -> thread di analisi: kick e basso originali, mono.
    struct AnalysisFrame { float kick = 0.0f, bass = 0.0f; };
    juce::AbstractFifo analysisFifo { 1 << 17 };
    std::vector<AnalysisFrame> analysisFrames;

    mutable juce::CriticalSection analysisLock; // mai preso dal thread audio
    juce::String trackName;
    PhaseCurve phaseCurve;
    AlignResult buttonResult, autoResult;
    bool buttonResultReady = false;
    std::atomic<bool> analysisRequested { false };

    std::atomic<float> autoDelayMs { 0.0f }, autoAllpassFreq { 120.0f };
    std::atomic<bool> autoInvert { false }, autoAllpass { false };
    std::atomic<juce::uint32> autoVersion { 0 }; // dispari = scrittura in corso
    Correction lastAutoCorrection;               // solo thread audio
    void storeAutoCorrection (const Correction&);
    bool loadAutoCorrection (Correction&) const;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassPhaseAlignAudioProcessor)
};
