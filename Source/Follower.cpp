#include "Follower.h"

static constexpr float twoPi = juce::MathConstants<float>::twoPi;

static int stepFor (double sampleRate) { return juce::jmax (1, juce::roundToInt (sampleRate / 3000.0)); }

int Follower::minimumLatency (double sampleRate)
{
    const int step = stepFor (sampleRate);
    const double lowRate = sampleRate / step;
    // discesa + risalita (4 passi l'una) + banda + anticipo
    return step * (8 + (int) (bandHalfMs * 0.001 * lowRate) + juce::roundToInt (glideMs * 0.001 * lowRate) + 1);
}

void Follower::prepare (double sampleRate, int totalLatency)
{
    rate = sampleRate;
    step = stepFor (rate);
    lowRate = rate / step;
    bandHalf = (int) (bandHalfMs * 0.001 * lowRate);
    lookahead = juce::roundToInt (glideMs * 0.001 * lowRate);
    extraDelay = totalLatency - step * (8 + bandHalf + lookahead);
    jassert (extraDelay >= 0);

    // Sinc finestrato, taglio a 1/4 della frequenza bassa di Nyquist: i bassi passano piatti.
    const int half = 4 * step;
    resampler.resize ((size_t) (2 * half + 1));
    double total = 0.0;
    for (int i = -half; i <= half; ++i)
    {
        const double x = juce::MathConstants<double>::pi * i * 0.5 / step;
        const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * i / (half + 1.0));
        const double v = (i == 0 ? 1.0 : std::sin (x) / x) * w;
        resampler[(size_t) (i + half)] = (float) v;
        total += v;
    }
    for (auto& v : resampler)
        v = (float) (v / total);

    // Filtro complesso: lascia solo le frequenze positive fra 0 e il taglio (guadagno 2).
    const auto design = [this] (std::vector<Complex>& h, double cutoff)
    {
        h.resize ((size_t) (2 * bandHalf + 1));
        const double centre = cutoff * 0.5;
        for (int i = -bandHalf; i <= bandHalf; ++i)
        {
            const double t = i / lowRate;
            const double x = juce::MathConstants<double>::pi * cutoff * t;
            const double w = 0.5 + 0.5 * std::cos (juce::MathConstants<double>::pi * i / (bandHalf + 1.0));
            const double v = 2.0 * cutoff / lowRate * (i == 0 ? 1.0 : std::sin (x) / x) * w;
            h[(size_t) (i + bandHalf)] = Complex (std::polar (v, juce::MathConstants<double>::twoPi * centre * t));
        }
    };
    design (narrow, 90.0);
    design (wide, 130.0);

    for (auto& v : input)  v.assign (resampler.size(), 0.0f);
    for (auto& v : low)    v.assign ((size_t) (2 * bandHalf + 1), 0.0f);
    for (auto& v : output) v.assign ((size_t) (extraDelay + (int) resampler.size() + 1), 0.0f);
    future.assign ((size_t) lookahead + 1, {});
    reset();
}

void Follower::reset()
{
    for (auto& v : input)  std::fill (v.begin(), v.end(), 0.0f);
    for (auto& v : low)    std::fill (v.begin(), v.end(), 0.0f);
    for (auto& v : output) std::fill (v.begin(), v.end(), 0.0f);
    std::fill (future.begin(), future.end(), Frame());
    inputPos = lowPos = futurePos = outputPos = counter = 0;
    theta = wideMix = energyNarrow = energyWide = kickPeak = bassPeak = 0.0f;
    previous = slope = {};
    sumBefore = sumAfter = sumNorm = 0.0;
    active = false;
}

void Follower::process (float kick, const float* bass, int channels, float* correction)
{
    input[0][(size_t) inputPos] = kick;
    for (int ch = 0; ch < channels; ++ch)
        input[1 + ch][(size_t) inputPos] = bass[ch];
    inputPos = (inputPos + 1) % (int) resampler.size(); // ora indica il campione piu' vecchio

    if (++counter >= step)
    {
        counter = 0;
        tick (channels);
    }

    for (int ch = 0; ch < channels; ++ch)
        correction[ch] = std::exchange (output[ch][(size_t) outputPos], 0.0f);
    outputPos = (outputPos + 1) % (int) output[0].size();
}

