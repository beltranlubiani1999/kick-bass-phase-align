#include "SciFiLook.h"
#include "BinaryData.h"

using namespace juce;

Font Ui::font (float height, bool strong)
{
    static const Typeface::Ptr medium = Typeface::createSystemTypefaceFor (BinaryData::ChakraPetchMedium_ttf, BinaryData::ChakraPetchMedium_ttfSize);
    static const Typeface::Ptr semi   = Typeface::createSystemTypefaceFor (BinaryData::ChakraPetchSemiBold_ttf, BinaryData::ChakraPetchSemiBold_ttfSize);
    return Font (strong ? semi : medium).withHeight (height);
}

SciFiLook::SciFiLook() { setAccent (accent); }

void SciFiLook::setAccent (Colour c)
{
    accent = c;
    setColour (ComboBox::textColourId, Ui::text);
    setColour (PopupMenu::textColourId, Ui::text);
    setColour (Slider::textBoxTextColourId, Ui::text);
    setColour (Slider::textBoxOutlineColourId, Colours::transparentBlack);
    setColour (Slider::textBoxBackgroundColourId, Colours::transparentBlack);
    setColour (Slider::textBoxHighlightColourId, accent.withAlpha (0.35f));
    setColour (Label::textColourId, Ui::text);
    setColour (TextEditor::backgroundColourId, Ui::background);
    setColour (TextEditor::textColourId, Ui::text);
    setColour (TextEditor::focusedOutlineColourId, accent);
    setColour (TextEditor::highlightColourId, accent.withAlpha (0.35f));
    setColour (TextEditor::highlightedTextColourId, Ui::text);
    setColour (CaretComponent::caretColourId, accent);
}

void SciFiLook::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, Slider& s)
{
    const auto area = Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float r = jmin (area.getWidth(), area.getHeight()) * 0.5f;
    const auto c = area.getCentre();
    const bool hot = s.isMouseOverOrDragging();
    const float angle = a0 + pos * (a1 - a0);
    const float zero = s.getMinimum() < 0 && s.getMaximum() > 0 ? a0 + (float) s.valueToProportionOfLength (0.0) * (a1 - a0) : a0;

    // Tacche
    const int ticks = r > 40 ? 24 : 16;
    for (int i = 0; i <= ticks; ++i)
    {
        const float a = a0 + (a1 - a0) * (float) i / (float) ticks;
        const bool major = i % (ticks / 4) == 0;
        g.setColour (major ? Ui::dim : Ui::faint);
        g.drawLine (Line<float> (c.getPointOnCircumference (r - (major ? 4.0f : 2.5f), a), c.getPointOnCircumference (r, a)), 1.0f);
    }

    const float ar = r - 9.0f;
    Path track, value;
    track.addCentredArc (c.x, c.y, ar, ar, 0, a0, a1, true);
    g.setColour (Ui::line);
    g.strokePath (track, PathStrokeType (3.0f));
    if (std::abs (angle - zero) > 0.01f)
    {
        value.addCentredArc (c.x, c.y, ar, ar, 0, jmin (zero, angle), jmax (zero, angle), true);
        g.setColour (accent.withAlpha (0.16f));
        g.strokePath (value, PathStrokeType (8.0f));
        g.setColour (accent);
        g.strokePath (value, PathStrokeType (3.0f));
    }

    const float kr = ar - 7.0f;
    g.setGradientFill (ColourGradient (Colour (0xff1c2630), c.x, c.y - kr, Colour (0xff0d1319), c.x, c.y + kr, false));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
    g.setColour (hot ? accent.withAlpha (0.6f) : Ui::faint);
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2, 1.0f);
    g.setColour (accent);
    g.drawLine (Line<float> (c.getPointOnCircumference (kr * 0.5f, angle), c.getPointOnCircumference (kr - 2.0f, angle)), 2.5f);
}

static void chamfered (Graphics& g, Rectangle<float> r, float cut, Colour fill, Colour stroke)
{
    Path p;
    p.startNewSubPath (r.getX(), r.getY());
    p.lineTo (r.getRight() - cut, r.getY());
    p.lineTo (r.getRight(), r.getY() + cut);
    p.lineTo (r.getRight(), r.getBottom());
    p.lineTo (r.getX() + cut, r.getBottom());
    p.lineTo (r.getX(), r.getBottom() - cut);
    p.closeSubPath();
    g.setColour (fill);
    g.fillPath (p);
    g.setColour (stroke);
    g.strokePath (p, PathStrokeType (1.0f));
}

void SciFiLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& b)
{
    const bool hot = b.isMouseOver (true) || b.isPopupActive();
    chamfered (g, Rectangle<int> (w, h).toFloat().reduced (0.5f), 7.0f, Colour (0xff141c24), hot ? accent : Ui::faint);
    const float cx = (float) w - 18.0f, cy = (float) h * 0.5f;
    Path p;
    p.startNewSubPath (cx - 5, cy - 2.5f); p.lineTo (cx, cy + 2.5f); p.lineTo (cx + 5, cy - 2.5f);
    g.setColour (accent);
    g.strokePath (p, PathStrokeType (1.8f));
}

void SciFiLook::positionComboBoxText (ComboBox& b, Label& l) { l.setBounds (8, 1, b.getWidth() - 38, b.getHeight() - 2); l.setFont (getComboBoxFont (b)); }
Font SciFiLook::getComboBoxFont (ComboBox& b)  { return Ui::font (b.getHeight() > 36 ? 21.0f : 16.0f, b.getHeight() > 36); }
Font SciFiLook::getPopupMenuFont()             { return Ui::font (17.0f); }
Font SciFiLook::getTextButtonFont (TextButton&, int) { return Ui::font (14.0f, true); }
Font SciFiLook::getLabelFont (Label& l)        { return Ui::font (l.getFont().getHeight()); }

void SciFiLook::drawPopupMenuBackground (Graphics& g, int w, int h)
{
    g.fillAll (Ui::panel);
    g.setColour (accent.withAlpha (0.5f));
    g.drawRect (0, 0, w, h, 1);
}

void SciFiLook::drawPopupMenuItem (Graphics& g, const Rectangle<int>& a, bool separator, bool active, bool hot, bool ticked, bool,
                                   const String& t, const String&, const Drawable*, const Colour*)
{
    if (separator) { g.setColour (Ui::line); g.fillRect (a.reduced (8, a.getHeight() / 2 - 1).withHeight (1)); return; }
    if (hot && active) { g.setColour (accent.withAlpha (0.16f)); g.fillRect (a.reduced (2, 0)); }
    if (ticked)        { g.setColour (accent); g.fillRect (a.getX() + 2, a.getY() + 4, 3, a.getHeight() - 8); }
    g.setColour (ticked ? accent : Ui::text.withAlpha (active ? 1.0f : 0.4f));
    g.setFont (getPopupMenuFont());
    g.drawText (t, a.reduced (16, 0), Justification::centredLeft);
}

void SciFiLook::drawPopupMenuSectionHeader (Graphics& g, const Rectangle<int>& a, const String& t)
{
    g.setColour (Ui::dim);
    g.setFont (Ui::font (13.0f, true));
    g.drawText (t, a.reduced (10, 2), Justification::bottomLeft);
}

void SciFiLook::getIdealPopupMenuItemSize (const String& t, bool separator, int, int& w, int& h)
{
    h = separator ? 8 : 28;
    w = getPopupMenuFont().getStringWidth (t) + 40;
}

void SciFiLook::drawToggleButton (Graphics& g, ToggleButton& b, bool hot, bool)
{
    const bool on = b.getToggleState();
    const auto r = b.getLocalBounds().toFloat();
    const auto sw = Rectangle<float> (2, r.getCentreY() - 8, 34, 16);
    chamfered (g, sw, 5.0f, on ? accent.withAlpha (0.22f) : Colour (0xff141c24), on || hot ? accent : Ui::faint);
    g.setColour (on ? accent : Ui::dim);
    g.fillRect (on ? sw.getRight() - 15 : sw.getX() + 4, sw.getY() + 4, 11.0f, 8.0f);
    g.setColour (on ? Ui::text : Ui::dim);
    g.setFont (Ui::font (15.0f, true));
    g.drawText (b.getButtonText(), r.withTrimmedLeft (44), Justification::centredLeft);
}

void SciFiLook::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool hot, bool down)
{
    const bool on = b.getToggleState();
    chamfered (g, b.getLocalBounds().toFloat().reduced (0.5f), 6.0f, on || down ? accent.withAlpha (0.2f) : Colour (0xff141c24), on || hot ? accent : Ui::faint);
    b.setColour (TextButton::textColourOffId, Ui::dim);
    b.setColour (TextButton::textColourOnId, Ui::text);
}
