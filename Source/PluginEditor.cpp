#include <algorithm>
#include <cmath>
#include "PluginEditor.h"

namespace
{
    constexpr int kWinW        = 460;
    constexpr int kWinH        = 302;
    constexpr int kBarsPerPage = 8;

    const juce::Colour kBgDark    (0xff0f141b);
    const juce::Colour kCardDark  (0xff161e29);
    const juce::Colour kBorderCol (0xff2a3647);
    const juce::Colour kCyan      (0xff22d3ee); // Vocal-analyzed chord
    const juce::Colour kSkyCopy   (0xff38bdf8); // Same-melody copied chord
    const juce::Colour kAmber     (0xfffbbf24); // Phrase-end turnaround
    const juce::Colour kViolet    (0xffa78bfa); // Auto-fill gap chord
    const juce::Colour kEmerald   (0xff34d399); // Manual locked chord
    const juce::Colour kTextMain  (0xfff1f5f9);
    const juce::Colour kTextMuted (0xff94a3b8);

    juce::Colour colourForStatus (uint8_t status)
    {
        switch (status)
        {
            case VocalChordDSP::StatusVocal:      return kCyan;
            case VocalChordDSP::StatusCopy:       return kSkyCopy;
            case VocalChordDSP::StatusTurnaround: return kAmber;
            case VocalChordDSP::StatusAutoFill:   return kViolet;
            case VocalChordDSP::StatusManual:     return kEmerald;
            default:                              return juce::Colour (0xff334155);
        }
    }

    juce::String shortStatusName (uint8_t status)
    {
        switch (status)
        {
            case VocalChordDSP::StatusVocal:      return "VOCAL";
            case VocalChordDSP::StatusCopy:       return "COPY";
            case VocalChordDSP::StatusTurnaround: return "TURN";
            case VocalChordDSP::StatusAutoFill:   return "FILL";
            case VocalChordDSP::StatusManual:     return "MANUAL";
            default:                              return "READY";
        }
    }
}

// ============================================================================
// MidiDragPad (Native OLE / OS drag-and-drop straight into FL Studio 20)
// ============================================================================
MidiDragPad::MidiDragPad()
{
    setRepaintsOnMouseActivity (true);
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
}

void MidiDragPad::setStatus (int validBarCount, const juce::String& overrideMsg)
{
    if (barCount != validBarCount || toastText != overrideMsg)
    {
        barCount  = validBarCount;
        toastText = overrideMsg;
        repaint();
    }
}

void MidiDragPad::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (1.0f);
    const bool ready   = (barCount > 0);
    const bool hovered = isMouseOver();

    g.setColour (ready
                     ? (hovered ? juce::Colour (0xff12394a) : juce::Colour (0xff0e2a38))
                     : juce::Colour (0xff131a24));
    g.fillRoundedRectangle (r, 7.0f);

    // Crisp dashed border (fillPath on createDashedStroke output)
    juce::Path outline;
    outline.addRoundedRectangle (r, 7.0f);
    juce::Path dashed;
    const float dashes[2] = { 6.0f, 4.0f };
    juce::PathStrokeType (1.4f).createDashedStroke (dashed, outline, dashes, 2);
    g.setColour (ready ? (hovered ? kCyan : kCyan.withAlpha (0.72f)) : juce::Colour (0xff3a485c));
    g.fillPath (dashed);

    // Minimal 6-dot drag grip handle on left side
    const float gx = 16.0f;
    const float gy = r.getCentreY() - 6.0f;
    g.setColour (ready ? kCyan : kTextMuted);
    for (int row = 0; row < 3; ++row)
    {
        for (int col = 0; col < 2; ++col)
            g.fillEllipse (gx + static_cast<float> (col) * 5.0f, gy + static_cast<float> (row) * 5.0f, 2.8f, 2.8f);
    }

    // Center headline + compact subline
    const juce::String mainLine = toastText.isNotEmpty()
        ? toastText
        : (ready ? "DRAG MIDI TO FL STUDIO" : "PLAY VOCAL TO BUILD MIDI");

    const juce::String subLine = toastText.isNotEmpty()
        ? (ready ? (juce::String (barCount) + " bars ready - drag anytime") : "Press Play in FL Studio")
        : (ready ? (juce::String (barCount) + " bars  |  1-3-5 Piano Chords") : "Auto-analyzes bar by bar & fills gaps");

    g.setColour (ready || toastText.isNotEmpty() ? kTextMain : kTextMuted);
    g.setFont (juce::Font (12.0f, juce::Font::bold));
    g.drawText (mainLine, 34, 7, getWidth() - 44, 18, juce::Justification::centred);

    g.setColour (ready ? kCyan.withAlpha (0.90f) : juce::Colour (0xff64748b));
    g.setFont (juce::Font (9.8f, juce::Font::plain));
    g.drawText (subLine, 34, 26, getWidth() - 44, 14, juce::Justification::centred);
}

