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
    explicit ScopeView (ScopeData& d) : data (d) {}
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

private:
    bool lowOnly = true;
    void drawGrid (juce::Graphics&, juce::Rectangle<int>);
    void drawWave (juce::Graphics&, juce::Rectangle<int>, const std::vector<float>&, juce::Colour);
    void drawStrip (juce::Graphics&, juce::Rectangle<int>);

    ScopeData& data;
    int selected = kickTrack;
    double viewStart = 0.0, viewLength = 1.0, dragStart = 0.0; // frazioni della finestra
    juce::Point<int> mouse { -1, -1 };
};

// Spettro di kick, basso e somma: in rosso dove sommandosi si cancellano.
class SpectrumView : public juce::Component
{
public:
    explicit SpectrumView (SpectrumData& d) : data (d) {}
    void setCurve (const PhaseCurve& c) { curve = c; }
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent& e) override { mouse = e.getPosition(); repaint(); }
    void mouseExit (const juce::MouseEvent&) override   { mouse = { -1, -1 }; repaint(); }

private:
    SpectrumData& data;
    PhaseCurve curve;
    juce::Point<int> mouse { -1, -1 };
    float topDb = 0.0f;
};
