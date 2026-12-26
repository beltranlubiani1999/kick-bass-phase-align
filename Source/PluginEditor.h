#pragma once
#include "PluginProcessor.h"
#include "SciFiLook.h"

// Onde (originale e nuova) che scorrono, con la nota, e spettro delle due voci.
class VoiceDisplay : public juce::Component
{
public:
    VoiceDisplay (AltraVoceProcessor& p, SciFiLook& l) : proc (p), look (l) { setOpaque (true); setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    void refresh();
private:
    void drawWaves (juce::Graphics&, juce::Rectangle<float>);
    void drawSpectrum (juce::Graphics&, juce::Rectangle<float>);
    AltraVoceProcessor& proc;
    SciFiLook& look;
    static constexpr int order = 12, points = 120;
    juce::dsp::FFT fft { order };
    juce::dsp::WindowingFunction<float> window { (size_t) 1 << order, juce::dsp::WindowingFunction<float>::hann };
    std::array<float, points> specIn {}, specOut {};
    std::array<float, 2 << order> work {};
    std::array<float, 1 << order> snap {};
};

class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState&, const juce::String& paramId, const juce::String& title, const juce::String& unit, const juce::String& help);
    void resized() override;
    void paint (juce::Graphics&) override;
    juce::Slider slider;
    const juce::String help;
private:
    juce::String title;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// Contenuto a misura fissa: la finestra lo ingrandisce o rimpicciolisce tutto insieme.
class AltraVocePanel : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = 1040, H = 660;
    explicit AltraVocePanel (AltraVoceProcessor&);
    ~AltraVocePanel() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    void refresh() { timerCallback(); }
private:
    using Apvts = juce::AudioProcessorValueTreeState;
    void timerCallback() override;
    void buildKnobs();
    void setChoice (const char* id, int value);
    juce::String helpFor (juce::Component*) const;

    AltraVoceProcessor& proc;
    SciFiLook look;
    VoiceDisplay display;
    juce::ComboBox voice, root, scale;
    juce::TextButton man { "UOMO" }, woman { "DONNA" }, speech { "PARLATO" }, sing { "CANTO" }, restore { "RIPRISTINA" }, tabVoice { "VOCE" }, tabRadio { "RADIO" };
    juce::ToggleButton keyOn { "ATTIVA" }, radio { "RADIO" }, live { "TEMPO REALE" }, bypass { "BYPASS" };
    Knob keyAmount, mix, gain;
    std::vector<std::unique_ptr<Knob>> knobs;
    int shownVoice = -1;
    bool showRadio = false;
    void setTab (bool radioTab);
    juce::String helpText, status;
    juce::OwnedArray<Apvts::ComboBoxAttachment> combos;
    juce::OwnedArray<Apvts::ButtonAttachment> buttons;
};

class AltraVoceEditor : public juce::AudioProcessorEditor
{
public:
    explicit AltraVoceEditor (AltraVoceProcessor&);
    void paint (juce::Graphics& g) override { g.fillAll (Ui::background); }
    void resized() override;
    AltraVocePanel panel;
};
