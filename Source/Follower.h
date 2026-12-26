#pragma once

#include <juce_dsp/juce_dsp.h>

//==============================================================================
// Fa seguire al basso l'onda del kick, istante per istante.
//
// Una correzione fissa funziona solo se il basso riparte sempre uguale. Molti synth
// ripartono con una fase diversa a ogni nota, e kick e basso hanno note diverse: la
// distanza fra le due onde cambia di continuo. Qui si misura la fase di entrambi nella
// banda dei bassi e si ruota la parte grave del basso finche' coincide con il kick,
// solo mentre il kick suona. Tutto il resto del basso passa intatto.
//
// Lavora a circa 3 kHz e produce un segnale da SOMMARE al basso ritardato di latency().
//==============================================================================
class Follower
{
public:
    void prepare (double sampleRate, int totalLatency);
    void reset();

    // Quanti Hz puo' essere spostata la nota del basso per seguire il kick.
    void setMaxShift (float hz) { maxShiftHz = hz; }

    // Un campione alla volta, segnali originali. In correction[] cio' che va sommato all'uscita.
    void process (float kick, const float* bass, int channels, float* correction);

    // Somiglianza (-1..1) delle due onde nei bassi mentre suona il kick, prima e dopo.
    std::atomic<float> matchBefore { 0.0f }, matchAfter { 0.0f };
    std::atomic<bool> active { false };

    static int minimumLatency (double sampleRate);

private:
    using Complex = std::complex<float>;
    static constexpr double bandHalfMs = 56.0;  // semi-durata dei filtri di banda
    static constexpr double glideMs = 5.0;      // tempo di aggancio
    static constexpr int signals = 3;           // kick, basso sinistro, basso destro

    void tick (int channels);

    double rate = 48000.0, lowRate = 3000.0;
    int step = 16, bandHalf = 0, lookahead = 0, counter = 0;

    std::vector<float> resampler;               // passa-basso per scendere e risalire
    std::vector<float> input[signals];
    int inputPos = 0;

    std::vector<Complex> narrow, wide;          // solo frequenze positive: fino a 90 e a 130 Hz
    std::vector<float> low[signals];
    int lowPos = 0;

    struct Frame { Complex kick, bass[2]; };
    std::vector<Frame> future;                  // anticipo che compensa il tempo di aggancio
    int futurePos = 0;

    std::vector<float> output[2];               // accumulo per la risalita
    int outputPos = 0, extraDelay = 0;

    float maxShiftHz = 30.0f, theta = 0.0f, wideMix = 0.0f, energyNarrow = 0.0f, energyWide = 0.0f;
    float kickPeak = 0.0f, bassPeak = 0.0f;
    Complex previous, slope;
    double sumBefore = 0.0, sumAfter = 0.0, sumNorm = 0.0;
};