void MidiDragPad::mouseDown (const juce::MouseEvent&)
{
    dragStarted = false;
}

void MidiDragPad::mouseDrag (const juce::MouseEvent& e)
{
    if (dragStarted || e.getDistanceFromDragStart() < 4)
        return;

    dragStarted = true;
    if (onCreateTempMidiFile != nullptr)
    {
        const juce::File midFile = onCreateTempMidiFile();
        if (midFile.existsAsFile())
        {
            juce::DragAndDropContainer::performExternalDragDropOfFiles (
                juce::StringArray { midFile.getFullPathName() }, false, this);
        }
    }
}

void MidiDragPad::mouseUp (const juce::MouseEvent&)
{
    if (! dragStarted && onClickedWithoutDrag != nullptr)
        onClickedWithoutDrag();
    dragStarted = false;
}

// ============================================================================
// VocalChordAudioProcessorEditor (Clean & Simple UI)
// ============================================================================
VocalChordAudioProcessorEditor::VocalChordAudioProcessorEditor (VocalChordAudioProcessor& p)
    : AudioProcessorEditor (&p), audioProcessor (p)
{
    setSize (kWinW, kWinH);

    auto styleBtn = [] (juce::TextButton& b, juce::Colour bg, juce::Colour txt)
    {
        b.setColour (juce::TextButton::buttonColourId,   bg);
        b.setColour (juce::TextButton::buttonOnColourId, bg.brighter (0.14f));
        b.setColour (juce::TextButton::textColourOffId,  txt);
        b.setColour (juce::TextButton::textColourOnId,   txt);
    };

    auto styleCombo = [] (juce::ComboBox& box)
    {
        box.setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff1f2937));
        box.setColour (juce::ComboBox::outlineColourId,    juce::Colour (0xff334155));
        box.setColour (juce::ComboBox::textColourId,       kTextMain);
        box.setColour (juce::ComboBox::arrowColourId,      kTextMuted);
    };

    // Header buttons
    styleBtn (autoKeyBtn, juce::Colour (0xff1e293b), kCyan);
    styleBtn (clearBtn,   juce::Colour (0xff361c24), juce::Colour (0xfffca5a5));

    autoKeyBtn.onClick = [this]()
    {
        int r = 0, s = 0;
        if (audioProcessor.runAutoKeyDetect (r, s))
        {
            const juce::String keyName = juce::String (VocalChordDSP::getNoteName (r))
                                       + (s == 0 ? " Major" : " Minor");
            setToast ("Key: " + keyName);
            repaint();
        }
        else
        {
            setToast ("Sing/play ~2s first");
        }
    };

    clearBtn.onClick = [this]()
    {
        audioProcessor.clearAllBars();
        pageIndex = 0;
        setToast ("Cleared");
        repaint();
    };

    addAndMakeVisible (autoKeyBtn);
    addAndMakeVisible (clearBtn);

    // Key dropdowns (Root & Scale)
    const juce::StringArray roots { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    for (int i = 0; i < roots.size(); ++i) rootBox.addItem (roots[i], i + 1);
    styleCombo (rootBox);
    addAndMakeVisible (rootBox);

    rootLabel.setText ("ROOT", juce::dontSendNotification);
    rootLabel.setFont (juce::Font (9.0f, juce::Font::bold));
    rootLabel.setColour (juce::Label::textColourId, kTextMuted);
    addAndMakeVisible (rootLabel);

    const juce::StringArray scales {
        "Major", "Minor", "Harmonic Min", "Dorian", "Phrygian", "Lydian", "Mixolydian"
    };
    for (int i = 0; i < scales.size(); ++i) scaleBox.addItem (scales[i], i + 1);
    styleCombo (scaleBox);
    addAndMakeVisible (scaleBox);

    scaleLabel.setText ("SCALE", juce::dontSendNotification);
    scaleLabel.setFont (juce::Font (9.0f, juce::Font::bold));
    scaleLabel.setColour (juce::Label::textColourId, kTextMuted);
    addAndMakeVisible (scaleLabel);

    // Paging arrows for the 8-bar strip
    styleBtn (prevPageBtn, juce::Colour (0xff1a2230), kTextMuted);
    styleBtn (nextPageBtn, juce::Colour (0xff1a2230), kTextMuted);

    prevPageBtn.onClick = [this]()
    {
        if (pageIndex > 0)
        {
            --pageIndex;
            repaint (barStripRect);
        }
    };

    nextPageBtn.onClick = [this]()
    {
        const int maxPages = VocalChordAudioProcessor::kMaxBars / kBarsPerPage;
        if (pageIndex + 1 < maxPages)
        {
            ++pageIndex;
            repaint (barStripRect);
        }
    };

    addAndMakeVisible (prevPageBtn);
    addAndMakeVisible (nextPageBtn);

    // Drag MIDI Pad + Save Export Button
    dragPad.onCreateTempMidiFile = [this]() { return writeTempMidiForDrag(); };
    dragPad.onClickedWithoutDrag = [this]()
    {
        if (audioProcessor.hasAnyBarChord())
            setToast ("Hold & drag into FL Studio");
        else
            setToast ("Play vocal in FL Studio first");
    };
    addAndMakeVisible (dragPad);

    styleBtn (exportMidBtn, juce::Colour (0xff0e7490), juce::Colours::white);
    exportMidBtn.onClick = [this]() { triggerSaveMidi(); };
    addAndMakeVisible (exportMidBtn);

    // Minimal footer controls: Pattern, Octave, Piano level slider
    const juce::StringArray patterns { "Block 1-3-5", "Arp 1-3-5", "Pulse 1-3-5" };
    for (int i = 0; i < patterns.size(); ++i) patternBox.addItem (patterns[i], i + 1);
    styleCombo (patternBox);
    addAndMakeVisible (patternBox);

    const juce::StringArray octaves { "Oct 3", "Oct 4", "Oct 5" };
    for (int i = 0; i < octaves.size(); ++i) octaveBox.addItem (octaves[i], i + 1);
    styleCombo (octaveBox);
    addAndMakeVisible (octaveBox);

    pianoLabel.setText ("PIANO", juce::dontSendNotification);
    pianoLabel.setFont (juce::Font (9.5f, juce::Font::bold));
    pianoLabel.setColour (juce::Label::textColourId, kTextMuted);
    pianoLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (pianoLabel);

    pianoVolSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    pianoVolSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 40, 18);
    pianoVolSlider.setTextValueSuffix ("%");
    pianoVolSlider.setColour (juce::Slider::backgroundColourId,     juce::Colour (0xff1f2937));
    pianoVolSlider.setColour (juce::Slider::trackColourId,          kCyan);
    pianoVolSlider.setColour (juce::Slider::thumbColourId,          juce::Colours::white);
    pianoVolSlider.setColour (juce::Slider::textBoxTextColourId,    kTextMain);
    pianoVolSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    addAndMakeVisible (pianoVolSlider);

    // Live re-harmonize whenever user switches Root, Scale, or Octave
    auto onKeyChanged = [this]()
    {
        const int r = std::max (0, rootBox.getSelectedId() - 1);
        const int s = std::max (0, scaleBox.getSelectedId() - 1);
        const int o = 3 + std::max (0, octaveBox.getSelectedId() - 1);
        audioProcessor.runFullSongReanalyze (r, s, o);
        repaint();
    };
    rootBox.onChange   = onKeyChanged;
    scaleBox.onChange  = onKeyChanged;
    octaveBox.onChange = onKeyChanged;

    // Attach APVTS
    rootAttach     = std::make_unique<ComboAttach>  (audioProcessor.apvts, "root",     rootBox);
    scaleAttach    = std::make_unique<ComboAttach>  (audioProcessor.apvts, "scale",    scaleBox);
    patternAttach  = std::make_unique<ComboAttach>  (audioProcessor.apvts, "pattern",  patternBox);
    octaveAttach   = std::make_unique<ComboAttach>  (audioProcessor.apvts, "octave",   octaveBox);
    pianoVolAttach = std::make_unique<SliderAttach> (audioProcessor.apvts, "pianoVol", pianoVolSlider);

    buildStaticBackground();
    startTimerHz (20);
}

