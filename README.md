# AI-Audio-DSP (VST3 / AU / Standalone)

Plugin audio de pré-mastering en **C++20 / JUCE 8**, conçu pour raffiner la musique générée par IA (Suno, Udio, etc.) en temps réel dans un DAW, sans bruit d'intermodulation ni écrasement de dynamique.

## Chaîne de traitement DSP (interne 64-bit)

1. **Infrasonic High-Pass Filter** — Butterworth 4e ordre (24 dB/oct, 10–60 Hz, défaut 20 Hz).
2. **Bark-Band Adaptive Spectral Attenuator** — STFT temps réel (FFT 2048, 75 % overlap) avec enveloppe critique de Bark, protection des transitoires par flux spectral, platitude spectrale, lissage fréquentiel 3-bins (zéro *musical noise*) et mode d'écoute **Delta / Residual**.
3. **Bipolar Mid-Band Processor** — `< 0` : chaleur harmonique limitée en bande (< 5,5 kHz) ; `> 0` : atténuation dynamique des résonances haut-médium (~2,9 kHz).
4. **LF Push-Pull Harmonic Enhancer & Sub Mono-Maker** — Mono-maker Linkwitz-Riley < 100 Hz + branche grave push-pull équilibrée en oversampling 4x/8x (annule les harmoniques paires, renforce la 3e harmonique propre dans 40–420 Hz).
5. **Asymmetric Triode Stage & Mid/Side Phase Stabilizer** — 4 modèles de triodes (`300B`, `12AU7`, `12AX7`, `6SN7`) avec pré-filtre anti-IMD (< 4,2 kHz), mémoire d'enveloppe (*sag*), réinjection résiduelle sur le Dry natif, et stabilisateur Mid/Side > 2,4 kHz préservant strictement la somme mono.
6. **K-Weighted Loudness Auto-Gain & Auto-Calibrate** — Comparaison A/B à volume égal (ITU-R BS.1770) et mode **Auto Calibrate (Learn)** sur 4 secondes de lecture.

---

## Compilation automatique sans rien installer (GitHub Actions)

1. Crée un dépôt GitHub (public ou privé) et pousse le contenu de ce dossier sur la branche `main`.
2. Ouvre l'onglet **Actions** de ton dépôt GitHub.
3. Le workflow **Build AI-Audio-DSP (VST3 / AU)** compile automatiquement :
   - **Windows x64** : `AI-Audio-DSP.vst3` + `AI-Audio-DSP.exe` (Standalone)
   - **macOS Universal (Apple Silicon + Intel)** : `AI-Audio-DSP.vst3`, `AI-Audio-DSP.component` (AU) + `AI-Audio-DSP.app`
4. Télécharge les binaires prêts à l'emploi dans la section **Artifacts** en bas de la page du run.

---

## Compilation locale (optionnel)

**Prérequis :** CMake >= 3.22, Git, et un compilateur C++20 (Visual Studio 2022 sur Windows ou Xcode Command Line Tools sur macOS). JUCE 8.0.4 est téléchargé automatiquement par CMake (`FetchContent`).

### Windows (PowerShell)
```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```
Le plugin compilé se trouve dans `build/AI-Audio-DSP_artefacts/Release/VST3/AI-Audio-DSP.vst3`.

### macOS (Terminal)
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
```
Les plugins compilés se trouvent dans `build/AI-Audio-DSP_artefacts/Release/VST3/` et `.../AU/`.
