// Prove del plugin con kick e basso sintetici, e screenshot dell'interfaccia.
#include "PluginEditor.h"

#include <iostream>

using Processor = KickBassPhaseAlignAudioProcessor;
static int failures = 0;

static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "OK    " : "ERRORE ") << what << std::endl;
    failures += ok ? 0 : 1;
}

struct Transport : juce::AudioPlayHead
{
    double beat = 0.0, bpm = 120.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p;
        p.setBpm (bpm);
        p.setPpqPosition (beat);
        p.setIsPlaying (true);
        return p;
    }
};

struct Song
{
    static constexpr double rate = 48000.0;
    double bassLateMs = 0.0, bassHz = 55.0;
    double kickHz = 55.0;
    bool invert = false, kickOn = true, randomPhase = false;

    float kick (double t) const // cassa in quattro con frequenza che scende a 55 Hz
    {
        const double u = std::fmod (t, 0.5);
        const double phase = kickHz * u + 3.0 * (1.0 - std::exp (-u / 0.02));
        return kickOn ? (float) (0.8 * std::exp (-u / 0.12) * std::sin (juce::MathConstants<double>::twoPi * phase)) : 0.0f;
    }
    float bass (double t) const // nota che riparte a ogni cassa
    {
        const double u = std::fmod (t - bassLateMs * 0.001 + 10.0, 0.5);
        const double w = juce::MathConstants<double>::twoPi * bassHz;
        const double env = std::exp (-u / 0.4) * juce::jmin (1.0, u / 0.002) * juce::jmin (1.0, (0.5 - u) / 0.005);
        if (randomPhase) // dente di sega addolcito
        {
            const auto note = (juce::int64) std::floor ((t + 10.0) / 0.5);
            const double phase = juce::Random (note * 7919 + 13).nextDouble() * juce::MathConstants<double>::twoPi;
            double x = 0.0;
            for (int h = 1; h <= 12; ++h)
                x += std::sin (h * (w * u + phase)) / h;
            return (float) (0.25 * env * x);
        }
        return (float) ((invert ? -1.0 : 1.0) * 0.45 * env * (std::sin (w * u) + 0.3 * std::sin (2 * w * u) + 0.12 * std::sin (3 * w * u)));
    }
};

struct Rig
{
    Processor p;
    Transport transport;
    double time = 0.0;
    std::vector<float> out;

    Rig()
    {
        p.setPlayHead (&transport);
        p.setRateAndBufferSizeDetails (Song::rate, 480);
        p.prepareToPlay (Song::rate, 480);
    }

    void play (const Song& s, double seconds, juce::AudioProcessorEditor* editor = nullptr, double speed = 40.0)
    {
        juce::AudioBuffer<float> buffer (4, 480);
        juce::MidiBuffer midi;
        for (int block = 0; block < (int) (seconds * 100.0); ++block)
        {
            transport.beat = time * transport.bpm / 60.0;
            for (int i = 0; i < 480; ++i)
            {
                const double t = time + i / Song::rate;
                buffer.setSample (0, i, s.bass (t));  buffer.setSample (1, i, s.bass (t));
                buffer.setSample (2, i, s.kick (t));  buffer.setSample (3, i, s.kick (t));
            }
            p.processBlock (buffer, midi);
            for (int i = 0; i < 480; ++i)
                out.push_back (buffer.getSample (0, i));
            time += 0.01;
            if (block % 4 == 3)
            {
                if (auto* e = dynamic_cast<KickBassPhaseAlignAudioProcessorEditor*> (editor))
                    e->refresh();
                juce::Thread::sleep ((int) (40.0 / speed * 10.0));
            }
        }
    }

