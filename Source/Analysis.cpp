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
    for (auto* v : { &kick, &bass, &sum, &kickLow, &bassLow, &sumLow })
        v->assign (n, 0.0f);
    blocks.assign (n / blockSize + 1, {});

    for (int i = 0; i < 2; ++i)
    {
        lowKick[i].coefficients = lowBass[i].coefficients = Coeffs::makeLowPass (sampleRate, 120.0f);
        lowKick[i].reset();
        lowBass[i].reset();
    }
    lastIndex = -1;
}

void ScopeData::clear()
{
    for (auto* v : { &kick, &bass, &sum, &kickLow, &bassLow, &sumLow })
        std::fill (v->begin(), v->end(), 0.0f);
    std::fill (blocks.begin(), blocks.end(), Block());
    lastIndex = -1;
}

void ScopeData::push (const VisualFrame& f)
{
    const int n = size();
    if (n == 0)
        return;

    const double phase = f.beat / numBeats;
    const int index = juce::jlimit (0, n - 1, (int) ((phase - std::floor (phase)) * n));
    const float kl = lowKick[1].processSample (lowKick[0].processSample (f.kick));
    const float bl = lowBass[1].processSample (lowBass[0].processSample (f.bass));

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
        sumLow[i] = kl + bl;
    }

    if (lastIndex >= 0 && lastIndex / blockSize != index / blockSize)
        summarise (lastIndex / blockSize);
    lastIndex = index;
}

const std::vector<float>& ScopeData::wave (int w) const
{
    const std::vector<float>* all[] { &kick, &bass, &sum, &kickLow, &bassLow, &sumLow };
    return *all[w];
}

float ScopeData::peak (int w) const
{
    float p = 0.0f;
    for (auto& b : blocks)
        p = juce::jmax (p, b.hi[w], -b.lo[w]);
    return p;
}

void ScopeData::summarise (int index)
{
    Block b;
    const int from = index * blockSize, count = juce::jmin (blockSize, size() - from);
    if (count <= 0)
        return;
    for (int w = 0; w < numWaves; ++w)
    {
        const auto range = juce::FloatVectorOperations::findMinAndMax (wave (w).data() + from, count);
        b.lo[w] = range.getStart();
        b.hi[w] = range.getEnd();
    }
    for (int i = from; i < from + count; ++i)
    {
        const float k = kickLow[(size_t) i], l = bassLow[(size_t) i];
        b.kk += k * k;
        b.bb += l * l;
        b.kb += k * l;
    }
    blocks[(size_t) index] = b;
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

double SpectrumData::captureMoment (const ScopeData& scope, double position)
{
    const int n = scope.size();
    if (length == 0 || n == 0)
        return 0.0;

    // 100 ms attorno al punto: abbastanza corti da isolare il momento, abbastanza
    // lunghi da distinguere le note gravi.
    const int span = juce::jmin (length, n, (int) (0.1 * rate));
    const int centre = (int) (position * n);
    std::fill (workKick.begin(), workKick.end(), 0.0f);
    std::fill (workBass.begin(), workBass.end(), 0.0f);
    for (int i = 0; i < span; ++i)
    {
        const auto from = (size_t) (((centre - span / 2 + i) % n + n) % n);
        const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) span);
        workKick[(size_t) i] = scope.kick[from] * w;
        workBass[(size_t) i] = scope.bass[from] * w;
    }
    fft->performRealOnlyForwardTransform (workKick.data(), true);
    fft->performRealOnlyForwardTransform (workBass.data(), true);

    const float scale = juce::square (4.0f / (float) span);
    const double hzPerBin = rate / (length * pad);
    float lowest = 0.0f, loudest = 0.0f;
    size_t worst = 0;
    for (size_t k = 0; k < powKick.size(); ++k)
    {
        const float kr = workKick[2 * k], ki = workKick[2 * k + 1], br = workBass[2 * k], bi = workBass[2 * k + 1];
        powKick[k] = (kr * kr + ki * ki) * scale;
        powBass[k] = (br * br + bi * bi) * scale;
        cross[k]   = (kr * br + ki * bi) * scale;

        const double hz = (double) k * hzPerBin;
        if (hz < 20.0 || hz > 1000.0)
            continue;
        loudest = juce::jmax (loudest, powKick[k] + powBass[k]);
        if (cross[k] < lowest)
        {
            lowest = cross[k];
            worst = k;
        }
    }
    frames = 1;

    // Meno di 1 dB perso, o segnale quasi assente: non e' una cancellazione.
    const float energy = powKick[worst] + powBass[worst];
    if (worst == 0 || energy < loudest * 0.004f || energy + 2.0f * lowest > energy * 0.794f)
        return 0.0;
    return (double) worst * hzPerBin;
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
float PhaseCurve::at (double f) const
{
    const double pos = std::log (juce::jmax (1.0, f) / lowHz) / std::log (highHz / lowHz) * (size - 1.0);
    if (pos <= 0.0 || pos >= size - 1.0)
        return 0.0f;
    const auto i = (size_t) pos;
    return radians[i] + (float) (pos - (double) i) * (radians[i + 1] - radians[i]);
}

