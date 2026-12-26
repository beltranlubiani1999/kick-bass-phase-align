#include "VoiceEngine.h"

using juce::int64;

namespace
{
    float hzToNote (float hz)   { return 69.0f + 12.0f * std::log2 (hz / 440.0f); }
    float noteToHz (float note) { return 440.0f * std::exp2 ((note - 69.0f) / 12.0f); }

    // Nota piu' vicina fra quelle permesse dalla scala.
    float nearestInScale (float note, int scaleMask)
    {
        if ((scaleMask & 0xfff) == 0) return note;
        float best = note, bestDist = 100.0f;
        const int centre = (int) std::lround (note);
        for (int n = centre - 6; n <= centre + 6; ++n)
            if ((scaleMask >> (((n % 12) + 12) % 12)) & 1)
                if (const float d = std::abs ((float) n - note); d < bestDist) { bestDist = d; best = (float) n; }
        return best;
    }
}

void VoiceEngine::prepare (double sampleRate)
{
    sr = sampleRate;
    hop       = juce::roundToInt (sr * 0.005);
    uvHop     = hop;
    decim     = juce::jmax (1, juce::roundToInt (sr / 16000.0));
    maxPeriod = (int) std::ceil (sr / minHz);

    const auto size = (size_t) juce::nextPowerOfTwo (juce::roundToInt (sr * 0.7));
    mask = (int64) size - 1;
    input.assign (size, 0.0f);
    output.assign (size, 0.0f);
    const auto dsize = (size_t) juce::nextPowerOfTwo ((int) size / decim);
    decMask = (int64) dsize - 1;
    decimated.assign (dsize, 0.0f);
    corr.assign ((size_t) (maxPeriod / decim + 4), 0.0f);

    for (int o = minOrder; o <= maxOrder; ++o)
        if (ffts[(size_t) o] == nullptr)
            ffts[(size_t) o] = std::make_unique<juce::dsp::FFT> (o);
    grain.assign  ((size_t) 2 << maxOrder, 0.0f);
    warped.assign ((size_t) 2 << maxOrder, 0.0f);
    noise.assign  ((size_t) 2 << maxOrder, 0.0f);

    using C = juce::dsp::IIR::Coefficients<float>;
    const float cut = (float) juce::jmin (sr * 0.45, 0.36 * sr / decim);
    lp1.coefficients = C::makeLowPass (sr, cut, 0.541f);
    lp2.coefficients = C::makeLowPass (sr, cut, 1.307f);
    hp.coefficients  = C::makeHighPass (sr, 50.0f, 0.707f);
    setLive (live);
}

void VoiceEngine::setLive (bool shouldBeLive)
{
    live      = shouldBeLive;
    look      = live ? 2 : lookFrames;
    window    = live ? 0.018 : 0.025;
    maxExtent = juce::roundToInt (sr * (live ? 0.015 : 0.026));
    latency   = juce::roundToInt (sr * (live ? 0.024 : 0.105));
    reset();
}

void VoiceEngine::reset()
{
    std::fill (input.begin(), input.end(), 0.0f);
    std::fill (output.begin(), output.end(), 0.0f);
    std::fill (decimated.begin(), decimated.end(), 0.0f);
    lp1.reset(); lp2.reset(); hp.reset();
    now = decCount = framesDone = framesDecided = markCount = 0;
    for (auto& c : columns) c.n = 0;
    track.fill (0.0f);
    loudness = 0;
    marks[0] = {};
    markCount = 1;
    outPos = 0; lastUsedMark = -1;
    evenPulse = wasVoiced = false;
    tremorPhase = 0; keyOffset = keyNote = wander = 0;
    envIn = envOut = 0; level = 1;
    rng.setSeed (1234);
    shownIn = 0; shownOut = 0;
}

