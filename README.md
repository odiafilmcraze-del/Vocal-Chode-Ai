# VocalChord AI v2 (Windows 64-bit Standalone EXE + VST3 — Mobox / Wine Optimized)

Vocal-to-Chord Progression & Chorus-Tracking Piano Melody engine built with **JUCE 7.0.12** and **CMake**.

## What's New in v2
- **Standalone `.exe` + VST3 Dual Build:** Run `VocalChord AI.exe` directly on the Mobox desktop (no Fruity Wrapper crashes in FL Studio 20!), or load `VocalChord AI.vst3` in FL Studio 21 / GameHub.
- **Romantic Piano + Chorus Mode:** Flowing broken piano arpeggios + right-hand lyrical melody that detects and follows your vocal's main chorus motif.
- **Basic Chords Only Mode:** Clean, warm sustained voice-led piano chords without extra melody.
- **Manual + Auto BPM & Key/Scale:** Auto-detects Key/Raga and BPM on vocal load, with manual Root Key, Scale, and BPM (50-200) controls that instantly regenerate and quantize all chords and melody.
- **Full Vocal Length Sync:** `Full Vocal`, `4 Bars`, `8 Bars`, `16 Bars`, and `32 Bars` options.
- **FL Studio MIDI Drag & Export Fix:** Generates fresh Format-1 `.mid` files (960 PPQ) with exact Tempo & Time Signature meta-events.

## GitHub Actions Cloud Build
1. Upload the contents **inside** `VocalChordAI/` (including `.github/workflows/build.yml`) to your GitHub repository.
2. Open the **Actions** tab and run **Build Windows Standalone & VST3 (Mobox Friendly)**.
3. Download the `VocalChordAI-Windows-x64-Standalone-VST3` artifact zip.
   - **For FL Studio 20 (Mobox):** Run `Standalone/VocalChord AI.exe` directly on the Mobox desktop, drop your vocal, generate chords/melody, and click `EXPORT .MID` (or drag into FL Studio 20).
   - **For FL Studio 21 (GameHub / Mobox):** Copy `VST3/VocalChord AI.vst3` into `C:\Program Files\Common Files\VST3\` and rescan plugins.
