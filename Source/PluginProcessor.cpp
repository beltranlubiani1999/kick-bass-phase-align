#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Analysis.h"

//==============================================================================
KickBassPhaseAlignAudioProcessor::KickBassPhaseAlignAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      juce::Thread ("Phase Align analysis"),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    visualFrames.resize ((size_t) visualFifo.getTotalSize());
    analysisFrames.resize ((size_t) analysisFifo.getTotalSize());
}

KickBassPhaseAlignAudioProcessor::~KickBassPhaseAlignAudioProcessor()
{
    stopThread (4000);
}

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
    KickBassPhaseAlignAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "delayMs", 1 },
        "Delay",
        juce::NormalisableRange<float> ((float) -maxShiftMs, (float) maxShiftMs, 0.001f),
        0.0f,
        juce::AudioParameterFloatAttributes().withLabel ("ms")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "polarityInvert", 1 },
        "Polarity Invert",
        false));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "allpassFreq", 1 },
        "All-Pass Frequency",
        juce::NormalisableRange<float> (20.0f, 2000.0f, 1.0f, 0.3f), // skew per comodo controllo
        120.0f,
        juce::AudioParameterFloatAttributes().withLabel ("Hz")));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "allpassEnabled", 1 },
        "All-Pass Enabled",
        false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "bypass", 1 },
        "Bypass",
        false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "spectral", 1 },
        "Frequency Phase Correction",
        true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "autoMode", 1 },
        "Auto Mode",
        false));

    return { params.begin(), params.end() };
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    stopThread (4000);

    currentSampleRate = sampleRate;
    visualSampleRate = sampleRate;
    shiftLatency = juce::roundToInt (sampleRate * maxShiftMs / 1000.0) + 2; // + 2: margine per l'interpolazione
    curveHalf = juce::roundToInt (sampleRate * curveHalfMs / 1000.0);
    setLatencySamples (shiftLatency + curveHalf);
    maxBlock = juce::jmax (1, samplesPerBlock);

    const auto ringSize = (size_t) juce::nextPowerOfTwo (2 * shiftLatency + 8);
    for (auto& r : inputRing)
        r.assign (ringSize, 0.0f);
    ringPos = 0;

    kickDelay.assign ((size_t) (shiftLatency + curveHalf), 0.0f);
    kickDelayPos = 0;

    fadeLength = juce::jmax (1, juce::roundToInt (sampleRate * 0.04));
    fadeLeft = 0;
    loadAutoCorrection (lastAutoCorrection);
    const bool bypassed = apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    paths[activePath].set (bypassed ? Correction() : isAutoMode() ? lastAutoCorrection : getManualCorrection(),
                           sampleRate, shiftLatency);

    // Caricato prima di prepare(): il filtro e' pronto dal primo campione.
    filterPending = false;
    loadCurve (wantedCurve(), activeFilter);
    const auto channels = juce::jmax (1, getMainBusNumOutputChannels());
    for (auto& f : phaseFilters)
        f.prepare ({ sampleRate, (juce::uint32) maxBlock, (juce::uint32) channels });
    filterScratch.setSize (channels, maxBlock);

    analysisFifo.reset();
    startThread (juce::Thread::Priority::low);
}

