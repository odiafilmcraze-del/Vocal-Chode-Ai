#include "PluginEditor.h"
#include <algorithm>
#include <cmath>

namespace
{
const juce::Colour kBgDark      { 0xFF0E1117 };
const juce::Colour kCardBg      { 0xFF161B25 };
const juce::Colour kCardBorder  { 0xFF283145 };
const juce::Colour kTextMain    { 0xFFF1F5F9 };
const juce::Colour kTextMuted   { 0xFF94A3B8 };
const juce::Colour kAmber       { 0xFFF59E0B };
const juce::Colour kTeal        { 0xFF14B8A6 };
const juce::Colour kSky         { 0xFF38BDF8 };
} // namespace

VocalChordLookAndFeel::VocalChordLookAndFeel()
{
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xFF0D1119));
    setColour (juce::ComboBox::textColourId, kTextMain);
    setColour (juce::ComboBox::outlineColourId, kCardBorder);
    setColour (juce::ComboBox::arrowColourId, kAmber);
    setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xFF151A24));
    setColour (juce::PopupMenu::textColourId, kTextMain);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, kAmber);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colour (0xFF0E1117));
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colour (0xFF0D1119));
    setColour (juce::Slider::textBoxTextColourId, kTextMain);
    setColour (juce::Slider::textBoxOutlineColourId, kCardBorder);
}

void VocalChordLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                              float sliderPos, float rotaryStartAngle, float rotaryEndAngle,
                                              juce::Slider&)
{
    const float radius = juce::jmin (static_cast<float> (width), static_cast<float> (height)) * 0.41f;
    const float cx = static_cast<float> (x) + static_cast<float> (width) * 0.5f;
    const float cy = static_cast<float> (y) + static_cast<float> (height) * 0.5f;
    const float angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    juce::Path bgArc;
    bgArc.addCentredArc (cx, cy, radius, radius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (juce::Colour (0xFF283145));
    g.strokePath (bgArc, juce::PathStrokeType (4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path valArc;
    valArc.addCentredArc (cx, cy, radius, radius, 0.0f, rotaryStartAngle, angle, true);
    g.setColour (kAmber);
    g.strokePath (valArc, juce::PathStrokeType (4.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float innerR = radius * 0.72f;
    g.setColour (juce::Colour (0xFF1D2433));
    g.fillEllipse (cx - innerR, cy - innerR, innerR * 2.0f, innerR * 2.0f);

    const float px = cx + std::sin (angle) * (innerR * 0.74f);
    const float py = cy - std::cos (angle) * (innerR * 0.74f);
    g.setColour (kTextMain);
    g.fillEllipse (px - 2.4f, py - 2.4f, 4.8f, 4.8f);
}

// ============================================================================
MidiDragTile::MidiDragTile (VocalChordAudioProcessor& p) : processor (p)
{
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void MidiDragTile::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (juce::Colour (0xFF132A2E));
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (kTeal);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.5f);

    g.setColour (kTextMain);
    g.setFont (juce::Font (12.0f, juce::Font::bold));
    g.drawText ("DRAG MIDI TO FL", getLocalBounds().withTrimmedBottom (12), juce::Justification::centred);

    g.setColour (kTeal);
    g.setFont (juce::Font (10.0f, juce::Font::plain));
    g.drawText ("Chords + Melody (.mid)", getLocalBounds().withTrimmedTop (14), juce::Justification::centred);
}

void MidiDragTile::mouseDown (const juce::MouseEvent&)
{
    dragStarted = false;
}

void MidiDragTile::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || e.getDistanceFromDragStart() < 4)
        return;

    dragStarted = true;
    const auto midiFile = processor.prepareTempMidiFile();
    if (midiFile.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ midiFile.getFullPathName() }, false, this);
    dragStarted = false;
}

void MidiDragTile::mouseUp (const juce::MouseEvent&)
{
    dragStarted = false;
}

// ============================================================================
VocalChordAudioProcessorEditor::VocalChordAudioProcessorEditor (VocalChordAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p), midiDragTile (p)
{
    setLookAndFeel (&lookAndFeel);
    setSize (880, 520);

    for (size_t i = 0; i < VocalAI::kRootNames.size(); ++i)
        rootBox.addItem (VocalAI::kRootNames[i], static_cast<int> (i + 1));
    for (size_t i = 0; i < VocalAI::kScales.size(); ++i)
        scaleBox.addItem (VocalAI::kScales[i].name, static_cast<int> (i + 1));

    barsBox.addItem ("Full Vocal", 1);
    barsBox.addItem ("4 Bars", 2);
    barsBox.addItem ("8 Bars", 3);
    barsBox.addItem ("16 Bars", 4);
    barsBox.addItem ("32 Bars", 5);

    for (size_t i = 0; i < VocalAI::kStyleNames.size(); ++i)
        styleBox.addItem (VocalAI::kStyleNames[i], static_cast<int> (i + 1));

    setupBox (rootBox,  rootLabel,  "ROOT KEY (SA)");
    setupBox (scaleBox, scaleLabel, "SCALE / RAGA");
    setupBox (barsBox,  barsLabel,  "PROGRESSION");
    setupBox (styleBox, styleLabel, "CHORD STYLE");

    setupKnob (bpmSlider,        bpmLabel,        "BPM",            "");
    setupKnob (humanizeSlider,   humanizeLabel,   "HUMAN TOUCH",    "%");
    setupKnob (strumSlider,      strumLabel,      "CHORD STRUM",    " ms");
    setupKnob (melodySlider,     melodyLabel,     "COUNTER MELODY", "%");
    setupKnob (previewVolSlider, previewVolLabel, "PREVIEW VOL",    "");

    auto regenCallback = [this]
    {
        audioProcessor.regenerateArrangement (false);
        repaint (chordsPanelBounds);
    };
    rootBox.onChange  = regenCallback;
    scaleBox.onChange = regenCallback;
    barsBox.onChange  = regenCallback;
    styleBox.onChange = regenCallback;

    bpmSlider.onValueChange      = regenCallback;
    humanizeSlider.onValueChange = regenCallback;
    strumSlider.onValueChange    = regenCallback;
    melodySlider.onValueChange   = regenCallback;

    loadVocalBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF1F2937));
    loadVocalBtn.setColour (juce::TextButton::textColourOffId, kAmber);
    loadVocalBtn.onClick = [this] { openVocalFileBrowser(); };
    addAndMakeVisible (loadVocalBtn);

    playBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF152A28));
    playBtn.setColour (juce::TextButton::textColourOffId, kTeal);
    playBtn.onClick = [this]
    {
        audioProcessor.togglePreviewPlayback();
        playBtn.setButtonText (audioProcessor.isPreviewPlaying() ? "STOP PREVIEW" : "PLAY PREVIEW");
    };
    addAndMakeVisible (playBtn);

    regenBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF231E2E));
    regenBtn.setColour (juce::TextButton::textColourOffId, kSky);
    regenBtn.onClick = [this]
    {
        audioProcessor.regenerateArrangement (true);
        repaint (chordsPanelBounds);
    };
    addAndMakeVisible (regenBtn);

    exportBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xFF292116));
    exportBtn.setColour (juce::TextButton::textColourOffId, kAmber);
    exportBtn.onClick = [this] { openMidiExportDialog(); };
    addAndMakeVisible (exportBtn);

    addAndMakeVisible (midiDragTile);

    auto& apvts = audioProcessor.getAPVTS();
    rootAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "root", rootBox);
    scaleAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "scale", scaleBox);
    barsAttachment       = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "bars", barsBox);
    styleAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, "style", styleBox);

    bpmAttachment        = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "bpm", bpmSlider);
    humanizeAttachment   = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "humanize", humanizeSlider);
    strumAttachment      = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "strumMs", strumSlider);
    melodyAttachment     = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "melody", melodySlider);
    previewVolAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, "previewGain", previewVolSlider);

    startTimerHz (24);
}

VocalChordAudioProcessorEditor::~VocalChordAudioProcessorEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void VocalChordAudioProcessorEditor::setupBox (juce::ComboBox& box, juce::Label& label, const juce::String& text)
{
    label.setText (text, juce::dontSendNotification);
    label.setFont (juce::Font (10.5f, juce::Font::bold));
    label.setColour (juce::Label::textColourId, kTextMuted);
    addAndMakeVisible (label);
    addAndMakeVisible (box);
}

void VocalChordAudioProcessorEditor::setupKnob (juce::Slider& slider, juce::Label& label,
                                                const juce::String& text, const juce::String& suffix)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 64, 18);
    slider.setTextValueSuffix (suffix);
    addAndMakeVisible (slider);

    label.setText (text, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::Font (10.5f, juce::Font::bold));
    label.setColour (juce::Label::textColourId, kTextMuted);
    addAndMakeVisible (label);
}

bool VocalChordAudioProcessorEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (const auto& f : files)
    {
        const auto ext = juce::File (f).getFileExtension().toLowerCase();
        if (ext == ".wav" || ext == ".mp3" || ext == ".flac" || ext == ".ogg" || ext == ".aiff" || ext == ".aif")
            return true;
    }
    return false;
}

