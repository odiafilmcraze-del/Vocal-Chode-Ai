#pragma once

#include <functional>
#include <memory>
#include "PluginProcessor.h"

// Clean external drag-and-drop pad: drag generated .mid straight into FL Studio 20 Piano Roll / Channel Rack
class MidiDragPad : public juce::Component
{
public:
    MidiDragPad();

    void setStatus (int validBarCount, const juce::String& overrideMsg);
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp   (const juce::MouseEvent& e) override;

    std::function<juce::File()> onCreateTempMidiFile;
    std::function<void()>       onClickedWithoutDrag;

private:
    int          barCount    = 0;
    bool         dragStarted = false;
    juce::String toastText;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MidiDragPad)
};

class VocalChordAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       private juce::Timer
{
public:
    explicit VocalChordAudioProcessorEditor (VocalChordAudioProcessor&);
    ~VocalChordAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent& e) override;

private:
    void timerCallback() override;
    void buildStaticBackground();
    void drawMainCard (juce::Graphics& g) const;
    void drawBarStrip (juce::Graphics& g) const;
    void showBarMenu (int barIdx, juce::Rectangle<int> anchor);
    void setToast (const juce::String& msg, int ticks = 50);
    juce::File writeTempMidiForDrag();
    void triggerSaveMidi();

    VocalChordAudioProcessor& audioProcessor;
    juce::Image cachedBg;

    // Layout rects (simple compact 460 x 302 window)
    juce::Rectangle<int> mainCardRect;
    juce::Rectangle<int> barStripRect;
    juce::Rectangle<int> barTiles[8];

    // Header buttons
    juce::TextButton autoKeyBtn { "AUTO KEY" };
    juce::TextButton clearBtn   { "CLEAR" };

    // Key selectors inside main card
    juce::Label    rootLabel, scaleLabel;
    juce::ComboBox rootBox, scaleBox;

    // Compact 8-bar strip arrows
    juce::TextButton prevPageBtn { "<" };
    juce::TextButton nextPageBtn { ">" };

    // Hero MIDI actions
    MidiDragPad      dragPad;
    juce::TextButton exportMidBtn { "EXPORT .MID" };

    // Minimal footer controls
    juce::ComboBox patternBox, octaveBox;
    juce::Label    pianoLabel;
    juce::Slider   pianoVolSlider;

    using ComboAttach  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;
    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;

    std::unique_ptr<ComboAttach>  rootAttach, scaleAttach, patternAttach, octaveAttach;
    std::unique_ptr<SliderAttach> pianoVolAttach;

    std::unique_ptr<juce::FileChooser> activeFileChooser;

    // Cached display state
    int    pageIndex      = 0;
    int    cachedBar      = 0;
    float  cachedBarProg  = 0.0f;
    double cachedBpm      = 120.0;
    bool   cachedPlaying  = false;
    bool   cachedVoiced   = false;
    int    cachedValidCnt = 0;
    VocalChordDSP::BarChord cachedActiveChord {};

    juce::String toastMsg;
    int          toastTicks = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChordAudioProcessorEditor)
};
