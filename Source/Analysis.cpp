#include "Analysis.h"

using Coeffs = juce::dsp::IIR::Coefficients<float>;

//==============================================================================
void ScopeData::configure (double sampleRate, double bpm, int beats)
{
    // Un'automazione del tempo lieve non deve azzerare il disegno.
    if (juce::approximatelyEqual (sampleRate, rate) && beats == numBeats && std::abs (bpm / tempo - 1.0) < 0.02)
        return;

    rate = sampleRate;
    tempo = bpm;
    numBeats = beats;
    windowMs = beats * 60000.0 / bpm;

    const auto n = (size_t) juce::jlimit (64, 1 << 21, (int) std::ceil (windowMs * 0.001 * sampleRate));
    for (auto* v : { &kick, &bass, &sum, &kickLow, &bassLow })
        v->assign (n, 0.0f);

    lowKick.coefficients = Coeffs::makeLowPass (sampleRate, 200.0f);
    lowBass.coefficients = Coeffs::makeLowPass (sampleRate, 200.0f);
    lowKick.reset();
    lowBass.reset();
    lastIndex = -1;
}

void ScopeData::clear()
{
    for (auto* v : { &kick, &bass, &sum, &kickLow, &bassLow })
        std::fill (v->begin(), v->end(), 0.0f);
    lastIndex = -1;
}

void ScopeData::push (const VisualFrame& f)
{
    const int n = size();
    if (n == 0)
        return;

    const double phase = f.beat / numBeats;
    const int index = juce::jlimit (0, n - 1, (int) ((phase - std::floor (phase)) * n));
    const float kl = lowKick.processSample (f.kick);
    const float bl = lowBass.processSample (f.bass);

    // Riempie i pochi indici saltati quando il tempo non coincide al campione.
    int gap = lastIndex < 0 ? 1 : (index - lastIndex + n) % n;
    if (gap > 8)
        gap = 1;

    for (int g = 0; g < juce::jmax (1, gap); ++g)
    {
        const auto i = (size_t) ((index - g + n) % n);
        kick[i] = f.kick;
        bass[i] = f.bass;
        sum[i] = f.kick + f.bass;
        kickLow[i] = kl;
        bassLow[i] = bl;
    }
    lastIndex = index;
}

//==============================================================================
void SpectrumData::configure (double sampleRate)
{
    if (juce::approximatelyEqual (sampleRate, rate))
        return;

    rate = sampleRate;
    int order = 13; // 8192 campioni: circa 170 ms a 48 kHz
    for (double r = sampleRate; r > 60000.0; r *= 0.5)
        ++order;

    length = 1 << order;
    fft = std::make_unique<juce::dsp::FFT> (order + 1);

    window.resize ((size_t) length);
    for (int i = 0; i < length; ++i)
        window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) length);

    ringKick.assign ((size_t) length, 0.0f);
    ringBass.assign ((size_t) length, 0.0f);
    workKick.assign ((size_t) (length * pad * 2), 0.0f);
    workBass.assign ((size_t) (length * pad * 2), 0.0f);
    const auto bins = (size_t) (length * pad / 2 + 1);
    powKick.resize (bins);
    powBass.resize (bins);
    cross.resize (bins);
    clear();
}

void SpectrumData::clear()
{
    for (auto* v : { &powKick, &powBass, &cross })
        std::fill (v->begin(), v->end(), 0.0f);
    filled = writePos = sinceLast = frames = 0;
    kickPeakEnergy = 0.0f;
}

void SpectrumData::push (const VisualFrame& f)
{
    if (length == 0)
        return;

    ringKick[(size_t) writePos] = f.kick;
    ringBass[(size_t) writePos] = f.bass;
    writePos = (writePos + 1) % length;
    filled = juce::jmin (filled + 1, length);

    if (++sinceLast >= length / 4 && filled == length)
    {
        sinceLast = 0;
        analyse();
    }
}

