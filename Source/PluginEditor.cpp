#include "PluginEditor.h"

using namespace juce;
static String u8 (const char* s) { return String::fromUTF8 (s); }

static String noteName (float hz)
{
    if (hz <= 0) return "--";
    const int n = roundToInt (69.0f + 12.0f * std::log2 (hz / 440.0f));
    return Voices::notes()[((n % 12) + 12) % 12] + String (n / 12 - 2);   // ottave come in Ableton (Do3 = 60)
}

//==============================================================================
void VoiceDisplay::refresh()
{
    const auto end = proc.scopePos.load (std::memory_order_acquire);
    const float rate = (float) jmax (8000.0, proc.getSampleRate());
    const int N = 1 << order;
    for (int which = 0; which < 2; ++which)
    {
        auto& ring = which == 0 ? proc.scopeIn : proc.scopeOut;
        auto& spec = which == 0 ? specIn : specOut;
        work.fill (0);
        for (int i = 0; i < N; ++i) work[(size_t) i] = ring[(size_t) ((end - (uint32) N + (uint32) i) % AltraVoceProcessor::scopeSize)].load (std::memory_order_relaxed);
        window.multiplyWithWindowingTable (work.data(), (size_t) N);
        fft.performFrequencyOnlyForwardTransform (work.data(), true);
        for (int p = 0; p < points; ++p)
        {
            const float f0 = 70.0f * std::pow (170.0f, (float) p / points), f1 = 70.0f * std::pow (170.0f, (float) (p + 1) / points);
            const int b0 = jlimit (1, N / 2 - 1, (int) (f0 / rate * N)), b1 = jlimit (b0 + 1, N / 2, (int) std::ceil (f1 / rate * N));
            float peak = 0;
            for (int b = b0; b < b1; ++b) peak = jmax (peak, work[(size_t) b]);
            const float db = Decibels::gainToDecibels (peak * 4.0f / N, -100.0f) + 4.5f * std::log2 (f0 / 1000.0f) * 0.7f;
            const float v = jlimit (0.0f, 1.0f, (db + 78.0f) / 72.0f);
            spec[(size_t) p] += (v > spec[(size_t) p] ? 0.55f : 0.16f) * (v - spec[(size_t) p]);
        }
    }
    repaint();
}

void VoiceDisplay::paint (Graphics& g)
{
    g.fillAll (Colour (0xff070b0f));
    auto r = getLocalBounds().toFloat();
    auto waves = r.removeFromLeft (r.getWidth() * 0.62f);
    drawWaves (g, waves);
    drawSpectrum (g, r);
    g.setColour (Ui::line);
    g.drawVerticalLine ((int) r.getX(), 0, (float) getHeight());
    g.drawRect (getLocalBounds(), 1);
    g.setColour (look.accent.withAlpha (0.8f));   // angoli da mirino
    const float w = (float) getWidth(), h = (float) getHeight(), c = 12;
    for (auto [x, y] : { std::pair (0.0f, 0.0f), std::pair (w - c, 0.0f), std::pair (0.0f, h - 1.5f), std::pair (w - c, h - 1.5f) }) g.fillRect (x, y, c, 1.5f);
    for (auto [x, y] : { std::pair (0.0f, 0.0f), std::pair (w - 1.5f, 0.0f), std::pair (0.0f, h - c), std::pair (w - 1.5f, h - c) }) g.fillRect (x, y, 1.5f, c);
}