void VocalChordAudioProcessorEditor::fileDragEnter (const juce::StringArray&, int, int)
{
    isDraggingVocalOver = true;
    repaint (dropZoneBounds);
}

void VocalChordAudioProcessorEditor::fileDragExit (const juce::StringArray&)
{
    isDraggingVocalOver = false;
    repaint (dropZoneBounds);
}

void VocalChordAudioProcessorEditor::filesDropped (const juce::StringArray& files, int, int)
{
    isDraggingVocalOver = false;
    if (!files.isEmpty())
    {
        audioProcessor.loadAndAnalyzeVocal (juce::File (files[0]));
        playBtn.setButtonText (audioProcessor.isPreviewPlaying() ? "STOP PREVIEW" : "PLAY PREVIEW");
        repaint();
    }
}

void VocalChordAudioProcessorEditor::mouseUp (const juce::MouseEvent& e)
{
    if (dropZoneBounds.contains (e.getPosition()))
        openVocalFileBrowser();
}

void VocalChordAudioProcessorEditor::openVocalFileBrowser()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Select Vocal Audio File",
        juce::File::getSpecialLocation (juce::File::userMusicDirectory),
        "*.wav;*.mp3;*.flac;*.ogg;*.aiff;*.aif");

    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;
    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        const auto result = fc.getResult();
        if (result.existsAsFile())
        {
            audioProcessor.loadAndAnalyzeVocal (result);
            playBtn.setButtonText (audioProcessor.isPreviewPlaying() ? "STOP PREVIEW" : "PLAY PREVIEW");
            repaint();
        }
    });
}

void VocalChordAudioProcessorEditor::openMidiExportDialog()
{
    fileChooser = std::make_unique<juce::FileChooser> (
        "Export Chord Progression + Melody MIDI",
        juce::File::getSpecialLocation (juce::File::userDesktopDirectory).getChildFile ("VocalChordAI_Track.mid"),
        "*.mid");

    const auto flags = juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting;
    fileChooser->launchAsync (flags, [this] (const juce::FileChooser& fc)
    {
        auto result = fc.getResult();
        if (result != juce::File())
        {
            if (!result.hasFileExtension (".mid"))
                result = result.withFileExtension (".mid");
            audioProcessor.exportMidiToFile (result);
        }
    });
}

void VocalChordAudioProcessorEditor::timerCallback()
{
    if (audioProcessor.isPreviewPlaying())
        repaint (chordsPanelBounds);
}

void VocalChordAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBgDark);

    // Header
    g.setColour (kAmber);
    g.fillEllipse (18.0f, 18.0f, 12.0f, 12.0f);
    g.setColour (kTextMain);
    g.setFont (juce::Font (19.0f, juce::Font::bold));
    g.drawText ("VocalChord AI", 38, 10, 200, 24, juce::Justification::centredLeft);

    g.setColour (kTextMuted);
    g.setFont (juce::Font (11.0f, juce::Font::plain));
    g.drawText ("Vocal-to-Chord & Melody Engine  |  Mobox / Wine Optimized", 38, 32, 360, 16,
                juce::Justification::centredLeft);

    const juce::ScopedLock sl (audioProcessor.getDataLock());
    const auto& analysis = audioProcessor.getAnalysis();
    const auto& arr = audioProcessor.getArrangement();

    // Vocal Drop Zone
    const auto dz = dropZoneBounds.toFloat();
    g.setColour (isDraggingVocalOver ? juce::Colour (0xFF242D3F) : kCardBg);
    g.fillRoundedRectangle (dz, 10.0f);
    g.setColour (isDraggingVocalOver ? kAmber : kCardBorder);
    g.drawRoundedRectangle (dz, 10.0f, isDraggingVocalOver ? 2.0f : 1.0f);

    if (!analysis.valid)
    {
        g.setColour (kTextMain);
        g.setFont (juce::Font (14.5f, juce::Font::bold));
        g.drawText ("DRAG & DROP VOCAL FILE HERE  (or Tap to Browse WAV / MP3 / FLAC)",
                    dropZoneBounds.withTrimmedBottom (18), juce::Justification::centred);

        g.setColour (analysis.errorMessage.isNotEmpty() ? juce::Colour (0xFFEF4444) : kTextMuted);
        g.setFont (juce::Font (11.5f, juce::Font::plain));
        g.drawText (analysis.errorMessage.isNotEmpty()
                        ? analysis.errorMessage
                        : "Auto-detects Key/Raga, BPM & builds fitting Chord Progression + Counter-Melody",
                    dropZoneBounds.withTrimmedTop (24), juce::Justification::centred);
    }
    else
    {
        // Draw vocal waveform + pitch contour
        const auto waveArea = dropZoneBounds.reduced (14, 10).withTrimmedTop (24);
        const float binW = static_cast<float> (waveArea.getWidth()) / static_cast<float> (VocalAI::VocalAnalysisResult::kDisplayBins);
        const float midY = static_cast<float> (waveArea.getCentreY());
        const float halfH = static_cast<float> (waveArea.getHeight()) * 0.46f;

        juce::Path pitchPath;
        bool penDown = false;

        for (int b = 0; b < VocalAI::VocalAnalysisResult::kDisplayBins; ++b)
        {
            const float bx = static_cast<float> (waveArea.getX()) + b * binW;
            const float pk = analysis.waveformPeaks[static_cast<size_t> (b)] * halfH;
            g.setColour (kTeal.withAlpha (0.28f));
            g.fillRect (bx, midY - pk, std::max (1.5f, binW - 1.0f), std::max (2.0f, pk * 2.0f));

            const float pn = analysis.pitchContourNorm[static_cast<size_t> (b)];
            if (pn >= 0.0f)
            {
                const float py = static_cast<float> (waveArea.getBottom()) - pn * static_cast<float> (waveArea.getHeight());
                if (!penDown)
                {
                    pitchPath.startNewSubPath (bx + binW * 0.5f, py);
                    penDown = true;
                }
                else
                {
                    pitchPath.lineTo (bx + binW * 0.5f, py);
                }
            }
            else
            {
                penDown = false;
            }
        }

        g.setColour (kAmber);
        g.strokePath (pitchPath, juce::PathStrokeType (2.0f));

        // Top info strip inside drop zone
        const auto& detScale = VocalAI::kScales[static_cast<size_t> (analysis.detectedScaleIndex)];
        juce::String summary;
        summary << "Vocal: " << analysis.fileName
                << "   |   Detected: " << VocalAI::kRootNames[static_cast<size_t> (analysis.detectedRootPc)]
                << " " << detScale.name
                << "   |   ~" << juce::roundToInt (analysis.detectedBpm) << " BPM";

        g.setColour (kTextMain);
        g.setFont (juce::Font (12.0f, juce::Font::bold));
        g.drawText (summary, dropZoneBounds.getX() + 14, dropZoneBounds.getY() + 7,
                    dropZoneBounds.getWidth() - 28, 20, juce::Justification::centredLeft);
    }

    // Controls card
    auto ctrlCard = juce::Rectangle<float> (16.0f, 162.0f, static_cast<float> (getWidth() - 32), 182.0f);
    g.setColour (kCardBg);
    g.fillRoundedRectangle (ctrlCard, 10.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (ctrlCard, 10.0f, 1.0f);

    // Generated Chord Progression Panel
    g.setColour (kCardBg);
    g.fillRoundedRectangle (chordsPanelBounds.toFloat(), 10.0f);
    g.setColour (kCardBorder);
    g.drawRoundedRectangle (chordsPanelBounds.toFloat(), 10.0f, 1.0f);

    const int totalBars = std::max (1, static_cast<int> (arr.chords.size()));
    const double currentBeat = audioProcessor.getPlayheadBeat();
    const bool playing = audioProcessor.isPreviewPlaying();
    const int activeBarIdx = playing ? std::clamp (static_cast<int> (currentBeat / 4.0), 0, totalBars - 1) : 0;

    // Show up to 8 bars at a time (auto-pages as playhead moves through Full Vocal)
    const int pageSize = std::min (8, totalBars);
    const int pageStart = (activeBarIdx / 8) * 8;
    const int pageEnd = std::min (totalBars, pageStart + pageSize);
    const int visibleBars = std::max (1, pageEnd - pageStart);

    juce::String panelTitle = "CHORD PROGRESSION  (" + juce::String (totalBars) + " BARS @ "
                            + juce::String (juce::roundToInt (arr.bpm)) + " BPM)";
    if (totalBars > 8)
        panelTitle << "   |   SHOWING BARS " << (pageStart + 1) << "-" << pageEnd;

    g.setColour (kTextMuted);
    g.setFont (juce::Font (11.0f, juce::Font::bold));
    g.drawText (panelTitle,
                chordsPanelBounds.getX() + 14, chordsPanelBounds.getY() + 8,
                chordsPanelBounds.getWidth() - 28, 18, juce::Justification::centredLeft);

    const auto cardsArea = chordsPanelBounds.reduced (14, 12).withTrimmedTop (22);
    const int gap = 8;
    const int cardW = (cardsArea.getWidth() - gap * (visibleBars - 1)) / visibleBars;

    for (int slot = 0; slot < visibleBars; ++slot)
    {
        const int barIdx = pageStart + slot;
        const auto& ch = arr.chords[static_cast<size_t> (barIdx)];
        const bool isActiveBar = playing && (barIdx == activeBarIdx);

        juce::Rectangle<int> box (cardsArea.getX() + slot * (cardW + gap), cardsArea.getY(), cardW, cardsArea.getHeight());
        g.setColour (isActiveBar ? juce::Colour (0xFF1D3342) : juce::Colour (0xFF0E121A));
        g.fillRoundedRectangle (box.toFloat(), 7.0f);
        g.setColour (isActiveBar ? kSky : kCardBorder);
        g.drawRoundedRectangle (box.toFloat(), 7.0f, isActiveBar ? 1.8f : 1.0f);

        g.setColour (kTextMuted);
        g.setFont (juce::Font (10.0f, juce::Font::bold));
        g.drawText ("BAR " + juce::String (barIdx + 1), box.withTrimmedBottom (box.getHeight() - 18), juce::Justification::centred);

        g.setColour (isActiveBar ? kSky : kAmber);
        g.setFont (juce::Font (visibleBars >= 6 ? 16.0f : 21.0f, juce::Font::bold));
        g.drawText (ch.chordName, box.reduced (2, 14), juce::Justification::centred);

        g.setColour (kTeal);
        g.setFont (juce::Font (10.5f, juce::Font::bold));
        g.drawText ("Swara: " + ch.swaraLabel, box.withTrimmedTop (box.getHeight() - 18), juce::Justification::centred);
    }
}