void VoiceEngine::process (const float* in, float* out, int numSamples, const VoiceSettings& s)
{
    // Pezzi sempre allineati allo stesso orologio: il risultato non dipende
    // dalla dimensione del buffer dell'host.
    const float envCoef = 1.0f - (float) std::exp (-1.0 / (sr * 0.03));
    const float lvlCoef = 1.0f - (float) std::exp (-1.0 / (sr * 0.02));

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = std::isfinite (in[i]) ? in[i] : 0.0f;
        input[(size_t) (now & mask)] = x;
        const float d = lp2.processSample (lp1.processSample (hp.processSample (x)));
        if (now % decim == 0)
            decimated[(size_t) (decCount++ & decMask)] = d;
        ++now;
        if (now % chunk == 0)
            runChunk (s);

        const int64 r = now - 1 - latency;
        float y = 0.0f, ref = 0.0f;
        if (r >= 0)
        {
            y = output[(size_t) (r & mask)];
            output[(size_t) (r & mask)] = 0.0f;
            ref = inAt (r);
        }

        // Stesso volume e stessa dinamica della voce originale.
        envIn  += envCoef * (ref * ref - envIn);
        envOut += envCoef * (y * y - envOut);
        if (envIn > 1.0e-6f && envOut > 1.0e-8f)
            level += lvlCoef * (juce::jlimit (0.3f, 3.5f, std::sqrt (envIn / envOut)) - level);
        out[i] = y * level;
    }
}

void VoiceEngine::runChunk (const VoiceSettings& s)
{
    // Un frame si puo' analizzare quando c'e' abbastanza segnale alla sua destra.
    const int reach = juce::roundToInt (sr * window * 0.5) + maxPeriod / 2 + 2 * decim;
    while (framesDone * hop + reach < now)
        analyseFrame (framesDone);

    while (placeNextMark()) {}
    synthesise (s);
}

//==============================================================================
void VoiceEngine::analyseFrame (int64 frame)
{
    const int W      = juce::roundToInt (sr * window / decim);
    const int minLag = juce::jmax (4, (int) (sr / decim / maxHz));
    const int maxLag = juce::jmin ((int) corr.size() - 2, maxPeriod / decim);
    const int64 centre = frame * hop / decim;

    auto at = [this] (int64 i) { return i < 0 ? 0.0f : decimated[(size_t) (i & decMask)]; };

    // Copia lineare, cosi' i cicli sotto sono veloci.
    float buf[2048];
    const int half = (W + maxLag) / 2 + 1;
    const int total = juce::jmin (2047, 2 * half + 1);
    float mean = 0;
    for (int i = 0; i < total; ++i) { buf[i] = at (centre - half + i); mean += buf[i]; }
    mean /= (float) total;
    float energy = 0;
    for (int i = 0; i < total; ++i) { buf[i] -= mean; energy += buf[i] * buf[i]; }
    const float rms = std::sqrt (energy / (float) total);
    loudness = juce::jmax (rms, loudness * 0.998f);

    auto& col = columns[(size_t) (frame % (lookFrames + 1))];
    col.n = 0;
    float best = 0.0f;

    if (rms > 0.0006f && rms > loudness * 0.012f)
    {
        for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
        {
            const float* a = buf + juce::jmax (0, half - (W + lag) / 2);
            const float* b = a + lag;
            float ab = 0, aa = 0, bb = 0;
            for (int i = 0; i < W; ++i) { ab += a[i] * b[i]; aa += a[i] * a[i]; bb += b[i] * b[i]; }
            const float floorE = loudness * loudness * 0.0004f * (float) W;
            corr[(size_t) lag] = ab / std::sqrt ((aa + floorE) * (bb + floorE) + 1.0e-20f);
        }
        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            const float l = corr[(size_t) lag - 1], c = corr[(size_t) lag], r = corr[(size_t) lag + 1];
            if (c < 0.3f || c < l || c <= r) continue;
            const float den = l - 2 * c + r;
            const float d   = den < -1.0e-9f ? juce::jlimit (-0.5f, 0.5f, 0.5f * (l - r) / den) : 0.0f;
            const float pk  = juce::jmin (1.0f, c - 0.25f * (l - r) * d);
            best = juce::jmax (best, pk);

            State st;
            st.lag  = (float) lag + d;
            // Un piccolo premio alle note alte evita gli errori di un'ottava sotto.
            st.cost = 1.0f - pk * (1.0f - 0.18f * st.lag / (float) maxLag);
            if (col.n < maxCand) col.s[(size_t) col.n++] = st;
            else
            {
                auto worst = std::max_element (col.s.begin(), col.s.begin() + maxCand,
                                               [] (auto& x, auto& y) { return x.cost < y.cost; });
                if (st.cost < worst->cost) *worst = st;
            }
        }
    }
    State uv;
    uv.lag = 0;
    uv.cost = juce::jmax (0.02f, best - 0.03f);
    col.s[(size_t) col.n++] = uv;

    // Un passo di Viterbi.
    if (frame > 0)
    {
        const auto& prev = columns[(size_t) ((frame - 1) % (lookFrames + 1))];
        float lowest = 1.0e9f;
        for (int j = 0; j < col.n; ++j)
        {
            auto& c = col.s[(size_t) j];
            float bestCost = 1.0e9f;
            for (int k = 0; k < prev.n; ++k)
            {
                const auto& p = prev.s[(size_t) k];
                float t = 0;
                if ((p.lag > 0) != (c.lag > 0)) t = 0.18f;
                else if (p.lag > 0)
                {
                    const float o = std::abs (std::log2 (p.lag / c.lag));
                    t = juce::jmin (1.6f * o, 0.45f + 0.3f * o);
                }
                if (p.cost + t < bestCost) { bestCost = p.cost + t; c.back = k; }
            }
            c.cost += bestCost;
            lowest = juce::jmin (lowest, c.cost);
        }
        for (int j = 0; j < col.n; ++j) col.s[(size_t) j].cost -= lowest;
    }
    framesDone = frame + 1;

    // Si decide il frame di qualche passo fa, quando il futuro e' gia' noto.
    if (frame >= look - 1)
    {
        int idx = 0;
        for (int j = 1; j < col.n; ++j) if (col.s[(size_t) j].cost < col.s[(size_t) idx].cost) idx = j;
        int64 f = frame;
        for (; f > frame - (look - 1); --f)
            idx = columns[(size_t) (f % (lookFrames + 1))].s[(size_t) idx].back;
        const float lag = columns[(size_t) (f % (lookFrames + 1))].s[(size_t) idx].lag;
        track[(size_t) (f % trackSize)] = lag > 0 ? (float) (sr / decim / lag) : 0.0f;
        framesDecided = f + 1;
    }
}

