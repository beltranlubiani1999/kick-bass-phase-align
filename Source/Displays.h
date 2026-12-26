#pragma once

#include "Analysis.h"

namespace Theme
{
    const juce::Colour background { 0xff1c1e21 }, panel { 0xff26282c }, grid { 0xff3a3d43 },
                       text { 0xffe8e9eb }, dimText { 0xffa0a4ab },
                       kick { 0xffc98500 }, bass { 0xff3987e5 }, sum { 0xffe8e9eb },
                       cancel { 0xffe5484d }, reinforce { 0xff7d838d },
                       selected { 0xff35c46a };
}

enum TrackId { kickTrack, bassTrack, sumTrack, numTracks };

inline juce::Colour trackColour (int track)
{
    return track == kickTrack ? Theme::kick : track == bassTrack ? Theme::bass : Theme::sum;
}

// Lista delle tracce: un clic sceglie quella in primo piano nel visualizzatore.
class TrackList : public juce::Component
{
public:
    struct Row { juce::String name, detail; };
    static constexpr int rowHeight = 46;

    void setRow (int track, const Row&);
    int getSelected() const { return selected; }
    void setSelected (int track) { selected = juce::jlimit (0, numTracks - 1, track); repaint(); }
    std::function<void()> onChange;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    Row rows[numTracks];
    int selected = kickTrack;
};

// Tutte le tracce sovrapposte: quella scelta verde e davanti, le altre tenui dietro.
// Sotto, la striscia di fase. Rotella = zoom, trascina = scorri, doppio clic = vista intera.
class ScopeView : public juce::Component
{
public:
    explicit ScopeView (ScopeData& d) : data (d) { setOpaque (true); }
    void advance(); // un passo dell'animazione di zoom
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void resetZoom();
    void setView (double start, double length);
    void setSelected (int track) { selected = track; repaint(); }
    void setLowOnly (bool on) { lowOnly = on; repaint(); }
    void mouseUp (const juce::MouseEvent&) override;

    // Clic sulla striscia di fase: posizione 0..1 nella finestra.
    std::function<void (double)> onPick;
    void setPicked (double position) { picked = position; repaint(); } // < 0 = nessuno

private:
    bool lowOnly = true;
    // Griglia e onde si disegnano direttamente nei pixel: molto piu' veloce che con
    // migliaia di rettangoli, e nitido anche con lo zoom di Windows.
    void drawWaves (juce::Graphics&, juce::Rectangle<int>);
    void columnRanges (int wave, int width, float height, std::vector<float>& top, std::vector<float>& bottom) const;
    juce::Image canvas;
    std::vector<float> tops[numTracks], bottoms[numTracks];
    void drawStrip (juce::Graphics&, juce::Rectangle<int>);

    ScopeData& data;
    int selected = kickTrack;
    double picked = -1.0;
    juce::Rectangle<int> stripArea() const { return getLocalBounds().withTrimmedBottom (18).removeFromBottom (18); }
    double targetStart = 0.0, targetLength = 1.0;
    double viewStart = 0.0, viewLength = 1.0, dragStart = 0.0; // frazioni della finestra
    juce::Point<int> mouse { -1, -1 };
};

// Spettro di kick, basso e somma: in rosso dove sommandosi si cancellano.
class SpectrumView : public juce::Component
{
public:
    explicit SpectrumView (SpectrumData& d) : data (d) { setOpaque (true); }
    void advance(); // le curve scivolano verso i valori nuovi
    void setCurve (const PhaseCurve& c) { curve = c; }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent& e) override { mouse = e.getPosition(); repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { mouse = { -1, -1 }; repaint(); }
    void mouseDown (const juce::MouseEvent&) override;

    // Mostra un momento fermo al posto della media dal vivo, con la frequenza evidenziata.
    void showMoment (const SpectrumData*, const juce::String& caption, double hz);
    std::function<void()> onBackToLive;

private:
    const SpectrumData& shown() const { return moment != nullptr ? *moment : data; }
    double frequencyAt (double x) const;
    float positionOf (double hz) const;

    const SpectrumData* moment = nullptr;
    juce::String caption;
    double pinnedHz = 0.0;
    std::vector<SpectrumData::Point> points; // una per pixel
    bool snap = true;

    SpectrumData& data;
    PhaseCurve curve;
    juce::Point<int> mouse { -1, -1 };
    float topDb = 0.0f;
};
