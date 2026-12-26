#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
void RobotFx::prepare (double sampleRate)
{
    sr = sampleRate;
    const double ms[] = { 5.3, 7.9, 11.7 };
    for (int i = 0; i < 3; ++i) combs[i].assign ((size_t) juce::roundToInt (sr * ms[i] * 0.001), 0.0f);
    chorusBuf.assign ((size_t) juce::nextPowerOfTwo (juce::roundToInt (sr * 0.05)), 0.0f);
    reset();
}

void RobotFx::reset()
{
    for (int i = 0; i < 3; ++i) { std::fill (combs[i].begin(), combs[i].end(), 0.0f); combPos[i] = 0; combLp[i] = 0; }
    std::fill (chorusBuf.begin(), chorusBuf.end(), 0.0f);
    chorusPos = 0; ringPhase = lfo = 0; held = holdCount = 0;
    now = {};
}

void RobotFx::process (const float* in, float* left, float* right, int n, const Amounts& target)
{
    constexpr float twoPi = juce::MathConstants<float>::twoPi;
    const float glide = 1.0f - (float) std::exp (-1.0 / (sr * 0.02));
    const int cmask = (int) chorusBuf.size() - 1;

    for (int i = 0; i < n; ++i)
    {
        now.metal   += glide * (target.metal   - now.metal);
        now.ring    += glide * (target.ring    - now.ring);
        now.ringHz  += glide * (target.ringHz  - now.ringHz);
        now.digital += glide * (target.digital - now.digital);
        now.chorus  += glide * (target.chorus  - now.chorus);
        float x = in[i];

        // Modulazione ad anello
        ringPhase += now.ringHz / sr;
        if (ringPhase >= 1.0) ringPhase -= 1.0;
        x *= 1.0f - now.ring + now.ring * 1.4f * std::sin (twoPi * (float) ringPhase);

        // Metallo: tre piccoli tubi risonanti
        float tube = 0;
        for (int c = 0; c < 3; ++c)
        {
            float& cell = combs[c][(size_t) combPos[c]];
            const float y = cell;
            combLp[c] += 0.7f * (y - combLp[c]);
            cell = x + combLp[c] * (0.55f + 0.33f * now.metal);
            if (++combPos[c] >= (int) combs[c].size()) combPos[c] = 0;
            tube += (c == 1 ? -y : y);
        }
        x = x * (1.0f - 0.45f * now.metal) + tube * now.metal * 0.38f;

        // Digitale: meno campioni e meno bit
        if (now.digital > 0.001f)
        {
            const float rate = 22000.0f * std::pow (0.11f, now.digital);
            holdCount += rate / (float) sr;
            const float levels = std::exp2 (12.0f - 7.5f * now.digital);
            if (holdCount >= 1.0f) { holdCount -= std::floor (holdCount); held = std::round (x * levels) / levels; }
            const float m = juce::jmin (1.0f, now.digital * 8.0f);
            x += m * (held - x);
        }

        // Coro
        chorusBuf[(size_t) chorusPos] = x;
        lfo += 0.6 / sr; if (lfo >= 1.0) lfo -= 1.0;
        auto tap = [&] (float ms, float phase)
        {
            const float d = (ms + 2.2f * std::sin (twoPi * ((float) lfo + phase))) * 0.001f * (float) sr;
            const int di = (int) d; const float t = d - (float) di;
            return chorusBuf[(size_t) ((chorusPos - di) & cmask)] * (1 - t) + chorusBuf[(size_t) ((chorusPos - di - 1) & cmask)] * t;
        };
        const float c = now.chorus, keep = 1.0f - 0.35f * c;
        left[i]  = x * keep + c * 0.55f * (tap (11.0f, 0.0f)  + 0.6f * tap (19.0f, 0.55f));
        right[i] = x * keep + c * 0.55f * (tap (14.0f, 0.33f) + 0.6f * tap (23.0f, 0.8f));
        chorusPos = (chorusPos + 1) & cmask;
    }
}

