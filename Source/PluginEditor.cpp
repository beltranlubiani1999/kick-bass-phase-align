#include "PluginEditor.h"

static juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

KickBassPhaseAlignAudioProcessorEditor::KickBassPhaseAlignAudioProcessorEditor (KickBassPhaseAlignAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    look.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff34373d));
    look.setColour (juce::TextButton::buttonOnColourId, Theme::selected.darker (0.7f));
    look.setColour (juce::TextButton::textColourOffId, Theme::text);
    look.setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    look.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff34373d));
    look.setColour (juce::ComboBox::outlineColourId, Theme::grid);
    look.setColour (juce::Slider::thumbColourId, Theme::bass);
    look.setColour (juce::Slider::trackColourId, Theme::bass.darker (0.4f));
    look.setColour (juce::Slider::backgroundColourId, Theme::grid);
    look.setColour (juce::Slider::textBoxOutlineColourId, Theme::grid);
    look.setColour (juce::Label::textColourId, Theme::text);
    setLookAndFeel (&look);

    for (auto* c : std::initializer_list<juce::Component*> { &trackList, &scopeView, &spectrumView, &windowBox, &freezeButton,
             &autoButton, &alignButton, &statusLabel, &delayLabel, &delaySlider,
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
    };

    freezeButton.setClickingTogglesState (true);

    trackList.onChange = [this] { selectTrack (trackList.getSelected()); };
    selectTrack ((int) processor.apvts.state.getProperty ("viewTrack", (int) kickTrack));

    // --- Automatico ---
    autoButton.setButtonText ("AUTOMATICO");
    autoButton.setClickingTogglesState (true);
    autoAttachment = std::make_unique<ButtonAttachment> (processor.apvts, "autoMode", autoButton);
    autoButton.onClick = [this]
    {
        buttonMessage.clear();
    };

    alignButton.onClick = [this]
    {
        processor.requestAnalysis();
        buttonMessage = "Ascolto... fai suonare kick e basso insieme";
    };

    statusLabel.setFont (juce::Font (15.0f));
    statusLabel.setMinimumHorizontalScale (0.9f);
    statusLabel.setJustificationType (juce::Justification::topLeft);

    // --- Manuale ---
    delayLabel.setText ("A mano: sposta il basso (ms)", juce::dontSendNotification);
    polarityButton.setButtonText (utf8 ("Inverti polarità"));
    allpassButton.setButtonText ("Ruota la fase");

    for (auto* s : { &delaySlider, &allpassFreqSlider, &followSlider })
    {
        s->setSliderStyle (juce::Slider::LinearHorizontal);
        s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 24);
    }
    delayAttachment = std::make_unique<SliderAttachment> (processor.apvts, "delayMs", delaySlider);
    allpassFreqAttachment = std::make_unique<SliderAttachment> (processor.apvts, "allpassFreq", allpassFreqSlider);
    followAttachment = std::make_unique<SliderAttachment> (processor.apvts, "follow", followSlider);
    followSlider.setTextValueSuffix (" %");
    followSlider.setDoubleClickReturnValue (true, 75.0);
    followLabel.setText ("Quanto il basso segue il kick", juce::dontSendNotification);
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
    setResizeLimits (820, 560, 1800, 1300);
    setSize (1000, 700);
    startTimerHz (30);
}

KickBassPhaseAlignAudioProcessorEditor::~KickBassPhaseAlignAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void KickBassPhaseAlignAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    g.setColour (Theme::text);
    g.setFont (juce::Font (19.0f, juce::Font::bold));
    g.drawText ("Kick-Bass Phase Align", 14, 10, 250, 28, juce::Justification::centredLeft);
}

void KickBassPhaseAlignAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (14, 10);

    auto header = area.removeFromTop (28);
    bypassButton.setBounds (header.removeFromRight (84));
    header.removeFromRight (8);
    freezeButton.setBounds (header.removeFromRight (124));
    header.removeFromRight (8);
    windowBox.setBounds (header.removeFromRight (90));
    header.removeFromRight (8);
    lowOnlyButton.setBounds (header.removeFromRight (170));
    area.removeFromTop (10);

    auto left = area.removeFromLeft (250);
    area.removeFromLeft (12);

    // A sinistra: tracce e comandi.
    trackList.setBounds (left.removeFromTop (numTracks * TrackList::rowHeight));
    left.removeFromTop (8);
    autoButton.setBounds (left.removeFromTop (40));
    followLabel.setBounds (left.removeFromTop (22));
    followSlider.setBounds (left.removeFromTop (26));
    statusLabel.setBounds (left.removeFromTop (58));

    allpassFreqSlider.setBounds (left.removeFromBottom (28));
    allpassButton.setBounds (left.removeFromBottom (26));
    polarityButton.setBounds (left.removeFromBottom (26));
    delaySlider.setBounds (left.removeFromBottom (28));
    delayLabel.setBounds (left.removeFromBottom (22));
    left.removeFromBottom (4);
    spectralButton.setBounds (left.removeFromBottom (26));
    alignButton.setBounds (left.removeFromBottom (30));

    // A destra: forme d'onda e frequenze.
    scopeView.setBounds (area.removeFromTop (area.getHeight() * 54 / 100));
    area.removeFromTop (6);
    spectrumView.setBounds (area);
}

void KickBassPhaseAlignAudioProcessorEditor::selectTrack (int track)
{
    trackList.setSelected (track);
    scopeView.setSelected (trackList.getSelected());
    processor.apvts.state.setProperty ("viewTrack", trackList.getSelected(), nullptr);
}

void KickBassPhaseAlignAudioProcessorEditor::updateTrackList()
{
    const auto level = [] (const std::vector<float>& v) -> juce::String
    {
        float peak = 0.0f;
        for (auto x : v)
            peak = juce::jmax (peak, std::abs (x));
        return peak > 1.0e-4f ? "picco " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB"
                              : juce::String ("nessun segnale");
    };

    const auto name = processor.getTrackName();
    const auto ms = processor.getActiveCorrection().delayMs;
    trackList.setRow (kickTrack, { "Kick (sidechain)", "riferimento, " + level (scope.kick) });
    trackList.setRow (bassTrack, { name.isEmpty() ? juce::String ("Basso") : name + " (basso)",
                                   (processor.isAutoMode() ? juce::String ("segue il kick, ") : (ms > 0.0f ? "+" : "") + juce::String (ms, 2) + " ms, ") + level (scope.bass) });
    trackList.setRow (sumTrack, { "Kick + basso insieme", level (scope.sum) });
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
        message = f.active ? "Bassi in fase col kick:\nprima " + percent (f.matchBefore) + ", ora " + percent (f.matchAfter)
                           : utf8 ("Aspetto che kick e basso suonino insieme. Se non succede, controlla il Sidechain");
    }
    else if (message.isEmpty())
    {
        message = "Accendi AUTOMATICO: il plugin ascolta le due tracce e corregge da solo";
    }
    statusLabel.setText (message, juce::dontSendNotification);

    alignButton.setEnabled (! automatic && ! processor.isAnalysisPending());
    for (auto* c : std::initializer_list<juce::Component*> { &delaySlider, &delayLabel, &polarityButton, &allpassButton, &spectralButton })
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
    scopeView.repaint();
    spectrumView.repaint();
}
