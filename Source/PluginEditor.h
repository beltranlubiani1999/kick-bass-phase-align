#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

//==============================================================================
class KickBassPhaseAlignAudioProcessorEditor : public juce::AudioProcessorEditor,
                                                private juce::Timer
{
public:
    explicit KickBassPhaseAlignAudioProcessorEditor (KickBassPhaseAlignAudioProcessor&);
    ~KickBassPhaseAlignAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    KickBassPhaseAlignAudioProcessor& processor;

    juce::Slider delaySlider;
    juce::Label delayLabel;

    juce::ToggleButton polarityButton { "Polarity Invert (180°)" };

    juce::ToggleButton allpassEnableButton { "All-Pass Fine Tune" };
    juce::Slider allpassFreqSlider;
    juce::Label allpassLabel;

    juce::TextButton autoAlignButton { "Auto-Align (analizza)" };
    juce::Label statusLabel;

    juce::ToggleButton bypassButton { "Bypass" };

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> delayAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> allpassFreqAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> polarityAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> allpassEnableAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> bypassAttachment;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KickBassPhaseAlignAudioProcessorEditor)
};
