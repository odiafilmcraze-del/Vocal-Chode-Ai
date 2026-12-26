#include "PluginEditor.h"

SwarArrangerAudioProcessorEditor::SwarArrangerAudioProcessorEditor(SwarArrangerAudioProcessor& p)
    : AudioProcessorEditor(&p), processor(p)
{
    setSize(760, 520);

    // Action Buttons
    analyzeBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFFDC2626));
    analyzeBtn.onClick = [this] { processor.startAnalysis(); };
    addAndMakeVisible(analyzeBtn);

    generateBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFFD97706));
    generateBtn.onClick = [this]
    {
        processor.stopAndGenerate();
        cachedArr = processor.getArrangementSnapshot();
        repaint();
    };
    addAndMakeVisible(generateBtn);

    previewBtn.setColour(juce::TextButton::buttonColourId, juce::Colour(0xFF059669));
    previewBtn.onClick = [this] { processor.toggleInternalPreview(); };
    addAndMakeVisible(previewBtn);

    addAndMakeVisible(muteBtn);
    muteAtt = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment>(
        processor.apvts, "muteMusic", muteBtn);

    // Dropdowns
    auto setupBox = [this](juce::ComboBox& box, juce::Label& lbl, const juce::String& text, const juce::StringArray& items)
    {
        box.addItemList(items, 1);
        addAndMakeVisible(box);
        lbl.setText(text, juce::dontSendNotification);
        lbl.setFont(juce::Font(11.5f, juce::Font::bold));
        lbl.setColour(juce::Label::textColourId, juce::Colour(0xFF9CA3AF));
        addAndMakeVisible(lbl);
    };

    setupBox(genreBox, genreLbl, "GENRE", { "Auto Detect", "Dance / Item Song", "Romantic Ballad", "Sad / Dard", "Desi Folk" });
    setupBox(pianoStyleBox, pianoStyleLbl, "PIANO CHORDS", { "Genre Pattern", "Basic Block Chords", "Basic 2-Beat Chords" });
    setupBox(bpmModeBox, bpmModeLbl, "BPM MODE", { "FL Host Sync", "Auto Vocal BPM", "Manual BPM" });
    setupBox(preIntroBox, preIntroLbl, "INTRO BARS", { "0 Bars", "4 Bars", "8 Bars" });
    setupBox(outroBox, outroLbl, "OUTRO BARS", { "4 Bars", "8 Bars" });

    genreAtt      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "genre", genreBox);
    pianoStyleAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "pianoStyle", pianoStyleBox);
    bpmModeAtt    = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "bpmMode", bpmModeBox);
    preIntroAtt   = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "preIntro", preIntroBox);
    outroAtt      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(processor.apvts, "outroBars", outroBox);

    // Manual BPM Slider
    manualBpmSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    manualBpmSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 44, 22);
    addAndMakeVisible(manualBpmSlider);
    manualBpmLbl.setText("MANUAL BPM", juce::dontSendNotification);
    manualBpmLbl.setFont(juce::Font(11.5f, juce::Font::bold));
    manualBpmLbl.setColour(juce::Label::textColourId, juce::Colour(0xFF9CA3AF));
    addAndMakeVisible(manualBpmLbl);
    manualBpmAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts, "manualBpm", manualBpmSlider);

    // Mixer Sliders
    setupSlider(pianoSlider, pianoLbl, "Indian Piano");
    setupSlider(bassSlider, bassLbl, "Bass");
    setupSlider(padSlider, padLbl, "Strings / Pad");
    setupSlider(hookSlider, hookLbl, "Intro/Mid Hook");

    pianoAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts, "pianoVol", pianoSlider);
    bassAtt  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts, "bassVol", bassSlider);
    padAtt   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts, "padVol", padSlider);
    hookAtt  = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(processor.apvts, "hookVol", hookSlider);

    // MIDI Drag & Drop Tiles
    dragPiano = std::make_unique<MidiDragTile>("Indian Piano Chords", juce::Colour(0xFFF59E0B), [this] { return processor.exportMidiToTemp(0); });
    dragBass  = std::make_unique<MidiDragTile>("Bassline MIDI",       juce::Colour(0xFF3B82F6), [this] { return processor.exportMidiToTemp(1); });
    dragHook  = std::make_unique<MidiDragTile>("Intro / Mid Hook",    juce::Colour(0xFFEC4899), [this] { return processor.exportMidiToTemp(3); });
    dragFull  = std::make_unique<MidiDragTile>("Full Song MIDI",      juce::Colour(0xFF10B981), [this] { return processor.exportMidiToTemp(-1); });

    addAndMakeVisible(*dragPiano);
    addAndMakeVisible(*dragBass);
    addAndMakeVisible(*dragHook);
    addAndMakeVisible(*dragFull);

    cachedArr = processor.getArrangementSnapshot();
    startTimerHz(15);
}

