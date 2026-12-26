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
    bool invert = false, kickOn = true;

    float kick (double t) const // cassa in quattro con frequenza che scende a 55 Hz
    {
        const double u = std::fmod (t, 0.5);
        const double phase = 55.0 * u + 3.0 * (1.0 - std::exp (-u / 0.02));
        return kickOn ? (float) (0.8 * std::exp (-u / 0.12) * std::sin (juce::MathConstants<double>::twoPi * phase)) : 0.0f;
    }
    float bass (double t) const // nota che riparte a ogni cassa
    {
        const double u = std::fmod (t - bassLateMs * 0.001 + 10.0, 0.5);
        const double w = juce::MathConstants<double>::twoPi * bassHz;
        const double env = std::exp (-u / 0.4) * juce::jmin (1.0, u / 0.002) * juce::jmin (1.0, (0.5 - u) / 0.005);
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
                r.set ("autoMode", mode > 0 ? 1.0f : 0.0f);
                r.play (s, 9.0);
                energy[mode] = r.lowEnergy (s, 2.0);
                match[mode] = r.similarity (s, 2.0);
            }
            std::cout << "      Basso a " << hz << " Hz, somiglianza col kick (niente / spostato / per frequenza): "
                      << juce::String (match[0], 2) << " / " << juce::String (match[1], 2) << " / " << juce::String (match[2], 2)
                      << ", bassi: +" << juce::String (energy[1] - energy[0], 1) << " / +" << juce::String (energy[2] - energy[0], 1) << " dB" << std::endl;
            check (match[2] > match[1] - 0.01 && match[2] > match[0] - 0.01, "Per frequenza non peggiora mai");
        }
    }

    // 3) L'automatico corregge da solo a finestra chiusa, segue i cambiamenti e sta fermo quando va bene.
    {
        Song s;
        s.bassLateMs = 9.0;
        Rig off, on;
        on.set ("autoMode", 1.0f);
        off.play (s, 8.0, nullptr, 4000.0);
        on.play (s, 8.0);
        check (on.lowEnergy (s, 2.0) - off.lowEnergy (s, 2.0) > 1.0,
               "Automatico: +" + juce::String (on.lowEnergy (s, 2.0) - off.lowEnergy (s, 2.0), 1) + " dB sui bassi");

        const auto settled = on.p.getActiveCorrection();
        on.play (s, 6.0);
        check (on.p.getActiveCorrection() == settled, "Automatico: non si muove se il suono non cambia");

        s.invert = true;
        on.play (s, 8.0);
        off.play (s, 8.0, nullptr, 4000.0);
        check (on.p.getActiveCorrection() != settled && on.lowEnergy (s, 2.0) > off.lowEnergy (s, 2.0) - 0.3, "Automatico: segue un basso cambiato");

        // Nessun click: i salti fra campioni non superano quelli del basso stesso.
        float jump = 0.0f, natural = 0.0f;
        for (size_t i = 1; i < on.out.size(); ++i)
            jump = juce::jmax (jump, std::abs (on.out[i] - on.out[i - 1]));
        for (size_t i = 1; i < off.out.size(); ++i)
            natural = juce::jmax (natural, std::abs (off.out[i] - off.out[i - 1]));
        check (jump < natural * 1.5f, "Automatico: niente click (salto " + juce::String (jump, 4) + ", basso " + juce::String (natural, 4) + ")");

        std::vector<float> k ((size_t) (4 * Song::rate)), b (k.size());
        for (size_t i = 0; i < k.size(); ++i)
        {
            k[i] = s.kick ((double) i / Song::rate);
            b[i] = s.bass ((double) i / Song::rate);
        }
        const auto started = juce::Time::getMillisecondCounterHiRes();
        findBestAlignment (k, b, Song::rate, {}, {}, true);
        const auto took = juce::Time::getMillisecondCounterHiRes() - started;
        check (took < 100.0, "Un'analisi dura " + juce::String (took, 0) + " ms (una al secondo, fuori dal thread audio)");

        juce::MemoryBlock state;
        on.p.getStateInformation (state);
        Rig restored;
        restored.p.setStateInformation (state.getData(), (int) state.getSize());
        check (restored.p.isAutoMode() && restored.p.getActiveCorrection() == on.p.getActiveCorrection()
                   && std::abs (restored.p.getPhaseCurve().at (55.0) - on.p.getPhaseCurve().at (55.0)) < 0.001f, "Il progetto riaperto conserva la correzione");
    }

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

    // 5) Screenshot prima e dopo.
    {
        Song s;
        s.bassLateMs = 9.0;
        Rig r;
        std::unique_ptr<juce::AudioProcessorEditor> e (r.p.createEditor());
        screenshot (*e, folder.getChildFile ("vuoto.png"));
        r.play (s, 6.2, e.get());
        screenshot (*e, folder.getChildFile ("prima.png"));
        r.set ("autoMode", 1.0f);
        r.play (s, 10.0, e.get());
        screenshot (*e, folder.getChildFile ("dopo.png"));
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).scopeView.setView (0.0, 0.12);
        dynamic_cast<KickBassPhaseAlignAudioProcessorEditor&> (*e).selectTrack (bassTrack);
        e->setSize (820, 560);
        screenshot (*e, folder.getChildFile ("zoom.png"));
    }

    std::cout << (failures == 0 ? "Tutto a posto" : "Prove fallite: " + juce::String (failures)) << std::endl;
    return failures == 0 ? 0 : 1;
}
