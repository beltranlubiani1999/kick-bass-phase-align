#include "HardwareLook.h"

using juce::Colour;

HardwareLook::HardwareLook()
{
    setColour (juce::TextButton::textColourOffId, Theme::text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::ComboBox::textColourId, Theme::text);
    setColour (juce::ComboBox::arrowColourId, Theme::text);
    setColour (juce::PopupMenu::backgroundColourId, Colour (0xff24262a));
    setColour (juce::Slider::textBoxTextColourId, Colour (0xff7ff0a8));
    setColour (juce::Slider::textBoxBackgroundColourId, Colour (0xff0c100e));
    setColour (juce::Slider::textBoxOutlineColourId, Colour (0xff050606));
    setColour (juce::Label::textColourId, Theme::text);
}

static void drawLed (juce::Graphics& g, juce::Point<float> c, float r, bool on, Colour colour)
{
    if (on)
    {
        g.setGradientFill ({ colour.withAlpha (0.55f), c, colour.withAlpha (0.0f), c.translated (r * 3.2f, 0.0f), true });
        g.fillEllipse (juce::Rectangle<float> (r * 6.4f, r * 6.4f).withCentre (c));
    }
    const auto dot = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);
    g.setColour (juce::Colours::black);
    g.fillEllipse (dot.expanded (1.2f));
    g.setGradientFill ({ on ? colour.brighter (0.9f) : Colour (0xff4a2f2f), c.translated (-r * 0.3f, -r * 0.4f),
                         on ? colour : Colour (0xff231616), c.translated (r, r), true });
    g.fillEllipse (dot);
}

void HardwareLook::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float position,
                                     float startAngle, float endAngle, juce::Slider& s)
{
    const auto area = juce::Rectangle<int> (x, y, w, h).toFloat();
    const auto c = area.getCentre();
    const float outer = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 1.0f;
    const float r = outer * 0.72f;
    const float angle = startAngle + position * (endAngle - startAngle);
    const float alpha = s.isEnabled() ? 1.0f : 0.4f;

    // Tacche: accese fino al valore, dal centro se lo zero e' in mezzo.
    const float zero = s.getMinimum() < 0.0 ? 0.5f : 0.0f;
    constexpr int ticks = 21;
    for (int i = 0; i < ticks; ++i)
    {
        const float t = (float) i / (ticks - 1.0f), a = startAngle + t * (endAngle - startAngle);
        const bool lit = s.isEnabled() && t >= juce::jmin (zero, position) - 0.001f && t <= juce::jmax (zero, position) + 0.001f;
        const float inner = outer * (i % 5 == 0 ? 0.84f : 0.89f);
        g.setColour (lit ? Theme::selected : Colour (0xff767b84).withMultipliedAlpha (alpha));
        g.drawLine ({ c.getPointOnCircumference (inner, a), c.getPointOnCircumference (outer, a) }, lit ? 2.2f : 1.4f);
    }

    // Ombra, bordo zigrinato, cappuccio.
    g.setGradientFill ({ juce::Colours::black.withAlpha (0.6f), c.translated (0.0f, r * 0.18f),
                         juce::Colours::transparentBlack, c.translated (0.0f, r * 1.35f), true });
    g.fillEllipse (juce::Rectangle<float> (r * 2.6f, r * 2.6f).withCentre (c.translated (0.0f, r * 0.14f)));

    juce::Path grip;
    constexpr int ridges = 36;
    for (int i = 0; i < ridges * 2; ++i)
    {
        const auto p = c.getPointOnCircumference (i % 2 == 0 ? r : r * 0.955f,
                                                  angle + juce::MathConstants<float>::pi * (float) i / ridges);
        if (i == 0) grip.startNewSubPath (p); else grip.lineTo (p);
    }
    grip.closeSubPath();
    g.setGradientFill ({ Colour (0xff5b6068), c.x, c.y - r, Colour (0xff15171a), c.x, c.y + r, false });
    g.fillPath (grip);

    const float cap = r * 0.80f;
    const auto top = juce::Rectangle<float> (cap * 2.0f, cap * 2.0f).withCentre (c);
    juce::ColourGradient metal (Colour (0xffb9bec6), c.x - cap * 0.7f, c.y - cap, Colour (0xff4b5057), c.x + cap * 0.6f, c.y + cap, false);
    metal.addColour (0.45, Colour (0xff868c95));
    g.setGradientFill (metal);
    g.fillEllipse (top);
    g.setColour (juce::Colours::white.withAlpha (0.35f));
    g.drawEllipse (top.reduced (0.8f), 1.0f);

    // Indice.
    juce::Path pointer;
    const float pw = juce::jmax (3.0f, r * 0.11f);
    pointer.addRoundedRectangle (-pw * 0.5f, -cap * 0.96f, pw, cap * 0.55f, pw * 0.4f);
    pointer.applyTransform (juce::AffineTransform::rotation (angle).translated (c));
    g.setColour (Colour (0xff101214));
    g.fillPath (pointer);

    if (! s.isEnabled())
    {
        g.setColour (Colour (0xff2b2e33).withAlpha (0.55f));
        g.fillEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
    }
}