void SwarArrangerAudioProcessorEditor::setupSlider(juce::Slider& s, juce::Label& l, const juce::String& name)
{
    s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 52, 18);
    s.setColour(juce::Slider::rotarySliderFillColourId, juce::Colour(0xFFF59E0B));
    s.setColour(juce::Slider::thumbColourId, juce::Colours::white);
    addAndMakeVisible(s);

    l.setText(name, juce::dontSendNotification);
    l.setJustificationType(juce::Justification::centred);
    l.setFont(juce::Font(12.0f, juce::Font::bold));
    l.setColour(juce::Label::textColourId, juce::Colours::white);
    addAndMakeVisible(l);
}

void SwarArrangerAudioProcessorEditor::timerCallback()
{
    cachedArr = processor.getArrangementSnapshot();
    analyzeBtn.setButtonText(processor.getIsAnalyzing() ? "Listening to Vocal..." : "1. Analyze Vocal");
    previewBtn.setButtonText(processor.getIsInternalPreviewPlaying() ? "Stop Preview" : "Play Preview");
    repaint();
}

void SwarArrangerAudioProcessorEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xFF111319));

    // Header bar
    g.setColour(juce::Colour(0xFF1A1E28));
    g.fillRect(0, 0, getWidth(), 62);

    g.setColour(juce::Colour(0xFFF59E0B));
    g.setFont(juce::Font(20.0f, juce::Font::bold));
    g.drawText("SWAR ARRANGER AI", 18, 10, 260, 26, juce::Justification::centredLeft);

    g.setColour(juce::Colour(0xFF9CA3AF));
    g.setFont(juce::Font(11.5f));
    g.drawText("Indian Vocal-to-Music & Piano Chords Arranger", 18, 36, 300, 18, juce::Justification::centredLeft);

    // Detected Badges (Scale, BPM, Genre)
    auto drawBadge = [&](int x, const juce::String& label, const juce::String& val, juce::Colour col)
    {
        juce::Rectangle<float> box((float)x, 12.0f, 138.0f, 38.0f);
        g.setColour(juce::Colour(0xFF111319));
        g.fillRoundedRectangle(box, 6.0f);
        g.setColour(col.withAlpha(0.7f));
        g.drawRoundedRectangle(box, 6.0f, 1.2f);
        g.setColour(juce::Colour(0xFF9CA3AF));
        g.setFont(juce::Font(9.5f, juce::Font::bold));
        g.drawText(label, box.withHeight(14.0f).translated(0, 2), juce::Justification::centred);
        g.setColour(juce::Colours::white);
        g.setFont(juce::Font(12.0f, juce::Font::bold));
        g.drawText(val, box.withTrimmedTop(14.0f), juce::Justification::centred);
    };

    drawBadge(315, "DETECTED THAAT / SCALE", cachedArr.getScaleName(), juce::Colour(0xFFF59E0B));
    drawBadge(460, "ACTIVE BPM", juce::String((int)cachedArr.bpm) + " BPM", juce::Colour(0xFF3B82F6));
    drawBadge(605, "GENRE VIBE", cachedArr.getGenreName(), juce::Colour(0xFFEC4899));

    // Timeline Visualization Box
    juce::Rectangle<float> tl(18.0f, 200.0f, (float)getWidth() - 36.0f, 76.0f);
    g.setColour(juce::Colour(0xFF1A1E28));
    g.fillRoundedRectangle(tl, 8.0f);
    g.setColour(juce::Colour(0xFF2D3343));
    g.drawRoundedRectangle(tl, 8.0f, 1.0f);

    if (!cachedArr.bars.empty())
    {
        float barW = (tl.getWidth() - 16.0f) / (float)cachedArr.bars.size();
        for (size_t i = 0; i < cachedArr.bars.size(); ++i)
        {
            juce::Colour col = juce::Colour(0xFF3B82F6); // Intro
            juce::String tag = "IN";
            if (cachedArr.bars[i].section == swar::SectionType::Vocal)      { col = juce::Colour(0xFF10B981); tag = "VOX"; }
            else if (cachedArr.bars[i].section == swar::SectionType::Mid)   { col = juce::Colour(0xFFEC4899); tag = "MID"; }
            else if (cachedArr.bars[i].section == swar::SectionType::Outro) { col = juce::Colour(0xFF8B5CF6); tag = "OUT"; }

            juce::Rectangle<float> br(tl.getX() + 8.0f + (float)i * barW, tl.getY() + 14.0f, std::max(2.0f, barW - 2.0f), 48.0f);
            g.setColour(col.withAlpha(0.75f));
            g.fillRoundedRectangle(br, 3.0f);

            if (barW >= 24.0f)
            {
                g.setColour(juce::Colours::white);
                g.setFont(juce::Font(9.5f, juce::Font::bold));
                g.drawText(tag, br.withHeight(22.0f), juce::Justification::centred);
                g.setColour(juce::Colour(0xFFFEF08A));
                g.setFont(juce::Font(11.0f, juce::Font::bold));
                g.drawText(cachedArr.bars[i].chordName, br.withTrimmedTop(22.0f), juce::Justification::centred);
            }
        }

        // Playhead line
        double totalBeats = (double)cachedArr.bars.size() * 4.0;
        if (totalBeats > 0.0)
        {
            float px = tl.getX() + 8.0f + (float)(processor.getCurrentPlayheadBeat() / totalBeats) * (tl.getWidth() - 16.0f);
            g.setColour(juce::Colours::white);
            g.drawLine(px, tl.getY() + 6.0f, px, tl.getBottom() - 6.0f, 2.0f);
        }
    }
}