void VoiceDisplay::drawWaves (Graphics& g, Rectangle<float> r)
{
    constexpr int n = AltraVoceProcessor::historySize;
    const auto end = proc.historyPos.load (std::memory_order_acquire);
    auto top = r.removeFromTop (30.0f).reduced (14, 0);
    auto body = r.reduced (1.0f, 10.0f);

    g.setColour (Ui::line.withAlpha (0.55f));
    for (int i = 1; i < 8; ++i) g.drawVerticalLine ((int) (r.getX() + r.getWidth() * (float) i / 8.0f), r.getY(), r.getBottom());
    g.drawHorizontalLine ((int) body.getCentreY(), r.getX(), r.getRight());

    auto at = [&] (int i, int field) { return proc.history[(size_t) ((end + (uint32) i) % n) * 4 + (size_t) field].load (std::memory_order_relaxed); };
    auto shape = [&] (int field)
    {
        Path p;
        auto y = [&] (float v, float sign) { return body.getCentreY() - sign * jmin (1.0f, std::pow (v, 0.7f)) * body.getHeight() * 0.48f; };
        for (int i = 0; i < n; ++i)
        {
            const float x = body.getX() + body.getWidth() * (float) i / (n - 1);
            if (i == 0) p.startNewSubPath (x, y (at (i, field), 1)); else p.lineTo (x, y (at (i, field), 1));
        }
        for (int i = n; --i >= 0;) p.lineTo (body.getX() + body.getWidth() * (float) i / (n - 1), y (at (i, field), -1));
        p.closeSubPath();
        return p;
    };
    g.setColour (Ui::dim.withAlpha (0.5f));
    g.fillPath (shape (0));
    const auto out = shape (1);
    g.setColour (look.accent.withAlpha (0.28f));
    g.fillPath (out);
    g.setColour (look.accent.withAlpha (0.8f));
    g.strokePath (out, PathStrokeType (1.0f));

    // Linea della nota: grigia l'originale, chiara la nuova.
    for (int which = 2; which < 4; ++which)
    {
        Path p; bool open = false; float last = 0;
        for (int i = 0; i < n; ++i)
        {
            const float hz = at (i, which);
            if (hz <= 0) { open = false; continue; }
            const float x = body.getX() + body.getWidth() * (float) i / (n - 1);
            const float y = body.getBottom() - body.getHeight() * jlimit (0.0f, 1.0f, std::log2 (hz / 50.0f) / 5.0f);
            if (! open || std::abs (y - last) > 26) p.startNewSubPath (x, y); else p.lineTo (x, y);
            open = true; last = y;
        }
        g.setColour (which == 2 ? Ui::dim : Colours::white.withAlpha (0.92f));
        g.strokePath (p, PathStrokeType (which == 2 ? 1.3f : 1.8f));
    }

    float hzIn = 0, hzOut = 0;
    for (int i = n - 1; i > n - 40 && hzOut <= 0; --i) { hzIn = at (i, 2); hzOut = at (i, 3); }
    g.setFont (Ui::font (14.0f, true));
    g.setColour (Ui::dim);
    g.drawText ("ORIGINALE  " + noteName (hzIn) + (hzIn > 0 ? "  " + String (roundToInt (hzIn)) + " Hz" : String()), top, Justification::centredLeft);
    g.setColour (look.accent);
    g.drawText ("NUOVA VOCE  " + noteName (hzOut) + (hzOut > 0 ? "  " + String (roundToInt (hzOut)) + " Hz" : String()), top, Justification::centredRight);
}

void VoiceDisplay::drawSpectrum (Graphics& g, Rectangle<float> r)
{
    auto top = r.removeFromTop (30.0f).reduced (14, 0);
    g.setFont (Ui::font (14.0f, true));
    g.setColour (Ui::dim);
    g.drawText ("SPETTRO", top, Justification::centredLeft);
    auto foot = r.removeFromBottom (20.0f);
    g.setFont (Ui::font (12.0f));
    for (auto [hz, label] : { std::pair (100.0f, "100"), std::pair (300.0f, "300"), std::pair (1000.0f, "1k"), std::pair (3000.0f, "3k"), std::pair (10000.0f, "10k") })
    {
        const float x = r.getX() + r.getWidth() * std::log (hz / 70.0f) / std::log (170.0f);
        g.setColour (Ui::line.withAlpha (0.55f));
        g.drawVerticalLine ((int) x, r.getY(), r.getBottom());
        g.setColour (Ui::dim);
        g.drawText (label, Rectangle<float> (x - 20, foot.getY(), 40, foot.getHeight()), Justification::centred);
    }
    auto curve = [&] (const std::array<float, points>& s)
    {
        Path p;
        for (int i = 0; i < points; ++i)
        {
            const float x = r.getX() + r.getWidth() * ((float) i + 0.5f) / points, y = r.getBottom() - s[(size_t) i] * r.getHeight();
            if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
        }
        return p;
    };
    const auto a = curve (specIn), b = curve (specOut);
    Path fill (b);
    fill.lineTo (r.getRight(), r.getBottom()); fill.lineTo (r.getX(), r.getBottom()); fill.closeSubPath();
    g.setGradientFill (ColourGradient (look.accent.withAlpha (0.3f), 0, r.getY(), look.accent.withAlpha (0.03f), 0, r.getBottom(), false));
    g.fillPath (fill);
    g.setColour (Ui::dim);
    g.strokePath (a, PathStrokeType (1.2f));
    g.setColour (look.accent);
    g.strokePath (b, PathStrokeType (1.8f));
}

