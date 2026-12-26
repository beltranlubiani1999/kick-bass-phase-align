#include "PluginEditor.h"

static juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

KickBassPhaseAlignAudioProcessorEditor::KickBassPhaseAlignAudioProcessorEditor (KickBassPhaseAlignAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setLookAndFeel (&look);

    for (auto* c : std::initializer_list<juce::Component*> { &trackList, &scopeView, &spectrumView, &windowBox, &freezeButton,
             &autoButton, &alignButton, &statusLabel, &delayLabel, &allpassLabel, &delaySlider,
             &allpassFreqSlider, &polarityButton, &allpassButton, &spectralButton, &bypassButton,
             &followSlider, &followLabel, &lowOnlyButton })
        addAndMakeVisible (c);

    int id = 1;
    for (const int beats : { 1, 2, 4, 8 })
        windowBox.addItem (juce::String (beats) + " beat", id++);
    windowBox.setSelectedId ((int) processor.apvts.state.getProperty ("viewWindow", 3), juce::dontSendNotification);
    windowBox.onChange = [this]
    {
        processor.apvts.state.setProperty ("viewWindow", windowBox.getSelectedId(), nullptr);
        scopeView.resetZoom();
        backToLive();
    };

    freezeButton.setClickingTogglesState (true);
    scopeView.onPick = [this] (double position) { pickMoment (position); };
    spectrumView.onBackToLive = [this] { backToLive(); };

    trackList.onChange = [this] { selectTrack (trackList.getSelected()); };
    selectTrack ((int) processor.apvts.state.getProperty ("viewTrack", (int) kickTrack));

    // --- Automatico ---
    autoButton.setButtonText ("AUTOMATICO");
    autoButton.setClickingTogglesState (true);
    autoAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "autoMode", autoButton);
    autoButton.onClick = [this]
    {
        buttonMessage.clear();
        backToLive(); // il momento fotografato non vale piu'
    };

    alignButton.onClick = [this]
    {
        processor.requestAnalysis();
        buttonMessage = "Ascolto... fai suonare kick e basso insieme";
    };

    statusLabel.setFont (juce::Font (13.5f, juce::Font::bold));
    statusLabel.setMinimumHorizontalScale (0.8f);
    statusLabel.setJustificationType (juce::Justification::centredLeft);

    // --- Manuale ---
    delayLabel.setText ("SPOSTA IL BASSO", juce::dontSendNotification);
    polarityButton.setButtonText (utf8 ("Inverti"));
    allpassButton.setButtonText ("Attiva");

    for (auto* s : { &delaySlider, &allpassFreqSlider, &followSlider })
    {
        s->setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 78, 21);
    }
    delayAttachment = std::make_unique<SliderAttachment> (processor.apvts, "delayMs", delaySlider);
    allpassFreqAttachment = std::make_unique<SliderAttachment> (processor.apvts, "allpassFreq", allpassFreqSlider);
    followAttachment = std::make_unique<SliderAttachment> (processor.apvts, "follow", followSlider);
    followSlider.setTextValueSuffix (" %");
    followSlider.setDoubleClickReturnValue (true, 75.0);
    delaySlider.setTextValueSuffix (" ms");
    allpassLabel.setText ("RUOTA LA FASE", juce::dontSendNotification);
    for (auto* l : { &delayLabel, &allpassLabel, &followLabel })
    {
        l->setFont (juce::Font (12.0f, juce::Font::bold));
        l->setJustificationType (juce::Justification::centred);
    }
    statusLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff0c100e));
    statusLabel.setColour (juce::Label::outlineColourId, juce::Colour (0xff050606));
    statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff7ff0a8));
    followLabel.setText ("SEGUI IL KICK", juce::dontSendNotification);
    lowOnlyButton.setToggleState (processor.apvts.state.getProperty ("viewLowOnly", true), juce::dontSendNotification);
    scopeView.setLowOnly (lowOnlyButton.getToggleState());
    lowOnlyButton.onClick = [this]
    {
        scopeView.setLowOnly (lowOnlyButton.getToggleState());
        processor.apvts.state.setProperty ("viewLowOnly", lowOnlyButton.getToggleState(), nullptr);
    };
    delaySlider.setDoubleClickReturnValue (true, 0.0);
    delaySlider.setNumDecimalPlacesToDisplay (2);
    allpassFreqSlider.setTextValueSuffix (" Hz");
    polarityAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "polarityInvert", polarityButton);
    allpassAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "allpassEnabled", allpassButton);
    spectralAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "spectral", spectralButton);
    bypassAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "bypass", bypassButton);

    // Butta via il segnale accumulato a finestra chiusa.
    processor.readVisualFrames (frames);
    shownCorrection = processor.getActiveCorrection();
    shownCurve = processor.getPhaseCurve();
    spectrumView.setCurve (shownCurve);

    setResizable (true, true);
    setResizeLimits (900, 670, 1800, 1300);
    setSize (1080, 760);
    setOpaque (true);
    vblank = juce::VBlankAttachment (this, [this]
    {
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now - lastFrame >= 10.0)
        {
            lastFrame = now;
            refresh();
        }
    });
}

