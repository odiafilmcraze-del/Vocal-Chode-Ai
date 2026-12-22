# VocalChord AI (Windows 64-bit VST3 — Mobox / Wine Optimized)

Vocal-to-Chord Progression & Counter-Melody VST3 plugin built with **JUCE 7.0.12** and **CMake**.

## Key Features
- **Vocal Drag & Drop + Tap Browse:** Supports WAV, MP3, FLAC, OGG, AIFF.
- **Pitch, Raga/Scale & BPM Detection:** YIN pitch tracking + normalized chroma matching across 14 Western scales & Indian ragas (Yaman, Bhairavi, Bhairav, Shivaranjani, Bhupali, Charukeshi, Kirwani, etc.).
- **Vocal-Aware Chord Progression:** 4 or 8 bars across 5 styles (*Auto Vocal-Fit, Emotional/Sad, Romantic/Bollywood, Uplifting/Pop, Sufi/Raga Drone*).
- **Counter-Melody & Human Touch:** Call-and-response fills in vocal gaps, micro-timing jitter, strum spread, and natural velocity curves.
- **Built-in Preview Synth + MIDI Drag & Export:** Drag directly from `DRAG MIDI TO FL` tile into FL Studio or click `EXPORT .MID` (Track 1 = Chords, Track 2 = Counter-Melody).

## Mobox / Wine Optimizations
- Pure 2D software renderer (no OpenGL dependency).
- Static MSVC runtime (`/MT`) to avoid missing `vcruntime140.dll` issues.
- Windows Media Foundation disabled (`JUCE_USE_WINDOWS_MEDIA_FORMAT=0`); pure C++ WAV/MP3/FLAC/OGG decoders enabled.

## GitHub Actions Cloud Build
1. Create a new repository on GitHub (e.g. `VocalChordAI`).
2. Extract this zip and upload the contents **inside** `VocalChordAI/` (including the hidden `.github/` folder) to the root of your repository.
3. Open the **Actions** tab and run **Build Windows VST3 (Mobox Friendly)** (it also runs automatically on push to `main` / `master`).
4. Download the `VocalChordAI-Windows-x64-Mobox-VST3` artifact zip.
5. Extract `VocalChord AI.vst3` into Mobox Wine's `C:\Program Files\Common Files\VST3\` folder.
6. In FL Studio: **Options -> Manage plugins -> Find installed plugins**, then load **VocalChord AI** in the Channel Rack.