std::vector<float> makePhaseFilter (const PhaseCurve& curve, double sampleRate, int half)
{
    std::vector<float> ir ((size_t) (2 * half + 1), 0.0f);
    ir[(size_t) half] = 1.0f;
    if (curve.isFlat())
        return ir;

    using Complex = juce::dsp::Complex<float>;
    const int n = juce::nextPowerOfTwo (8 * half);
    juce::dsp::FFT fft (juce::roundToInt (std::log2 (n)));
    std::vector<Complex> spectrum ((size_t) n), time ((size_t) n);
    for (int k = 0; k <= n / 2; ++k)
    {
        spectrum[(size_t) k] = std::polar (1.0f, curve.at (k * sampleRate / n));
        if (k > 0 && k < n / 2)
            spectrum[(size_t) (n - k)] = std::conj (spectrum[(size_t) k]);
    }
    fft.perform (spectrum.data(), time.data(), true);

    for (int i = -half; i <= half; ++i)
    {
        const float edge = (float) std::abs (i) / (float) half; // bordi sfumati nella meta' esterna
        const float w = edge < 0.5f ? 1.0f : 0.5f + 0.5f * std::cos (juce::MathConstants<float>::twoPi * (edge - 0.5f));
        ir[(size_t) (i + half)] = time[(size_t) ((i + n) % n)].real() * w;
    }
    return ir;
}

// Quanto ruotare ogni frequenza del basso (gia' spostato di lag campioni) perche' segua il kick.
static PhaseCurve findPhaseCurve (const std::vector<float>& kick, const std::vector<float>& bass, double rate,
                                  double lag, bool invert, float kickMax)
{
    using Complex = juce::dsp::Complex<float>;
    constexpr int order = 9, length = 1 << order; // circa 170 ms
    juce::dsp::FFT fft (order);
    std::vector<Complex> in ((size_t) length), k ((size_t) length), b ((size_t) length);
    std::vector<std::complex<double>> cross ((size_t) length / 2);
    std::vector<double> powK ((size_t) length / 2), powB ((size_t) length / 2);

    const int whole = juce::roundToInt (lag);
    const int n = (int) kick.size();
    for (int start = 0; start + length <= n; start += length / 8)
    {
        float peak = 0.0f;
        for (int i = length / 4; i < length * 3 / 4; ++i)
            peak = juce::jmax (peak, std::abs (kick[(size_t) (start + i)]));
        if (peak < kickMax * 0.1f)
            continue;

        const auto transform = [&] (const std::vector<float>& v, int offset, std::vector<Complex>& out)
        {
            for (int i = 0; i < length; ++i)
            {
                const int j = start + i - offset;
                const float w = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / length);
                in[(size_t) i] = j >= 0 && j < n ? v[(size_t) j] * w : 0.0f;
            }
            fft.perform (in.data(), out.data(), false);
        };
        transform (kick, 0, k);
        transform (bass, whole, b);

        for (size_t i = 0; i < cross.size(); ++i)
        {
            cross[i] += std::complex<double> (k[i] * std::conj (b[i]));
            powK[i] += std::norm (k[i]);
            powB[i] += std::norm (b[i]);
        }
    }

    // Resto frazionario dello spostamento e polarita'.
    for (size_t i = 0; i < cross.size(); ++i)
        cross[i] *= std::polar (invert ? -1.0 : 1.0, juce::MathConstants<double>::twoPi * (double) i / length * (lag - whole));

    constexpr int size = PhaseCurve::size;
    std::array<std::complex<double>, size> c;
    std::array<double, size> weight {};
    double loudest = 0.0;
    int anchor = 0;
    for (int i = 0; i < size; ++i)
    {
        const double pos = PhaseCurve::frequency (i) * length / rate;
        const auto j = (size_t) pos;
        const double t = pos - (double) j;
        const auto lerp = [&] (const auto& v) { return v[j] * (1.0 - t) + v[j + 1] * t; };
        c[(size_t) i] = lerp (cross);
        const double mag = std::abs (c[(size_t) i]);
        const double coherence = mag / std::sqrt (lerp (powK) * lerp (powB) + 1.0e-20);
        weight[(size_t) i] = juce::jlimit (0.0, 1.0, (coherence - 0.25) / 0.3);
        if (mag > loudest)
        {
            loudest = mag;
            anchor = i;
        }
    }

    PhaseCurve curve;
    if (loudest <= 0.0)
        return curve;

    // Fase continua, partendo dalla frequenza dove kick e basso si sovrappongono di piu'.
    std::array<double, size> phase {};
    phase[(size_t) anchor] = std::arg (c[(size_t) anchor]);
    for (int i = anchor + 1; i < size; ++i)
        phase[(size_t) i] = phase[(size_t) i - 1] + std::arg (c[(size_t) i] * std::conj (c[(size_t) i - 1]));
    for (int i = anchor - 1; i >= 0; --i)
        phase[(size_t) i] = phase[(size_t) i + 1] + std::arg (c[(size_t) i] * std::conj (c[(size_t) i + 1]));

    for (int i = 0; i < size; ++i)
    {
        // Dove uno dei due suoni e' troppo debole non c'e' niente da correggere.
        const double db = 20.0 * std::log10 (std::abs (c[(size_t) i]) / loudest + 1.0e-12);
        const double level = juce::jlimit (0.0, 1.0, (db + 50.0) / 16.0);
        const double edge = juce::jlimit (0.0, 1.0, juce::jmin (i, size - 1 - i) / 5.0);
        curve.radians[(size_t) i] = (float) (juce::jlimit (-3.1, 3.1, phase[(size_t) i]) * weight[(size_t) i] * level * edge);
    }

    for (int pass = 0; pass < 2; ++pass)
    {
        const auto r = curve.radians;
        for (size_t i = 1; i + 1 < (size_t) size; ++i)
            curve.radians[i] = 0.25f * r[i - 1] + 0.5f * r[i] + 0.25f * r[i + 1];
    }
    return curve;
}