//==============================================================================
Knob::Knob (AudioProcessorValueTreeState& s, const String& id, const String& t, const String& unit, const String& h)
    : help (h), title (t.toUpperCase().replace (String::fromUTF8 ("à"), String::fromUTF8 ("À")))
{
    slider.setSliderStyle (Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (Slider::TextBoxBelow, false, 84, 20);
    slider.setRotaryParameters (MathConstants<float>::pi * 1.22f, MathConstants<float>::pi * 2.78f, true);
    addAndMakeVisible (slider);
    attachment = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
    const bool decimals = slider.getInterval() < 0.5;
    const bool sign = slider.getMinimum() < 0;
    slider.textFromValueFunction = [=] (double v)
    {
        String n = decimals ? String (v, 1) : String (roundToInt (v));
        if (n == "-0.0") n = "0.0";
        return (sign && v > 0.04 ? "+" : "") + n + (unit.isEmpty() ? "" : " " + unit);
    };
    slider.valueFromTextFunction = [] (const String& v) { return v.replaceCharacter (',', '.').retainCharacters ("-0123456789.").getDoubleValue(); };
    slider.updateText();
    if (auto* p = s.getParameter (id))
        slider.setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));
}

void Knob::resized() { slider.setBounds (getLocalBounds().withTrimmedTop (20)); }

void Knob::paint (Graphics& g)
{
    g.setColour (Ui::dim);
    g.setFont (Ui::font (14.0f, true));
    g.drawFittedText (title, getLocalBounds().removeFromTop (18), Justification::centred, 1);
}

//==============================================================================
static String knobHelp (int k)
{
    switch (k)
    {
        case Voices::pitch:      return u8 ("Pitch: alza o abbassa la nota, in semitoni. 12 = un'ottava.");
        case Voices::timbre:     return u8 ("Timbro: a sinistra voce più grossa e grave, a destra più piccola e acuta, senza cambiare la nota.");
        case Voices::intonation: return u8 ("Intonazione: 0% voce piatta, 100% come l'hai registrata, oltre più espressiva.");
        case Voices::breath:     return u8 ("Soffio: aggiunge aria alla voce. Al massimo diventa un sussurro.");
        case Voices::rough:      return u8 ("Ruvidità: voce roca e graffiata.");
        case Voices::tremor:     return u8 ("Tremolio: la voce trema, come quella di una persona anziana.");
        case Voices::bright:     return u8 ("Brillantezza: a sinistra voce scura, a destra voce chiara.");
        case Voices::body:       return u8 ("Corpo: toglie o aggiunge bassi alla voce.");
        case Voices::metal:      return u8 ("Metallo: la voce risuona come dentro un tubo di metallo.");
        case Voices::ringMix:    return u8 ("Modulazione: quanto la voce vibra come un robot da film.");
        case Voices::ringHz:     return u8 ("Frequenza: velocità della modulazione. Si sente solo se Modulazione è sopra zero.");
        case Voices::digital:    return u8 ("Digitale: suono sgranato, da vecchio computer.");
        case Voices::chorus:     return u8 ("Coro: più voci sovrapposte e larghe.");
        case Voices::grit:       return u8 ("Grinta: voce graffiata e carica, come urlata nel microfono.");
        case Voices::depth:      return u8 ("Profondità: voce più grossa, con più petto e più bassi.");
        case Voices::echo:       return u8 ("Eco dub: ripetizioni a tempo con il brano, che si scuriscono man mano.");
        default:                 return {};
    }
}