void SpectrumData::analyse()
{
    std::fill (workKick.begin(), workKick.end(), 0.0f);
    std::fill (workBass.begin(), workBass.end(), 0.0f);

    float kickEnergy = 0.0f, bassEnergy = 0.0f;
    for (int i = 0; i < length; ++i)
    {
        const auto r = (size_t) ((writePos + i) % length);
        const auto w = window[(size_t) i];
        workKick[(size_t) i] = ringKick[r] * w;
        workBass[(size_t) i] = ringBass[r] * w;
        kickEnergy += workKick[(size_t) i] * workKick[(size_t) i];
        bassEnergy += workBass[(size_t) i] * workBass[(size_t) i];
    }
    kickEnergy /= (float) length;
    bassEnergy /= (float) length;

    // Silenzio: l'ultima immagine resta a schermo.
    constexpr float silence = 1.0e-8f;
    kickPeakEnergy = juce::jmax (kickEnergy, kickPeakEnergy * 0.99f);
    if (kickEnergy < silence && bassEnergy < silence)
        return;

    // La cancellazione esiste solo mentre suona il kick: fra un colpo e l'altro
    // il basso da solo falserebbe la media.
    if (kickPeakEnergy > silence && kickEnergy < kickPeakEnergy * 0.01f)
        return;

    fft->performRealOnlyForwardTransform (workKick.data(), true);
    fft->performRealOnlyForwardTransform (workBass.data(), true);

    ++frames;
    const float alpha = juce::jmax (0.06f, 1.0f / (float) frames);
    const float scale = juce::square (4.0f / (float) length); // sinusoide a fondo scala = 0 dB

    for (size_t k = 0; k < powKick.size(); ++k)
    {
        const float kr = workKick[2 * k], ki = workKick[2 * k + 1];
        const float br = workBass[2 * k], bi = workBass[2 * k + 1];
        powKick[k] += alpha * ((kr * kr + ki * ki) * scale - powKick[k]);
        powBass[k] += alpha * ((br * br + bi * bi) * scale - powBass[k]);
        cross[k]   += alpha * ((kr * br + ki * bi) * scale - cross[k]);
    }
}

SpectrumData::Point SpectrumData::at (double frequency) const
{
    Point p;
    if (frames == 0)
        return p;

    const double pos = juce::jlimit (0.0, (double) powKick.size() - 2.0, frequency * length * pad / rate);
    const auto i = (size_t) pos;
    const auto t = (float) (pos - (double) i);
    const auto lerp = [&] (const std::vector<float>& v) { return v[i] + t * (v[i + 1] - v[i]); };
    const auto db = [] (float power) { return 10.0f * std::log10 (juce::jmax (power, 1.0e-12f)); };

    const float k = lerp (powKick), b = lerp (powBass), x = lerp (cross);
    p.kickDb = db (k);
    p.bassDb = db (b);
    p.expectedDb = db (k + b);
    p.sumDb = db (juce::jmax (0.0f, k + b + 2.0f * x));
    p.changeDb = p.sumDb - p.expectedDb;
    return p;
}

