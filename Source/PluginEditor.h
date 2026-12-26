#pragma once

#include "PluginProcessor.h"
#include "Displays.h"
#include "HardwareLook.h"

class KickBassPhaseAlignAudioProcessorEditor : public juce::AudioProcessorEditor
{
public:
    explicit KickBassPhaseAlignAudioProcessorEditor (KickBassPhaseAlignAudioProcessor&);
    ~KickBassPhaseAlignAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh(); // legge il segnale nuovo e aggiorna i disegni

    ScopeView scopeView { scope };
    TrackList trackList;
    void selectTrack (int);
    void backToLive();
    void pickMoment (double position); // clic sulla striscia di fase

private:
    void updateStatus();
    void updateTrackList();
    static juce::String describe (const Correction&, const PhaseCurve&);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    KickBassPhaseAlignAudioProcessor& processor;
    HardwareLook look;
    juce::Image chassis; // telaio disegnato una volta sola per ogni grandezza
    std::vector<juce::Rectangle<int>> sections, screens;

    ScopeData scope;
    SpectrumData spectrum, moment;
    SpectrumView spectrumView { spectrum };
    std::vector<VisualFrame> frames;
    Correction shownCorrection;
    PhaseCurve shownCurve;

    juce::ComboBox windowBox;
    juce::TextButton freezeButton { "Ferma immagine" };
    juce::TextButton autoButton, alignButton { "Allinea una volta" };
    juce::Label statusLabel, delayLabel, allpassLabel;
    juce::Slider delaySlider, allpassFreqSlider, followSlider;
    juce::Label followLabel;
    juce::ToggleButton lowOnlyButton { "Mostra solo i bassi" };
    juce::ToggleButton polarityButton, allpassButton, spectralButton { "Correggi fase per frequenza" }, bypassButton { "Bypass" };

    juce::String buttonMessage;

    std::unique_ptr<SliderAttachment> delayAttachment, allpassFreqAttachment, followAttachment;
    std::unique_ptr<ButtonAttachment> polarityAttachment, allpassAttachment, bypassAttachment, autoAttachment, spectralAttachment;

    // Un fotogramma a ogni aggiornamento del monitor (al massimo circa 75 al secondo).
    double lastFrame = 0.0;
    juce::VBlankAttachment vblank;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassPhaseAlignAudioProcessorEditor)
};