AltraVocePanel::AltraVocePanel (AltraVoceProcessor& p)
    : proc (p), display (p, look),
      keyAmount (p.apvts, "keyamount", "Correzione", "%", u8 ("Correzione: quanto la voce viene portata sulle note della tonalità scelta.")),
      mix  (p.apvts, "mix", "Mix", "%", u8 ("Mix: 0% solo voce originale, 100% solo voce nuova.")),
      gain (p.apvts, "gain", "Volume", "dB", u8 ("Volume in uscita."))
{
    setLookAndFeel (&look);
    int id = 1; String group;
    for (auto& v : Voices::all())
    {
        if (group != v.group) { group = v.group; voice.addSectionHeading (group); }
        voice.addItem (u8 (v.name), id++);
    }
    root.addItemList (Voices::notes(), 1);
    scale.addItemList (Voices::scales(), 1);
    for (auto* c : std::initializer_list<Component*> { &display, &voice, &root, &scale, &man, &woman, &speech, &sing, &restore, &tabVoice, &tabRadio, &radio, &keyOn, &live, &bypass, &keyAmount, &mix, &gain })
        addAndMakeVisible (c);

    combos.add (new Apvts::ComboBoxAttachment (p.apvts, "voice", voice));
    combos.add (new Apvts::ComboBoxAttachment (p.apvts, "root", root));
    combos.add (new Apvts::ComboBoxAttachment (p.apvts, "scale", scale));
    buttons.add (new Apvts::ButtonAttachment (p.apvts, "keyon", keyOn));
    buttons.add (new Apvts::ButtonAttachment (p.apvts, "live", live));
    buttons.add (new Apvts::ButtonAttachment (p.apvts, "radio", radio));
    radio.onClick    = [this] { if (radio.getToggleState()) setTab (true); };
    tabVoice.onClick = [this] { setTab (false); };
    tabRadio.onClick = [this] { setTab (true); };
    buttons.add (new Apvts::ButtonAttachment (p.apvts, "bypass", bypass));

    man.onClick    = [this] { setChoice ("source", 0); };
    woman.onClick  = [this] { setChoice ("source", 1); };
    speech.onClick = [this] { setChoice ("singing", 0); };
    sing.onClick   = [this] { setChoice ("singing", 1); };
    restore.onClick = [this]
    {
        const auto& v = Voices::all()[(size_t) jmax (0, shownVoice)];
        StringArray ids;
        if (showRadio) for (auto& k : RadioFx::knobs()) ids.add (k.id);
        else           for (int k : Voices::knobsFor (v)) ids.add (Voices::paramId (v, k));
        for (auto& i : ids)
            if (auto* q = proc.apvts.getParameter (i))
            { q->beginChangeGesture(); q->setValueNotifyingHost (q->getDefaultValue()); q->endChangeGesture(); }
    };
    setSize (W, H);
    timerCallback();
    startTimerHz (40);
}

void AltraVocePanel::setTab (bool radioTab)
{
    if (radioTab == showRadio) return;
    showRadio = radioTab;
    buildKnobs();
}

AltraVocePanel::~AltraVocePanel() { knobs.clear(); setLookAndFeel (nullptr); }

void AltraVocePanel::setChoice (const char* id, int value)
{
    if (auto* p = proc.apvts.getParameter (id))
    { p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 ((float) value)); p->endChangeGesture(); }
    timerCallback();
}