//==============================================================================
AlignResult findBestAlignment (std::vector<float> kick, std::vector<float> bass,
                               double sampleRate, const Correction& current)
{
    using Status = AlignResult::Status;
    AlignResult result;

    const auto filter = [] (std::vector<float>& v, Coeffs::Ptr c)
    {
        juce::dsp::IIR::Filter<float> f (c);
        for (auto& x : v)
            x = f.processSample (x);
    };

    // Sotto i 180 Hz bastano circa 3000 campioni al secondo.
    const int step = juce::jmax (1, (int) (sampleRate / 3000.0));
    const double rate = sampleRate / step;
    const int n = (int) juce::jmin (kick.size(), bass.size()) / step;

    for (auto* v : { &kick, &bass })
    {
        filter (*v, Coeffs::makeLowPass (sampleRate, 180.0f));
        filter (*v, Coeffs::makeLowPass (sampleRate, 180.0f));
        for (int i = 0; i < n; ++i)
            (*v)[(size_t) i] = (*v)[(size_t) (i * step)];
        v->resize ((size_t) n);
        filter (*v, Coeffs::makeHighPass (rate, 30.0f));
    }

    const auto peak = [] (const std::vector<float>& v)
    {
        float m = 0.0f;
        for (auto x : v)
            m = juce::jmax (m, std::abs (x));
        return m;
    };

    const float kickMax = peak (kick);
    if (kickMax < 1.0e-3f)       { result.status = Status::noKick; return result; }
    if (peak (bass) < 1.0e-3f)   { result.status = Status::noBass; return result; }

    const int maxLag = (int) (KickBassPhaseAlignAudioProcessor::maxShiftMs * 0.001 * rate);
    const int margin = maxLag + 1;

    std::vector<int> active; // campioni in cui suona il kick
    double kickEnergy = 0.0, bassEnergy = 0.0;
    float envelope = 0.0f;
    const float release = std::exp (-1.0f / (float) (0.03 * rate));
    for (int i = 0; i < n - margin; ++i)
    {
        const float x = kick[(size_t) i];
        envelope = juce::jmax (std::abs (x), envelope * release);
        if (i >= margin && envelope >= kickMax * 0.05f)
        {
            active.push_back (i);
            kickEnergy += (double) x * x;
            bassEnergy += (double) bass[(size_t) i] * bass[(size_t) i];
        }
    }

    const double norm = std::sqrt (kickEnergy * bassEnergy);
    if (norm <= 1.0e-9)
    {
        result.status = Status::noOverlap;
        return result;
    }

    // Correlazione per ogni spostamento (positivo = basso ritardato). freq 0 = senza all-pass.
    const auto correlate = [&] (float freq)
    {
        auto b = bass;
        if (freq > 0.0f)
            filter (b, Coeffs::makeAllPass (rate, freq));

        std::vector<double> corr ((size_t) (2 * margin + 1));
        for (int lag = -margin; lag <= margin; ++lag)
        {
            double sum = 0.0;
            for (const int i : active)
                sum += (double) kick[(size_t) i] * b[(size_t) (i - lag)];
            corr[(size_t) (lag + margin)] = sum;
        }
        return corr;
    };

    // A parita' di risultato vince la correzione piu' semplice: spostamento piccolo,
    // polarita' normale, niente all-pass.
    double best = 0.0, bestCorr = 0.0, bestLag = 0.0;
    for (const float freq : { 0.0f, 35.0f, 42.0f, 50.0f, 60.0f, 72.0f, 86.0f, 104.0f, 125.0f, 150.0f, 180.0f })
    {
        const auto corr = correlate (freq);
        for (int lag = -maxLag; lag <= maxLag; ++lag)
            for (const bool invert : { false, true })
            {
                const double sign = invert ? -1.0 : 1.0;
                const double y1 = corr[(size_t) (lag + margin)] * sign;
                const double score = y1 * (1.0 - 0.15 * std::abs (lag) / maxLag)
                                        * (invert ? 0.92 : 1.0) * (freq > 0.0f ? 0.92 : 1.0);
                if (score <= best)
                    continue;

                // Interpolazione parabolica: precisione sotto il campione.
                const double y0 = corr[(size_t) (lag + margin - 1)] * sign;
                const double y2 = corr[(size_t) (lag + margin + 1)] * sign;
                const double curve = y0 - 2.0 * y1 + y2;
                best = score;
                bestCorr = y1;
                bestLag = lag + (curve < 0.0 ? juce::jlimit (-0.5, 0.5, 0.5 * (y0 - y2) / curve) : 0.0);
                result.correction.invert = invert;
                result.correction.allpass = freq > 0.0f;
                result.correction.allpassFreq = freq > 0.0f ? freq : current.allpassFreq;
            }
    }

    if (bestCorr < 0.1 * norm)
    {
        result.correction = current;
        result.status = Status::noOverlap;
        return result;
    }

    const double limit = KickBassPhaseAlignAudioProcessor::maxShiftMs;
    result.correction.delayMs = (float) juce::jlimit (-limit, limit, bestLag * 1000.0 / rate);

    // Quanto si guadagna rispetto alla correzione in uso adesso.
    const auto corrNow = correlate (current.allpass ? juce::jmin (current.allpassFreq, (float) rate * 0.45f) : 0.0f);
    const double p = juce::jlimit (0.0, 2.0 * margin - 1.0e-6, current.delayMs * 0.001 * rate + margin);
    const auto i = (size_t) p;
    const double before = (corrNow[i] + (p - (double) i) * (corrNow[i + 1] - corrNow[i])) * (current.invert ? -1.0 : 1.0);

    const double base = kickEnergy + bassEnergy, floorE = base * 1.0e-3;
    result.gainDb = (float) (10.0 * std::log10 (juce::jmax (floorE, base + 2.0 * bestCorr)
                                              / juce::jmax (floorE, base + 2.0 * before)));
    result.status = result.gainDb < 0.2f ? Status::alreadyAligned : Status::ok;
    return result;
}