float VoiceEngine::f0At (double pos) const noexcept
{
    const double p = juce::jmax (0.0, pos / hop);
    const int64 a = juce::jmin ((int64) p, framesDecided - 1), b = juce::jmin (a + 1, framesDecided - 1);
    if (a < 0) return 0.0f;
    const float fa = track[(size_t) (a % trackSize)], fb = track[(size_t) (b % trackSize)];
    const float t = (float) juce::jlimit (0.0, 1.0, p - (double) a);
    if (fa > 0 && fb > 0 && std::abs (std::log2 (fa / fb)) < 0.4f) return fa + t * (fb - fa);
    return t < 0.5f ? fa : fb;
}

//==============================================================================
bool VoiceEngine::placeNextMark()
{
    const Mark prev = marks[(size_t) ((markCount - 1) % markSize)];
    const float f0 = f0At ((double) prev.pos + hop * 0.5);
    const int T = f0 > 0 ? juce::jlimit (8, maxPeriod, juce::roundToInt (sr / f0)) : uvHop;

    // Serve il segnale fino in fondo alla ricerca. Dal vivo non si aspetta che
    // la nota sia decisa anche in questo punto: vale l'ultima conosciuta.
    if (prev.pos + 2 * T + 4 >= now) return false;
    if (! live && prev.pos + T + T / 4 + hop >= (framesDecided - 1) * hop) return false;

    Mark m;
    m.voiced = f0 > 0;
    const int step = juce::jmax (1, juce::roundToInt (sr / 48000.0));

    if (! m.voiced)
        m.pos = prev.pos + uvHop;
    else if (! prev.voiced)
    {
        // Inizio di una parte intonata: parte dal picco del primo ciclo.
        const int64 from = prev.pos + juce::jmin (uvHop, T) / 2;
        float peak = -1;
        for (int64 i = from; i < from + T; ++i)
            if (const float a = std::abs (inAt (i)); a > peak) { peak = a; m.pos = i; m.polarity = inAt (i) < 0 ? -1.0f : 1.0f; }
    }
    else
    {
        // Ciclo successivo: il punto dove l'onda somiglia di piu' al ciclo precedente.
        m.polarity = prev.polarity;
        const int range = juce::jmax (2, T / 5), halfT = T / 2;
        float loc = 1.0e-9f;
        for (int i = -range - halfT; i <= range + halfT; i += step) loc = juce::jmax (loc, std::abs (inAt (prev.pos + T + i)));
        float bestScore = -1.0e9f;
        m.pos = prev.pos + T;
        for (int d = -range; d <= range; d += step)
        {
            const int64 c = prev.pos + T + d;
            float ab = 0, aa = 1.0e-12f, bb = 1.0e-12f;
            for (int i = -halfT; i <= halfT; i += step)
            {
                const float a = inAt (prev.pos + i), b = inAt (c + i);
                ab += a * b; aa += a * a; bb += b * b;
            }
            const float off = (float) d / (float) range;
            const float score = ab / std::sqrt (aa * bb) + 0.12f * m.polarity * inAt (c) / loc - 0.04f * off * off;
            if (score > bestScore) { bestScore = score; m.pos = c; }
        }
    }
    marks[(size_t) (markCount++ % markSize)] = m;
    return true;
}