KickBassPhaseAlignAudioProcessorEditor::~KickBassPhaseAlignAudioProcessorEditor()
{
    vblank = {};
    setLookAndFeel (nullptr);
}

void KickBassPhaseAlignAudioProcessorEditor::paint (juce::Graphics& g)
{
    const float pixels = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (chassis.isNull() || chassis.getWidth() != juce::roundToInt ((float) getWidth() * pixels))
        chassis = HardwareLook::makeChassis (getWidth(), getHeight(), pixels, sections, screens);
    g.drawImage (chassis, getLocalBounds().toFloat());

    // Nome inciso.
    g.setFont (juce::Font (20.0f, juce::Font::bold));
    const juce::Rectangle<int> title (32, 10, 270, 32);
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawText ("KICK-BASS PHASE ALIGN", title.translated (0, -1), juce::Justification::centredLeft);
    g.setColour (Theme::text);
    g.drawText ("KICK-BASS PHASE ALIGN", title, juce::Justification::centredLeft);
}

void KickBassPhaseAlignAudioProcessorEditor::resized()
{
    chassis = {};
    auto area = getLocalBounds().reduced (20, 10);

    auto header = area.removeFromTop (32);
    header.removeFromRight (12);
    bypassButton.setBounds (header.removeFromRight (100));
    header.removeFromRight (8);
    freezeButton.setBounds (header.removeFromRight (150));
    header.removeFromRight (8);
    windowBox.setBounds (header.removeFromRight (90));
    header.removeFromRight (12);
    lowOnlyButton.setBounds (header.removeFromRight (180));
    area.removeFromTop (14);
    area.removeFromBottom (16);

    auto left = area.removeFromLeft (262);
    area.removeFromLeft (20);

    // A sinistra: tracce e comandi.
    trackList.setBounds (left.removeFromTop (numTracks * TrackList::rowHeight));
    left.removeFromTop (6);

    auto manual = left.removeFromBottom (222);
    left.removeFromBottom (8);
    sections = { left, manual };

    // Sezione automatica: pulsante, manopola grande e schermino.
    left.reduce (10, 10);
    autoButton.setBounds (left.removeFromTop (40));
    left.removeFromTop (6);
    auto knob = left.removeFromLeft (118);
    left.removeFromLeft (8);
    followLabel.setBounds (knob.removeFromTop (16));
    followSlider.setBounds (knob.withHeight (juce::jmin (knob.getHeight(), 190)));
    statusLabel.setBounds (left.withSizeKeepingCentre (left.getWidth(), juce::jmin (left.getHeight(), 110)));

    // Sezione manuale: due manopole piccole.
    manual.reduce (10, 8);
    alignButton.setBounds (manual.removeFromTop (30));
    manual.removeFromTop (4);
    spectralButton.setBounds (manual.removeFromTop (24));
    manual.removeFromTop (4);
    auto shift = manual.removeFromLeft (manual.getWidth() / 2);
    delayLabel.setBounds (shift.removeFromTop (16));
    allpassLabel.setBounds (manual.removeFromTop (16));
    polarityButton.setBounds (shift.removeFromBottom (22).withSizeKeepingCentre (96, 22));
    allpassButton.setBounds (manual.removeFromBottom (22).withSizeKeepingCentre (96, 22));
    delaySlider.setBounds (shift);
    allpassFreqSlider.setBounds (manual);

    // A destra: forme d'onda e frequenze.
    scopeView.setBounds (area.removeFromTop (area.getHeight() * 54 / 100));
    area.removeFromTop (18);
    spectrumView.setBounds (area);
    screens = { scopeView.getBounds(), spectrumView.getBounds() };
}

void KickBassPhaseAlignAudioProcessorEditor::selectTrack (int track)
{
    trackList.setSelected (track);
    scopeView.setSelected (trackList.getSelected());
    processor.apvts.state.setProperty ("viewTrack", trackList.getSelected(), nullptr);
}

void KickBassPhaseAlignAudioProcessorEditor::pickMoment (double position)
{
    moment.configure (processor.visualSampleRate.load());
    const double hz = moment.captureMoment (scope, position);
    const auto where = "Beat " + juce::String (1.0 + position * scope.beats(), 2) + ": ";
    spectrumView.showMoment (&moment, where + (hz > 0.0 ? "si cancellano a " + juce::String (juce::roundToInt (hz)) + " Hz"
                                                       : juce::String ("qui non si cancellano"))
                                          + utf8 ("   (clic qui sotto, fuori dal rosso, per tornare dal vivo)"), hz);
    scopeView.setPicked (position);
}

void KickBassPhaseAlignAudioProcessorEditor::backToLive()
{
    spectrumView.showMoment (nullptr, {}, 0.0);
    scopeView.setPicked (-1.0);
}

