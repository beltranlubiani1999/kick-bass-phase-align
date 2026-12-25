# Kick/Bass Phase Align — guida compilazione e installazione

Plugin VST3 per allineare in fase una traccia (es. **basso**) rispetto a una
traccia di riferimento (es. **kick**), tramite:

- Delay fine (sub-sample) in millisecondi
- Inversione di polarità (180°)
- Rotazione di fase continua (filtro all-pass)
- **Auto-Align**: analisi automatica che calcola da sola il miglior delay
  tramite cross-correlazione tra le due tracce

Il plugin ha **due ingressi**: "Input" (la traccia da correggere) e
"Sidechain" (la traccia di riferimento). In Ableton questo si collega
tramite il routing sidechain del device.

---

## 1. Prerequisiti (Windows)

1. **Git** — https://git-scm.com/downloads
2. **CMake** (versione 3.22 o superiore) — https://cmake.org/download/
   - Durante l'installazione spunta "Add CMake to the system PATH"
3. **Visual Studio 2022 Community** (gratuito) — https://visualstudio.microsoft.com/
   - Nell'installer, seleziona il carico di lavoro **"Sviluppo di applicazioni desktop con C++"**

Non serve installare JUCE a mano: il progetto lo scarica da solo alla prima
compilazione (richiede connessione internet).

## 1-bis. Prerequisiti (macOS)

1. **Xcode** (dall'App Store) + Command Line Tools (`xcode-select --install`)
2. **CMake**: `brew install cmake`
3. **Git**: incluso con Xcode Command Line Tools

---

## 2. Compilazione

Apri un terminale nella cartella del progetto (quella con `CMakeLists.txt`) ed esegui:

### Windows (PowerPoint/CMD/PowerShell)

```
cmake -B build -G "Visual Studio 17 2022"
cmake --build build --config Release
```

La prima configurazione scaricherà JUCE (può richiedere qualche minuto).

### macOS

```
cmake -B build -G "Xcode"
cmake --build build --config Release
```

Se tutto va a buon fine, il file del plugin si troverà in:

- **Windows**: `build\KickBassPhaseAlign_artefacts\Release\VST3\Kick-Bass Phase Align.vst3`
- **macOS**: `build/KickBassPhaseAlign_artefacts/Release/VST3/Kick-Bass Phase Align.vst3`

---

## 3. Installazione in Ableton Live

Copia la cartella `.vst3` generata in:

- **Windows**: `C:\Program Files\Common Files\VST3\`
- **macOS**: `~/Library/Audio/Plug-Ins/VST3/` (o `/Library/Audio/Plug-Ins/VST3/` per tutti gli utenti)

Poi in Ableton:

1. `Preferenze` → `Librerie` (o `Plug-ins` a seconda della versione)
2. Assicurati che **"Usa cartella plugin VST3 di sistema"** sia attivo
3. Clicca **"Reindividua cartelle plugin"** / **"Rescan"**
4. Il plugin comparirà come **"Kick-Bass Phase Align"** nella categoria Plug-In/VST3

---

## 4. Come si usa (routing sidechain in Ableton)

1. Trascina **"Kick-Bass Phase Align"** sulla traccia del **basso** (la traccia
   che vuoi correggere).
2. Clicca sulla piccola icona "sidechain" in basso a sinistra nel device
   (l'icona con le due frecce, presente su molti plugin con secondo ingresso)
   per aprire il pannello di routing laterale.
3. Imposta **"Audio From"** sulla traccia del **kick** come sorgente sidechain.
4. Premi **"Auto-Align"** nell'interfaccia del plugin: suonando insieme
   kick e basso, il plugin calcola l'offset ottimale e imposta da solo lo
   slider Delay.
5. Regola a orecchio/visivamente con lo slider Delay, la Polarity e
   l'All-Pass se vuoi un fine-tuning ulteriore.

---

## 5. Problemi comuni

- **"JUCE download failed"**: controlla la connessione internet; se sei
  dietro un proxy aziendale potrebbe servire configurare Git per usarlo.
- **Il plugin non compare in Ableton**: verifica di aver copiato il file
  `.vst3` (che è in realtà una cartella) e non solo file interni; rifai la
  scansione plugin.
- **Non vedo il routing sidechain**: il bus "Sidechain" compare solo se il
  plugin è caricato come **audio effect** su una traccia audio/MIDI con
  instrument, non come effetto master.