void KickBassPhaseAlignAudioProcessor::releaseResources()
{
    stopThread (4000);
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::Path::set (const Correction& c, double sampleRate, int latency)
{
    settings = c;
    delay = juce::jlimit (1.0, 2.0 * latency, latency + c.delayMs * 0.001 * sampleRate);

    // All-pass del secondo ordine, Q = 1/sqrt 2.
    const auto n = 1.0 / std::tan (juce::MathConstants<double>::pi * c.allpassFreq / sampleRate);
    const auto invQ = juce::MathConstants<double>::sqrt2;
    const auto norm = 1.0 / (1.0 + invQ * n + n * n);
    b0 = (float) (norm * (1.0 - n * invQ + n * n));
    b1 = (float) (norm * 2.0 * (1.0 - n * n));
    for (int ch = 0; ch < 2; ++ch)
        z1[ch] = z2[ch] = 0.0f;
}

float KickBassPhaseAlignAudioProcessor::Path::process (const std::vector<float>& ring, int writePos, int ch)
{
    const int mask = (int) ring.size() - 1;
    const auto whole = (int) delay;
    const auto t = (float) (delay - whole);
    const auto at = [&] (int d) { return ring[(size_t) ((writePos - d) & mask)]; };

    // Interpolazione di Lagrange del terzo ordine fra i campioni attorno al ritardo.
    float x = at (whole);
    if (t > 0.0f)
        x = at (whole - 1) * (-t * (t - 1.0f) * (t - 2.0f) / 6.0f)
          + x              * ((t + 1.0f) * (t - 1.0f) * (t - 2.0f) / 2.0f)
          + at (whole + 1) * (-(t + 1.0f) * t * (t - 2.0f) / 2.0f)
          + at (whole + 2) * ((t + 1.0f) * t * (t - 1.0f) / 6.0f);

    if (settings.allpass)
    {
        const float y = b0 * x + z1[ch];
        z1[ch] = b1 * x - b1 * y + z2[ch];
        z2[ch] = x - b0 * y;
        x = y;
    }
    return settings.invert ? -x : x;
}

//==============================================================================
Correction KickBassPhaseAlignAudioProcessor::getManualCorrection() const
{
    Correction c;
    c.delayMs     = apvts.getRawParameterValue ("delayMs")->load();
    c.invert      = apvts.getRawParameterValue ("polarityInvert")->load() > 0.5f;
    c.allpass     = apvts.getRawParameterValue ("allpassEnabled")->load() > 0.5f;
    c.allpassFreq = apvts.getRawParameterValue ("allpassFreq")->load();
    return c;
}

void KickBassPhaseAlignAudioProcessor::setManualCorrection (const Correction& c)
{
    const auto set = [this] (const char* id, float value)
    {
        auto* p = apvts.getParameter (id);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (value));
        p->endChangeGesture();
    };
    set ("delayMs", c.delayMs);
    set ("polarityInvert", c.invert ? 1.0f : 0.0f);
    set ("allpassEnabled", c.allpass ? 1.0f : 0.0f);
    if (c.allpass)
        set ("allpassFreq", c.allpassFreq);
}

void KickBassPhaseAlignAudioProcessor::storeAutoCorrection (const Correction& c)
{
    ++autoVersion;
    autoDelayMs = c.delayMs;
    autoInvert = c.invert;
    autoAllpass = c.allpass;
    autoAllpassFreq = c.allpassFreq;
    ++autoVersion;
}

// Se la scrittura e' in corso non tocca dest: si riprova al blocco successivo.
bool KickBassPhaseAlignAudioProcessor::loadAutoCorrection (Correction& dest) const
{
    const auto before = autoVersion.load();
    Correction c;
    c.delayMs = autoDelayMs;
    c.invert = autoInvert;
    c.allpass = autoAllpass;
    c.allpassFreq = autoAllpassFreq;
    if ((before & 1) != 0 || autoVersion.load() != before)
        return false;
    dest = c;
    return true;
}

Correction KickBassPhaseAlignAudioProcessor::getActiveCorrection() const
{
    Correction c = getManualCorrection();
    if (isAutoMode())
        loadAutoCorrection (c);
    return c;
}

//==============================================================================
PhaseCurve KickBassPhaseAlignAudioProcessor::getPhaseCurve() const
{
    const juce::ScopedLock sl (analysisLock);
    return isSpectral() ? phaseCurve : PhaseCurve();
}

void KickBassPhaseAlignAudioProcessor::setPhaseCurve (const PhaseCurve& c)
{
    const juce::ScopedLock sl (analysisLock);
    phaseCurve = c;
}

PhaseCurve KickBassPhaseAlignAudioProcessor::wantedCurve() const
{
    return apvts.getRawParameterValue ("bypass")->load() > 0.5f ? PhaseCurve() : getPhaseCurve();
}

