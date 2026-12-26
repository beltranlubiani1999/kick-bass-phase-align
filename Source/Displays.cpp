#include "Displays.h"

static juce::String utf8 (const char* s) { return juce::String::fromUTF8 (s); }

static juce::Font uiFont (float size, bool bold = false)
{
    return juce::Font (size, bold ? juce::Font::bold : juce::Font::plain);
}

static void drawTooltip (juce::Graphics& g, juce::Rectangle<int> limits, juce::Point<int> at, const juce::StringArray& lines)
{
    const auto font = uiFont (12.5f);
    int w = 0;
    for (auto& l : lines)
        w = juce::jmax (w, font.getStringWidth (l));

    juce::Rectangle<int> box (at.x + 14, at.y + 12, w + 16, lines.size() * 16 + 10);
    if (box.getRight() > limits.getRight())
        box.setX (at.x - 14 - box.getWidth());
    box = box.constrainedWithin (limits);

    g.setColour (juce::Colour (0xf0121315));
    g.fillRoundedRectangle (box.toFloat(), 4.0f);
    g.setColour (Theme::grid);
    g.drawRoundedRectangle (box.toFloat(), 4.0f, 1.0f);
    g.setColour (Theme::text);
    g.setFont (font);
    box.reduce (8, 5);
    for (auto& l : lines)
        g.drawText (l, box.removeFromTop (16), juce::Justification::centredLeft);
}

//==============================================================================
void TrackList::setRow (int track, const Row& row)
{
    if (rows[track].name != row.name || rows[track].detail != row.detail)
    {
        rows[track] = row;
        repaint();
    }
}

void TrackList::paint (juce::Graphics& g)
{
    for (int i = 0; i < numTracks; ++i)
    {
        juce::Rectangle<int> r (0, i * rowHeight, getWidth(), rowHeight - 4);
        const bool on = i == selected;
        g.setColour (on ? Theme::selected.withAlpha (0.18f) : Theme::panel);
        g.fillRoundedRectangle (r.toFloat(), 4.0f);
        g.setColour (on ? Theme::selected : trackColour (i));
        g.fillRect (r.removeFromLeft (5));
        r.reduce (9, 4);
        g.setColour (Theme::text);
        g.setFont (uiFont (14.5f, true));
        g.drawText (rows[i].name, r.removeFromTop (19), juce::Justification::centredLeft);
        g.setColour (Theme::dimText);
        g.setFont (uiFont (12.0f));
        g.drawFittedText (rows[i].detail, r, juce::Justification::centredLeft, 1);
    }
}

void TrackList::mouseDown (const juce::MouseEvent& e)
{
    const int row = e.y / rowHeight;
    if (row < numTracks)
    {
        setSelected (row);
        if (onChange)
            onChange();
    }
}

//==============================================================================
void ScopeView::drawGrid (juce::Graphics& g, juce::Rectangle<int> area)
{
    for (int b = 0; b <= data.beats() * 4 && data.beats() > 0; ++b)
    {
        const double x = ((double) b / (data.beats() * 4) - viewStart) / viewLength * area.getWidth();
        if (x < 0.0 || x >= area.getWidth())
            continue;
        g.setColour (Theme::grid.withAlpha (b % 4 == 0 ? 1.0f : 0.35f));
        g.drawVerticalLine (area.getX() + (int) x, (float) area.getY(), (float) area.getBottom());
    }
}

