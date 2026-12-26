# Altra Voce

Plugin VST3 che cambia la voce di una registrazione (o dal vivo) lasciando
uguali parole, ritmo e tempi.

- **Voci**: bambina, donna, donna anziana, bambino, uomo, uomo anziano, robot
  classico, robot metallico, androide, la mia voce, dancehall. Ogni voce ha le proprie manopole e le ricorda.
- **Pitch** cambia la nota, **Timbro** cambia il corpo della voce: sono indipendenti.
- **Tonalità**: porta la voce sulle note della scala scelta.
- **Parlato / Canto**: in Canto le note restano quelle cantate, a meno di ottave.
- **Radio**: effetto ricetrasmittente su qualsiasi voce (`Source/RadioFx.cpp`).
- **Dancehall**: voce originale profonda e graffiata, con eco a tempo.
- **Tempo reale**: ritardo di 24 ms invece di 105 ms, con un po' meno precisione.

Il motore (`Source/VoiceEngine.cpp`) e' un PSOLA: insegue la nota, taglia un pezzo
di suono attorno a ogni ciclo, ne sposta le formanti con una FFT e lo rimette allo
stesso istante. Le voci sono in `Source/Voices.h`.

## Compilazione

GitHub Actions compila la versione Windows a ogni push su questo ramo e mette lo
zip nel ramo `build-output-altra-voce`. A mano:

    cmake -B build -A x64
    cmake --build build --config Release

Prove (Linux): `cmake -B build -G Ninja -DALTRAVOCE_BUILD_TESTS=ON`, poi
`AltraVoceTests check`, `render` e `shot` (vedi `Tests/Main.cpp`).

I caratteri Chakra Petch sono sotto licenza OFL (`Fonts/OFL.txt`).