void KickBassPhaseAlignAudioProcessor::loadCurve (const PhaseCurve& curve, int filter)
{
    auto ir = makePhaseFilter (curve, currentSampleRate, curveHalf);

    // Uno zero in piu' o in meno in coda: dalla lunghezza il thread audio capisce
    // quando il filtro nuovo e' davvero installato.
    if (phaseFilters[filter].getCurrentIRSize() == (int) ir.size())
        ir.push_back (0.0f);
    pendingFilterSize = (int) ir.size();
    filterWarmup = 2 * curveHalf + juce::roundToInt (currentSampleRate * 0.07); // memoria + dissolvenza interna
    filterFade = 0;

    juce::AudioBuffer<float> buffer (1, (int) ir.size());
    buffer.copyFrom (0, 0, ir.data(), (int) ir.size());
    phaseFilters[filter].loadImpulseResponse (std::move (buffer), currentSampleRate, juce::dsp::Convolution::Stereo::no,
                                     juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
    loadedCurve = curve;
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::requestAnalysis()
{
    const juce::ScopedLock sl (analysisLock);
    buttonResultReady = false;
    analysisRequested = true;
}

bool KickBassPhaseAlignAudioProcessor::takeAnalysisResult (AlignResult& dest)
{
    const juce::ScopedLock sl (analysisLock);
    if (! buttonResultReady)
        return false;
    dest = buttonResult;
    buttonResultReady = false;
    return true;
}

AlignResult KickBassPhaseAlignAudioProcessor::getLastAutoResult() const
{
    const juce::ScopedLock sl (analysisLock);
    return autoResult;
}

void KickBassPhaseAlignAudioProcessor::updateTrackProperties (const TrackProperties& properties)
{
    const juce::ScopedLock sl (analysisLock);
    trackName = properties.name;
}

juce::String KickBassPhaseAlignAudioProcessor::getTrackName() const
{
    const juce::ScopedLock sl (analysisLock);
    return trackName;
}

void KickBassPhaseAlignAudioProcessor::run()
{
    const double rate = currentSampleRate;
    const auto historyLength = (size_t) (4.0 * rate), minimum = (size_t) (2.0 * rate);
    std::vector<float> kick, bass;
    size_t newSamples = 0;

    while (! threadShouldExit())
    {
        wait (100);

        if (! filterPending)
            if (const auto curve = wantedCurve(); curve.radians != loadedCurve.radians)
            {
                loadCurve (curve, activeFilter ^ 1);
                filterPending = true;
            }

        int s1 = 0, n1 = 0, s2 = 0, n2 = 0;
        analysisFifo.prepareToRead (analysisFifo.getNumReady(), s1, n1, s2, n2);
        float peak = 0.0f;
        const auto oldSize = kick.size();
        const auto append = [&] (int start, int count)
        {
            for (int i = start; i < start + count; ++i)
            {
                const auto f = analysisFrames[(size_t) i];
                kick.push_back (f.kick);
                bass.push_back (f.bass);
                peak = juce::jmax (peak, std::abs (f.kick), std::abs (f.bass));
            }
        };
        append (s1, n1);
        append (s2, n2);
        analysisFifo.finishedRead (n1 + n2);

        if (peak < 1.0e-4f) // il silenzio non conta come ascolto
        {
            kick.resize (oldSize);
            bass.resize (oldSize);
        }
        else
        {
            newSamples += (size_t) (n1 + n2);
        }

        if (kick.size() > historyLength)
        {
            const auto excess = (std::ptrdiff_t) (kick.size() - historyLength);
            kick.erase (kick.begin(), kick.begin() + excess);
            bass.erase (bass.begin(), bass.begin() + excess);
        }

        const bool requested = analysisRequested.load();
        const bool automatic = isAutoMode() && newSamples >= (size_t) rate;
        if (kick.size() < minimum || ! (requested || automatic))
            continue;

        const auto current = getActiveCorrection();
        const auto result = findBestAlignment (kick, bass, rate, current, getPhaseCurve(), isSpectral());
        newSamples = 0;

        // Si cambia solo se ne vale la pena, per non inseguire ogni nota.
        if (isAutoMode() && result.status == AlignResult::Status::ok && result.gainDb >= 0.4f)
        {
            storeAutoCorrection (result.correction);
            setPhaseCurve (result.curve);
        }

        const juce::ScopedLock sl (analysisLock);
        if (isAutoMode())
            autoResult = result;
        if (requested)
        {
            buttonResult = result;
            buttonResultReady = true;
            analysisRequested = false;
        }
    }
}

bool KickBassPhaseAlignAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Input principale e output devono combaciare (stereo o mono, entrambi uguali).
    auto mainIn  = layouts.getChannelSet (true, 0);
    auto mainOut = layouts.getChannelSet (false, 0);

    if (mainIn != mainOut)
        return false;

    if (mainIn != juce::AudioChannelSet::mono() && mainIn != juce::AudioChannelSet::stereo())
        return false;

    // Il bus sidechain è opzionale ma se presente deve essere mono o stereo.
    if (layouts.inputBuses.size() > 1)
    {
        auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled()
            && sc != juce::AudioChannelSet::mono()
            && sc != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const auto mainIn = getBusBuffer (buffer, true, 0);
    const auto sidechain = getBusCount (true) > 1 ? getBusBuffer (buffer, true, 1) : juce::AudioBuffer<float>();
    auto mainOut = getBusBuffer (buffer, false, 0);

    const int numSamples = buffer.getNumSamples();
    const int numChannels = juce::jmin (2, mainIn.getNumChannels(), mainOut.getNumChannels());
    const int scChannels = sidechain.getNumChannels();

    if (numChannels == 0 || numSamples == 0)
        return;

    loadAutoCorrection (lastAutoCorrection);
    const bool bypassed = apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    const Correction wanted = bypassed ? Correction() : isAutoMode() ? lastAutoCorrection : getManualCorrection();
    const int ringMask = (int) inputRing[0].size() - 1;

    // --- Posizione musicale ---
    double bpm = visualBpm.load();
    bool playing = false;
    double startBeat = freeRunningBeat;

    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto t = pos->getBpm(); t.hasValue() && *t > 0.0)
                bpm = *t;

            if (auto ppq = pos->getPpqPosition(); pos->getIsPlaying() && ppq.hasValue())
            {
                playing = true;
                startBeat = *ppq;
            }
        }

    visualBpm = bpm;
    const double beatsPerSample = bpm / (60.0 * currentSampleRate);
    const double beatLatency = playing ? getLatencySamples() * beatsPerSample : 0.0;

    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    visualFifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    // Durante l'export l'analisi si ferma: la correzione resta quella gia' trovata
    // e ogni export suona uguale.
    int aStart1 = 0, aSize1 = 0, aStart2 = 0, aSize2 = 0;
    analysisFifo.prepareToWrite (isNonRealtime() ? 0 : numSamples, aStart1, aSize1, aStart2, aSize2);

    for (int i = 0; i < numSamples; ++i)
    {
        if (fadeLeft == 0 && paths[activePath].settings != wanted)
        {
            activePath ^= 1;
            paths[activePath].set (wanted, currentSampleRate, shiftLatency);
            fadeLeft = fadeLength;
        }
        const float fade = 1.0f - (float) fadeLeft / (float) fadeLength;
        float dry = 0.0f, kick = 0.0f;

        // Il sidechain va letto prima di scrivere l'uscita: i canali possono coincidere.
        for (int ch = 0; ch < scChannels; ++ch)
            kick += sidechain.getReadPointer (ch)[i];

        for (int ch = 0; ch < numChannels; ++ch)
        {
            const float in = mainIn.getReadPointer (ch)[i];
            inputRing[ch][(size_t) ringPos] = in;

            float out = paths[activePath].process (inputRing[ch], ringPos, ch);
            if (fadeLeft > 0)
                out = fade * out + (1.0f - fade) * paths[activePath ^ 1].process (inputRing[ch], ringPos, ch);

            mainOut.getWritePointer (ch)[i] = out;
            dry += in;
        }

        dry /= (float) numChannels;
        kick /= (float) juce::jmax (1, scChannels);

        ringPos = (ringPos + 1) & ringMask;
        fadeLeft = juce::jmax (0, fadeLeft - 1);

        if (i < aSize1 + aSize2)
            analysisFrames[(size_t) (i < aSize1 ? aStart1 + i : aStart2 + i - aSize1)] = { kick, dry };

        std::swap (kick, kickDelay[(size_t) kickDelayPos]);
        kickDelayPos = (kickDelayPos + 1) % (int) kickDelay.size();

        if (i < size1 + size2)
            visualFrames[(size_t) (i < size1 ? start1 + i : start2 + i - size1)]
                = { startBeat + i * beatsPerSample - beatLatency, kick, 0.0f };
    }

    // Rotazione di fase per frequenza.
    for (int start = 0; start < numSamples; start += maxBlock)
    {
        juce::AudioBuffer<float> part (mainOut.getArrayOfWritePointers(), mainOut.getNumChannels(),
                                       start, juce::jmin (maxBlock, numSamples - start));
        applyPhaseFilter (part);
    }

    for (int i = 0; i < size1 + size2; ++i)
    {
        float wet = 0.0f;
        for (int ch = 0; ch < numChannels; ++ch)
            wet += mainOut.getReadPointer (ch)[i];
        visualFrames[(size_t) (i < size1 ? start1 + i : start2 + i - size1)].bass = wet / (float) numChannels;
    }

    visualFifo.finishedWrite (size1 + size2);
    analysisFifo.finishedWrite (aSize1 + aSize2);
    freeRunningBeat = startBeat + numSamples * beatsPerSample;
}

