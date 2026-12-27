# VocalChord 1-3-5 Simple (v3 — Drag & Drop MIDI + Clean UI)

Ultra-lightweight C++17 / JUCE 7.0.12 VST3 plugin for FL Studio 20 with a **minimal, clutter-free `460 x 302` interface**, built-in **MIDI File Drag & Drop**, and 1-click **`.mid` Export**.

The full bar-by-bar Kurfaat-style analysis engine runs automatically under the hood:
- Diatonic `1-3-5` triad counting inside the locked `ROOT` + `SCALE`.
- Clean vocal analysis (YIN + harmonic confidence + stability streak + strong-beat weights).
- Automatic Same-Melody Copy (`COPY`) and Phrase-End Turnaround (`TURN`).
- Automatic Smart Gap Fill (`FILL`) for silent intro/middle/outro bars, resuming vocal analysis instantly when singing returns.
- Built-in warm piano synth preview + live MIDI output.

## Quick Workflow
1. Load `VocalChord 1-3-5` on your dry vocal track (after Auto-Tune, before Reverb).
2. Set `ROOT` & `SCALE` (or play ~2s and click `AUTO KEY`).
3. Play the song in FL Studio 20 from Bar 1 to end.
4. **Drag `DRAG MIDI TO FL STUDIO`** straight into FL Keys / Piano Roll / Channel Rack — OR click **`EXPORT .MID`** to save the `.mid` file.
5. Optional: left-click any bar chip (`1..8`) to cycle its Top-3 vocal-matched chords; right-click to pick any chord or clear.

## Build & Install (GitHub Actions -> FL Studio 20)
1. Upload these files to a public GitHub repository (create `.github/workflows/build.yml` via **Add file -> Create new file**).
2. Open **Actions** and wait for **Build VocalChord 1-3-5 Simple v3 VST3 (Windows)** to turn green.
3. Download **VocalChord-135-Simple-v3-VST3-Windows-x64** from **Artifacts** and extract.
4. Copy **`VocalChord 1-3-5.vst3`** to `C:\Program Files\Common Files\VST3\`.
5. In FL Studio 20: **Options -> Manage plugins -> Find installed plugins**.
