#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
KickBassPhaseAlignAudioProcessor::KickBassPhaseAlignAudioProcessor()
    : AudioProcessor (BusesProperties()
          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    analysisMain.resize (analysisBlockSize, 0.0f);
    analysisSidechain.resize (analysisBlockSize, 0.0f);
}

KickBassPhaseAlignAudioProcessor::~KickBassPhaseAlignAudioProcessor() = default;

//==============================================================================
juce::AudioProcessorValueTreeState::ParameterLayout
    KickBassPhaseAlignAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "delayMs", 1 },
        "Delay",
        juce::NormalisableRange<float> (-50.0f, 50.0f, 0.001f),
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

    return { params.begin(), params.end() };
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;

    juce::dsp::ProcessSpec spec;
    spec.sampleRate = sampleRate;
    spec.maximumBlockSize = (juce::uint32) samplesPerBlock;
    spec.numChannels = (juce::uint32) getMainBusNumOutputChannels();

    delayLine.prepare (spec);
    delayLine.setMaximumDelayInSamples ((int) (sampleRate * (maxLagMs / 1000.0) * 4.0) + samplesPerBlock);
    delayLine.reset();

    allpassFilters.resize ((size_t) spec.numChannels);
    for (auto& f : allpassFilters)
        f.reset();

    allpassCoefficients = juce::dsp::IIR::Coefficients<float>::makeAllPass (sampleRate, 120.0f);
    for (auto& f : allpassFilters)
        f.coefficients = allpassCoefficients;

    analysisSamplesCollected = 0;
    std::fill (analysisMain.begin(), analysisMain.end(), 0.0f);
    std::fill (analysisSidechain.begin(), analysisSidechain.end(), 0.0f);
}

void KickBassPhaseAlignAudioProcessor::releaseResources() {}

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
void KickBassPhaseAlignAudioProcessor::collectAnalysisSamples (
    const juce::AudioBuffer<float>& mainBuf,
    const juce::AudioBuffer<float>& scBuf)
{
    const int numSamples = mainBuf.getNumSamples();
    const int mainChans = mainBuf.getNumChannels();
    const int scChans = scBuf.getNumChannels();

    for (int i = 0; i < numSamples && analysisSamplesCollected < analysisBlockSize; ++i)
    {
        float mSum = 0.0f;
        for (int ch = 0; ch < mainChans; ++ch)
            mSum += mainBuf.getSample (ch, i);
        mSum /= (float) juce::jmax (1, mainChans);

        float sSum = 0.0f;
        for (int ch = 0; ch < scChans; ++ch)
            sSum += scBuf.getSample (ch, i);
        sSum /= (float) juce::jmax (1, scChans);

        analysisMain[(size_t) analysisSamplesCollected] = mSum;
        analysisSidechain[(size_t) analysisSamplesCollected] = sSum;
        ++analysisSamplesCollected;
    }

    if (analysisSamplesCollected >= analysisBlockSize)
    {
        runCrossCorrelationAndApply();
        autoAlignRequested = false;
        autoAlignInProgress = false;
        analysisSamplesCollected = 0;
    }
}