void KickBassPhaseAlignAudioProcessor::applyPhaseFilter (juce::AudioBuffer<float>& buffer)
{
    const int n = buffer.getNumSamples(), channels = juce::jmin (buffer.getNumChannels(), filterScratch.getNumChannels());
    const int active = activeFilter;
    const bool pending = filterPending;

    if (pending)
    {
        for (int ch = 0; ch < channels; ++ch)
            filterScratch.copyFrom (ch, 0, buffer, ch, 0, n);
        auto block = juce::dsp::AudioBlock<float> (filterScratch).getSubBlock (0, (size_t) n);
        phaseFilters[active ^ 1].process (juce::dsp::ProcessContextReplacing<float> (block));
    }

    juce::dsp::AudioBlock<float> block (buffer);
    phaseFilters[active].process (juce::dsp::ProcessContextReplacing<float> (block));

    if (! pending || phaseFilters[active ^ 1].getCurrentIRSize() != pendingFilterSize)
        return;

    if (filterWarmup > 0)
    {
        filterWarmup -= n;
        return;
    }

    for (int i = 0; i < n; ++i)
    {
        const float mix = juce::jmin (1.0f, (float) ++filterFade / (float) fadeLength);
        for (int ch = 0; ch < channels; ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            d[i] += mix * (filterScratch.getReadPointer (ch)[i] - d[i]);
        }
    }

    if (filterFade >= fadeLength)
    {
        activeFilter = active ^ 1;
        filterPending = false;
    }
}