void VocalChordAudioProcessorEditor::resized()
{
    // Top-right action buttons
    exportBtn.setBounds    (getWidth() - 112, 12, 96, 32);
    regenBtn.setBounds     (getWidth() - 216, 12, 96, 32);
    playBtn.setBounds      (getWidth() - 332, 12, 108, 32);
    loadVocalBtn.setBounds (getWidth() - 442, 12, 102, 32);

    dropZoneBounds = { 16, 54, getWidth() - 32, 96 };

    // Row 1: ComboBoxes
    const int row1Y = 172;
    const int gap = 12;
    const int startX = 28;
    const int usableW = getWidth() - 56;

    const int wRoot  = 110;
    const int wScale = 230;
    const int wBars  = 120;
    const int wStyle = usableW - (wRoot + wScale + wBars + gap * 3);

    int cx = startX;
    rootLabel.setBounds  (cx, row1Y, wRoot, 15);
    rootBox.setBounds    (cx, row1Y + 17, wRoot, 28);
    cx += wRoot + gap;

    scaleLabel.setBounds (cx, row1Y, wScale, 15);
    scaleBox.setBounds   (cx, row1Y + 17, wScale, 28);
    cx += wScale + gap;

    barsLabel.setBounds  (cx, row1Y, wBars, 15);
    barsBox.setBounds    (cx, row1Y + 17, wBars, 28);
    cx += wBars + gap;

    styleLabel.setBounds (cx, row1Y, wStyle, 15);
    styleBox.setBounds   (cx, row1Y + 17, wStyle, 28);

    // Row 2: 5 Knobs (BPM + 4) + MIDI Drag-and-Drop Tile on the right
    const int row2Y = 232;
    const int dragTileW = 174;
    const int knobsAreaW = usableW - dragTileW - 12;
    const int knobW = knobsAreaW / 5;

    auto placeKnob = [&] (int idx, juce::Slider& slider, juce::Label& label)
    {
        const int kx = startX + idx * knobW;
        label.setBounds  (kx, row2Y, knobW, 15);
        slider.setBounds (kx + (knobW - 88) / 2, row2Y + 16, 88, 80);
    };

    placeKnob (0, bpmSlider,        bpmLabel);
    placeKnob (1, humanizeSlider,   humanizeLabel);
    placeKnob (2, strumSlider,      strumLabel);
    placeKnob (3, melodySlider,     melodyLabel);
    placeKnob (4, previewVolSlider, previewVolLabel);

    midiDragTile.setBounds (getWidth() - 28 - dragTileW, row2Y + 14, dragTileW, 82);

    chordsPanelBounds = { 16, 356, getWidth() - 32, 148 };
}