VocalChordAudioProcessorEditor::~VocalChordAudioProcessorEditor()
{
    stopTimer();
}

void VocalChordAudioProcessorEditor::setToast (const juce::String& msg, int ticks)
{
    toastMsg   = msg;
    toastTicks = ticks;
    dragPad.setStatus (cachedValidCnt, toastMsg);
}

juce::File VocalChordAudioProcessorEditor::writeTempMidiForDrag()
{
    if (! audioProcessor.hasAnyBarChord())
    {
        setToast ("Play vocal first!");
        return {};
    }

    const auto midiData = audioProcessor.buildExportMidiBytes();
    if (midiData.empty())
    {
        setToast ("No chords to drag");
        return {};
    }

    const auto tempDir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("VocalChord135");
    tempDir.createDirectory();

    // Remove stale temp files older than 1 hour so disk stays clean
    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::hours (1.0);
    for (const auto& old : tempDir.findChildFiles (juce::File::findFiles, false, "*.mid"))
    {
        if (old.getLastModificationTime() < cutoff)
            old.deleteFile();
    }

    const auto outFile = tempDir.getChildFile (audioProcessor.getSuggestedMidiFileName (true));
    if (outFile.replaceWithData (midiData.data(), midiData.size()))
    {
        setToast ("Dragging " + outFile.getFileName());
        return outFile;
    }

    setToast ("Temp MIDI write failed");
    return {};
}

