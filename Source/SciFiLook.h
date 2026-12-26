#pragma once
#include <juce_gui_basics/juce_gui_basics.h>

namespace Ui
{
    const juce::Colour background { 0xff0a0e13 }, panel { 0xff10161d }, line { 0xff22303b },
                       text { 0xffdbe6ec }, dim { 0xff7f93a0 }, faint { 0xff3a4b57 };
    juce::Font font (float height, bool strong = false);
}

// Aspetto sobrio da pannello di bordo: fondo scuro, linee sottili, un solo colore acceso.
class SciFiLook : public juce::LookAndFeel_V4
{
public:
    SciFiLook();
    void setAccent (juce::Colour c);
    juce::Colour accent { 0xff4fd8e8 };

    void drawRotarySlider (juce::Graphics&, int, int, int, int, float, float, float, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int, int, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int, int) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool, bool, bool, bool, bool,
                            const juce::String&, const juce::String&, const juce::Drawable*, const juce::Colour*) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>&, const juce::String&) override;
    void getIdealPopupMenuItemSize (const juce::String&, bool, int, int&, int&) override;
    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool, bool) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool, bool) override;
    juce::Font getTextButtonFont (juce::TextButton&, int) override;
    juce::Font getLabelFont (juce::Label&) override;
};
