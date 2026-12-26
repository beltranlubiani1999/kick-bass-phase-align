#pragma once

#include "Displays.h"

// Aspetto da macchinetta: manopole in metallo, pulsanti con la luce, levette, viti.
class HardwareLook : public juce::LookAndFeel_V4
{
public:
    HardwareLook();

    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool, bool) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;

    // Telaio in metallo spazzolato con viti; i riquadri sono le sezioni e gli schermi incassati.
    static juce::Image makeChassis (int w, int h, float pixels, const std::vector<juce::Rectangle<int>>& sections,
                                    const std::vector<juce::Rectangle<int>>& screens);
};
