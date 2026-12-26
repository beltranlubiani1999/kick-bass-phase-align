#pragma once

#include "PluginProcessor.h"
#include "Displays.h"

class KickBassPhaseAlignAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                private juce::Timer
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

private:
    void timerCallback() override { refresh(); }
    void updateStatus();
    void updateTrackList();
    static juce::String describe (const Correction&, const PhaseCurve&);

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttachment = juce::AudioProcessorValueTreeState::ButtonAttachment;

    KickBassPhaseAlignAudioProcessor& processor;
    juce::LookAndFeel_V4 look;

    ScopeData scope;
    SpectrumData spectrum;
    SpectrumView spectrumView { spectrum };
    std::vector<VisualFrame> frames;
    Correction shownCorrection;
    PhaseCurve shownCurve;

    juce::ComboBox windowBox;
    juce::TextButton freezeButton { "Ferma immagine" };
    juce::TextButton autoButton, alignButton { "Allinea una volta" };
    juce::Label statusLabel, delayLabel;
    juce::Slider delaySlider, allpassFreqSlider, followSlider;
    juce::Label followLabel;
    juce::ToggleButton lowOnlyButton { "Mostra solo i bassi" };
    juce::ToggleButton polarityButton, allpassButton, spectralButton { "Correggi fase per frequenza" }, bypassButton { "Bypass" };

    juce::String buttonMessage;

    std::unique_ptr<SliderAttachment> delayAttachment, allpassFreqAttachment, followAttachment;
    std::unique_ptr<ButtonAttachment> polarityAttachment, allpassAttachment, bypassAttachment, autoAttachment, spectralAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassPhaseAlignAudioProcessorEditor)
};
