# Kick/Bass Phase Align — guida compilazione e installazione

Plugin VST3 per mettere in fase il **basso** rispetto al **kick**.

- **Lista tracce** a sinistra: kick, basso e i due insieme. Quella scelta
  diventa verde e passa davanti nel visualizzatore, le altre restano dietro.
- **Forme d'onda** a tempo con il brano (1, 2, 4 o 8 beat). Rotella = zoom,
  trascina = scorri, doppio clic = vista intera. La striscia sotto e' rossa nei
  momenti in cui i bassi si cancellano.
- **Frequenze**: spettro di kick, basso e somma. In rosso, con Hz e dB persi, i
  punti in cui si cancellano.
- **Clic sul rosso**: un clic sulla striscia sotto le onde ferma lo spettro su quel
  momento e segna la frequenza che si cancella. Un clic su una colonna rossa dello
  spettro tiene fissi Hz e dB. Un clic fuori dal rosso torna dal vivo.
- **AUTOMATICO**: mentre suona il kick, la parte grave del basso (sotto i 90 Hz
  circa) segue istante per istante l'onda del kick. Funziona anche se il basso
  riparte con una fase diversa a ogni nota, a finestra chiusa e nell'export.
  *Quanto il basso segue il kick* decide di quanti Hz la nota del basso si puo'
  spostare durante il colpo (100% = 40 Hz).
- **Mostra solo i bassi**: disegna le onde sotto i 120 Hz, dove conta la fase.
- **Correggi fase per frequenza** (per "Allinea una volta"): oltre a spostare il basso, ne
  ruota la fase in modo diverso a ogni frequenza fra 25 e 260 Hz, perche' l'onda
  segua quella del kick. I volumi e gli acuti non cambiano.
- **Allinea una volta**: fa la stessa analisi una volta e scrive il risultato nei
  comandi manuali.

La latenza dichiarata e' di circa 75 ms: serve a poter anticipare il
basso e a correggere la fase delle note gravi.
Ableton la compensa da solo sulle altre tracce.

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
4. Fai partire il brano e accendi **AUTOMATICO**, oppure premi
   **Allinea una volta**.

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
