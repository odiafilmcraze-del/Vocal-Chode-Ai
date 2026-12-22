#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <array>
#include <vector>

namespace VocalAI
{

struct ScaleDef
{
    const char* name;
    int count;
    std::array<int, 7> intervals;
};

inline constexpr std::array<const char*, 12> kRootNames = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

inline constexpr std::array<const char*, 12> kSwaraShort = {
    "S", "r", "R", "g", "G", "m", "M", "P", "d", "D", "n", "N"
};

inline constexpr std::array<ScaleDef, 14> kScales = {{
    { "Bilawal / Major",      7, { 0, 2, 4, 5, 7, 9, 11 } },
    { "Asavari / Minor",      7, { 0, 2, 3, 5, 7, 8, 10 } },
    { "Kirwani / Harm Minor", 7, { 0, 2, 3, 5, 7, 8, 11 } },
    { "Kalyan / Raga Yaman",  7, { 0, 2, 4, 6, 7, 9, 11 } },
    { "Raga Bhairavi",        7, { 0, 1, 3, 5, 7, 8, 10 } },
    { "Raga Bhairav",         7, { 0, 1, 4, 5, 7, 8, 11 } },
    { "Raga Kafi / Dorian",   7, { 0, 2, 3, 5, 7, 9, 10 } },
    { "Raga Khamaj / Mixo",   7, { 0, 2, 4, 5, 7, 9, 10 } },
    { "Raga Charukeshi",      7, { 0, 2, 4, 5, 7, 8, 10 } },
    { "Raga Todi",            7, { 0, 1, 3, 6, 7, 8, 11 } },
    { "Raga Shivaranjani",    5, { 0, 2, 3, 7, 9, 0, 0 } },
    { "Raga Bhupali",         5, { 0, 2, 4, 7, 9, 0, 0 } },
    { "Raga Malkauns",        5, { 0, 3, 5, 8, 10, 0, 0 } },
    { "Raga Durga",           5, { 0, 2, 5, 7, 9, 0, 0 } }
}};

struct VocalAnalysisResult
{
    bool valid = false;
    juce::String fileName;
    juce::String errorMessage;

    double durationSeconds = 0.0;
    double detectedBpm = 120.0;
    int detectedRootPc = 0;
    int detectedScaleIndex = 0;
    float keyConfidence = 0.0f;

    std::array<float, 12> globalChroma{};

    // 64 normalized slices over the active vocal phrase (for fast bar-level chord/melody mapping)
    static constexpr int kNumSlices = 64;
    std::array<std::array<float, 12>, kNumSlices> slicePitchWeights{};
    std::array<float, kNumSlices> sliceVoicedRatio{};
    std::array<float, kNumSlices> sliceAvgMidi{};

    // Detected main chorus / hook region (in slice indices 0..kNumSlices-1)
    int chorusStartSlice = 0;
    int chorusEndSlice = 16;
    std::array<float, 16> chorusMotifMidi{}; // 16-step pitch contour of the main chorus

    // UI visualization data (120 display bins)
    static constexpr int kDisplayBins = 120;
    std::array<float, kDisplayBins> waveformPeaks{};
    std::array<float, kDisplayBins> pitchContourNorm{}; // -1.0 = unvoiced, 0.0..1.0 = pitch height
};

class VocalAnalyzer
{
public:
    VocalAnalyzer();
    VocalAnalysisResult analyzeFile (const juce::File& file) const;

private:
    mutable juce::AudioFormatManager formatManager;
};

} // namespace VocalAI
