// Prove del plugin.
//   AltraVoceTests render <in.wav> <out.wav> <voce> [param=valore ...]
//   AltraVoceTests shot <out.png> <in.wav> <voce> [param=valore ...]
//   AltraVoceTests check
#include "PluginEditor.h"
#include <iostream>

using namespace juce;

static AudioBuffer<float> load (const String& path, double& rate)
{
    AudioFormatManager m; m.registerBasicFormats();
    std::unique_ptr<AudioFormatReader> r (m.createReaderFor (File (path)));
    jassert (r != nullptr);
    AudioBuffer<float> b (2, (int) r->lengthInSamples);
    r->read (&b, 0, b.getNumSamples(), 0, true, true);
    rate = r->sampleRate;
    return b;
}

static void set (AltraVoceProcessor& p, const String& id, float v)
{
    auto* q = p.apvts.getParameter (id);
    if (q == nullptr) { std::cerr << "parametro sconosciuto " << id << std::endl; std::exit (2); }
    q->setValueNotifyingHost (q->convertTo0to1 (v));
}

static void configure (AltraVoceProcessor& p, const StringArray& a, int from)
{
    set (p, "voice", a[from].getFloatValue());
    for (int i = from + 1; i < a.size(); ++i)
        if (! a[i].startsWith ("tab="))
        set (p, a[i].upToFirstOccurrenceOf ("=", false, false), a[i].fromFirstOccurrenceOf ("=", false, false).getFloatValue());
}

static AudioBuffer<float> run (AltraVoceProcessor& p, const AudioBuffer<float>& in, double rate, int block, bool mixedBlocks = false)
{
    p.setPlayConfigDetails (2, 2, rate, block);
    p.prepareToPlay (rate, block);
    const int lat = p.getLatencySamples(), total = in.getNumSamples() + lat;
    AudioBuffer<float> out (2, total); out.clear();
    for (int c = 0; c < 2; ++c) out.copyFrom (c, 0, in, c, 0, in.getNumSamples());
    MidiBuffer midi; Random rnd (3);
    for (int s = 0; s < total;)
    {
        const int n = jmin (total - s, mixedBlocks ? 1 + rnd.nextInt (block) : block);
        AudioBuffer<float> view (out.getArrayOfWritePointers(), 2, s, n);
        p.processBlock (view, midi);
        s += n;
    }
    AudioBuffer<float> trimmed (2, in.getNumSamples());
    for (int c = 0; c < 2; ++c) trimmed.copyFrom (c, 0, out, c, lat, in.getNumSamples());
    return trimmed;
}