void ScopeView::drawWave (juce::Graphics& g, juce::Rectangle<int> area, const std::vector<float>& wave, juce::Colour colour)
{
    const int n = (int) wave.size();
    const float mid = (float) area.getCentreY();

    float peak = 0.0f;
    for (auto v : wave)
        peak = juce::jmax (peak, std::abs (v));
    if (peak <= 1.0e-4f)
        return;

    // Ogni traccia riempie il riquadro, per confrontare le forme: il livello vero e' nella lista.
    const float scale = (float) area.getHeight() * 0.46f / peak;
    const double first = viewStart * n, perPixel = viewLength * n / area.getWidth();
    g.setColour (colour);

    if (perPixel > 2.0)
    {
        juce::RectangleList<float> columns;
        for (int x = 0; x < area.getWidth(); ++x)
        {
            const int from = juce::jlimit (0, n - 1, (int) (first + x * perPixel));
            const int to   = juce::jlimit (from + 1, n, (int) (first + (x + 1) * perPixel) + 1);
            float lo = 0.0f, hi = 0.0f;
            for (int i = from; i < to; ++i)
            {
                lo = juce::jmin (lo, wave[(size_t) i]);
                hi = juce::jmax (hi, wave[(size_t) i]);
            }
            columns.addWithoutMerging ({ (float) (area.getX() + x), mid - hi * scale, 1.0f, (hi - lo) * scale });
        }
        g.fillRectList (columns);
    }
    else
    {
        juce::Path p;
        const int from = juce::jmax (0, (int) first - 1), to = juce::jmin (n - 1, (int) (first + viewLength * n) + 2);
        const auto xAt = [&] (int i) { return (float) (area.getX() + (i - first) / perPixel); };
        p.startNewSubPath (xAt (from), mid);
        for (int i = from; i <= to; ++i)
            p.lineTo (xAt (i), mid - wave[(size_t) i] * scale);
        p.lineTo (xAt (to), mid);
        p.closeSubPath();
        g.fillPath (p);
    }
}

void ScopeView::drawStrip (juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour (Theme::panel);
    g.fillRect (area);

    const int n = data.size();
    if (n == 0)
        return;

    float peakK = 0.0f, peakB = 0.0f;
    for (int i = 0; i < n; ++i)
    {
        peakK = juce::jmax (peakK, std::abs (data.kickLow[(size_t) i]));
        peakB = juce::jmax (peakB, std::abs (data.bassLow[(size_t) i]));
    }
    if (peakK < 1.0e-4f || peakB < 1.0e-4f)
        return;

    // Un blocco deve contenere almeno un ciclo dei bassi: 25 ms = 40 Hz.
    const double msPerPixel = data.lengthMs() * viewLength / area.getWidth();
    const int step = 4;
    const int half = (int) (juce::jmax (25.0, step * msPerPixel) * 0.5 / data.lengthMs() * n);

    for (int x = 0; x < area.getWidth(); x += step)
    {
        const int centre = (int) ((viewStart + viewLength * (x + step * 0.5) / area.getWidth()) * n);
        double kb = 0.0, kk = 0.0, bb = 0.0;
        for (int i = juce::jmax (0, centre - half); i < juce::jmin (n, centre + half); i += 4)
        {
            const double k = data.kickLow[(size_t) i], b = data.bassLow[(size_t) i];
            kb += k * b;  kk += k * k;  bb += b * b;
        }
        if (kk + bb < 1.0e-9)
            continue;

        const auto c = (float) (2.0 * kb / (kk + bb)); // -1 cancella, +1 rinforza
        g.setColour ((c < 0.0f ? Theme::cancel : Theme::reinforce).withAlpha (juce::jmin (1.0f, std::abs (c) * 1.3f)));
        g.fillRect (area.getX() + x, area.getY(), step, area.getHeight());
    }
}