void VocalChordAudioProcessorEditor::triggerSaveMidi()
{
    if (! audioProcessor.hasAnyBarChord())
    {
        setToast ("Play vocal or click a bar first");
        return;
    }

    const auto midiData = audioProcessor.buildExportMidiBytes();
    const auto defaultFile = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                 .getChildFile (audioProcessor.getSuggestedMidiFileName (false));

    activeFileChooser = std::make_unique<juce::FileChooser> (
        "Export 1-3-5 Piano Chords MIDI", defaultFile, "*.mid");

    activeFileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                                    [this, midiData] (const juce::FileChooser& fc)
                                    {
                                        auto file = fc.getResult();
                                        if (file != juce::File{})
                                        {
                                            if (! file.hasFileExtension (".mid"))
                                                file = file.withFileExtension (".mid");
                                            if (file.replaceWithData (midiData.data(), midiData.size()))
                                                setToast ("Saved: " + file.getFileName());
                                            else
                                                setToast ("Error saving MIDI");
                                        }
                                    });
}

void VocalChordAudioProcessorEditor::buildStaticBackground()
{
    cachedBg = juce::Image (juce::Image::ARGB, kWinW, kWinH, true);
    juce::Graphics g (cachedBg);

    g.fillAll (kBgDark);

    // Compact header bar
    g.setColour (juce::Colour (0xff141b25));
    g.fillRect (0, 0, kWinW, 42);
    g.setColour (kBorderCol);
    g.drawHorizontalLine (42, 0.0f, static_cast<float> (kWinW));

    g.setColour (kTextMain);
    g.setFont (juce::Font (16.5f, juce::Font::bold));
    g.drawText ("VOCAL CHORD", 16, 0, 130, 42, juce::Justification::centredLeft);

    g.setColour (juce::Colour (0xff164e63));
    g.fillRoundedRectangle (148.0f, 13.0f, 44.0f, 16.0f, 8.0f);
    g.setColour (kCyan);
    g.setFont (juce::Font (9.2f, juce::Font::bold));
    g.drawText ("1-3-5", 148, 13, 44, 16, juce::Justification::centred);
}