void KickBassPhaseAlignAudioProcessorEditor::updateTrackList()
{
    const auto level = [this] (int wave) -> juce::String
    {
        const float peak = scope.peak (wave);
        return peak > 1.0e-4f ? "picco " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB"
                              : juce::String ("nessun segnale");
    };

    const auto name = processor.getTrackName();
    const auto ms = processor.getActiveCorrection().delayMs;
    trackList.setRow (kickTrack, { "Kick (sidechain)", "riferimento, " + level (ScopeData::kickWave) });
    trackList.setRow (bassTrack, { name.isEmpty() ? juce::String ("Basso") : name + " (basso)",
                                   (processor.isAutoMode() ? juce::String ("segue il kick, ") : (ms > 0.0f ? "+" : "") + juce::String (ms, 2) + " ms, ") + level (ScopeData::bassWave) });
    trackList.setRow (sumTrack, { "Kick + basso insieme", level (ScopeData::sumWave) });
}

juce::String KickBassPhaseAlignAudioProcessorEditor::describe (const Correction& c, const PhaseCurve& curve)
{
    juce::String s = std::abs (c.delayMs) < 0.05f ? juce::String ("basso non spostato")
                   : "basso " + juce::String (std::abs (c.delayMs), 2) + (c.delayMs > 0.0f ? " ms dopo" : " ms prima");
    if (c.invert)
        s << utf8 (", polarità invertita");
    if (c.allpass)
        s << ", fase ruotata a " << juce::roundToInt (c.allpassFreq) << " Hz";
    if (! curve.isFlat())
        s << ", fase corretta frequenza per frequenza";
    return s;
}

void KickBassPhaseAlignAudioProcessorEditor::updateStatus()
{
    using Status = AlignResult::Status;
    const auto problem = [] (Status s) -> juce::String
    {
        if (s == Status::noKick)    return utf8 ("Non sento il kick: sceglilo nel menu Sidechain di Ableton");
        if (s == Status::noBass)    return "Non sento il basso su questa traccia";
        if (s == Status::noOverlap) return utf8 ("Una correzione fissa qui non basta: usa AUTOMATICO");
        return {};
    };

    AlignResult result;
    if (processor.takeAnalysisResult (result))
    {
        buttonMessage = problem (result.status);
        if (result.status == Status::ok)
        {
            processor.setManualCorrection (result.correction);
            processor.setPhaseCurve (result.curve);
            buttonMessage = "Fatto: " + describe (result.correction, result.curve) + " (+" + juce::String (result.gainDb, 1) + " dB sui bassi)";
        }
        else if (result.status == Status::alreadyAligned)
        {
            buttonMessage = utf8 ("Già allineati: non serve cambiare nulla");
        }
    }

    juce::String message = buttonMessage;
    const bool automatic = processor.isAutoMode();
    if (automatic)
    {
        const auto& f = processor.getFollower();
        const auto percent = [] (float v) { return juce::String (juce::roundToInt (juce::jmax (0.0f, v) * 100.0f)) + "%"; };
        message = f.active ? "BASSI IN FASE\nprima  " + percent (f.matchBefore) + "\nora  " + percent (f.matchAfter)
                           : utf8 ("Aspetto che kick e basso suonino insieme. Se non succede, controlla il Sidechain");
    }
    else if (message.isEmpty())
    {
        message = "Accendi AUTOMATICO: il plugin ascolta le due tracce e corregge da solo";
    }
    statusLabel.setText (message, juce::dontSendNotification);

    alignButton.setEnabled (! automatic && ! processor.isAnalysisPending());
    for (auto* c : std::initializer_list<juce::Component*> { &delaySlider, &delayLabel, &allpassLabel, &polarityButton, &allpassButton, &spectralButton })
        c->setEnabled (! automatic);
    for (auto* c : std::initializer_list<juce::Component*> { &followSlider, &followLabel })
        c->setEnabled (automatic);
    allpassFreqSlider.setEnabled (! automatic && allpassButton.getToggleState());
}

void KickBassPhaseAlignAudioProcessorEditor::refresh()
{
    processor.readVisualFrames (frames);

    const double rate = processor.visualSampleRate.load();
    scope.configure (rate, processor.visualBpm.load(), 1 << (windowBox.getSelectedId() - 1));
    spectrum.configure (rate);

    // Dopo una correzione la media delle frequenze riparte: si vede subito l'effetto.
    const auto correction = processor.getActiveCorrection();
    const auto curve = processor.getPhaseCurve();
    if (correction != shownCorrection || curve.radians != shownCurve.radians)
    {
        shownCorrection = correction;
        shownCurve = curve;
        spectrumView.setCurve (curve);
        if (! freezeButton.getToggleState())
            spectrum.clear();
    }

    if (! freezeButton.getToggleState())
        for (auto& f : frames)
        {
            scope.push (f);
            spectrum.push (f);
        }

    updateStatus();
    updateTrackList();
    scopeView.advance();
    spectrumView.advance();
    scopeView.repaint();
    spectrumView.repaint();
}
