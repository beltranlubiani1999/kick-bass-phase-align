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
        juce::ParameterID { "autoMode", 1 },
        "Auto Mode",
        false));

    return { params.begin(), params.end() };
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::prepareToPlay (double sampleRate, int)
{
    stopThread (4000);

    currentSampleRate = sampleRate;
    visualSampleRate = sampleRate;
    latencySamples = juce::roundToInt (sampleRate * maxShiftMs / 1000.0) + 2; // + 2: margine per l'interpolazione
    setLatencySamples (latencySamples);

    const auto ringSize = (size_t) juce::nextPowerOfTwo (2 * latencySamples + 8);
    for (auto& r : inputRing)
        r.assign (ringSize, 0.0f);
    ringPos = 0;

    kickDelay.assign ((size_t) juce::jmax (1, latencySamples), 0.0f);
    kickDelayPos = 0;

    fadeLength = juce::jmax (1, juce::roundToInt (sampleRate * 0.04));
    fadeLeft = 0;
    loadAutoCorrection (lastAutoCorrection);
    const bool bypassed = apvts.getRawParameterValue ("bypass")->load() > 0.5f;
    paths[activePath].set (bypassed ? Correction() : isAutoMode() ? lastAutoCorrection : getManualCorrection(),
                           sampleRate, latencySamples);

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
        const auto result = findBestAlignment (kick, bass, rate, current);
        newSamples = 0;

        // Si cambia solo se ne vale la pena, per non inseguire ogni nota.
        if (isAutoMode() && result.status == AlignResult::Status::ok && result.gainDb >= 0.5f)
            storeAutoCorrection (result.correction);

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
    const double beatLatency = playing ? latencySamples * beatsPerSample : 0.0;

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
            paths[activePath].set (wanted, currentSampleRate, latencySamples);
            fadeLeft = fadeLength;
        }
        const float fade = 1.0f - (float) fadeLeft / (float) fadeLength;
        float dry = 0.0f, wet = 0.0f, kick = 0.0f;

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
            wet += out;
        }

        dry /= (float) numChannels;
        wet /= (float) numChannels;
        kick /= (float) juce::jmax (1, scChannels);

        ringPos = (ringPos + 1) & ringMask;
        fadeLeft = juce::jmax (0, fadeLeft - 1);

        if (i < aSize1 + aSize2)
            analysisFrames[(size_t) (i < aSize1 ? aStart1 + i : aStart2 + i - aSize1)] = { kick, dry };

        std::swap (kick, kickDelay[(size_t) kickDelayPos]);
        kickDelayPos = (kickDelayPos + 1) % (int) kickDelay.size();

        if (i < size1 + size2)
            visualFrames[(size_t) (i < size1 ? start1 + i : start2 + i - size1)]
                = { startBeat + i * beatsPerSample - beatLatency, kick, wet };
    }

    visualFifo.finishedWrite (size1 + size2);
    analysisFifo.finishedWrite (aSize1 + aSize2);
    freeRunningBeat = startBeat + numSamples * beatsPerSample;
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