void ScopeView::paint (juce::Graphics& g)
{
    auto wave = getLocalBounds();
    const auto axis = wave.removeFromBottom (18);
    const auto strip = wave.removeFromBottom (18);
    wave.removeFromBottom (3);

    g.setColour (Theme::panel);
    g.fillRect (wave);
    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (wave);
        drawGrid (g, wave);

        const std::vector<float>* waves[] { lowOnly ? &data.kickLow : &data.kick,
                                              lowOnly ? &data.bassLow : &data.bass,
                                              lowOnly ? &data.sumLow : &data.sum };
        for (const int t : { sumTrack, bassTrack, kickTrack })
            if (t != selected)
                drawWave (g, wave, *waves[t], trackColour (t).withAlpha (t == sumTrack ? 0.13f : 0.36f));
        drawWave (g, wave, *waves[selected], Theme::selected.withAlpha (0.78f));

        g.setColour (Theme::dimText);
        g.drawHorizontalLine (wave.getCentreY(), 0.0f, (float) getWidth());

        if (data.writeIndex() >= 0) // punto in cui si sta scrivendo
        {
            const double x = ((double) data.writeIndex() / data.size() - viewStart) / viewLength * getWidth();
            g.setColour (Theme::text.withAlpha (0.5f));
            g.drawVerticalLine ((int) x, 0.0f, (float) wave.getBottom());
        }
    }
    drawStrip (g, strip);

    g.setFont (uiFont (12.0f));
    g.setColour (Theme::dimText);
    const auto range = juce::String (viewStart * data.lengthMs(), 1) + " - " + juce::String ((viewStart + viewLength) * data.lengthMs(), 1) + " ms";
    g.drawText (range, wave.reduced (8, 5), juce::Justification::bottomLeft);
    g.drawText ("Rotella: zoom   Trascina: scorri   Doppio clic: tutto", wave.reduced (8, 5), juce::Justification::bottomRight);

    if (data.beats() > 0)
    {
        const int div = viewLength * data.beats() <= 2.0 ? 4 : 1;
        for (int b = 0; b < data.beats() * div; ++b)
        {
            const int x = (int) (((double) b / (data.beats() * div) - viewStart) / viewLength * getWidth());
            if (x >= 0 && x < getWidth() - 30)
                g.drawText (juce::String (b / div + 1) + (b % div != 0 ? "." + juce::String (b % div + 1) : juce::String()),
                            axis.withX (x + 4).withWidth (40), juce::Justification::centredLeft);
        }
    }

    if (mouse.x < 0 || data.size() == 0)
        return;

    g.setColour (Theme::text.withAlpha (0.8f));
    g.drawVerticalLine (mouse.x, 0.0f, (float) axis.getY());

    const double pos = juce::jlimit (0.0, 1.0, viewStart + viewLength * mouse.x / getWidth());
    const auto i = (size_t) juce::jlimit (0, data.size() - 1, (int) (pos * data.size()));
    const auto db = [] (float v) { return juce::String (juce::Decibels::gainToDecibels (std::abs (v), -90.0f), 1) + " dB"; };
    drawTooltip (g, getLocalBounds(), mouse,
                 { "Kick " + db (data.kick[i]), "Basso " + db (data.bass[i]),
                   juce::String (pos * data.lengthMs(), 1) + " ms",
                   "Beat " + juce::String (1.0 + pos * data.beats(), 2) });
}

void ScopeView::setView (double start, double length)
{
    viewLength = juce::jlimit (0.002, 1.0, length);
    viewStart = juce::jlimit (0.0, 1.0 - viewLength, start);
    repaint();
}

void ScopeView::resetZoom()                              { setView (0.0, 1.0); }
void ScopeView::mouseMove (const juce::MouseEvent& e)    { mouse = e.getPosition(); repaint(); }
void ScopeView::mouseExit (const juce::MouseEvent&)      { mouse = { -1, -1 }; repaint(); }
void ScopeView::mouseDown (const juce::MouseEvent&)      { dragStart = viewStart; }
void ScopeView::mouseDoubleClick (const juce::MouseEvent&) { resetZoom(); }

void ScopeView::mouseDrag (const juce::MouseEvent& e)
{
    mouse = e.getPosition();
    setView (dragStart - viewLength * e.getDistanceFromDragStartX() / getWidth(), viewLength);
}

void ScopeView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double at = (double) e.x / getWidth(), anchor = viewStart + viewLength * at;
    const double length = juce::jlimit (0.002, 1.0, viewLength * std::pow (2.0, -2.0 * w.deltaY));
    setView (anchor - length * at, length);
}