static int checks()
{
    int bad = 0;
    auto check = [&] (bool ok, const String& what) { std::cout << (ok ? "OK     " : "ERRORE ") << what << std::endl; bad += ok ? 0 : 1; };

    for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        AudioBuffer<float> in (2, (int) (rate * 3)); in.clear();
        double ph = 0;
        for (int i = 0; i < in.getNumSamples(); ++i)
        {
            const double t = i / rate, hz = 130.0 + 40.0 * std::sin (t * 4.0);
            ph += hz / rate;
            float x = 0; for (int h = 1; h < 20; ++h) x += (float) (std::sin (MathConstants<double>::twoPi * ph * h) / h);
            x *= 0.2f * (std::fmod (t, 0.5) < 0.35 ? 1.0f : 0.0f);
            in.setSample (0, i, x); in.setSample (1, i, x);
        }
        for (float live : { 0.0f, 1.0f })
            for (int v = 0; v < (int) Voices::all().size(); ++v)
            {
                AltraVoceProcessor a, b;
                for (auto* p : { &a, &b }) { set (*p, "voice", (float) v); set (*p, "live", live); }
                const auto t0 = Time::getMillisecondCounterHiRes();
                const auto x = run (a, in, rate, 512);
                const double cpu = (Time::getMillisecondCounterHiRes() - t0) / 30.0;
                const auto y = run (b, in, rate, 997, true);
                float diff = 0; bool finite = true;
                for (int i = 0; i < x.getNumSamples(); ++i)
                {
                    diff = jmax (diff, std::abs (x.getSample (0, i) - y.getSample (0, i)));
                    finite = finite && std::isfinite (x.getSample (0, i));
                }
                const float peak = x.getMagnitude (0, x.getNumSamples());
                check (finite && peak > 0.05f && peak <= 1.0f && diff < 1.0e-4f,
                       String (rate) + " Hz, " + String::fromUTF8 (Voices::all()[(size_t) v].name) + (live > 0 ? ", tempo reale" : "")
                       + ": picco " + String (peak, 2) + ", diff buffer " + String (diff, 6) + ", CPU " + String (cpu, 1) + "%");
            }
    }

    // Rumore, silenzio, valori non validi, parametri a caso e cambio di modo in corsa.
    AltraVoceProcessor p; Random r (5);
    p.setPlayConfigDetails (2, 2, 48000, 256); p.prepareToPlay (48000, 256);
    bool ok = true; MidiBuffer midi; AudioBuffer<float> b (2, 256);
    for (int n = 0; n < 6000; ++n)
    {
        if (n % 20 == 0) { auto& ps = p.getParameters(); ps[r.nextInt (ps.size())]->setValueNotifyingHost (r.nextFloat()); set (p, "bypass", 0); }
        const float g = n % 300 < 100 ? 0.0f : r.nextFloat() * 1.5f;
        for (int i = 0; i < 256; ++i) for (int c = 0; c < 2; ++c) b.setSample (c, i, g * (r.nextFloat() * 2 - 1) * (n % 7 ? 0.2f : 1.0f) + g * std::sin ((float) (n * 256 + i) * 0.02f));
        if (n == 1000) b.setSample (0, 3, std::numeric_limits<float>::quiet_NaN());
        p.processBlock (b, midi);
        if (n > 1100) for (int i = 0; i < 256; ++i) ok = ok && std::isfinite (b.getSample (0, i)) && std::abs (b.getSample (0, i)) < 4.0f;
    }
    check (ok, "parametri a caso, silenzio e valori non validi");

    // Radio: dopo il parlato arrivano i tre bip, poi silenzio.
    {
        AltraVoceProcessor q; set (q, "voice", 9); set (q, "radio", 1);
        AudioBuffer<float> in (2, 48000 * 3); in.clear();
        for (int i = 4800; i < 48000; ++i) for (int c = 0; c < 2; ++c) in.setSample (c, i, 0.3f * std::sin ((float) i * 0.09f));
        const auto o = run (q, in, 48000, 512);
        const float bips = o.getMagnitude (0, (int) (48000 * 1.72), 9600), after = o.getMagnitude (0, 48000 * 5 / 2, 24000);
        check (bips > 0.08f && after < 0.001f, "radio: bip " + String (bips, 3) + ", poi silenzio " + String (after, 5));
    }

    // Lo stato salvato torna uguale.
    AltraVoceProcessor s1, s2; MemoryBlock data;
    set (s1, "voice", 5); set (s1, "grandpa_tremor", 77); set (s1, "live", 1);
    s1.getStateInformation (data); s2.setStateInformation (data.getData(), (int) data.getSize());
    check (s2.apvts.getRawParameterValue ("voice")->load() == 5 && std::abs (s2.apvts.getRawParameterValue ("grandpa_tremor")->load() - 77) < 0.01f
           && s2.apvts.getRawParameterValue ("live")->load() == 1, "regolazioni salvate e ricaricate");
    std::cout << (bad == 0 ? "Tutto a posto" : String (bad) + " errori") << std::endl;
    return bad;
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI gui;
    StringArray a (argv + 1, argc - 1);
    if (a[0] == "check") return checks();

    const bool shot = a[0] == "shot";
    double rate = 0;
    auto in = load (shot ? a[2] : a[1], rate);
    AltraVoceProcessor p;
    configure (p, a, 3);
    const auto out = run (p, in, rate, 480);
    if (shot)
    {
        std::unique_ptr<AudioProcessorEditor> e (p.createEditor());
        if (a.contains ("tab=radio")) for (auto* c : static_cast<AltraVoceEditor*> (e.get())->panel.getChildren())
            if (auto* t = dynamic_cast<TextButton*> (c); t != nullptr && t->getButtonText() == "RADIO") { t->onClick(); break; }
        for (int i = 0; i < 30; ++i) static_cast<AltraVoceEditor*> (e.get())->panel.refresh();
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.5f);
        File f (a[1]); f.deleteFile(); FileOutputStream os (f);
        PNGImageFormat().writeImageToStream (img, os);
        return 0;
    }
    File f (a[2]); f.deleteFile();
    std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (new FileOutputStream (f), rate, 2, 24, {}, 0));
    w->writeFromAudioSampleBuffer (out, 0, out.getNumSamples());
    return 0;
}