//==============================================================================
AlignResult findBestAlignment (std::vector<float> kick, std::vector<float> bass,
                               double sampleRate, const Correction& current,
                               const PhaseCurve& currentCurve, bool spectral)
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
    const auto correlate = [&] (float freq, const PhaseCurve& curve)
    {
        auto b = bass;
        if (! curve.isFlat())
        {
            const int half = (int) (KickBassPhaseAlignAudioProcessor::curveHalfMs * 0.001 * rate);
            const auto ir = makePhaseFilter (curve, rate, half);
            for (int i = 0; i < n; ++i)
            {
                float y = 0.0f;
                for (int j = juce::jmax (0, i + half - n + 1); j <= juce::jmin (2 * half, i + half); ++j)
                    y += ir[(size_t) j] * bass[(size_t) (i + half - j)];
                b[(size_t) i] = y;
            }
        }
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
        if (spectral && freq > 0.0f) // ci pensa la correzione per frequenza
            break;
        const auto corr = correlate (freq, {});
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

    if (bestCorr < 0.05 * norm)
    {
        result.correction = current;
        result.curve = currentCurve;
        result.status = Status::noOverlap;
        return result;
    }

    const double limit = KickBassPhaseAlignAudioProcessor::maxShiftMs;
    result.correction.delayMs = (float) juce::jlimit (-limit, limit, bestLag * 1000.0 / rate);

    const auto corrAt = [&] (const std::vector<double>& corr, const Correction& c)
    {
        const double p = juce::jlimit (0.0, 2.0 * margin - 1.0e-6, c.delayMs * 0.001 * rate + margin);
        const auto i = (size_t) p;
        return (corr[i] + (p - (double) i) * (corr[i + 1] - corr[i])) * (c.invert ? -1.0 : 1.0);
    };

    if (spectral)
    {
        // Lo spostamento migliore da solo non e' per forza il migliore insieme alla
        // rotazione: si provano anche quelli vicini.
        const auto shifted = result.correction;
        for (const float extra : { 0.0f, -8.0f, -4.0f, 4.0f, 8.0f })
        {
            auto candidate = shifted;
            candidate.delayMs += extra;
            if (std::abs (candidate.delayMs) > (float) limit)
                continue;

            const auto curve = findPhaseCurve (kick, bass, rate, candidate.delayMs * 0.001 * rate, candidate.invert, kickMax);
            const double withCurve = corrAt (correlate (0.0f, curve), candidate);
            if (withCurve > bestCorr + 0.02 * norm)
            {
                bestCorr = withCurve;
                result.correction = candidate;
                result.curve = curve;
            }
        }
    }

    // Quanto si guadagna rispetto alla correzione in uso adesso.
    const double before = corrAt (correlate (current.allpass ? juce::jmin (current.allpassFreq, (float) rate * 0.45f) : 0.0f,
                                             currentCurve), current);

    const double base = kickEnergy + bassEnergy, floorE = base * 1.0e-3;
    result.gainDb = (float) (10.0 * std::log10 (juce::jmax (floorE, base + 2.0 * bestCorr)
                                              / juce::jmax (floorE, base + 2.0 * before)));
    result.status = result.gainDb < 0.2f ? Status::alreadyAligned : Status::ok;
    return result;
}