    // Energia sotto i 150 Hz di kick + uscita, ultimi secondi.
    double lowEnergy (const Song& s, double seconds) const
    {
        juce::dsp::IIR::Filter<float> f (juce::dsp::IIR::Coefficients<float>::makeLowPass (Song::rate, 150.0f));
        double e = 0.0;
        for (auto i = out.size() - (size_t) (seconds * Song::rate); i < out.size(); ++i)
            e += juce::square ((double) f.processSample (out[i] + s.kick ((double) i / Song::rate - p.getLatencySamples() / Song::rate)));
        return 10.0 * std::log10 (e);
    }

    // Somiglianza (-1..1) fra kick e uscita sotto i 150 Hz, mentre suona il kick.
    double similarity (const Song& s, double seconds) const
    {
        juce::dsp::IIR::Filter<float> f (juce::dsp::IIR::Coefficients<float>::makeLowPass (Song::rate, 150.0f)), g (f.coefficients);
        double kb = 0.0, kk = 0.0, bb = 0.0;
        for (auto i = out.size() - (size_t) (seconds * Song::rate); i < out.size(); ++i)
        {
            const double t = (double) i / Song::rate - p.getLatencySamples() / Song::rate;
            const double k = f.processSample (s.kick (t)), b = g.processSample (out[i]);
            if (std::fmod (t, 0.5) < 0.3) { kb += k * b; kk += k * k; bb += b * b; }
        }
        return kb / std::sqrt (kk * bb);
    }

    // Come sopra, ma a finestre di 25 ms: conta la forma dell'onda e non il volume che scende.
    double localSimilarity (const Song& s, double seconds) const
    {
        juce::dsp::IIR::Filter<float> f[2], g[2];
        for (auto* x : { &f[0], &f[1], &g[0], &g[1] })
            x->coefficients = juce::dsp::IIR::Coefficients<float>::makeLowPass (Song::rate, 90.0f);
        double total = 0.0, weight = 0.0;
        for (auto i = out.size() - (size_t) (seconds * Song::rate); i + 1200 < out.size();)
        {
            double kb = 0.0, kk = 0.0, bb = 0.0;
            for (int n = 0; n < 1200; ++n, ++i)
            {
                const double t = (double) i / Song::rate - p.getLatencySamples() / Song::rate;
                const double k = f[1].processSample (f[0].processSample (s.kick (t))), b = g[1].processSample (g[0].processSample (out[i]));
                kb += k * b; kk += k * k; bb += b * b;
            }
            total += kb;
            weight += std::sqrt (kk * bb);
        }
        return total / weight;
    }