float VoiceEngine::targetHz (float hz, const VoiceSettings& s)
{
    const float in = hzToNote (hz);
    float note;
    if (s.singing)
    {
        const float centre = std::round (in);
        const float octave = s.robotPitch ? 0.0f : 12.0f * std::round (s.shiftSemis / 12.0f);
        note = centre + (in - centre) * s.intonation + octave;
    }
    else
    {
        const float src = hzToNote (s.sourceHz);
        const float dst = s.robotPitch ? hzToNote (s.robotHz) : src + s.shiftSemis;
        note = dst + (in - src) * s.intonation;
    }
    note += s.pitchSemis;
    if (s.stepped) note = std::round (note);

    // Tonalita': si avvicina alla nota giusta con un piccolo scivolamento.
    // Si resta sulla nota di prima finche' un'altra non e' chiaramente piu' vicina:
    // cosi' il vibrato non fa saltare avanti e indietro.
    float wanted = 0.0f;
    if (s.keyOn)
    {
        const float nearest = nearestInScale (note, s.scaleMask);
        const bool allowed = ((s.scaleMask >> (((juce::roundToInt (keyNote) % 12) + 12) % 12)) & 1) != 0;
        if (! wasVoiced || ! allowed || std::abs (nearest - note) + 0.55f < std::abs (keyNote - note))
            keyNote = nearest;
        wanted = (keyNote - note) * s.keyAmount;
    }
    const float glide = wasVoiced ? juce::jlimit (0.15f, 1.0f, 130.0f / juce::jmax (100.0f, hz) * (0.35f + 0.65f * s.keyAmount)) : 1.0f;
    // Quando la nota da raggiungere cambia, lo scarto salta: si riparte da li'.
    if (std::abs (wanted - keyOffset) > 0.7f) keyOffset = wanted - (wanted > keyOffset ? 0.3f : -0.3f);
    keyOffset += glide * (wanted - keyOffset);
    note += keyOffset;

    return juce::jlimit (40.0f, 2500.0f, noteToHz (note));
}