int KickBassPhaseAlignAudioProcessor::readVisualFrames (std::vector<VisualFrame>& dest)
{
    int start1 = 0, size1 = 0, start2 = 0, size2 = 0;
    visualFifo.prepareToRead (visualFifo.getNumReady(), start1, size1, start2, size2);
    dest.clear();
    dest.insert (dest.end(), visualFrames.begin() + start1, visualFrames.begin() + start1 + size1);
    dest.insert (dest.end(), visualFrames.begin() + start2, visualFrames.begin() + start2 + size2);
    visualFifo.finishedRead (size1 + size2);
    return (int) dest.size();
}

//==============================================================================
juce::AudioProcessorEditor* KickBassPhaseAlignAudioProcessor::createEditor()
{
    return new KickBassPhaseAlignAudioProcessorEditor (*this);
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    Correction c;
    c.delayMs = autoDelayMs;
    c.invert = autoInvert;
    c.allpass = autoAllpass;
    c.allpassFreq = autoAllpassFreq;
    state.setProperty ("autoDelayMs", c.delayMs, nullptr);
    state.setProperty ("autoInvert", c.invert, nullptr);
    state.setProperty ("autoAllpass", c.allpass, nullptr);
    state.setProperty ("autoAllpassFreq", c.allpassFreq, nullptr);
    {
        const juce::ScopedLock sl (analysisLock);
        juce::StringArray values;
        for (auto r : phaseCurve.radians)
            values.add (juce::String (r, 4));
        state.setProperty ("phaseCurve", values.joinIntoString (" "), nullptr);
    }
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void KickBassPhaseAlignAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
    {
        const auto state = juce::ValueTree::fromXml (*xmlState);
        const auto limit = (float) maxShiftMs;
        Correction c;
        c.delayMs     = juce::jlimit (-limit, limit, (float) state.getProperty ("autoDelayMs", 0.0f));
        c.invert      = state.getProperty ("autoInvert", false);
        c.allpass     = state.getProperty ("autoAllpass", false);
        c.allpassFreq = juce::jlimit (20.0f, 2000.0f, (float) state.getProperty ("autoAllpassFreq", 120.0f));
        PhaseCurve curve;
        const auto values = juce::StringArray::fromTokens (state.getProperty ("phaseCurve").toString(), " ", "");
        if (values.size() == PhaseCurve::size)
            for (int i = 0; i < PhaseCurve::size; ++i)
                curve.radians[(size_t) i] = juce::jlimit (-3.2f, 3.2f, values[i].getFloatValue());
        setPhaseCurve (curve);
        apvts.replaceState (state);
        storeAutoCorrection (c);
    }
}

//==============================================================================
// Questa funzione è richiesta da JUCE per istanziare il plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KickBassPhaseAlignAudioProcessor();
}
