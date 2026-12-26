#pragma once
#include <juce_dsp/juce_dsp.h>
#include <array>

// Effetto ricetrasmittente: banda stretta, microfono schiacciato e saturo,
// fruscio solo mentre si trasmette, scatto del pulsante e bip di fine messaggio.
class RadioFx
{
public:
    enum Knob { quality, drive, hiss, crackle, beep, pause, numKnobs };
    struct KnobInfo { const char* id; const char* name; const char* unit; float min, max, step, def; const char* help; };
    static const std::array<KnobInfo, numKnobs>& knobs();

    struct Amounts { bool on = false; float quality = 0.35f, drive = 0.5f, hiss = 0.4f, crackle = 0.15f, beep = 0.6f, pauseSeconds = 0.6f; };

    void prepare (double sampleRate);
    void reset();
    // "key" e' il segnale prima del ritardo del motore: cosi' la trasmissione
    // si apre un attimo prima della voce, come quando si preme il pulsante.
    void process (const float* key, float* left, float* right, int n, const Amounts&);

private:
    using Filter = juce::dsp::IIR::Filter<float>;
    using Coefs  = juce::dsp::IIR::Coefficients<float>;
    void setBand (float quality);
    float noise() noexcept { return rng.nextFloat() * 2.0f - 1.0f; }

    double sr = 44100;
    std::array<Filter, 2> hp, lp, noiseHp, noiseLp;
    Filter post;
    float bandQuality = -1, amount = 0, keyEnv = 0, voiceEnv = 0, open = 0;
    bool transmitting = false;
    int hold = 0, tone = -1, click = -1, dropLeft = 0;
    float dropGain = 1, dropTarget = 1, crack = 0;
    double phase = 0;
    juce::Random rng { 77 };
};
