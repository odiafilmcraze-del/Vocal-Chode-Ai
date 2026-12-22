#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <vector>
#include "VocalAnalyzer.h"
#include "ChordMelodyEngine.h"

class VocalChordAudioProcessor : public juce::AudioProcessor
{
public:
    VocalChordAudioProcessor();
    ~VocalChordAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;

    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override;

    const juce::String getName() const override;

    bool acceptsMidi() const override;
    bool producesMidi() const override;
    bool isMidiEffect() const override;
    double getTailLengthSeconds() const override;

    int getNumPrograms() override;
    int getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int index, const juce::String& newName) override;

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getAPVTS() noexcept { return apvts; }

    // Vocal & Arrangement API for Editor
    void loadAndAnalyzeVocal (const juce::File& file);
    void regenerateArrangement (bool bumpSeed = false);
    juce::File prepareTempMidiFile();
    bool exportMidiToFile (const juce::File& destFile);

    void togglePreviewPlayback() noexcept;
    bool isPreviewPlaying() const noexcept { return previewPlaying.load (std::memory_order_relaxed); }
    double getPlayheadBeat() const noexcept { return playheadBeatAtomic.load (std::memory_order_relaxed); }

    const VocalAI::VocalAnalysisResult& getAnalysis() const noexcept { return currentAnalysis; }
    const VocalAI::GeneratedArrangement& getArrangement() const noexcept { return currentArrangement; }
    juce::CriticalSection& getDataLock() noexcept { return dataLock; }

    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

private:
    struct SynthVoice
    {
        bool active = false;
        int midiNote = 60;
        int channel = 1;
        double phase = 0.0;
        double phaseInc = 0.0;
        float velocity = 0.8f;
        float env = 0.0f;
        bool releasing = false;
    };

    void triggerSynthNote (int midiNote, int channel, int velocity) noexcept;
    void releaseSynthNote (int midiNote, int channel) noexcept;
    void releaseAllSynthNotes() noexcept;

    juce::AudioProcessorValueTreeState apvts;
    VocalAI::VocalAnalyzer analyzer;

    juce::CriticalSection dataLock;
    VocalAI::VocalAnalysisResult currentAnalysis;
    VocalAI::GeneratedArrangement currentArrangement;

    std::atomic<int> variationSeed { 0 };
    std::atomic<bool> previewPlaying { false };
    std::atomic<bool> resetPlayheadRequested { false };
    std::atomic<double> playheadBeatAtomic { 0.0 };

    double currentSampleRate = 44100.0;
    double playheadBeat = 0.0;
    std::array<SynthVoice, 24> voices{};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChordAudioProcessor)
};
