#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <memory>
#include <vector>

// Motore del cambia voce.
//
// Lavora un ciclo di voce alla volta (PSOLA): trova la nota cantata o parlata,
// taglia un pezzetto di suono attorno a ogni ciclo e lo rimette nello stesso
// punto del tempo, ma piu' fitto o piu' rado. Cosi' cambia la nota e non il
// ritmo. Ogni pezzetto passa per una FFT dove si spostano le formanti (il
// "corpo" della voce) in modo indipendente dalla nota.
struct VoiceSettings
{
    // Nota
    bool  robotPitch   = false;   // nota centrale fissa invece di uno spostamento
    float shiftSemis   = 0.0f;    // spostamento per le voci umane
    float robotHz      = 110.0f;  // nota centrale per i robot
    float sourceHz     = 120.0f;  // nota tipica di chi parla
    float pitchSemis   = 0.0f;    // manopola Pitch
    float intonation   = 1.0f;    // 0 = monotona, 1 = naturale, 2 = esagerata
    bool  singing      = false;   // conserva la nota cantata (a meno di ottave)
    bool  stepped      = false;   // nota a gradini di semitono
    bool  keyOn        = false;
    int   scaleMask    = 0xfff;   // bit 0 = Do
    float keyAmount    = 1.0f;

    // Timbro: moltiplicatori delle formanti
    float formant      = 1.0f;
    float formantLow   = 1.0f;    // correzione sotto 1 kHz
    float formantHigh  = 1.0f;    // correzione sopra 4 kHz

    float breath = 0, rough = 0, tremor = 0;   // 0..1
    float bright = 0, body = 0;                // -1..1
};

class VoiceEngine
{
public:
    void prepare (double sampleRate);
    void reset();
    // Tempo reale: meno ritardo, ma la nota viene decisa con meno contesto.
    // Azzera il motore, quindi va chiamata solo quando la scelta cambia.
    void setLive (bool shouldBeLive);
    bool isLive() const noexcept { return live; }
    int  getLatency() const noexcept { return latency; }
    void process (const float* in, float* out, int numSamples, const VoiceSettings&);

    float getInputHz()  const noexcept { return shownIn.load(); }
    float getOutputHz() const noexcept { return shownOut.load(); }

private:
    struct Frame { float f0 = 0; };
    struct Mark  { juce::int64 pos = 0; bool voiced = false; float polarity = 1; };

    static constexpr int   chunk = 32, maxCand = 7, lookFrames = 5, trackSize = 1024, markSize = 1024;
    static constexpr float minHz = 65.0f, maxHz = 1100.0f;

    float  inAt  (juce::int64 i) const noexcept { return input[(size_t) (i & mask)]; }
    void   runChunk (const VoiceSettings&);
    void   analyseFrame (juce::int64 frame);
    float  f0At (double pos) const noexcept;
    bool   placeNextMark();
    void   synthesise (const VoiceSettings&);
    void   addGrain (const Mark&, int left, int right, double outPos, float gain, const VoiceSettings&);
    float  targetHz (float hz, const VoiceSettings&);
    float  random() noexcept { return rng.nextFloat() * 2.0f - 1.0f; }

    double sr = 44100;
    bool live = false;
    int look = lookFrames;
    double window = 0.025;
    int latency = 0, hop = 220, decim = 3, uvHop = 220, maxPeriod = 700, maxExtent = 1200;
    juce::int64 now = 0, mask = 0;                // campioni ricevuti
    std::vector<float> input, output, decimated;  // anelli
    juce::int64 decMask = 0, decCount = 0;
    juce::dsp::IIR::Filter<float> lp1, lp2, hp;

    // Inseguimento della nota
    struct State { float lag = 0, cost = 0; int back = 0; };
    struct Column { std::array<State, maxCand + 1> s; int n = 0; };
    std::array<Column, lookFrames + 1> columns;
    std::array<float, trackSize> track {};
    juce::int64 framesDone = 0, framesDecided = 0;
    std::vector<float> corr;
    float loudness = 0;

    std::array<Mark, markSize> marks {};
    juce::int64 markCount = 0;

    // Risintesi
    double outPos = 0;
    juce::int64 lastUsedMark = -1, cleared = 0;
    bool evenPulse = false;
    double tremorPhase = 0;
    float keyOffset = 0, keyNote = 0, wander = 0;
    bool wasVoiced = false;
    juce::Random rng { 1234 };

    static constexpr int minOrder = 8, maxOrder = 15;
    std::array<std::unique_ptr<juce::dsp::FFT>, maxOrder + 1> ffts;
    std::vector<float> grain, warped, noise;
    std::array<float, 257> eq {};
    float eqBright = -9, eqBody = -9;

    float envIn = 0, envOut = 0, level = 1;
    std::atomic<float> shownIn { 0 }, shownOut { 0 };
};