void AltraVocePanel::timerCallback()
{
    auto value = [this] (const char* id) { return roundToInt (proc.apvts.getRawParameterValue (id)->load()); };
    if (const int v = value ("voice"); v != shownVoice) { shownVoice = v; buildKnobs(); }
    man.setToggleState (value ("source") == 0, dontSendNotification);
    woman.setToggleState (value ("source") == 1, dontSendNotification);
    speech.setToggleState (value ("singing") == 0, dontSendNotification);
    sing.setToggleState (value ("singing") == 1, dontSendNotification);
    tabVoice.setToggleState (! showRadio, dontSendNotification);
    tabRadio.setToggleState (showRadio, dontSendNotification);
    const float knobAlpha = showRadio && value ("radio") == 0 ? 0.45f : 1.0f;
    for (auto& k : knobs) k->setAlpha (knobAlpha);
    const bool key = value ("keyon") != 0;
    for (auto* c : std::initializer_list<Component*> { &root, &scale, &keyAmount }) c->setAlpha (key ? 1.0f : 0.45f);

    display.refresh();

    const auto h = helpFor (Desktop::getInstance().getMainMouseSource().getComponentUnderMouse());
    const double sr = proc.getSampleRate();
    const String st = "RITARDO " + String (sr > 0 ? roundToInt (1000.0 * proc.getLatencySamples() / sr) : 0) + " ms";
    if (h != helpText || st != status) { helpText = h; status = st; repaint (0, H - 34, W, 34); }
}

String AltraVocePanel::helpFor (Component* c) const
{
    for (; c != nullptr && c != this; c = c->getParentComponent())
    {
        if (auto* k = dynamic_cast<Knob*> (c)) return k->help;
        if (c == &voice)  return u8 ("Scegli la voce. Ogni voce ricorda le sue regolazioni.");
        if (c == &man || c == &woman)  return u8 ("Dì al plugin se nella registrazione parla un uomo o una donna.");
        if (c == &speech) return u8 ("Parlato: la voce prende l'altezza naturale del personaggio scelto.");
        if (c == &sing)   return u8 ("Canto: le note restano quelle cantate, al massimo cambiano di ottava.");
        if (c == &keyOn || c == &root || c == &scale) return u8 ("Tonalità: porta la voce sulle note del tuo brano.");
        if (c == &live)   return u8 ("Tempo reale: per sentirti mentre parli o canti. Spento, la qualità è migliore sulle registrazioni.");
        if (c == &bypass) return u8 ("Bypass: senti la voce originale.");
        if (c == &radio || c == &tabRadio) return u8 ("Radio: fa uscire qualsiasi voce da una ricetrasmittente, con fruscio e bip finali.");
        if (c == &tabVoice) return u8 ("Mostra le manopole della voce scelta.");
        if (c == &restore) return u8 ("Riporta queste manopole ai valori di partenza.");
    }
    return u8 ("Passa il mouse su un comando per sapere cosa fa. Doppio clic su una manopola per azzerarla.");
}

void AltraVocePanel::buildKnobs()
{
    const auto& v = Voices::all()[(size_t) shownVoice];
    const String g (v.group);
    look.setAccent (Colour (v.robot ? 0xffe9b45a : g.contains ("FEMMINILI") ? 0xffb59cff : 0xff4fd8e8));
    knobs.clear();
    if (showRadio)
        for (auto& k : RadioFx::knobs())
        {
            knobs.push_back (std::make_unique<Knob> (proc.apvts, k.id, u8 (k.name), k.unit, u8 (k.help)));
            addAndMakeVisible (*knobs.back());
        }
    else for (int k : Voices::knobsFor (v))
    {
        const auto& info = Voices::knobs()[(size_t) k];
        knobs.push_back (std::make_unique<Knob> (proc.apvts, Voices::paramId (v, k), u8 (info.name), info.unit, knobHelp (k)));
        addAndMakeVisible (*knobs.back());
    }
    resized();
    sendLookAndFeelChange();
    repaint();
}

static const Rectangle<int> voiceBox { 20, 66, 250, 252 }, keyBox { 20, 330, 250, 170 }, outBox { 20, 512, 250, 112 },
                            screenBox { 284, 66, 736, 252 }, knobBox { 284, 330, 736, 294 };