//==============================================================================
void SpectrumView::paint (juce::Graphics& g)
{
    constexpr double lowHz = 20.0, highHz = 1000.0;
    constexpr float rangeDb = 48.0f;

    auto area = getLocalBounds();
    auto axis = area.removeFromBottom (18);
    const auto phaseStrip = area.removeFromBottom (12);
    area.removeFromBottom (3);
    g.setColour (Theme::panel);
    g.fillRect (area);
    g.fillRect (phaseStrip);

    const int w = area.getWidth();
    const auto freqAt = [&] (double x) { return lowHz * std::pow (highHz / lowHz, x / w); };
    const auto xAt = [&] (double f) { return (float) (w * std::log (f / lowHz) / std::log (highHz / lowHz)); };

    g.setFont (uiFont (12.0f));
    for (const int f : { 20, 30, 40, 50, 60, 80, 100, 150, 200, 300, 500, 1000 })
    {
        const auto x = (int) xAt (f);
        g.setColour (Theme::grid.withAlpha (0.6f));
        g.drawVerticalLine (x, (float) area.getY(), (float) area.getBottom());
        g.setColour (Theme::dimText);
        const auto label = f == 1000 ? juce::String ("1 kHz") : juce::String (f) + (f == 20 ? " Hz" : "");
        g.drawText (label, juce::Rectangle<int> (x - 25, axis.getY(), 50, axis.getHeight())
                               .constrainedWithin (axis), juce::Justification::centred);
    }

    // Quanto viene ruotata ogni frequenza del basso: arancio = avanti, azzurro = indietro.
    const auto degreesAt = [&] (double f) { return juce::radiansToDegrees (curve.at (f)); };
    for (int x = 0; x < w; ++x)
    {
        const auto d = (float) degreesAt (freqAt (x));
        g.setColour ((d > 0.0f ? Theme::kick : Theme::bass).withAlpha (juce::jmin (1.0f, std::abs (d) / 120.0f)));
        g.drawVerticalLine (x, (float) phaseStrip.getY(), (float) phaseStrip.getBottom());
    }
    g.setColour (Theme::dimText);
    g.setFont (uiFont (11.0f));
    g.drawText (curve.isFlat() ? "" : "correzione della fase", phaseStrip.reduced (6, 0), juce::Justification::centredRight);
    g.setFont (uiFont (12.0f));

    std::vector<SpectrumData::Point> points ((size_t) w);
    float loudest = -120.0f;
    for (int x = 0; x < w; ++x)
    {
        points[(size_t) x] = data.at (freqAt (x));
        loudest = juce::jmax (loudest, points[(size_t) x].kickDb, points[(size_t) x].bassDb, points[(size_t) x].sumDb);
    }

    // La scala segue il segnale a scatti di 6 dB, cosi' non balla.
    const float wantedTop = 6.0f * std::ceil ((loudest + 14.0f) / 6.0f);
    if (data.hasData() && std::abs (wantedTop - topDb) > 0.1f && (wantedTop > topDb || loudest < topDb - 22.0f))
        topDb = wantedTop;
    const float bottomDb = topDb - rangeDb;
    const auto yAt = [&] (float db)
    {
        return juce::jmap (juce::jlimit (bottomDb, topDb, db), bottomDb, topDb, (float) area.getBottom(), (float) area.getY());
    };

    for (float db = topDb - 12.0f; db > bottomDb; db -= 12.0f)
    {
        g.setColour (Theme::grid.withAlpha (0.6f));
        g.drawHorizontalLine ((int) yAt (db), 0.0f, (float) w);
        if (data.hasData())
        {
            g.setColour (Theme::dimText);
            g.drawText (juce::String ((int) db) + " dB", w - 60, (int) yAt (db) - 15, 56, 14, juce::Justification::centredRight);
        }
    }

    if (! data.hasData())
    {
        g.setColour (Theme::dimText);
        g.setFont (uiFont (15.0f));
        g.drawText ("Premi play in Ableton per vedere le frequenze", area, juce::Justification::centred);
        return;
    }

    // Zone di cancellazione: solo dove c'e' davvero segnale.
    struct Dip { int x; float db; };
    std::vector<Dip> dips;
    bool inside = false;
    for (int x = 0; x < w; ++x)
    {
        const auto& p = points[(size_t) x];
        const bool audible = p.expectedDb > loudest - 24.0f;
        if (audible && p.changeDb < -1.0f)
        {
            g.setColour (Theme::cancel.withAlpha (juce::jlimit (0.15f, 0.6f, -p.changeDb / 14.0f)));
            g.drawVerticalLine (x, (float) area.getY(), (float) area.getBottom());
            if (! inside)
                dips.push_back ({ x, p.changeDb });
            else if (p.changeDb < dips.back().db)
                dips.back() = { x, p.changeDb };
            inside = true;
        }
        else
        {
            inside = false;
        }
    }

    const auto drawCurve = [&] (auto member, juce::Colour c, float thickness)
    {
        juce::Path path;
        for (int x = 0; x < w; ++x)
        {
            const float y = yAt (points[(size_t) x].*member);
            if (x == 0) path.startNewSubPath (0.0f, y); else path.lineTo ((float) x, y);
        }
        g.setColour (c);
        g.strokePath (path, juce::PathStrokeType (thickness, juce::PathStrokeType::curved));
    };
    drawCurve (&SpectrumData::Point::kickDb, Theme::kick, 2.0f);
    drawCurve (&SpectrumData::Point::bassDb, Theme::bass, 2.0f);
    drawCurve (&SpectrumData::Point::sumDb, Theme::sum, 2.0f);

    // Le tre cancellazioni peggiori, con frequenza e dB persi.
    std::sort (dips.begin(), dips.end(), [] (auto& a, auto& b) { return a.db < b.db; });
    std::vector<juce::Rectangle<int>> used;
    for (size_t i = 0; i < dips.size() && used.size() < 3; ++i)
    {
        if (dips[i].db > -2.0f)
            break;
        const auto label = juce::String (juce::roundToInt (freqAt (dips[i].x))) + " Hz  " + juce::String (dips[i].db, 1) + " dB";
        g.setFont (uiFont (13.0f, true));
        auto box = juce::Rectangle<int> (dips[i].x - 62, area.getY() + 28, 124, 20).constrainedWithin (area);
        if (std::any_of (used.begin(), used.end(), [&] (auto& u) { return u.intersects (box); }))
            continue;
        used.push_back (box);
        g.setColour (juce::Colour (0xffa8282d));
        g.fillRoundedRectangle (box.toFloat(), 4.0f);
        g.setColour (juce::Colours::white);
        g.drawText (label, box, juce::Justification::centred);
    }

    // Legenda.
    int lx = 8;
    const auto legend = [&] (juce::Colour c, const juce::String& name)
    {
        g.setFont (uiFont (12.5f));
        const int tw = g.getCurrentFont().getStringWidth (name);
        g.setColour (Theme::panel.withAlpha (0.85f));
        g.fillRect (lx - 2, area.getY() + 5, tw + 24, 18);
        g.setColour (c);
        g.fillRect (lx, area.getY() + 12, 14, 4);
        g.setColour (Theme::text);
        g.drawText (name, lx + 19, area.getY() + 5, tw + 4, 18, juce::Justification::centredLeft);
        lx += tw + 36;
    };
    legend (Theme::kick, "Kick");
    legend (Theme::bass, "Basso");
    legend (Theme::sum, "Kick + basso insieme");
    legend (Theme::cancel, "Cancellazione");

    if (mouse.x >= 0 && mouse.x < w && mouse.y < area.getBottom())
    {
        const auto& p = points[(size_t) mouse.x];
        g.setColour (Theme::text.withAlpha (0.8f));
        g.drawVerticalLine (mouse.x, 0.0f, (float) area.getBottom());
        const auto change = std::abs (p.changeDb) < 0.5f ? juce::String ("Nessun effetto di fase")
                          : (p.changeDb < 0.0f ? juce::String ("Si cancellano: ") : juce::String ("Si rinforzano: +"))
                                + juce::String (p.changeDb, 1) + " dB";
        drawTooltip (g, area, mouse, { juce::String (freqAt (mouse.x), 1) + " Hz",
                                       "Kick " + juce::String (p.kickDb, 1) + " dB",
                                       "Basso " + juce::String (p.bassDb, 1) + " dB", change,
                                       "Fase del basso ruotata di " + juce::String (juce::roundToInt (degreesAt (freqAt (mouse.x)))) + utf8 ("°") });
    }
}