//==============================================================================
AltraVoceProcessor::AltraVoceProcessor()
    : AudioProcessor (BusesProperties().withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "AltraVoce", createLayout())
{
    auto p = [this] (const juce::String& id) { return apvts.getRawParameterValue (id); };
    pVoice = p ("voice"); pSource = p ("source"); pSing = p ("singing"); pKeyOn = p ("keyon"); pRoot = p ("root");
    pScale = p ("scale"); pKeyAmount = p ("keyamount"); pMix = p ("mix"); pGain = p ("gain"); pBypass = p ("bypass"); pLive = p ("live");

    for (auto& v : Voices::all())
    {
        std::array<std::atomic<float>*, Voices::numKnobs> a {};
        for (int k : Voices::knobsFor (v)) a[(size_t) k] = p (Voices::paramId (v, k));
        voiceParams.push_back (a);
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout AltraVoceProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto id = [] (const String& s) { return ParameterID { s, 1 }; };

    StringArray names;
    for (auto& v : Voices::all()) names.add (String::fromUTF8 (v.name));
    l.add (std::make_unique<AudioParameterChoice> (id ("voice"), "Voce", names, 1));
    l.add (std::make_unique<AudioParameterChoice> (id ("source"), "Chi parla", StringArray { "Uomo", "Donna" }, 0));
    l.add (std::make_unique<AudioParameterBool>   (id ("singing"), "Canto", false));
    l.add (std::make_unique<AudioParameterBool>   (id ("live"), "Tempo reale", false,
                                                   AudioParameterBoolAttributes().withAutomatable (false)));
    l.add (std::make_unique<AudioParameterBool>   (id ("keyon"), String::fromUTF8 ("Tonalità attiva"), false));
    l.add (std::make_unique<AudioParameterChoice> (id ("root"), String::fromUTF8 ("Tonalità"), Voices::notes(), 0));
    l.add (std::make_unique<AudioParameterChoice> (id ("scale"), "Scala", Voices::scales(), 1));
    auto percent = AudioParameterFloatAttributes().withLabel ("%");
    l.add (std::make_unique<AudioParameterFloat>  (id ("keyamount"), "Correzione", NormalisableRange<float> (0, 100, 1), 80.0f, percent));
    l.add (std::make_unique<AudioParameterFloat>  (id ("mix"), "Mix", NormalisableRange<float> (0, 100, 1), 100.0f, percent));
    l.add (std::make_unique<AudioParameterFloat>  (id ("gain"), "Volume", NormalisableRange<float> (-24, 12, 0.1f), 0.0f,
                                                   AudioParameterFloatAttributes().withLabel ("dB")));
    l.add (std::make_unique<AudioParameterBool>   (id ("bypass"), "Bypass", false));

    for (auto& v : Voices::all())
        for (int k : Voices::knobsFor (v))
        {
            const auto& info = Voices::knobs()[(size_t) k];
            NormalisableRange<float> range (info.min, info.max, info.step);
            if (k == Voices::ringHz) range.setSkewForCentre (120.0f);
            l.add (std::make_unique<AudioParameterFloat> (id (Voices::paramId (v, k)),
                                                          String::fromUTF8 (v.name) + " - " + String::fromUTF8 (info.name),
                                                          range, v.defaults[(size_t) k],
                                                          AudioParameterFloatAttributes().withLabel (info.unit)));
        }
    return l;
}

bool AltraVoceProcessor::isBusesLayoutSupported (const BusesLayout& b) const
{
    const auto in = b.getMainInputChannelSet(), out = b.getMainOutputChannelSet();
    const auto mono_ = juce::AudioChannelSet::mono(), stereo = juce::AudioChannelSet::stereo();
    return (out == mono_ || out == stereo) && (in == mono_ || in == stereo) && ! (in == stereo && out == mono_);
}

void AltraVoceProcessor::prepareToPlay (double sr, int block)
{
    engine.setLive (pLive->load() > 0.5f);
    engine.prepare (sr);
    fx.prepare (sr);
    setLatencySamples (engine.getLatency());
    dry.setSize (2, juce::roundToInt (sr * 0.2));
    dry.clear();
    dryPos = 0;
    for (auto* v : { &mono, &wet, &wetL, &wetR }) v->assign ((size_t) juce::jmax (64, block), 0.0f);
    mix.reset (sr, 0.03); gain.reset (sr, 0.03);
    mix.setCurrentAndTargetValue (pMix->load() * 0.01f);
    gain.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (pGain->load()));
    columnSize = juce::roundToInt (sr * 4.0 / historySize);
    columnCount = 0; column = {};
}

VoiceSettings AltraVoceProcessor::readSettings (RobotFx::Amounts& a) const
{
    const auto index = (size_t) juce::jlimit (0, (int) Voices::all().size() - 1, juce::roundToInt (pVoice->load()));
    const auto& v = Voices::all()[index];
    auto knob = [&] (int k) { auto* p = voiceParams[index][(size_t) k]; return p != nullptr ? p->load() : 0.0f; };
    const bool woman = pSource->load() > 0.5f;
    const auto& from = woman ? v.fromWoman : v.fromMan;

    VoiceSettings s;
    s.robotPitch  = v.robot;
    s.robotHz     = v.robotHz;
    s.stepped     = v.stepped;
    s.shiftSemis  = from.semis;
    s.sourceHz    = woman ? 205.0f : 120.0f;
    s.pitchSemis  = knob (Voices::pitch);
    s.intonation  = knob (Voices::intonation) * 0.01f;
    s.singing     = pSing->load() > 0.5f;
    s.keyOn       = pKeyOn->load() > 0.5f;
    s.scaleMask   = Voices::scaleMask (juce::roundToInt (pScale->load()), juce::roundToInt (pRoot->load()));
    s.keyAmount   = pKeyAmount->load() * 0.01f;
    s.formant     = from.formant * std::exp2 (knob (Voices::timbre) / 12.0f);
    s.formantLow  = v.formantLow;
    s.formantHigh = v.formantHigh;
    s.breath      = knob (Voices::breath) * 0.01f;
    s.rough       = knob (Voices::rough) * 0.01f;
    s.tremor      = knob (Voices::tremor) * 0.01f;
    s.bright      = knob (Voices::bright) * 0.01f;
    s.body        = knob (Voices::body) * 0.01f;

    a = {};
    if (v.robot)
        a = { knob (Voices::metal) * 0.01f, knob (Voices::ringMix) * 0.01f, knob (Voices::ringHz),
              knob (Voices::digital) * 0.01f, knob (Voices::chorus) * 0.01f };
    return s;
}

void AltraVoceProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer&)         { run (b, pBypass->load() > 0.5f); }
void AltraVoceProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer&) { run (b, true); }

void AltraVoceProcessor::run (juce::AudioBuffer<float>& buffer, bool bypassed)
{
    juce::ScopedNoDenormals noDenormals;
    const int total = buffer.getNumSamples();
    const int ins = getTotalNumInputChannels(), outs = getTotalNumOutputChannels();
    if (ins == 0 || outs == 0 || mono.empty()) return;

    if (const bool live = pLive->load() > 0.5f; live != engine.isLive())
    {
        engine.setLive (live);
        fx.reset();
        triggerAsyncUpdate();   // l'host va avvisato del nuovo ritardo fuori dal thread audio
    }

    RobotFx::Amounts amounts;
    const auto settings = readSettings (amounts);
    mix.setTargetValue (bypassed ? 0.0f : pMix->load() * 0.01f);
    gain.setTargetValue (bypassed ? 1.0f : juce::Decibels::decibelsToGain (pGain->load()));
    const int latency = engine.getLatency(), dryLen = dry.getNumSamples();

    for (int start = 0; start < total;)
    {
        const int n = juce::jmin (total - start, (int) mono.size());
        const float* l = buffer.getReadPointer (0, start);
        const float* r = buffer.getReadPointer (ins > 1 ? 1 : 0, start);
        for (int i = 0; i < n; ++i) mono[(size_t) i] = 0.5f * (l[i] + r[i]);

        engine.process (mono.data(), wet.data(), n, settings);
        fx.process (wet.data(), wetL.data(), wetR.data(), n, amounts);

        float* outL = buffer.getWritePointer (0, start);
        float* outR = outs > 1 ? buffer.getWritePointer (1, start) : nullptr;
        auto sp = scopePos.load (std::memory_order_relaxed);
        for (int i = 0; i < n; ++i)
        {
            const float inL = l[i], inR = r[i];
            dry.setSample (0, dryPos, inL);
            dry.setSample (1, dryPos, inR);
            const int rd = (dryPos - latency + dryLen) % dryLen;
            const float dl = dry.getSample (0, rd), drr = dry.getSample (1, rd);
            dryPos = (dryPos + 1) % dryLen;

            const float m = mix.getNextValue(), g = gain.getNextValue();
            auto soft = [] (float x)   // solo sopra 0.9, per non gracchiare quando si urla
            {
                const float a = std::abs (x);
                return a <= 0.9f ? x : std::copysign (0.9f + 0.1f * std::tanh ((a - 0.9f) * 10.0f), x);
            };
            const float yl = (dl  + m * (soft (wetL[(size_t) i] * g) - dl));
            const float yr = (drr + m * (soft (wetR[(size_t) i] * g) - drr));
            outL[i] = outR != nullptr ? yl : 0.5f * (yl + yr);
            if (outR != nullptr) outR[i] = yr;

            const float shownDry = 0.5f * (dl + drr), shownWet = 0.5f * (yl + yr);
            scopeIn [sp % scopeSize].store (shownDry, std::memory_order_relaxed);
            scopeOut[sp % scopeSize].store (shownWet, std::memory_order_relaxed);
            ++sp;
            column.inPeak  = juce::jmax (column.inPeak,  std::abs (shownDry));
            column.outPeak = juce::jmax (column.outPeak, std::abs (shownWet));
            if (++columnCount >= columnSize)
            {
                const auto h = historyPos.load (std::memory_order_relaxed);
                const auto at = (size_t) (h % historySize) * 4;
                history[at].store (column.inPeak); history[at + 1].store (column.outPeak);
                history[at + 2].store (engine.getInputHz()); history[at + 3].store (engine.getOutputHz());
                historyPos.store (h + 1, std::memory_order_release);
                column = {}; columnCount = 0;
            }
        }
        scopePos.store (sp, std::memory_order_release);
        start += n;
    }
}

void AltraVoceProcessor::getStateInformation (juce::MemoryBlock& data)
{
    if (auto xml = apvts.copyState().createXml()) copyXmlToBinary (*xml, data);
}

void AltraVoceProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size); xml != nullptr && xml->hasTagName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*xml));
}

juce::AudioProcessorEditor* AltraVoceProcessor::createEditor() { return new AltraVoceEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AltraVoceProcessor(); }