void VocalChordAudioProcessorEditor::drawMainCard (juce::Graphics& g) const
{
    const auto r = mainCardRect.toFloat();
    g.setColour (kCardDark);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (kBorderCol);
    g.drawRoundedRectangle (r, 8.0f, 1.0f);

    // Subtle vertical divider between Key selectors and Active Chord display
    g.setColour (kBorderCol);
    g.drawLine (196.0f, r.getY() + 14.0f, 196.0f, r.getBottom() - 14.0f, 1.0f);

    // Live transport & vocal dot under Root/Scale
    g.setColour (cachedVoiced ? kCyan : (cachedPlaying ? kEmerald : juce::Colour (0xff475569)));
    g.fillEllipse (28.0f, 111.0f, 8.0f, 8.0f);

    const juce::String trLine = "BAR " + juce::String (cachedBar + 1)
                              + "  |  " + juce::String (static_cast<int> (std::lround (cachedBpm))) + " BPM";
    g.setColour (cachedPlaying ? kEmerald : kTextMuted);
    g.setFont (juce::Font (10.0f, juce::Font::bold));
    g.drawText (trLine, 42, 107, 142, 16, juce::Justification::centredLeft);

    // Active chord symbol + 1-3-5 notes + tiny status badge
    const juce::Colour stCol = colourForStatus (cachedActiveChord.status);
    const juce::String stTxt = shortStatusName (cachedActiveChord.status);

    g.setColour (stCol.withAlpha (0.20f));
    g.fillRoundedRectangle (380.0f, 57.0f, 54.0f, 15.0f, 7.5f);
    g.setColour (stCol.withAlpha (0.65f));
    g.drawRoundedRectangle (380.0f, 57.0f, 54.0f, 15.0f, 7.5f, 0.9f);
    g.setColour (stCol);
    g.setFont (juce::Font (8.2f, juce::Font::bold));
    g.drawText (stTxt, 380, 57, 54, 15, juce::Justification::centred);

    g.setColour (kTextMain);
    g.setFont (juce::Font (34.0f, juce::Font::bold));
    g.drawText (VocalChordDSP::getChordSymbol (cachedActiveChord), 210, 62, 220, 40, juce::Justification::centred);

    const juce::String notesTxt = cachedActiveChord.isValid()
        ? juce::String (VocalChordDSP::getChordNotesText (cachedActiveChord))
        : "Play vocal to detect";
    g.setColour (cachedActiveChord.isValid() ? kCyan : kTextMuted);
    g.setFont (juce::Font (11.0f, juce::Font::bold));
    g.drawText (notesTxt, 210, 105, 220, 16, juce::Justification::centred);

    // Slim bar progress strip at bottom inside card
    g.setColour (juce::Colour (0xff0b1016));
    g.fillRect (r.getX() + 1.0f, r.getBottom() - 4.0f, r.getWidth() - 2.0f, 3.0f);
    if (cachedPlaying)
    {
        g.setColour (kCyan);
        g.fillRect (r.getX() + 1.0f, r.getBottom() - 4.0f, (r.getWidth() - 2.0f) * std::clamp (cachedBarProg, 0.0f, 1.0f), 3.0f);
    }
}