void Follower::tick (int channels)
{
    const int taps = (int) resampler.size(), bandTaps = (int) narrow.size();

    // --- Discesa a frequenza bassa e segnali di banda, con ampiezza e fase ---
    Frame frame;
    Complex bandN[signals], bandW[signals];
    for (int s = 0; s <= channels; ++s)
    {
        float v = 0.0f;
        for (int i = 0; i < taps; ++i)
            v += resampler[(size_t) i] * input[s][(size_t) ((inputPos + i) % taps)];
        low[s][(size_t) lowPos] = v;

        for (int i = 0; i < bandTaps; ++i)
        {
            const float x = low[s][(size_t) ((lowPos + bandTaps - i) % bandTaps)];
            bandN[s] += narrow[(size_t) i] * x;
            bandW[s] += wide[(size_t) i] * x;
        }
    }
    lowPos = (lowPos + 1) % bandTaps;

    // La banda larga serve solo alle note alte: con quelle gravi prenderebbe meta' della seconda armonica.
    const auto smooth = [this] (float ms) { return 1.0f - std::exp (-1000.0f / (ms * (float) lowRate)); };
    energyNarrow += smooth (20.0f) * (std::norm (bandN[1]) - energyNarrow);
    energyWide   += smooth (20.0f) * (std::norm (bandW[1]) - energyWide);
    wideMix += smooth (15.0f) * ((energyNarrow < 0.7f * energyWide ? 1.0f : 0.0f) - wideMix);

    frame.kick = bandN[0] + wideMix * (bandW[0] - bandN[0]);
    for (int ch = 0; ch < channels; ++ch)
        frame.bass[ch] = bandN[1 + ch] + wideMix * (bandW[1 + ch] - bandN[1 + ch]);

    future[(size_t) futurePos] = frame;
    futurePos = (futurePos + 1) % (int) future.size();
    const Frame now = future[(size_t) futurePos];

    const auto mono = [channels] (const Frame& f) { return channels > 1 ? 0.5f * (f.bass[0] + f.bass[1]) : f.bass[0]; };

    // --- Dove deve andare la fase (guardando un po' avanti) ---
    const Complex bass = mono (frame), wanted = frame.kick * std::conj (bass);
    kickPeak = juce::jmax (std::abs (frame.kick), kickPeak * (1.0f - smooth (2000.0f)));
    bassPeak = juce::jmax (std::abs (bass), bassPeak * (1.0f - smooth (2000.0f)));

    const auto ramp = [] (float x, float from, float to) { return juce::jlimit (0.0f, 1.0f, (x - from) / (to - from)); };
    const auto level = [] (float x, float peak) { return 20.0f * std::log10 (x / (peak + 1.0e-9f) + 1.0e-9f); };

    float weight = 0.0f;
    if (kickPeak > 1.0e-3f && bassPeak > 1.0e-3f)
        weight = ramp (level (std::abs (frame.kick), kickPeak), -34.0f, -24.0f)
               * ramp (level (std::abs (bass), bassPeak), -40.0f, -30.0f);

    // Distanza fra le due note, in Hz: oltre il limite scelto il basso resta com'e'.
    slope += smooth (8.0f) * (wanted * std::conj (previous) - slope);
    previous = wanted;
    const float hz = std::abs (std::arg (slope)) / twoPi * (float) lowRate;
    weight *= 1.0f - ramp (hz, maxShiftHz, maxShiftHz * 1.25f + 1.0f);

    if (weight > 0.0f)
    {
        const float error = std::remainder (std::arg (wanted) - theta, twoPi);
        theta += error * (1.0f - std::exp (-weight / (float) juce::jmax (1, lookahead)));
    }
    else
    {
        // Finito il kick, la fase torna piano a quella originale: mezzo giro al secondo non si sente.
        theta = std::remainder (theta, twoPi);
        const float back = twoPi * 0.5f / (float) lowRate;
        theta -= juce::jlimit (-back, back, theta);
    }

    // --- Correzione = banda ruotata meno banda originale, riportata a frequenza piena ---
    const Complex rotation = std::polar (1.0f, theta) - 1.0f;
    for (int ch = 0; ch < channels; ++ch)
    {
        const float c = (now.bass[ch] * rotation).real() * (float) step;
        const int size = (int) output[ch].size();
        for (int i = 0; i < taps; ++i)
            output[ch][(size_t) ((outputPos + extraDelay + i) % size)] += c * resampler[(size_t) i];
    }

    // --- Quanto si somigliano le onde, prima e dopo ---
    const Complex b = mono (now);
    if (std::abs (now.kick) > kickPeak * 0.06f && std::abs (b) > bassPeak * 0.03f)
    {
        const double fade = 1.0 - smooth (2000.0f);
        const Complex c = now.kick * std::conj (b);
        sumBefore = sumBefore * fade + c.real();
        sumAfter  = sumAfter * fade + (c * std::conj (std::polar (1.0f, theta))).real();
        sumNorm   = sumNorm * fade + std::abs (c);
        matchBefore = (float) (sumBefore / (sumNorm + 1.0e-12));
        matchAfter  = (float) (sumAfter / (sumNorm + 1.0e-12));
        active = true;
    }
}
