#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class MidiDragTile : public juce::Component
{
public:
    MidiDragTile(juce::String titleText, juce::Colour accentCol, std::function<juce::File()> exportFn)
        : title(std::move(titleText)), accent(accentCol), onExport(std::move(exportFn)) {}

    void paint(juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced(2.0f);
        g.setColour(isHovered ? accent.withAlpha(0.28f) : juce::Colour(0xFF1F2430));
        g.fillRoundedRectangle(r, 8.0f);
        g.setColour(accent);
        g.drawRoundedRectangle(r, 8.0f, 1.5f);

        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(13.0f, juce::Font::bold));
        g.drawText(title, r.removeFromTop(r.getHeight() * 0.58f), juce::Justification::centredBottom);

        g.setColour(juce::Colour(0xFF9CA3AF));
        g.setFont(juce::Font(11.0f));
        g.drawText("Drag to FL Piano Roll", r, juce::Justification::centredTop);
    }

    void mouseEnter(const juce::MouseEvent&) override { isHovered = true; repaint(); }
    void mouseExit(const juce::MouseEvent&) override  { isHovered = false; repaint(); }

    void mouseDown(const juce::MouseEvent&) override { dragStarted = false; }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (!dragStarted && e.getDistanceFromDragStart() > 6 && onExport)
        {
            dragStarted = true;
            auto f = onExport();
            if (f.existsAsFile())
                juce::DragAndDropContainer::performExternalDragDropOfFiles({ f.getFullPathName() }, false, this);
        }
    }

private:
    juce::String title;
    juce::Colour accent;
    std::function<juce::File()> onExport;
    bool isHovered = false;
    bool dragStarted = false;
};

class SwarArrangerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                         private juce::Timer
{
public:
    explicit SwarArrangerAudioProcessorEditor(SwarArrangerAudioProcessor&);
    ~SwarArrangerAudioProcessorEditor() override = default;

    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setupSlider(juce::Slider& s, juce::Label& l, const juce::String& name);

    SwarArrangerAudioProcessor& processor;

    juce::TextButton analyzeBtn { "1. Analyze Vocal" };
    juce::TextButton generateBtn { "2. Stop & Generate Music" };
    juce::TextButton previewBtn { "Play Preview" };
    juce::ToggleButton muteBtn { "Mute Preview" };

    juce::ComboBox genreBox, pianoStyleBox, bpmModeBox, preIntroBox, outroBox;
    juce::Label genreLbl, pianoStyleLbl, bpmModeLbl, manualBpmLbl, preIntroLbl, outroLbl;
    juce::Slider manualBpmSlider;

    juce::Slider pianoSlider, bassSlider, padSlider, hookSlider;
    juce::Label pianoLbl, bassLbl, padLbl, hookLbl;

    std::unique_ptr<MidiDragTile> dragPiano, dragBass, dragHook, dragFull;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> genreAtt, pianoStyleAtt, bpmModeAtt, preIntroAtt, outroAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> manualBpmAtt, pianoAtt, bassAtt, padAtt, hookAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt;

    swar::ArrangementData cachedArr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SwarArrangerAudioProcessorEditor)
};