void HardwareLook::drawButtonBackground (juce::Graphics& g, juce::Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.5f);
    g.setColour (Colour (0xff0b0c0d));
    g.fillRoundedRectangle (r.expanded (1.5f), 6.0f);
    const bool pressed = down || b.getToggleState();
    auto light = Colour (over ? 0xff5b616a : 0xff50555d), dark = Colour (0xff2c2f34);
    if (pressed)
        std::swap (light, dark);
    g.setGradientFill ({ light, r.getX(), r.getY(), dark, r.getX(), r.getBottom(), false });
    g.fillRoundedRectangle (r, 5.0f);
    if (! pressed)
    {
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawLine (r.getX() + 5.0f, r.getY() + 1.0f, r.getRight() - 5.0f, r.getY() + 1.0f, 1.0f);
    }
    if (b.getClickingTogglesState())
        drawLed (g, { r.getX() + 16.0f, r.getCentreY() }, 4.5f, b.getToggleState(), Theme::selected);
}

void HardwareLook::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    auto r = b.getLocalBounds();
    if (b.getClickingTogglesState())
        r.removeFromLeft (28);
    r.removeFromRight (b.getClickingTogglesState() ? 8 : 0);
    g.setColour (Theme::text.withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (juce::Font (b.getHeight() > 34 ? 17.0f : 14.0f, juce::Font::bold));
    g.drawFittedText (b.getButtonText(), r, juce::Justification::centred, 1);
}

void HardwareLook::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool)
{
    // Levetta: a destra e con la luce quando e' accesa.
    const float alpha = b.isEnabled() ? 1.0f : 0.45f;
    const bool on = b.getToggleState();
    const auto slot = juce::Rectangle<float> (3.0f, (float) b.getHeight() * 0.5f - 8.0f, 32.0f, 16.0f);
    g.setColour (Colour (0xff0b0c0d));
    g.fillRoundedRectangle (slot.expanded (1.0f), 5.0f);
    g.setColour ((on ? Theme::selected.darker (0.5f) : Colour (0xff1d1f22)).withMultipliedAlpha (alpha));
    g.fillRoundedRectangle (slot, 4.0f);
    const auto handle = slot.withWidth (15.0f).translated (on ? 17.0f : 0.0f, 0.0f).reduced (1.0f);
    g.setGradientFill ({ Colour (over ? 0xffd5d9df : 0xffbfc4cb).withMultipliedAlpha (alpha), handle.getX(), handle.getY(),
                         Colour (0xff5b6068).withMultipliedAlpha (alpha), handle.getX(), handle.getBottom(), false });
    g.fillRoundedRectangle (handle, 3.0f);

    g.setColour (Theme::text.withMultipliedAlpha (alpha));
    g.setFont (juce::Font (14.0f));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().withTrimmedLeft (41), juce::Justification::centredLeft, 1);
}

