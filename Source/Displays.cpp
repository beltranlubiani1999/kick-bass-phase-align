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
void ScopeView::columnRanges (int id, int width, float height, std::vector<float>& top, std::vector<float>& bottom) const
{
    const auto& wave = data.wave (id);
    const int n = (int) wave.size();
    const float mid = height * 0.5f, peak = data.peak (id);
    top.assign ((size_t) width, mid);
    bottom.assign ((size_t) width, mid);
    if (peak <= 1.0e-4f)
        return;

    // Ogni traccia riempie il riquadro, per confrontare le forme: il livello vero e' nella lista.
    const float scale = height * 0.46f / peak;
    const double first = viewStart * n, perPixel = viewLength * n / width;
    const auto interpolated = [&] (double pos)
    {
        const double p = juce::jlimit (0.0, n - 1.001, pos);
        const auto i = (size_t) p;
        return wave[i] + (float) (p - (double) i) * (wave[i + 1] - wave[i]);
    };

    for (int x = 0; x < width; ++x)
    {
        const double a = first + x * perPixel, b = a + perPixel;
        float lo = 0.0f, hi = 0.0f;
        const auto include = [&] (float low, float high) { lo = juce::jmin (lo, low); hi = juce::jmax (hi, high); };

        if (perPixel < 2.0)
        {
            const float v = interpolated ((a + b) * 0.5);
            include (v, v);
        }
        else if (perPixel < ScopeData::blockSize)
        {
            for (int i = juce::jlimit (0, n - 1, (int) a); i <= juce::jlimit (0, n - 1, (int) b); ++i)
                include (wave[(size_t) i], wave[(size_t) i]);
        }
        else
        {
            const int last = juce::jlimit (0, n - 1, (int) b - 1) / ScopeData::blockSize;
            for (int k = juce::jlimit (0, n - 1, (int) a) / ScopeData::blockSize; k <= last; ++k)
                include (data.blocks[(size_t) k].lo[id], data.blocks[(size_t) k].hi[id]);
        }
        top[(size_t) x] = mid - hi * scale;
        bottom[(size_t) x] = mid - lo * scale;
    }
}

void ScopeView::drawWaves (juce::Graphics& g, juce::Rectangle<int> area)
{
    const float pixels = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int w = juce::roundToInt ((float) area.getWidth() * pixels), h = juce::roundToInt ((float) area.getHeight() * pixels);
    if (w <= 0 || h <= 0)
        return;
    if (canvas.getWidth() != w || canvas.getHeight() != h)
        canvas = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType());

    // Dal fondo verso l'alto: quella scelta per ultima.
    struct Layer { const float* top; const float* bottom; float r, g, b, alpha; };
    std::array<Layer, numTracks> layers;
    size_t count = 0;
    const int first = lowOnly ? ScopeData::kickLowWave : ScopeData::kickWave; // stesso ordine di TrackId
    const auto add = [&] (int t, juce::Colour c, float alpha)
    {
        columnRanges (first + t, w, (float) h, tops[t], bottoms[t]);
        layers[count++] = { tops[t].data(), bottoms[t].data(), (float) c.getRed(), (float) c.getGreen(), (float) c.getBlue(), alpha };
    };
    for (const int t : { sumTrack, bassTrack, kickTrack })
        if (t != selected)
            add (t, trackColour (t), t == sumTrack ? 0.13f : 0.36f);
    add (selected, Theme::selected, 0.78f);

    // Colore di fondo di ogni colonna: pannello o riga della griglia.
    std::vector<juce::Colour> base ((size_t) w, Theme::panel);
    for (int b = 0; b <= data.beats() * 4 && data.beats() > 0; ++b)
    {
        const int x = (int) (((double) b / (data.beats() * 4) - viewStart) / viewLength * w);
        if (x >= 0 && x < w)
            base[(size_t) x] = Theme::panel.interpolatedWith (Theme::grid, b % 4 == 0 ? 1.0f : 0.35f);
    }
    std::vector<float> red ((size_t) w), green ((size_t) w), blue ((size_t) w);

    juce::Image::BitmapData bitmap (canvas, juce::Image::BitmapData::writeOnly);
    for (int y = 0; y < h; ++y)
    {
        for (size_t x = 0; x < (size_t) w; ++x)
        {
            red[x] = base[x].getRed();
            green[x] = base[x].getGreen();
            blue[x] = base[x].getBlue();
        }
        const float row = (float) y;
        for (size_t l = 0; l < count; ++l)
        {
            const Layer layer = layers[l];
            for (size_t x = 0; x < (size_t) w; ++x)
            {
                // Quanta parte del pixel e' coperta: bordi morbidi.
                const float from = juce::jmax (row, layer.top[x]), to = juce::jmin (row + 1.0f, layer.bottom[x]);
                const float a = juce::jmax (0.0f, to - from) * layer.alpha;
                red[x]   += a * (layer.r - red[x]);
                green[x] += a * (layer.g - green[x]);
                blue[x]  += a * (layer.b - blue[x]);
            }
        }
        auto* line = reinterpret_cast<juce::PixelARGB*> (bitmap.getLinePointer (y));
        for (int x = 0; x < w; ++x)
            line[x].setARGB (255, (juce::uint8) red[(size_t) x], (juce::uint8) green[(size_t) x], (juce::uint8) blue[(size_t) x]);
    }
    g.setOpacity (1.0f);
    g.drawImage (canvas, area.toFloat());
}

