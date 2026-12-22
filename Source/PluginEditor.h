#pragma once

#include <juce_gui_extra/juce_gui_extra.h>
#include <memory>
#include "PluginProcessor.h"

class VocalChordLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VocalChordLookAndFeel();

    void drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                           juce::Slider& slider) override;
};

class MidiDragTile : public juce::Component
{
public:
    explicit MidiDragTile (VocalChordAudioProcessor& p);

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

private:
    VocalChordAudioProcessor& processor;
    bool dragStarted = false;
};

class VocalChordAudioProcessorEditor : public juce::AudioProcessorEditor,
                                       public juce::FileDragAndDropTarget,
                                       public juce::DragAndDropContainer,
                                       private juce::Timer
{
public:
    explicit VocalChordAudioProcessorEditor (VocalChordAudioProcessor&);
    ~VocalChordAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseUp (const juce::MouseEvent& e) override;

    // FileDragAndDropTarget
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray& files, int x, int y) override;
    void fileDragExit (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

private:
    void timerCallback() override;
    void openVocalFileBrowser();
    void openMidiExportDialog();
    void setupBox (juce::ComboBox& box, juce::Label& label, const juce::String& text);
    void setupKnob (juce::Slider& slider, juce::Label& label, const juce::String& text, const juce::String& suffix);

    VocalChordAudioProcessor& audioProcessor;
    VocalChordLookAndFeel lookAndFeel;

    bool isDraggingVocalOver = false;
    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::ComboBox rootBox, scaleBox, barsBox, styleBox;
    juce::Label rootLabel, scaleLabel, barsLabel, styleLabel;

    juce::Slider bpmSlider, humanizeSlider, strumSlider, melodySlider, previewVolSlider;
    juce::Label bpmLabel, humanizeLabel, strumLabel, melodyLabel, previewVolLabel;

    juce::TextButton loadVocalBtn { "LOAD VOCAL" };
    juce::TextButton playBtn      { "PLAY PREVIEW" };
    juce::TextButton regenBtn     { "REGENERATE" };
    juce::TextButton exportBtn    { "EXPORT .MID" };
    MidiDragTile midiDragTile;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> rootAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> scaleAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> barsAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> styleAttachment;

    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> bpmAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> humanizeAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> strumAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> melodyAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> previewVolAttachment;

    juce::Rectangle<int> dropZoneBounds;
    juce::Rectangle<int> chordsPanelBounds;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalChordAudioProcessorEditor)
};
