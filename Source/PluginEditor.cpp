#include "PluginProcessor.h"
#include "PluginEditor.h"

//==============================================================================
KickBassPhaseAlignAudioProcessorEditor::KickBassPhaseAlignAudioProcessorEditor (
    KickBassPhaseAlignAudioProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setSize (420, 360);

    // --- Delay ---
    delaySlider.setSliderStyle (juce::Slider::LinearHorizontal);
    delaySlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 24);
    addAndMakeVisible (delaySlider);

    delayLabel.setText ("Delay (ms) - negativo = anticipa, positivo = ritarda", juce::dontSendNotification);
    delayLabel.setFont (juce::Font (14.0f));
    addAndMakeVisible (delayLabel);

    delayAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.apvts, "delayMs", delaySlider);

    // --- Polarity ---
    addAndMakeVisible (polarityButton);
    polarityAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "polarityInvert", polarityButton);

    // --- All-pass ---
    addAndMakeVisible (allpassEnableButton);
    allpassEnableAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "allpassEnabled", allpassEnableButton);

    allpassFreqSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    allpassFreqSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 80, 24);
    addAndMakeVisible (allpassFreqSlider);

    allpassLabel.setText ("All-Pass Frequency (Hz)", juce::dontSendNotification);
    allpassLabel.setFont (juce::Font (14.0f));
    addAndMakeVisible (allpassLabel);

    allpassFreqAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.apvts, "allpassFreq", allpassFreqSlider);

    // --- Auto-Align ---
    addAndMakeVisible (autoAlignButton);
    autoAlignButton.onClick = [this]
    {
        processor.requestAutoAlign();
        statusLabel.setText ("Analisi in corso...", juce::dontSendNotification);
    };

    statusLabel.setText ("Pronto.", juce::dontSendNotification);
    statusLabel.setJustificationType (juce::Justification::centred);
    addAndMakeVisible (statusLabel);

    // --- Bypass ---
    addAndMakeVisible (bypassButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, "bypass", bypassButton);

    startTimerHz (10);
}

KickBassPhaseAlignAudioProcessorEditor::~KickBassPhaseAlignAudioProcessorEditor()
{
    stopTimer();
}

//==============================================================================
void KickBassPhaseAlignAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff1e1e24));

    g.setColour (juce::Colours::white);
    g.setFont (juce::Font (20.0f, juce::Font::bold));
    g.drawFittedText ("Kick / Bass Phase Align", getLocalBounds().removeFromTop (36),
                       juce::Justification::centred, 1);
}

void KickBassPhaseAlignAudioProcessorEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (36); // spazio per il titolo

    delayLabel.setBounds (area.removeFromTop (20));
    delaySlider.setBounds (area.removeFromTop (32));

    area.removeFromTop (12);
    polarityButton.setBounds (area.removeFromTop (28));

    area.removeFromTop (16);
    allpassEnableButton.setBounds (area.removeFromTop (28));
    allpassLabel.setBounds (area.removeFromTop (20));
    allpassFreqSlider.setBounds (area.removeFromTop (32));

    area.removeFromTop (20);
    autoAlignButton.setBounds (area.removeFromTop (36));
    area.removeFromTop (6);
    statusLabel.setBounds (area.removeFromTop (24));

    area.removeFromTop (16);
    bypassButton.setBounds (area.removeFromTop (28));
}

//==============================================================================
void KickBassPhaseAlignAudioProcessorEditor::timerCallback()
{
    if (processor.autoAlignInProgress.load())
    {
        statusLabel.setText ("Analisi in corso...", juce::dontSendNotification);
    }
    else
    {
        const float offset = processor.lastDetectedOffsetMs.load();
        statusLabel.setText ("Ultimo offset rilevato: " + juce::String (offset, 2) + " ms",
                              juce::dontSendNotification);
    }
}