//==============================================================================
void VoiceEngine::synthesise (const VoiceSettings& s)
{
    if (s.bright != eqBright || s.body != eqBody)
    {
        eqBright = s.bright; eqBody = s.body;
        for (size_t i = 0; i < eq.size(); ++i)
        {
            const float hz  = juce::jmax (30.0f, (float) (i * i) / 65536.0f * (float) sr * 0.5f);
            const float oct = std::log2 (hz / 1500.0f);
            const float tilt = s.bright * 10.0f * std::tanh (oct * 0.7f);
            const float low  = s.body * 9.0f / (1.0f + std::pow (hz / 320.0f, 3.0f));
            eq[i] = juce::Decibels::decibelsToGain (tilt + low);
        }
    }

    // Tutto quello che finisce prima di "due" deve essere gia' scritto.
    const double due = (double) (now - latency + chunk + maxExtent + 8);

    while (outPos < due)
    {
        // Segno di analisi piu' vicino (con il successivo gia' noto).
        int64 k = juce::jmax ((int64) 1, markCount - markSize + 2);
        k = juce::jmax (k, lastUsedMark - 2);
        const auto dist = [&] (int64 i) { return std::abs ((double) marks[(size_t) (i % markSize)].pos - outPos); };
        // Dal vivo si puo' usare anche l'ultimo segno, senza conoscere il successivo.
        const int64 usable = live ? markCount : markCount - 1;
        if (k >= usable) break;
        while (k + 1 < usable && dist (k + 1) <= dist (k)) ++k;

        Mark m = marks[(size_t) (k % markSize)];
        if (! m.voiced && k == lastUsedMark)
        {
            if (k + 1 >= usable) break;
            m = marks[(size_t) (++k % markSize)];
        }
        // Il segno successivo potrebbe essere piu' vicino ma non ancora pronto.
        if (! live && k + 1 >= usable && outPos > (double) m.pos + maxPeriod) break;

        const int64 before = marks[(size_t) ((k - 1) % markSize)].pos;
        const int64 after  = k + 1 < markCount ? marks[(size_t) ((k + 1) % markSize)].pos
                                               : juce::jmin (now, m.pos + juce::jmax ((int64) 4, m.voiced ? m.pos - before : (int64) uvHop));
        const int left  = (int) juce::jlimit ((int64) 4, (int64) maxPeriod, m.pos - before);
        const int right = (int) juce::jlimit ((int64) 4, (int64) maxPeriod, after - m.pos);
        lastUsedMark = k;

        if (m.voiced)
        {
            float hz = f0At (outPos);
            if (hz <= 0) hz = (float) (sr / juce::jmax (8, right));
            float target = targetHz (hz, s);
            const float dt = 1.0f / target;
            wasVoiced = true;

            // Tremolio (4-6 Hz, un po' irregolare) e ruvidita' delle corde vocali.
            wander += juce::jmin (1.0f, dt * 6.0f) * (random() - wander);
            tremorPhase += juce::MathConstants<double>::twoPi * (4.9 + 2.0 * wander) * dt;
            if (tremorPhase > juce::MathConstants<double>::twoPi) tremorPhase -= juce::MathConstants<double>::twoPi;
            const float trem = (float) std::sin (tremorPhase) + wander;
            target *= std::exp2 ((trem * s.tremor * 0.95f + random() * s.rough * 0.42f) / 12.0f);
            evenPulse = ! evenPulse;
            const float gain = std::sqrt (juce::jlimit (0.05f, 8.0f, hz / target))
                             * (1.0f + 0.28f * s.tremor * (float) std::sin (tremorPhase + 0.8))
                             * (1.0f + s.rough * (0.22f * random() + (evenPulse ? 0.26f : -0.26f)));

            addGrain (m, left, right, outPos, gain, s);
            shownIn = hz; shownOut = target;
            outPos += sr / target;
        }
        else
        {
            wasVoiced = false;
            addGrain (m, left, right, (double) m.pos, 1.0f, s);
            shownIn = 0; shownOut = 0;
            outPos = juce::jmax (outPos + 1.0, (double) after);
        }
    }
}