void VocalChordAudioProcessorEditor::drawBarStrip (juce::Graphics& g) const
{
    const int startBar = pageIndex * kBarsPerPage;

    for (int i = 0; i < kBarsPerPage; ++i)
    {
        const int barIdx = startBar + i;
        const auto tile  = barTiles[i];
        const auto tf    = tile.toFloat();
        const auto c     = audioProcessor.getBarChord (barIdx);
        const bool isNow = (barIdx == cachedBar && cachedPlaying);
        const juce::Colour accent = colourForStatus (c.status);

        g.setColour (isNow ? juce::Colour (0xff1d2d3f) : kCardDark);
        g.fillRoundedRectangle (tf, 5.0f);

        if (c.isValid())
        {
            g.setColour (accent);
            g.fillRoundedRectangle (tf.getX(), tf.getY(), tf.getWidth(), 3.0f, 1.5f);
        }

        g.setColour (isNow ? kCyan : (c.isValid() ? accent.withAlpha (0.50f) : kBorderCol));
        g.drawRoundedRectangle (tf, 5.0f, isNow ? 1.5f : 0.9f);

        g.setColour (isNow ? kCyan : kTextMuted);
        g.setFont (juce::Font (8.5f, juce::Font::bold));
        g.drawText (juce::String (barIdx + 1), tile.getX() + 4, tile.getY() + 5, 22, 10, juce::Justification::centredLeft);

        g.setColour (c.isValid() ? kTextMain : juce::Colour (0xff475569));
        g.setFont (juce::Font (13.5f, juce::Font::bold));
        g.drawText (VocalChordDSP::getChordSymbol (c), tile.getX(), tile.getY() + 18, tile.getWidth(), 22, juce::Justification::centred);
    }
}

void VocalChordAudioProcessorEditor::paint (juce::Graphics& g)
{
    if (cachedBg.isValid())
        g.drawImageAt (cachedBg, 0, 0);

    drawMainCard (g);
    drawBarStrip (g);
}

void VocalChordAudioProcessorEditor::resized()
{
    autoKeyBtn.setBounds (304, 9, 80, 24);
    clearBtn.setBounds   (390, 9, 54, 24);

    mainCardRect = { 16, 50, kWinW - 32, 86 };

    rootLabel.setBounds  (28, 59, 54, 12);
    rootBox.setBounds    (28, 73, 56, 24);
    scaleLabel.setBounds (90, 59, 94, 12);
    scaleBox.setBounds   (90, 73, 96, 24);

    barStripRect = { 16, 146, kWinW - 32, 50 };
    prevPageBtn.setBounds (16,  146, 20, 50);
    nextPageBtn.setBounds (424, 146, 20, 50);

    const int startX = 40;
    const int tileW  = 44;
    const int gap    = 4;
    for (int i = 0; i < kBarsPerPage; ++i)
        barTiles[i] = { startX + i * (tileW + gap), 146, tileW, 50 };

    dragPad.setBounds      (16,  206, 294, 48);
    exportMidBtn.setBounds (318, 206, 126, 48);

    patternBox.setBounds     (16,  264, 104, 26);
    octaveBox.setBounds      (128, 264, 68,  26);
    pianoLabel.setBounds     (204, 264, 42,  26);
    pianoVolSlider.setBounds (250, 264, 194, 26);
}

