#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "VocalChordDSP.h"
#include "BasicPianoSynth.h"
#include "MidiExporter.h"

class VocalChordAudioProcessor : public juce::AudioProcessor
{
public:
    static constexpr int kMaxBars = VocalChordDSP::kMaxBars;

    VocalChordAudioProcessor();
    ~VocalChordAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "VocalChord 1-3-5"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 1.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Thread-safe UI accessors
    VocalChordDSP::BarChord getBarChord (int barIdx) const noexcept;
    int getBarRefIdx (int barIdx) const noexcept;
    std::array<int, 3> getBarTop3Degrees (int barIdx) const noexcept;
    int getBarManualDegree (int barIdx) const noexcept;
    bool hasBarVocalData (int barIdx) const noexcept;
    std::array<uint8_t, 7> getBarMatchPcts (int barIdx, int rootPc, int scaleIdx) const noexcept;

    void setBarManualChord (int barIdx, int degree);
    void cycleBarCandidate (int barIdx);
    void unlockBarToVocal (int barIdx);
    void clearSingleBar (int barIdx);
    void clearAllBars();
    void runFullSongReanalyze (int rootPc, int scaleIdx, int octave);
    void runFullSongReanalyze();
    void runSmartFillGaps();
    bool runAutoKeyDetect (int& outRootPc, int& outScaleIdx);
    bool hasAnyBarChord() const noexcept;
    int  getValidBarCount() const noexcept;
    juce::String getSuggestedMidiFileName (bool withUniqueTag) const;
    std::vector<uint8_t> buildExportMidiBytes();

    juce::AudioProcessorValueTreeState apvts;

    // Lock-free telemetry read by lightweight 20 Hz GUI timer
    std::atomic<int>      uiCurrentBar     { 0 };
    std::atomic<float>    uiBarProgress    { 0.0f };
    std::atomic<double>   uiCurrentBpm     { 120.0 };
    std::atomic<int>      uiTimeSigNum     { 4 };
    std::atomic<int>      uiTimeSigDen     { 4 };
    std::atomic<bool>     uiIsPlaying      { false };
    std::atomic<float>    uiDetectedMidi   { -1.0f };
    std::atomic<float>    uiConfidence     { 0.0f };
    std::atomic<bool>     uiIsVoiced       { false };
    std::atomic<uint32_t> uiActiveChord    { 0u };
    std::atomic<int>      uiActiveRefIdx   { -1 };
    std::atomic<int>      uiTotalVocalBars { 0 };
    std::atomic<int>      uiCopyBars       { 0 };
    std::atomic<int>      uiTurnBars       { 0 };

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    void finalizeCurrentBar (int barIdx, int rootPc, int scaleIdx, int octave,
                             bool sameMelOn, bool turnOn);
    void triggerPatternStep (int stepInBar, int totalSteps, int patternMode,
                             const VocalChordDSP::BarChord& chord,
                             juce::MidiBuffer& midiOut, int sampleOffset);
    void stopActiveNotes (juce::MidiBuffer& midiOut, int sampleOffset);
    void resetBarAccumulator() noexcept;
    void saveAccumulatorToBar (int barIdx) noexcept;
    void refreshBarCounts() noexcept;
    VocalChordDSP::BarAnalysis loadBarAnalysis (int barIdx) const noexcept;
    void storeSolveResults (const std::vector<VocalChordDSP::BarSolveInfo>& solved) noexcept;
    void updateActiveChordTelemetry (const VocalChordDSP::BarChord& c, int refIdx) noexcept;

    VocalChordDSP   dsp;
    BasicPianoSynth piano;

    // Lock-free atomic bar state shared between audio thread & message thread
    std::array<std::atomic<uint32_t>, kMaxBars> barChords {};
    std::array<std::atomic<int8_t>,   kMaxBars> barRefIdx {};
    std::array<std::atomic<int8_t>,   kMaxBars> barManualDeg {};
    std::array<std::array<std::atomic<uint8_t>, 3>, kMaxBars> barTop3 {};

    // Per-bar saved vocal pitch signatures (lets RE-ANALYZE / key change re-solve the entire song)
    std::array<std::array<std::atomic<float>, 12>, kMaxBars> savedBarHist {};
    std::array<std::array<std::atomic<int8_t>, 4>, kMaxBars> savedBeatDom {};
    std::array<std::atomic<int8_t>, kMaxBars> savedFirstStrong {};
    std::array<std::atomic<int8_t>, kMaxBars> savedDominant {};
    std::array<std::atomic<float>,  kMaxBars> savedTotalW {};
    std::array<std::atomic<int>,    kMaxBars> savedVoicedFrames {};

    std::array<std::atomic<float>, 12> globalKeyHist {};

    // Audio-thread live analysis accumulators
    double currentSampleRate   = 44100.0;
    double freeRunPpq          = 0.0;
    int    activeBarIdx        = -1;
    int    lastStepInBar       = -1;
    int    highestBarTouched   = -1;
    bool   wasTransportPlaying = false;
    bool   barEarlyPeekDone    = false;
    int    lastVocalDegree     = -1;
    int    consecutiveGapBars  = 0;

    std::array<float, 12>                 curBarHist {};
    std::array<std::array<float, 12>, 4>  curBeatHist {};
    float  curBarTotalWeight   = 0.0f;
    int    curBarVoicedFrames  = 0;
    int    curBarFirstStrongPc = -1;

    // Active sounding piano/MIDI notes
    std::array<int, 3> soundingNotes { -1, -1, -1 };
    int soundingCount = 0;
    VocalChordDSP::BarChord currentLiveChord {};
    int currentLiveRefIdx = -1;

    std::atomic<bool> pendingClearReset { false };

    int lastRootPc   = 0;
    int lastScaleIdx = 0;
    int lastOctave   = 3;

    // Parameter raw pointers
    std::atomic<float>* rootParam       = nullptr;
    std::atomic<float>* scaleParam      = nullptr;
    std::atomic<float>* patternParam    = nullptr;
    std::atomic<float>* octaveParam     = nullptr;
    std::atomic<float>* syncModeParam   = nullptr;
    std::atomic<float>* copyMelParam    = nullptr;
    std::atomic<float>* turnaroundParam = nullptr;
    std::atomic<float>* vocalVolParam   = nullptr;
    std::atomic<float>* pianoVolParam   = nullptr;
    std::atomic<float>* gateDbParam     = nullptr;
    std::atomic<float>* freeBpmParam    = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChordAudioProcessor)
};