void HardwareLook::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<int> (w, h).toFloat().reduced (1.5f);
    g.setColour (Colour (0xff0b0c0d));
    g.fillRoundedRectangle (r.expanded (1.5f), 6.0f);
    g.setGradientFill ({ Colour (0xff50555d), 0.0f, r.getY(), Colour (0xff2c2f34), 0.0f, r.getBottom(), false });
    g.fillRoundedRectangle (r, 5.0f);
    juce::Path arrow;
    arrow.addTriangle ((float) w - 22.0f, (float) h * 0.42f, (float) w - 12.0f, (float) h * 0.42f, (float) w - 17.0f, (float) h * 0.62f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId));
    g.fillPath (arrow);
}

juce::Label* HardwareLook::createSliderTextBox (juce::Slider& s)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (s);
    label->setFont (juce::Font (14.0f, juce::Font::bold));
    label->setJustificationType (juce::Justification::centred);
    return label;
}

juce::Image HardwareLook::makeChassis (int w, int h, float pixels, const std::vector<juce::Rectangle<int>>& sections,
                                       const std::vector<juce::Rectangle<int>>& screens)
{
    juce::Image image (juce::Image::RGB, juce::jmax (1, juce::roundToInt ((float) w * pixels)),
                       juce::jmax (1, juce::roundToInt ((float) h * pixels)), false, juce::SoftwareImageType());
    juce::Graphics g (image);
    g.addTransform (juce::AffineTransform::scale (pixels));

    juce::ColourGradient body (Colour (0xff474b52), 0.0f, 0.0f, Colour (0xff2a2d31), 0.0f, (float) h, false);
    g.setGradientFill (body);
    g.fillAll();
    juce::Random random (42);
    for (int y = 0; y < h; ++y) // spazzolatura
    {
        g.setColour ((random.nextBool() ? juce::Colours::white : juce::Colours::black).withAlpha (random.nextFloat() * 0.045f));
        g.fillRect (0, y, w, 1);
    }

    const auto full = juce::Rectangle<int> (w, h).toFloat();
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawRect (full, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawRect (full.reduced (1.0f).translated (-1.0f, -1.0f), 1.0f);

    for (auto& s : sections) // sezioni incise
    {
        const auto r = s.toFloat();
        g.setColour (juce::Colours::black.withAlpha (0.20f));
        g.fillRoundedRectangle (r, 7.0f);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawRoundedRectangle (r, 7.0f, 1.0f);
        g.setColour (juce::Colours::white.withAlpha (0.10f));
        g.drawRoundedRectangle (r.translated (0.0f, 1.0f), 7.0f, 1.0f);
    }
    for (auto& s : screens) // schermi incassati
    {
        const auto r = s.toFloat().expanded (6.0f);
        g.setColour (Colour (0xff08090a));
        g.fillRoundedRectangle (r, 6.0f);
        g.setColour (juce::Colours::white.withAlpha (0.16f));
        g.drawLine (r.getX() + 6.0f, r.getBottom() + 0.5f, r.getRight() - 6.0f, r.getBottom() + 0.5f, 1.0f);
        g.setColour (Theme::background);
        g.fillRect (s);
    }

    float turn = 0.4f;
    for (const auto c : { juce::Point<float> (12.0f, 12.0f), { (float) w - 12.0f, 12.0f }, { 12.0f, (float) h - 12.0f }, { (float) w - 12.0f, (float) h - 12.0f } })
    {
        const auto screw = juce::Rectangle<float> (12.0f, 12.0f).withCentre (c);
        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (screw.expanded (1.2f));
        g.setGradientFill ({ Colour (0xffb4b9c0), screw.getX(), screw.getY(), Colour (0xff585d64), screw.getRight(), screw.getBottom(), false });
        g.fillEllipse (screw);
        g.setColour (Colour (0xff1b1d20));
        g.drawLine ({ c.getPointOnCircumference (4.6f, turn), c.getPointOnCircumference (-4.6f, turn) }, 1.8f);
        turn += 1.1f;
    }
    return image;
}