    void set (const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
};

static void screenshot (juce::Component& c, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream stream (file);
    juce::PNGImageFormat().writeImageToStream (c.createComponentSnapshot (c.getLocalBounds()), stream);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File folder = argc > 1 ? juce::File (juce::String (argv[1])) : juce::File::getCurrentWorkingDirectory();

    // Secondo argomento: esegue solo quel gruppo, cosi' i gruppi girano in parallelo.
    const juce::String only = argc > 2 ? argv[2] : "";
    const auto wants = [&] (const char* group) { return only.isEmpty() || only == group; };

    if (wants ("base")) {
    // 1) Il ritardo e' esatto, anche in anticipo e con frazioni di campione.
    for (const float ms : { 0.0f, -10.0f, 10.0f, 3.137f, -25.0f, 25.0f })
    {
        Rig r;
        Song s;
        s.kickOn = false;
        r.set ("delayMs", ms);
        r.set ("spectral", 0.0f);
        r.play (s, 1.0, nullptr, 4000.0);
        double err = 0.0;
        for (int i = 24000; i < 48000; ++i)
            err = juce::jmax (err, (double) std::abs (r.out[(size_t) i] - s.bass (i / Song::rate - r.p.getLatencySamples() / Song::rate - ms * 0.001)));
        check (err < 0.002, "Delay " + juce::String (ms, 3) + " ms (errore massimo " + juce::String (err, 6) + ")");
    }

    // 2) Il pulsante trova la correzione, in entrambe le direzioni.
    for (const double late : { 8.0, -8.0, 15.0 })
    {
        Song s;
        s.bassLateMs = late;
        Rig r;
        r.play (s, 5.0);
        const double before = r.lowEnergy (s, 2.0);
        r.p.requestAnalysis();
        AlignResult result;
        for (int i = 0; i < 100 && ! r.p.takeAnalysisResult (result); ++i)
            juce::Thread::sleep (20);
        r.p.setManualCorrection (result.correction);
        r.p.setPhaseCurve (result.curve);
        r.play (s, 4.0);
        const double gain = r.lowEnergy (s, 2.0) - before;
        check (result.status == AlignResult::Status::ok && gain > 0.5,
               "Allinea, basso spostato di " + juce::String (late) + " ms: delay " + juce::String (result.correction.delayMs, 2)
                   + " inv " + juce::String ((int) result.correction.invert) + " all-pass " + juce::String (result.correction.allpass ? result.correction.allpassFreq : 0.0f)
                   + ", previsto +" + juce::String (result.gainDb, 1) + " dB, misurato +" + juce::String (gain, 1) + " dB");
    }

    }

    if (wants ("fissa"))
    // 2b) La correzione per frequenza: volumi intatti, e onde piu' simili del solo spostamento.
    {
        PhaseCurve curve;
        for (int i = 0; i < PhaseCurve::size; ++i)
            curve.radians[(size_t) i] = 2.0f * std::sin ((float) i / (PhaseCurve::size - 1.0f) * juce::MathConstants<float>::pi);
        const auto ir = makePhaseFilter (curve, 48000.0, 2400);
        double worst = 0.0;
        for (double f = 20.0; f < 20000.0; f *= 1.03)
        {
            std::complex<double> h;
            for (size_t i = 0; i < ir.size(); ++i)
                h += (double) ir[i] * std::polar (1.0, -juce::MathConstants<double>::twoPi * f * (double) i / 48000.0);
            worst = juce::jmax (worst, std::abs (20.0 * std::log10 (std::abs (h))));
        }
        check (worst < 0.5, "Correzione per frequenza: volumi intatti (scarto massimo " + juce::String (worst, 2) + " dB)");

        for (const double hz : { 55.0, 48.0, 65.0, 82.0 })
        {
            Song s;
            s.bassLateMs = 9.0;
            s.bassHz = hz;
            double energy[3], match[3];
            for (int mode = 0; mode < 3; ++mode) // niente, solo spostamento, per frequenza
            {
                Rig r;
                r.set ("spectral", mode == 2 ? 1.0f : 0.0f);
                r.play (s, 5.0);
                if (mode > 0)
                {
                    r.p.requestAnalysis();
                    AlignResult result;
                    for (int w = 0; w < 100 && ! r.p.takeAnalysisResult (result); ++w)
                        juce::Thread::sleep (20);
                    r.p.setManualCorrection (result.correction);
                    r.p.setPhaseCurve (result.curve);
                }
                r.play (s, 4.0);
                energy[mode] = r.lowEnergy (s, 2.0);
                match[mode] = r.similarity (s, 2.0);
            }
            std::cout << "      Basso a " << hz << " Hz, somiglianza col kick (niente / spostato / per frequenza): "
                      << juce::String (match[0], 2) << " / " << juce::String (match[1], 2) << " / " << juce::String (match[2], 2)
                      << ", bassi: +" << juce::String (energy[1] - energy[0], 1) << " / +" << juce::String (energy[2] - energy[0], 1) << " dB" << std::endl;
            check (match[2] > match[1] - 0.01 && match[2] > match[0] - 0.01, "Per frequenza non peggiora mai");
        }
    }

    if (wants ("auto")) {
    // 3) L'automatico, con un basso come quelli veri: ogni nota riparte con una fase a caso.
    for (const double hz : { 55.0, 69.3, 41.2, 49.0 })
    {
        Song s;
        s.randomPhase = true;
        s.bassHz = hz;
        s.kickHz = 45.0;
        Rig off, on;
        on.set ("autoMode", 1.0f);
        off.play (s, 8.0, nullptr, 4000.0);
        on.play (s, 8.0, nullptr, 4000.0);
        const auto before = off.localSimilarity (s, 6.0), after = on.localSimilarity (s, 6.0);
        check (after > 0.8, "Automatico, basso " + juce::String (hz, 1) + " Hz e kick 45 Hz: somiglianza " + juce::String (before, 2) + " -> " + juce::String (after, 2)
                                + " (il plugin dice " + juce::String (on.p.getFollower().matchBefore, 2) + " -> " + juce::String (on.p.getFollower().matchAfter, 2)
                                + "), bassi +" + juce::String (on.lowEnergy (s, 6.0) - off.lowEnergy (s, 6.0), 1) + " dB");

        // Sopra i 150 Hz il basso non cambia; niente click.
        juce::dsp::IIR::Filter<float> a (juce::dsp::IIR::Coefficients<float>::makeHighPass (Song::rate, 400.0f)), b (a.coefficients);
        juce::dsp::IIR::Filter<float> a2 (a.coefficients), b2 (a.coefficients);
        double diff = 0.0, ref = 0.0;
        for (size_t i = 0; i < on.out.size(); ++i)
        {
            const double x = a2.processSample (a.processSample (off.out[i])), y = b2.processSample (b.processSample (on.out[i]));
            diff += (x - y) * (x - y);
            ref += x * x;
        }
        check (diff < ref * 0.001, "   acuti del basso intatti, nessun click (differenza " + juce::String (10.0 * std::log10 (diff / ref), 0) + " dB)");

        // Volume del basso, a finestre: la rotazione non deve creare buchi.
        double worst = 0.0;
        for (size_t start = 48000; start + 4800 < on.out.size(); start += 4800)
        {
            double x = 0.0, y = 0.0;
            for (size_t i = start; i < start + 4800; ++i) { x += off.out[i] * off.out[i]; y += on.out[i] * on.out[i]; }
            worst = juce::jmin (worst, 10.0 * std::log10 (y / x));
        }
        std::cout << "      calo massimo di volume del basso in 100 ms: " << juce::String (worst, 1) << " dB" << std::endl;
    }
    {
        // Senza kick il basso esce identico.
        Song s;
        s.kickOn = false;
        Rig on;
        on.set ("autoMode", 1.0f);
        const auto started = juce::Time::getMillisecondCounterHiRes();
        on.play (s, 2.0, nullptr, 4000.0);
        const auto took = juce::Time::getMillisecondCounterHiRes() - started;
        double err = 0.0;
        for (int i = 24000; i < 96000; ++i)
            err = juce::jmax (err, (double) std::abs (on.out[(size_t) i] - s.bass (i / Song::rate - on.p.getLatencySamples() / Song::rate)));
        check (err < 0.001, "Automatico senza kick: basso intatto");
        check (took < 300.0, "2 secondi di audio elaborati in " + juce::String (took, 0) + " ms");

        juce::MemoryBlock state;
        on.set ("follow", 60.0f);
        on.p.getStateInformation (state);
        Rig restored;
        restored.p.setStateInformation (state.getData(), (int) state.getSize());
        check (restored.p.isAutoMode() && restored.p.apvts.getRawParameterValue ("follow")->load() > 59.0f, "Il progetto riaperto conserva le regolazioni");
    }
    for (const double rate : { 44100.0, 88200.0, 96000.0, 192000.0 })
        check (juce::roundToInt (rate * 0.025) + 2 + juce::roundToInt (rate * 0.05) >= Follower::minimumLatency (rate), "Latenza sufficiente a " + juce::String (rate) + " Hz");

    }

    if (wants ("base"))
    // 4) Kick scollegato.
    {
        Song s;
        s.kickOn = false;
        Rig r;
        r.play (s, 4.0);
        r.p.requestAnalysis();
        AlignResult result;
        for (int i = 0; i < 100 && ! r.p.takeAnalysisResult (result); ++i)
            juce::Thread::sleep (20);
        check (result.status == AlignResult::Status::noKick, "Kick assente: avvisa");
    }

    if (wants ("base"))
    {
        // Clic sul rosso: nella prima meta' della finestra si cancellano a 50 Hz, nella seconda si sommano.
        ScopeData scope;
        scope.configure (Song::rate, 120.0, 4);
        for (int i = 0; i < 96000; ++i)
        {
            const auto k = (float) std::sin (juce::MathConstants<double>::twoPi * 50.0 * i / Song::rate);
            const auto h = (float) (0.2 * std::sin (juce::MathConstants<double>::twoPi * 150.0 * i / Song::rate));
            scope.push ({ i * 2.0 / Song::rate, 0.5f * k, (i < 48000 ? -0.4f : 0.4f) * k + h });
        }
        SpectrumData moment;
        moment.configure (Song::rate);
        const double hz = moment.captureMoment (scope, 0.25);
        check (std::abs (hz - 50.0) < 3.0 && moment.at (hz).changeDb < -10.0f,
               "Clic sul rosso: trova " + juce::String (hz, 1) + " Hz (vero 50), " + juce::String (moment.at (hz).changeDb, 1) + " dB");
        check (moment.captureMoment (scope, 0.75) <= 0.0, "Clic fuori dal rosso: nessuna cancellazione");
    }

    if (wants ("foto") || only == "tempi")
    // 5) Screenshot prima e dopo.
    {
        Song s;
        s.randomPhase = true;
        s.kickHz = 45.0;
        Rig r;
        std::unique_ptr<juce::AudioProcessorEditor> e (r.p.createEditor());
        screenshot (*e, folder.getChildFile ("vuoto.png"));
        r.play (s, 6.2, e.get());
        screenshot (*e, folder.getChildFile ("prima.png"));
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).pickMoment (0.132);
        screenshot (*e, folder.getChildFile ("clic.png"));
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).backToLive();
        r.set ("autoMode", 1.0f);
        r.play (s, 10.0, e.get());
        screenshot (*e, folder.getChildFile ("dopo.png"));
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).scopeView.setView (0.0, 0.12);
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).selectTrack (bassTrack);
        if (only == "tempi" || only.isEmpty())
        {
            // Quanto costa un fotogramma a grandezza grande, vista intera e ingrandita.
            auto& ed = dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e);
            e->setSize (1500, 950);
            for (const double zoom : { 1.0, 0.1, 0.01 })
            {
                ed.scopeView.setView (0.0, zoom);
                juce::Image image (juce::Image::ARGB, 1500, 950, true);
                const auto started = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 60; ++i)
                {
                    ed.refresh();
                    juce::Graphics g (image);
                    e->paintEntireComponent (g, true);
                }
                std::cout << "      fotogramma, zoom " << zoom << ": " << juce::String ((juce::Time::getMillisecondCounterHiRes() - started) / 60.0, 1) << " ms" << std::endl;
            }
            ed.scopeView.setView (0.0, 1.0);
            for (auto* part : e->getChildren())
            {
                juce::Image image (juce::Image::ARGB, 1500, 950, true);
                const auto started = juce::Time::getMillisecondCounterHiRes();
                for (int i = 0; i < 20; ++i)
                {
                    juce::Graphics g (image);
                    part->paintEntireComponent (g, true);
                }
                const auto ms = (juce::Time::getMillisecondCounterHiRes() - started) / 20.0;
                if (ms > 0.3)
                    std::cout << "         " << part->getWidth() << "x" << part->getHeight() << ": " << juce::String (ms, 1) << " ms" << std::endl;
            }
            ed.scopeView.setView (0.0, 0.12);
        }
        e->setSize (900, 670);
        screenshot (*e, folder.getChildFile ("zoom.png"));
    }

    std::cout << (failures == 0 ? "Tutto a posto" : "Prove fallite: " + juce::String (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