void VocalChordAudioProcessorEditor::showBarMenu (int barIdx, juce::Rectangle<int> anchor)
{
    const int rootPc   = std::max (0, rootBox.getSelectedId() - 1);
    const int scaleIdx = std::max (0, scaleBox.getSelectedId() - 1);
    const int octave   = 3 + std::max (0, octaveBox.getSelectedId() - 1);
    const auto pcts    = audioProcessor.getBarMatchPcts (barIdx, rootPc, scaleIdx);
    const bool hasVoc  = audioProcessor.hasBarVocalData (barIdx);
    const auto cur     = audioProcessor.getBarChord (barIdx);

    juce::PopupMenu menu;
    menu.addSectionHeader ("Bar " + juce::String (barIdx + 1) + "  (1-3-5)");

    for (int deg = 0; deg < 7; ++deg)
    {
        const auto tri = VocalChordDSP::buildTriad (rootPc, scaleIdx, deg, octave, VocalChordDSP::StatusManual);
        const juce::String lbl = juce::String (VocalChordDSP::getChordSymbol (tri))
                               + "  (" + VocalChordDSP::getChordNotesText (tri) + ")"
                               + (hasVoc ? ("  -  " + juce::String (pcts[static_cast<size_t> (deg)]) + "%") : "");
        menu.addItem (100 + deg, lbl, true, cur.isValid() && static_cast<int> (cur.degree) == deg);
    }

    menu.addSeparator();
    if (audioProcessor.getBarManualDegree (barIdx) >= 0)
        menu.addItem (200, "Auto Vocal Analysis");
    menu.addItem (201, "Clear Bar");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                            .withTargetScreenArea (localAreaToGlobal (anchor)),
                        [this, barIdx] (int result)
                        {
                            if (result >= 100 && result < 107)
                                audioProcessor.setBarManualChord (barIdx, result - 100);
                            else if (result == 200)
                                audioProcessor.unlockBarToVocal (barIdx);
                            else if (result == 201)
                                audioProcessor.clearSingleBar (barIdx);
                            repaint();
                        });
}

void VocalChordAudioProcessorEditor::mouseDown (const juce::MouseEvent& e)
{
    const auto pos = e.getPosition();
    const int startBar = pageIndex * kBarsPerPage;

    for (int i = 0; i < kBarsPerPage; ++i)
    {
        if (barTiles[i].contains (pos))
        {
            const int barIdx = startBar + i;
            if (e.mods.isRightButtonDown())
                showBarMenu (barIdx, barTiles[i]);
            else
                audioProcessor.cycleBarCandidate (barIdx);

            const auto updated = audioProcessor.getBarChord (barIdx);
            setToast ("Bar " + juce::String (barIdx + 1) + ": " + VocalChordDSP::getChordSymbol (updated));
            repaint (barStripRect);
            return;
        }
    }
}

void VocalChordAudioProcessorEditor::timerCallback()
{
    cachedBar      = audioProcessor.uiCurrentBar.load (std::memory_order_relaxed);
    cachedBarProg  = audioProcessor.uiBarProgress.load (std::memory_order_relaxed);
    cachedBpm      = audioProcessor.uiCurrentBpm.load (std::memory_order_relaxed);
    cachedPlaying  = audioProcessor.uiIsPlaying.load (std::memory_order_relaxed);
    cachedVoiced   = audioProcessor.uiIsVoiced.load (std::memory_order_relaxed);
    cachedValidCnt = audioProcessor.getValidBarCount();
    cachedActiveChord = VocalChordDSP::BarChord::unpack (audioProcessor.uiActiveChord.load (std::memory_order_relaxed));

    if (cachedPlaying)
    {
        const int targetPage = std::clamp (cachedBar / kBarsPerPage, 0,
                                           (VocalChordAudioProcessor::kMaxBars / kBarsPerPage) - 1);
        if (targetPage != pageIndex)
            pageIndex = targetPage;
    }

    if (toastTicks > 0)
    {
        if (--toastTicks == 0)
            toastMsg.clear();
    }

    dragPad.setStatus (cachedValidCnt, toastMsg);
    repaint (mainCardRect);
    repaint (barStripRect);
}