void VoiceEngine::addGrain (const Mark& m, int left, int right, double pos, float gain, const VoiceSettings& s)
{
    const int longest = juce::jmax (left, right);
    int order = minOrder;
    while (order < maxOrder && (1 << order) < 5 * longest) ++order;
    const int N = 1 << order, H = N / 2;

    std::fill (grain.begin(), grain.begin() + 2 * N, 0.0f);
    float energy = 0;
    auto hann = [left, right] (int i)
    {
        const float x = i < 0 ? (float) -i / (float) left : (float) i / (float) right;
        return 0.5f + 0.5f * std::cos (juce::MathConstants<float>::pi * x);
    };
    for (int i = -left + 1; i < right; ++i)
    {
        const float v = inAt (m.pos + i) * hann (i);
        grain[(size_t) ((i + N) & (N - 1))] = v;
        energy += v * v;
    }
    if (energy < 1.0e-12f) return;

    auto& fft = *ffts[(size_t) order];
    fft.performRealOnlyForwardTransform (grain.data(), true);

    const float breath = s.breath;
    const bool useNoise = breath > 0.001f && m.voiced;
    if (useNoise)
    {
        std::fill (noise.begin(), noise.begin() + 2 * N, 0.0f);
        float ne = 0;
        for (int i = -left + 1; i < right; ++i)
        {
            const float v = random() * hann (i);
            noise[(size_t) ((i + N) & (N - 1))] = v;
            ne += v * v;
        }
        fft.performRealOnlyForwardTransform (noise.data(), true);
        const float norm = 1.0f / std::sqrt (ne + 1.0e-12f);
        for (int i = 0; i < 2 * (H + 1); ++i) noise[(size_t) i] *= norm;
    }

    // Mappa delle frequenze: ogni zona della voce ha il suo spostamento.
    // Le consonanti sorde si spostano meno, altrimenti le "s" diventano fischi.
    const float amount = m.voiced ? 1.0f : 0.45f;
    auto scaled = [amount] (float v) { return std::pow (v, amount); };
    const float a1 = scaled (s.formant * s.formantLow), a2 = scaled (s.formant), a3 = scaled (s.formant * s.formantHigh);
    const float hzPerBin = (float) sr / (float) N;
    const float srcHz[] = { 0.0f, 700.0f, 1500.0f, 3500.0f, 5500.0f };
    const float dstHz[] = { 0.0f, 700.0f * a1, 1500.0f * a2, 3500.0f * a2, 5500.0f * a3 };
    int seg = 0;

    const double whole = std::floor (pos);
    const float shift = -juce::MathConstants<float>::twoPi * (float) (pos - whole) / (float) N;
    float cr = 1, ci = 0;
    const float rr = std::cos (shift), ri = std::sin (shift);
    const float g = gain / std::sqrt (a2);
    const float eqScale = 256.0f / std::sqrt ((float) H);

    std::fill (warped.begin(), warped.begin() + 2 * N, 0.0f);
    for (int b = 1; b < H; ++b)
    {
        const float f = (float) b * hzPerBin;
        while (seg < 4 && f > dstHz[seg + 1]) ++seg;
        const float from = seg < 4 ? srcHz[seg] + (f - dstHz[seg]) * (srcHz[seg + 1] - srcHz[seg]) / (dstHz[seg + 1] - dstHz[seg])
                                   : f / a3;
        const float p = from / hzPerBin;
        const int i0 = (int) p;
        if (i0 + 1 > H) break;
        const float t = p - (float) i0;
        float re = grain[(size_t) (2 * i0)]     * (1 - t) + grain[(size_t) (2 * i0 + 2)] * t;
        float im = grain[(size_t) (2 * i0 + 1)] * (1 - t) + grain[(size_t) (2 * i0 + 3)] * t;

        if (useNoise)
        {
            // Il soffio sostituisce prima gli acuti, poi tutta la voce (sussurro).
            const float hf  = f / (f + 1800.0f * (1.0f - breath) + 1.0f);
            const float mixN = juce::jlimit (0.0f, 1.0f, breath * 1.25f * (hf + breath * (1.0f - hf)));
            const float mag = std::sqrt (re * re + im * im) * mixN * 1.2f;
            const float keep = std::sqrt (1.0f - mixN * mixN);
            re = re * keep + noise[(size_t) (2 * b)] * mag;
            im = im * keep + noise[(size_t) (2 * b + 1)] * mag;
        }

        // Rotazione per la posizione fra un campione e l'altro.
        const float nr = cr * rr - ci * ri; ci = cr * ri + ci * rr; cr = nr;
        const float e = g * eq[(size_t) juce::jlimit (0, 256, (int) (std::sqrt ((float) b) * eqScale))];
        warped[(size_t) (2 * b)]     = (re * cr - im * ci) * e;
        warped[(size_t) (2 * b + 1)] = (re * ci + im * cr) * e;
    }
    fft.performRealOnlyInverseTransform (warped.data());

    const int ext = juce::jmin (maxExtent, H - 1);
    const int fade = juce::jmax (1, ext / 5);
    const int64 base = (int64) whole, oldest = now - latency;
    for (int i = -ext; i <= ext; ++i)
    {
        const int64 dst = base + i;
        if (dst < 0 || dst < oldest) continue;
        const int edge = ext - std::abs (i);
        const float w = edge < fade ? (float) edge / (float) fade : 1.0f;
        output[(size_t) (dst & mask)] += warped[(size_t) ((i + N) & (N - 1))] * w;
    }
}