void ScopeView::drawStrip (juce::Graphics& g, juce::Rectangle<int> area)
{
    g.setColour (Theme::panel);
    g.fillRect (area);

    const int n = data.size();
    if (n == 0)
        return;

    if (data.peak (ScopeData::kickLowWave) < 1.0e-4f || data.peak (ScopeData::bassLowWave) < 1.0e-4f)
        return;

    // Un blocco deve contenere almeno un ciclo dei bassi: 25 ms = 40 Hz.
    const double msPerPixel = data.lengthMs() * viewLength / area.getWidth();
    const int step = 4;
    const int half = (int) (juce::jmax (25.0, step * msPerPixel) * 0.5 / data.lengthMs() * n);

    for (int x = 0; x < area.getWidth(); x += step)
    {
        const int centre = (int) ((viewStart + viewLength * (x + step * 0.5) / area.getWidth()) * n);
        double kb = 0.0, kk = 0.0, bb = 0.0;
        const int last = juce::jmin (n - 1, centre + half) / ScopeData::blockSize;
        for (int b = juce::jmax (0, centre - half) / ScopeData::blockSize; b <= last; ++b)
        {
            const auto& block = data.blocks[(size_t) b];
            kb += block.kb;  kk += block.kk;  bb += block.bb;
        }
        if (kk + bb < 1.0e-8)
            continue;

        const auto c = (float) (2.0 * kb / (kk + bb)); // -1 cancella, +1 rinforza
        g.setColour ((c < 0.0f ? Theme::cancel : Theme::reinforce).withAlpha (juce::jmin (1.0f, std::abs (c) * 1.3f)));
        g.fillRect (area.getX() + x, area.getY(), step, area.getHeight());
    }
}