void KickBassPhaseAlignAudioProcessor::runCrossCorrelationAndApply()
{
    // Cross-correlazione normalizzata tra analysisMain e analysisSidechain,
    // cercando il ritardo (in campioni, positivo o negativo) che massimizza
    // la somiglianza tra le due forme d'onda nella banda bassa.
    const int maxLagSamples = (int) (currentSampleRate * (maxLagMs / 1000.0));
    const int n = analysisBlockSize;

    double bestScore = -1.0e18;
    int bestLag = 0;

    // Energia di normalizzazione (per rendere il punteggio comparabile tra lag diversi)
    double energyMain = 1.0e-9;
    double energySc = 1.0e-9;
    for (int i = 0; i < n; ++i)
    {
        energyMain += (double) analysisMain[(size_t) i] * analysisMain[(size_t) i];
        energySc   += (double) analysisSidechain[(size_t) i] * analysisSidechain[(size_t) i];
    }
    const double normFactor = std::sqrt (energyMain * energySc);

    for (int lag = -maxLagSamples; lag <= maxLagSamples; ++lag)
    {
        double sum = 0.0;
        int count = 0;

        for (int i = 0; i < n; ++i)
        {
            int j = i + lag;
            if (j < 0 || j >= n)
                continue;

            sum += (double) analysisMain[(size_t) i] * analysisSidechain[(size_t) j];
            ++count;
        }

        if (count < n / 4) // troppo poca sovrapposizione per fidarsi del risultato
            continue;

        const double score = sum / normFactor;

        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }

    // bestLag positivo significa: il riferimento (sidechain) è in anticipo rispetto
    // al main, quindi il main va ritardato di bestLag campioni per allinearsi.
    const double offsetMs = (bestLag / currentSampleRate) * 1000.0;
    lastDetectedOffsetMs = (float) offsetMs;

    if (auto* param = apvts.getParameter ("delayMs"))
    {
        const auto range = apvts.getParameterRange ("delayMs");
        const float clamped = juce::jlimit (range.start, range.end, (float) offsetMs);
        param->setValueNotifyingHost (range.convertTo0to1 (clamped));
    }
}

//==============================================================================
void KickBassPhaseAlignAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto mainInBlock  = getBusBuffer (buffer, true, 0);
    auto scInBlock    = getBusBuffer (buffer, true, 1);
    auto mainOutBlock = getBusBuffer (buffer, false, 0);

    const bool bypassed = apvts.getRawParameterValue ("bypass")->load() > 0.5f;

    // --- Raccolta campioni per l'analisi automatica, se richiesta dalla UI ---
    if (autoAlignRequested)
    {
        autoAlignInProgress = true;
        collectAnalysisSamples (mainInBlock, scInBlock);
    }

    if (bypassed)
    {
        if (mainOutBlock.getArrayOfWritePointers() != mainInBlock.getArrayOfReadPointers())
            mainOutBlock.makeCopyOf (mainInBlock, true);
        return;
    }

    const float delayMs = apvts.getRawParameterValue ("delayMs")->load();
    const bool polarityInvert = apvts.getRawParameterValue ("polarityInvert")->load() > 0.5f;
    const bool allpassEnabled = apvts.getRawParameterValue ("allpassEnabled")->load() > 0.5f;
    const float allpassFreq = apvts.getRawParameterValue ("allpassFreq")->load();

    const double delaySamples = (delayMs / 1000.0) * currentSampleRate;

    if (allpassEnabled)
    {
        auto* newCoeffs = juce::dsp::IIR::Coefficients<float>::makeAllPass (currentSampleRate, allpassFreq).get();
        allpassCoefficients->coefficients = newCoeffs->coefficients;
    }

    const int numChannels = mainOutBlock.getNumChannels();
    const int numSamples = mainOutBlock.getNumSamples();

    for (int ch = 0; ch < numChannels; ++ch)
    {
        auto* in  = mainInBlock.getReadPointer (juce::jmin (ch, mainInBlock.getNumChannels() - 1));
        auto* out = mainOutBlock.getWritePointer (ch);

        for (int i = 0; i < numSamples; ++i)
        {
            float sample = in[i];

            // 1) Delay frazionario (positivo = ritarda, negativo = anticipa
            //    nei limiti del buffer già scritto in questa linea di delay)
            delayLine.pushSample (ch, sample);
            float delayed = delayLine.popSample (ch, (float) juce::jmax (0.0, delaySamples), true);

            // 2) Inversione di polarità
            if (polarityInvert)
                delayed = -delayed;

            // 3) Rotazione di fase continua (all-pass), opzionale
            if (allpassEnabled && ch < (int) allpassFilters.size())
                delayed = allpassFilters[(size_t) ch].processSample (delayed);

            out[i] = delayed;
        }
    }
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
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void KickBassPhaseAlignAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xmlState));
}

//==============================================================================
// Questa funzione è richiesta da JUCE per istanziare il plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new KickBassPhaseAlignAudioProcessor();
}
