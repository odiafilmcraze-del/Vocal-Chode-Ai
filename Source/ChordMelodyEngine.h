#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <vector>
#include "VocalAnalyzer.h"

namespace VocalAI
{

inline constexpr std::array<const char*, 5> kStyleNames = {
    "Auto Vocal-Fit",
    "Emotional / Sad",
    "Romantic / Bollywood",
    "Uplifting / Pop",
    "Sufi / Raga Drone"
};

struct GeneratedNote
{
    double startBeats = 0.0;
    double durationBeats = 1.0;
    int midiNote = 60;
    int velocity = 90;
    int channel = 1; // 1 = Chords, 2 = Counter-Melody
};

struct BarChordInfo
{
    int barIndex = 0;
    int degreeIndex = 0;
    int chordRootPc = 0;
    juce::String chordName;
    juce::String swaraLabel;
    std::array<int, 4> midiNotes{};
    int noteCount = 3;
};

struct GeneratedArrangement
{
    double bpm = 120.0;
    int numBars = 4;
    int rootPc = 0;
    int scaleIndex = 0;
    std::vector<BarChordInfo> chords;
    std::vector<GeneratedNote> notes;
};

class ChordMelodyEngine
{
public:
    static GeneratedArrangement generate (const VocalAnalysisResult& analysis,
                                          int rootPc,
                                          int scaleIndex,
                                          int numBars,
                                          int styleIndex,
                                          float humanizeAmount,   // 0.0 .. 1.0
                                          float strumMs,          // 0.0 .. 80.0
                                          float melodyDensity,    // 0.0 .. 1.0
                                          int variationSeed);

    static bool writeMidiFile (const GeneratedArrangement& arrangement,
                               const juce::File& destinationFile,
                               bool includeChords = true,
                               bool includeMelody = true);
};

} // namespace VocalAI