void AltraVocePanel::resized()
{
    radio.setBounds (640, 18, 106, 28);
    live.setBounds (756, 18, 150, 28);
    bypass.setBounds (916, 18, 110, 28);

    voice.setBounds (36, 100, 218, 44);
    man.setBounds (36, 184, 105, 32);     woman.setBounds (149, 184, 105, 32);
    speech.setBounds (36, 256, 105, 32);  sing.setBounds (149, 256, 105, 32);

    keyOn.setBounds (156, 338, 100, 24);
    root.setBounds (36, 374, 100, 32);
    scale.setBounds (36, 448, 218, 32);
    keyAmount.setBounds (150, 366, 104, 80);
    mix.setBounds (36, 520, 105, 100);
    gain.setBounds (149, 520, 105, 100);
    display.setBounds (screenBox);
    tabVoice.setBounds (knobBox.getX() + 12, 340, 90, 26);
    tabRadio.setBounds (knobBox.getX() + 108, 340, 90, 26);
    restore.setBounds (knobBox.getRight() - 124, 340, 110, 26);

    // Le prime due manopole (Pitch e Timbro) sono grandi.
    const int n = (int) knobs.size();
    const int y = 372;
    for (int i = 0; i < n; ++i)
    {
        if (i < 2) { knobs[(size_t) i]->setBounds (knobBox.getX() + 10 + i * 156, y + 22, 154, 190); continue; }
        const int cols = (n - 2 + 1) / 2, c = (i - 2) % cols, r = (i - 2) / cols;
        const int x0 = knobBox.getX() + 330, w = (knobBox.getWidth() - 340) / cols;
        knobs[(size_t) i]->setBounds (x0 + c * w, y + r * 124, w, 116);
    }
}

void AltraVocePanel::paint (Graphics& g)
{
    g.fillAll (Ui::background);
    g.setColour (look.accent);
    g.fillRect (20, 22, 3, 22);
    g.setColour (Ui::text);
    g.setFont (Ui::font (25.0f, true).withExtraKerningFactor (0.14f));
    g.drawText ("ALTRA VOCE", 34, 14, 300, 38, Justification::centredLeft);
    g.setColour (Ui::line);
    g.drawHorizontalLine (56, 20, W - 20);

    for (auto r : { voiceBox, keyBox, outBox, knobBox })
    {
        g.setColour (Ui::panel); g.fillRect (r);
        g.setColour (Ui::line);  g.drawRect (r, 1);
        g.setColour (look.accent.withAlpha (0.8f));
        g.fillRect (r.getX(), r.getY(), 26, 2);
    }
    g.setFont (Ui::font (14.0f, true));
    g.setColour (Ui::dim);
    auto label = [&] (const String& t, int x, int y) { g.drawText (t, x, y, 260, 18, Justification::centredLeft); };
    label ("VOCE", 36, 76);
    label (u8 ("NELLA REGISTRAZIONE C'È"), 36, 160);
    label ("TIPO DI VOCE", 36, 232);
    label (u8 ("TONALITÀ"), 36, 341);
    label ("SCALA", 36, 426);
    const auto& v = Voices::all()[(size_t) jmax (0, shownVoice)];
    g.setColour (look.accent);
    label (showRadio ? String ("RICETRASMITTENTE") : u8 (v.name).toUpperCase(), knobBox.getX() + 214, 344);
    g.setColour (Ui::line);
    g.drawVerticalLine (knobBox.getX() + 324, 384.0f, 610.0f);

    g.setFont (Ui::font (14.0f));
    g.setColour (Ui::dim);
    g.drawText (helpText, 20, H - 30, 860, 22, Justification::centredLeft);
    g.drawText (status, W - 180, H - 30, 160, 22, Justification::centredRight);
}

//==============================================================================
AltraVoceEditor::AltraVoceEditor (AltraVoceProcessor& p) : AudioProcessorEditor (p), panel (p)
{
    addAndMakeVisible (panel);
    setResizable (true, true);
    getConstrainer()->setFixedAspectRatio ((double) AltraVocePanel::W / AltraVocePanel::H);
    setResizeLimits (AltraVocePanel::W * 6 / 10, AltraVocePanel::H * 6 / 10, AltraVocePanel::W * 2, AltraVocePanel::H * 2);
    setSize (AltraVocePanel::W, AltraVocePanel::H);
}

void AltraVoceEditor::resized()
{
    panel.setTransform (AffineTransform::scale ((float) getWidth() / (float) AltraVocePanel::W));
}
