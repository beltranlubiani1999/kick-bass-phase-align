#include "RadioFx.h"

const std::array<RadioFx::KnobInfo, RadioFx::numKnobs>& RadioFx::knobs()
{
    static const std::array<KnobInfo, numKnobs> k {{
        { "radio_quality", "Qualità",     "%", 0, 100, 1, 20, "Qualità: a sinistra radiolina scadente e nasale, a destra radio più pulita." },
        { "radio_drive",   "Distorsione", "%", 0, 100, 1, 50, "Distorsione: quanto gracchia la voce, come se parlassi troppo vicino al microfono." },
        { "radio_hiss",    "Fruscio",     "%", 0, 100, 1, 40, "Fruscio: il rumore di fondo che si sente mentre la radio trasmette." },
        { "radio_crackle", "Disturbi",    "%", 0, 100, 1, 15, "Disturbi: scariche e piccoli vuoti, come con il segnale debole." },
        { "radio_beep",    "Bip finale",  "%", 0, 100, 1, 60, "Bip finale: volume dei tre bip e degli scatti del pulsante. A zero spariscono." },
        { "radio_pause",   "Pausa",       "s", 0.2f, 3, 0.1f, 0.6f, "Pausa: quanto silenzio serve prima che la radio chiuda e faccia i bip." },
    }};
    return k;
}

void RadioFx::prepare (double sampleRate)
{
    sr = sampleRate;
    bandQuality = -1;
    setBand (0.35f);
    post.coefficients = Coefs::makeLowPass (sr, (float) juce::jmin (sr * 0.45, 5200.0), 0.707f);
    reset();
}

void RadioFx::reset()
{
    for (auto* set : { &hp, &lp, &noiseHp, &noiseLp }) for (auto& f : *set) f.reset();
    post.reset();
    amount = keyEnv = voiceEnv = open = crack = 0;
    transmitting = false;
    hold = dropLeft = 0; tone = click = -1;
    dropGain = dropTarget = 1; phase = 0;
    rng.setSeed (77);
}

void RadioFx::setBand (float q)
{
    if (std::abs (q - bandQuality) < 0.002f) return;
    bandQuality = q;
    const float low  = 620.0f * std::pow (0.35f, q), high = 2150.0f * std::pow (2.3f, q);
    const float qs[] = { 0.541f, 1.307f };
    for (size_t i = 0; i < 2; ++i)
    {
        // Riscrive i coefficienti sul posto: nessuna allocazione se gia' creati.
        auto h = juce::dsp::IIR::ArrayCoefficients<float>::makeHighPass (sr, low, qs[i]);
        auto l = juce::dsp::IIR::ArrayCoefficients<float>::makeLowPass (sr, high, qs[i]);
        *hp[i].coefficients = h; *noiseHp[i].coefficients = h;
        *lp[i].coefficients = l; *noiseLp[i].coefficients = l;
    }
}

void RadioFx::process (const float* key, float* left, float* right, int n, const Amounts& a)
{
    if (! a.on && amount < 1.0e-4f)
    {
        if (amount > 0) reset();
        return;
    }
    setBand (a.quality);

    const auto coef = [this] (double seconds) { return 1.0f - (float) std::exp (-1.0 / (sr * seconds)); };
    const float fade = coef (0.01), keyUp = coef (0.004), keyDown = coef (0.05), up = coef (0.006), down = coef (0.12),
                gate = coef (0.004), dropC = coef (0.003);
    const float gainIn = 1.0f + 9.0f * a.drive * a.drive * 2.0f;
    const float trim   = 0.36f / std::tanh (0.36f * gainIn);
    const int toneLen[] = { (int) (sr * 0.1), (int) (sr * 0.1), (int) (sr * 0.09) };
    const int toneAll = toneLen[0] + toneLen[1] + toneLen[2], clickLen = (int) (sr * 0.018);

    for (int i = 0; i < n; ++i)
    {
        amount += fade * ((a.on ? 1.0f : 0.0f) - amount);

        // Pulsante di trasmissione: si apre con la voce, si chiude dopo la pausa.
        const float k = std::abs (key[i]);
        keyEnv += (k > keyEnv ? keyUp : keyDown) * (k - keyEnv);
        if (keyEnv > 0.011f)
        {
            if (! transmitting) { transmitting = true; click = 0; }
            hold = (int) (sr * a.pauseSeconds);
            tone = -1;
        }
        else if (transmitting && tone < 0 && --hold <= 0)
        {
            tone = 0; phase = 0;
        }

        float bip = 0;
        if (tone >= 0)
        {
            int t = tone, which = 0;
            while (which < 3 && t >= toneLen[which]) t -= toneLen[which++];
            if (tone < toneAll)
            {
                static constexpr double hz[] = { 500.0, 1000.0, 2000.0 };
                static constexpr float vol[] = { 0.19f, 0.17f, 0.07f };
                phase += hz[which] / sr;
                const float edge = juce::jmin (1.0f, (float) juce::jmin (t, toneLen[which] - t) / (float) (sr * 0.003));
                const float w = std::sin (juce::MathConstants<float>::twoPi * (float) (phase - std::floor (phase)));
                bip = vol[which] * edge * std::tanh (1.6f * w);
            }
            if (++tone > toneAll + (int) (sr * 0.03)) { tone = -1; transmitting = false; click = 0; }
        }
        open += gate * ((transmitting ? 1.0f : 0.0f) - open);

        // Voce: banda stretta, livello schiacciato, saturazione.
        float x = 0.5f * (left[i] + right[i]);
        for (auto& f : hp) x = f.processSample (x);
        for (auto& f : lp) x = f.processSample (x);
        const float e = x * x;
        voiceEnv += (e > voiceEnv ? up : down) * (e - voiceEnv);
        x *= juce::jmin (12.0f, 0.2f / (std::sqrt (voiceEnv) + 0.004f));
        const float bent = x * gainIn + 0.12f * a.drive;   // un filo asimmetrica, come un vero microfonino
        x = post.processSample ((std::tanh (bent) - std::tanh (0.12f * a.drive)) * trim);

        // Fruscio e scariche
        float h = noise();
        for (auto& f : noiseHp) h = f.processSample (h);
        for (auto& f : noiseLp) h = f.processSample (h);
        h *= a.hiss * a.hiss * 0.16f;

        if (--dropLeft <= 0)
        {
            const bool gap = a.crackle > 0.001f && dropTarget > 0.99f && rng.nextFloat() < 0.15f + 0.5f * a.crackle;
            dropTarget = gap ? 1.0f - a.crackle * rng.nextFloat() : 1.0f;
            dropLeft = (int) (sr * (gap ? 0.01 + 0.07 * rng.nextFloat() : 0.05 + 0.5 * (1.1 - a.crackle) * rng.nextFloat()));
        }
        dropGain += dropC * (dropTarget - dropGain);
        if (rng.nextFloat() < a.crackle * a.crackle * 60.0f / (float) sr) crack = 0.25f + 0.35f * rng.nextFloat();
        crack *= 1.0f - coef (0.0025);
        const float scratch = crack * noise() * a.crackle;

        float clk = 0;
        if (click >= 0)
        {
            const float t = (float) click / (float) clickLen;
            clk = noise() * 0.5f * std::exp (-6.0f * t) * juce::jmin (1.0f, t * 12.0f);
            if (++click >= clickLen) click = -1;
        }

        const float y = open * (x * dropGain + h * (1.0f + 1.5f * (1.0f - dropGain)) + scratch) + a.beep * (bip * 1.6f + clk);
        left[i]  += amount * (y - left[i]);
        right[i] += amount * (y - right[i]);
    }
}