void ScopeView::paint (juce::Graphics& g)
{
    g.fillAll (Theme::background);
    auto wave = getLocalBounds();
    const auto axis = wave.removeFromBottom (18);
    const auto strip = wave.removeFromBottom (18);
    wave.removeFromBottom (3);

    {
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (wave);
        drawWaves (g, wave);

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

    if (picked >= 0.0)
    {
        const auto x = (float) ((picked - viewStart) / viewLength * getWidth());
        g.setColour (juce::Colours::white);
        g.drawRect (juce::Rectangle<float> (x - 5.0f, (float) strip.getY() - 1.0f, 10.0f, (float) strip.getHeight() + 2.0f), 2.0f);
        g.drawVerticalLine ((int) x, 0.0f, (float) wave.getBottom());
    }

    if (stripArea().contains (mouse) && data.size() > 0)
    {
        drawTooltip (g, getLocalBounds(), mouse.translated (0, -50),
                     { "Rosso = si cancellano", "Clic: mostra la frequenza sotto" });
        return;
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
    viewLength = targetLength = juce::jlimit (0.002, 1.0, length);
    viewStart = targetStart = juce::jlimit (0.0, 1.0 - viewLength, start);
    repaint();
}

void ScopeView::advance()
{
    const auto glide = [] (double& value, double target, double snap)
    {
        value = std::abs (target - value) < snap ? target : value + 0.35 * (target - value);
    };
    glide (viewLength, targetLength, targetLength * 0.002);
    glide (viewStart, targetStart, targetLength * 0.002);
}

void ScopeView::resetZoom()                              { targetStart = 0.0; targetLength = 1.0; }
void ScopeView::mouseMove (const juce::MouseEvent& e)
{
    mouse = e.getPosition();
    setMouseCursor (stripArea().contains (mouse) ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    repaint();
}

void ScopeView::mouseUp (const juce::MouseEvent& e)
{
    if (onPick && ! e.mouseWasDraggedSinceMouseDown() && stripArea().contains (e.getPosition()))
        onPick (juce::jlimit (0.0, 1.0, viewStart + viewLength * e.x / getWidth()));
}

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
    // Si parte dalla destinazione, non da dove e' arrivata l'animazione: piu' scatti di rotella si sommano.
    const double at = (double) e.x / getWidth(), anchor = targetStart + targetLength * at;
    targetLength = juce::jlimit (0.002, 1.0, targetLength * std::pow (2.0, -2.0 * w.deltaY));
    targetStart = juce::jlimit (0.0, 1.0 - targetLength, anchor - targetLength * at);
}

//==============================================================================
static constexpr double lowHz = 20.0, highHz = 1000.0;

double SpectrumView::frequencyAt (double x) const { return lowHz * std::pow (highHz / lowHz, x / getWidth()); }
float SpectrumView::positionOf (double hz) const  { return (float) (getWidth() * std::log (hz / lowHz) / std::log (highHz / lowHz)); }

void SpectrumView::showMoment (const SpectrumData* m, const juce::String& text, double hz)
{
    moment = m;
    caption = text;
    pinnedHz = hz;
    snap = true;
    repaint();
}

void SpectrumView::advance()
{
    const auto w = (size_t) juce::jmax (0, getWidth());
    const bool jump = snap || points.size() != w;
    points.resize (w);
    for (size_t x = 0; x < w; ++x)
    {
        const auto target = shown().at (frequencyAt ((double) x));
        auto& p = points[x];
        if (jump)
        {
            p = target;
            continue;
        }
        const auto glide = [] (float& v, float t) { v += 0.3f * (t - v); };
        glide (p.kickDb, target.kickDb);
        glide (p.bassDb, target.bassDb);
        glide (p.sumDb, target.sumDb);
        glide (p.expectedDb, target.expectedDb);
        glide (p.changeDb, target.changeDb);
    }
    snap = ! shown().hasData();
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    // Cerca la cancellazione piu' forte vicino al clic.
    float worst = -1.0f, loudest = -120.0f;
    double hz = 0.0;
    for (int x = 0; x < getWidth(); ++x)
        loudest = juce::jmax (loudest, shown().at (frequencyAt (x)).expectedDb);
    for (int x = e.x - 8; x <= e.x + 8; ++x)
    {
        const auto p = shown().at (frequencyAt (x));
        if (p.expectedDb > loudest - 24.0f && p.changeDb < worst)
        {
            worst = p.changeDb;
            hz = frequencyAt (x);
        }
    }

    pinnedHz = hz;
    if (hz <= 0.0 && moment != nullptr && onBackToLive)
        onBackToLive();
    repaint();
}

void SpectrumView::paint (juce::Graphics& g)
{
    constexpr float rangeDb = 48.0f;
    const auto& source = shown();

    g.fillAll (Theme::background);
    auto area = getLocalBounds();
    auto axis = area.removeFromBottom (18);
    const auto phaseStrip = area.removeFromBottom (12);
    area.removeFromBottom (3);
    g.setColour (Theme::panel);
    g.fillRect (area);
    g.fillRect (phaseStrip);

    const int w = area.getWidth();
    const auto freqAt = [this] (double x) { return frequencyAt (x); };
    const auto xAt = [this] (double f) { return positionOf (f); };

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

    if (snap || (int) points.size() != w)
        advance();

    float loudest = -120.0f;
    for (int x = 0; x < w; ++x)
    {
        loudest = juce::jmax (loudest, points[(size_t) x].kickDb, points[(size_t) x].bassDb, points[(size_t) x].sumDb);
    }

    // La scala segue il segnale a scatti di 6 dB, cosi' non balla.
    const float wantedTop = 6.0f * std::ceil ((loudest + 14.0f) / 6.0f);
    if (source.hasData() && std::abs (wantedTop - topDb) > 0.1f && (wantedTop > topDb || loudest < topDb - 22.0f))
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
        if (source.hasData())
        {
            g.setColour (Theme::dimText);
            g.drawText (juce::String ((int) db) + " dB", w - 60, (int) yAt (db) - 15, 56, 14, juce::Justification::centredRight);
        }
    }

    if (! source.hasData())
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
        path.preallocateSpace (w * 2);
        for (int x = 0; x < w; x += 2)
        {
            const float y = yAt (points[(size_t) x].*member);
            if (x == 0) path.startNewSubPath (0.0f, y); else path.lineTo ((float) x, y);
        }
        g.setColour (c);
        g.strokePath (path, juce::PathStrokeType (thickness));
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
        if (pinnedHz > 0.0) // gia' scritta grande sulla frequenza scelta
            break;
        used.push_back (box);
        g.setColour (juce::Colour (0xffa8282d));
        g.fillRoundedRectangle (box.toFloat(), 4.0f);
        g.setColour (juce::Colours::white);
        g.drawText (label, box, juce::Justification::centred);
    }

    // Frequenza scelta con un clic.
    if (pinnedHz > 0.0)
    {
        const auto p = source.at (pinnedHz);
        const float x = xAt (pinnedHz);
        g.setColour (Theme::cancel);
        g.fillRect (x - 1.5f, (float) area.getY(), 3.0f, (float) area.getHeight());
        g.setColour (juce::Colours::white);
        for (const float db : { p.kickDb, p.bassDb, p.sumDb })
            g.drawEllipse (x - 4.0f, yAt (db) - 4.0f, 8.0f, 8.0f, 2.0f);

        const juce::String title = juce::String (juce::roundToInt (pinnedHz)) + " Hz";
        const juce::String detail = p.changeDb < -0.5f ? "si perdono " + juce::String (-p.changeDb, 1) + " dB" : juce::String ("ora non si cancella");
        auto box = juce::Rectangle<int> ((int) x + 10, area.getY() + 50, 150, 46);
        if (box.getRight() > area.getRight())
            box.setX ((int) x - 160);
        g.setColour (juce::Colour (0xffa8282d));
        g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (juce::Colours::white);
        g.setFont (uiFont (20.0f, true));
        g.drawText (title, box.removeFromTop (27), juce::Justification::centredBottom);
        g.setFont (uiFont (13.0f));
        g.drawText (detail, box, juce::Justification::centred);
    }

    if (moment != nullptr)
    {
        g.setFont (uiFont (13.0f, true));
        const auto bar = area.withTrimmedTop (26).removeFromTop (20);
        g.setColour (Theme::panel.withAlpha (0.85f));
        g.fillRect (bar);
        g.setColour (Theme::text);
        g.drawText (caption, bar.reduced (8, 0), juce::Justification::centredLeft);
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
