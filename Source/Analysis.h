#pragma once

#include "PluginProcessor.h"

//==============================================================================
// Forma d'onda di kick e basso su una finestra di N beat, sincronizzata al brano.
class ScopeData
{
public:
    void configure (double sampleRate, double bpm, int beats);
    void clear();
    void push (const VisualFrame&);

    int size() const { return (int) kick.size(); }
    double lengthMs() const { return windowMs; }
    int beats() const { return numBeats; }
    int writeIndex() const { return lastIndex; }

    std::vector<float> kick, bass, sum;  // segnale completo
    std::vector<float> kickLow, bassLow; // sotto i 200 Hz, per la striscia di fase

private:
    double rate = 0.0, tempo = 0.0, windowMs = 0.0;
    int numBeats = 0, lastIndex = -1;
    juce::dsp::IIR::Filter<float> lowKick, lowBass;
};

//==============================================================================
// Spettri mediati di kick e basso, e del loro spettro incrociato: quest'ultimo
// dice, frequenza per frequenza, se sommandosi si rinforzano o si cancellano.
class SpectrumData
{
public:
    void configure (double sampleRate);
    void clear();
    void push (const VisualFrame&);

    struct Point
    {
        float kickDb = -120.0f, bassDb = -120.0f, sumDb = -120.0f;
        float expectedDb = -120.0f; // somma senza interazione di fase
        float changeDb = 0.0f;      // sum - expected: negativo = cancellazione
    };

    Point at (double frequency) const;
    bool hasData() const { return frames > 0; }

private:
    void analyse();

    static constexpr int pad = 2;
    double rate = 0.0;
    int length = 0, filled = 0, writePos = 0, sinceLast = 0, frames = 0;
    float kickPeakEnergy = 0.0f;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, ringKick, ringBass, workKick, workBass;
    std::vector<float> powKick, powBass, cross;
};

//==============================================================================
// Cerca la correzione del basso (spostamento, polarita' e, se serve, rotazione di
// fase a una certa frequenza) che da' piu' energia alla somma kick + basso fra 30 e
// 180 Hz, contando solo i momenti in cui suona il kick. Il basso e' quello originale.
// Con spectral, dopo lo spostamento calcola anche quanto ruotare ogni frequenza
// perche' l'onda del basso segua quella del kick.
AlignResult findBestAlignment (std::vector<float> kick, std::vector<float> bass,
                               double sampleRate, const Correction& current,
                               const PhaseCurve& currentCurve, bool spectral);

// Filtro che ruota la fase secondo la curva senza cambiare i volumi: dura
// 2 * half + 1 campioni e ritarda di half campioni.
std::vector<float> makePhaseFilter (const PhaseCurve&, double sampleRate, int half);
