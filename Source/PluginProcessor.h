#pragma once
#include <JuceHeader.h>
#include "IndianMusicEngine.h"
#include "SimpleSynth.h"

class SwarArrangerAudioProcessor : public juce::AudioProcessor
{
public:
    SwarArrangerAudioProcessor();
    ~SwarArrangerAudioProcessor() override = default;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}

    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "SwarArrangerAI"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.5; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& destData) override;
    void setStateInformation(const void* data, int sizeInBytes) override;

    // UI Actions
    void startAnalysis();
    void stopAndGenerate();
    void toggleInternalPreview();
    juce::File exportMidiToTemp(int trackFilter);

    bool getIsAnalyzing() const { return isAnalyzing.load(); }
    bool getIsInternalPreviewPlaying() const { return internalPreviewPlaying.load(); }
    double getCurrentPlayheadBeat() const { return currentPlayheadBeat.load(); }

    swar::ArrangementData getArrangementSnapshot() const
    {
        const juce::ScopedLock sl(dataLock);
        return arrangement;
    }

    juce::AudioProcessorValueTreeState apvts;

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    mutable juce::CriticalSection dataLock;
    swar::IndianMusicEngine engine;
    swar::ArrangementData arrangement;
    swar::SimpleSynth synth;

    std::atomic<bool> isAnalyzing { false };
    std::atomic<bool> internalPreviewPlaying { false };
    std::atomic<double> currentPlayheadBeat { 0.0 };

    double currentSampleRate = 44100.0;
    double lastHostBpm = 110.0;
    double prevBeat = -1.0;
    bool wasPlaying = false;
    std::vector<float> monoTemp;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwarArrangerAudioProcessor)
};
