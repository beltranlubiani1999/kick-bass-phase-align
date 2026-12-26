#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "VoiceEngine.h"

// Elenco delle voci e delle manopole di ciascuna.
// Ogni voce ha i propri parametri: cosi' le regolazioni di una non toccano le altre.
namespace Voices
{
    enum Knob { pitch, timbre, intonation, breath, rough, tremor, bright, body,
                metal, ringMix, ringHz, digital, chorus, grit, depth, echo, numKnobs };

    struct KnobInfo { const char* id; const char* name; const char* unit; float min, max, step; };

    inline const std::array<KnobInfo, numKnobs>& knobs()
    {
        static const std::array<KnobInfo, numKnobs> k {{
            { "pitch",   "Pitch",          "st", -24, 24,  0.1f },
            { "timbre",  "Timbro",         "",   -12, 12,  0.1f },
            { "inton",   "Intonazione",    "%",    0, 200, 1 },
            { "breath",  "Soffio",         "%",    0, 100, 1 },
            { "rough",   "Ruvidità",       "%",    0, 100, 1 },
            { "tremor",  "Tremolio",       "%",    0, 100, 1 },
            { "bright",  "Brillantezza",   "%", -100, 100, 1 },
            { "body",    "Corpo",          "%", -100, 100, 1 },
            { "metal",   "Metallo",        "%",    0, 100, 1 },
            { "ring",    "Modulazione",    "%",    0, 100, 1 },
            { "ringhz",  "Frequenza",      "Hz",  10, 800, 1 },
            { "digital", "Digitale",       "%",    0, 100, 1 },
            { "chorus",  "Coro",           "%",    0, 100, 1 },
            { "grit",    "Grinta",         "%",    0, 100, 1 },
            { "depth",   "Profondità",     "%",    0, 100, 1 },
            { "echo",    "Eco dub",        "%",    0, 100, 1 },
        }};
        return k;
    }

    struct Source { float semis, formant; };

    struct Voice
    {
        const char* id; const char* name; const char* group;
        bool robot;
        Source fromMan, fromWoman;            // spostamento secondo chi parla
        float formantLow, formantHigh;
        float robotHz; bool stepped;
        std::array<float, numKnobs> defaults;
    };

    inline const std::array<Voice, 11>& all()
    {
        //                                                                          pit tim int  sof ruv tre bri  cor met mod  freq dig cor
        static const std::array<Voice, 11> v {{
            { "girl",   "Bambina",         "VOCI FEMMINILI", false, { 13, 1.36f }, {   6, 1.20f }, 1.03f, 0.96f, 0, false, { 0, 0, 115,  8,  0,  0,  10, -25, 0, 0, 60, 0, 0 } },
            { "woman",  "Donna",           "VOCI FEMMINILI", false, { 10, 1.17f }, {  -2, 0.94f }, 1.02f, 0.98f, 0, false, { 0, 0, 110, 10,  0,  0,   5,   0, 0, 0, 60, 0, 0 } },
            { "granny", "Donna anziana",   "VOCI FEMMINILI", false, {  7, 1.11f }, {  -4, 0.93f }, 1.00f, 0.92f, 0, false, { 0, 0,  90, 26, 24, 34, -12, -20, 0, 0, 60, 0, 0 } },
            { "boy",    "Bambino",         "VOCI MASCHILI",  false, { 11, 1.28f }, {   3, 1.13f }, 1.00f, 0.98f, 0, false, { 0, 0, 115,  4,  6,  0,   5, -10, 0, 0, 60, 0, 0 } },
            { "man",    "Uomo",            "VOCI MASCHILI",  false, { -3, 0.91f }, { -10, 0.84f }, 1.00f, 1.00f, 0, false, { 0, 0, 100,  0,  0,  0,   0,  15, 0, 0, 60, 0, 0 } },
            { "grandpa","Uomo anziano",    "VOCI MASCHILI",  false, {  2, 0.95f }, {  -7, 0.86f }, 0.98f, 0.92f, 0, false, { 0, 0,  85, 22, 32, 30, -15, -10, 0, 0, 60, 0, 0 } },
            { "robot",  "Robot classico",  "ROBOT",          true,  {  0, 1.00f }, {   0, 0.88f }, 1.00f, 1.00f, 110, false, { 0, 0,  0,  0,  0,  0,  10,   0, 25,  0,  60,  0,  0 } },
            { "metal",  "Robot metallico", "ROBOT",          true,  {  0, 0.88f }, {   0, 0.78f }, 1.00f, 1.05f,  82, false, { 0, 0,  0,  0,  0,  0,  15,  10, 50, 14, 120, 10,  0 } },
            { "android","Androide",        "ROBOT",          true,  {  0, 1.10f }, {   0, 0.96f }, 1.00f, 1.00f, 175, true,  { 0, 0, 60,  0,  0,  0,  15,   0, 12,  0,  40, 10, 45 } },
            // Le voci nuove vanno in fondo: i progetti gia' salvati ricordano il numero.
            { "own",    "La mia voce",     "SENZA CAMBIO",   false, {  0, 1.00f }, {   0, 1.00f }, 1.00f, 1.00f, 0, false, { 0, 0, 100,  0,  0,  0,   0,   0, 0, 0, 60, 0, 0 } },
            { "dub",    "Dancehall",       "STILE",          false, { -1, 1.00f }, {  -8, 0.90f }, 1.00f, 1.00f, 0, false, { 0, 0, 115,  0,  0,  0,  15,   0, 0, 0, 60, 0, 0, 55, 50, 30 } },
        }};
        return v;
    }

    inline std::vector<int> knobsFor (const Voice& v)
    {
        if (v.defaults[depth] > 0) return { pitch, timbre, intonation, grit, depth, echo, breath, bright };
        if (v.robot) return { pitch, timbre, intonation, bright, metal, ringMix, ringHz, digital, chorus };
        return { pitch, timbre, intonation, breath, rough, tremor, bright, body };
    }

    inline juce::String paramId (const Voice& v, int knob) { return juce::String (v.id) + "_" + knobs()[(size_t) knob].id; }

    inline juce::StringArray notes()  { return { "Do", "Do#", "Re", "Re#", "Mi", "Fa", "Fa#", "Sol", "Sol#", "La", "La#", "Si" }; }
    inline juce::StringArray scales() { return { "Maggiore", "Minore", "Minore armonica", "Pentatonica magg.", "Pentatonica min.", "Cromatica" }; }

    inline int scaleMask (int scale, int root)
    {
        static const std::vector<std::vector<int>> steps {
            { 0, 2, 4, 5, 7, 9, 11 }, { 0, 2, 3, 5, 7, 8, 10 }, { 0, 2, 3, 5, 7, 8, 11 },
            { 0, 2, 4, 7, 9 }, { 0, 3, 5, 7, 10 }, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 } };
        int m = 0;
        for (int s : steps[(size_t) juce::jlimit (0, 5, scale)]) m |= 1 << ((s + root) % 12);
        return m;
    }
}