void SwarArrangerAudioProcessorEditor::resized()
{
    // Row 1: Action Buttons
    analyzeBtn.setBounds(18, 76, 175, 36);
    generateBtn.setBounds(205, 76, 200, 36);
    previewBtn.setBounds(417, 76, 145, 36);
    muteBtn.setBounds(575, 80, 150, 28);

    // Row 2: Settings
    genreLbl.setBounds(18, 124, 130, 16);        genreBox.setBounds(18, 142, 130, 28);
    pianoStyleLbl.setBounds(156, 124, 142, 16);  pianoStyleBox.setBounds(156, 142, 142, 28);
    bpmModeLbl.setBounds(306, 124, 122, 16);     bpmModeBox.setBounds(306, 142, 122, 28);
    manualBpmLbl.setBounds(436, 124, 134, 16);   manualBpmSlider.setBounds(436, 142, 134, 28);
    preIntroLbl.setBounds(578, 124, 80, 16);     preIntroBox.setBounds(578, 142, 80, 28);
    outroLbl.setBounds(664, 124, 78, 16);        outroBox.setBounds(664, 142, 78, 28);

    // Row 3 (Y=200..276) is Timeline painted in paint()

    // Row 4: Mixer Knobs
    int knobY = 305;
    int knobW = 140;
    pianoLbl.setBounds(55, knobY - 18, knobW, 18);   pianoSlider.setBounds(55, knobY, knobW, 92);
    bassLbl.setBounds(225, knobY - 18, knobW, 18);   bassSlider.setBounds(225, knobY, knobW, 92);
    padLbl.setBounds(395, knobY - 18, knobW, 18);    padSlider.setBounds(395, knobY, knobW, 92);
    hookLbl.setBounds(565, knobY - 18, knobW, 18);   hookSlider.setBounds(565, knobY, knobW, 92);

    // Row 5: MIDI Drag & Drop Tiles
    int tileY = 432;
    int tileW = 172;
    int tileH = 70;
    dragPiano->setBounds(18, tileY, tileW, tileH);
    dragBass->setBounds(202, tileY, tileW, tileH);
    dragHook->setBounds(386, tileY, tileW, tileH);
    dragFull->setBounds(570, tileY, tileW, tileH);
}
