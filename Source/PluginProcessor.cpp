#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "PluginProcessor.h"
#include "PluginEditor.h"

VocalChordAudioProcessor::VocalChordAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createParameterLayout())
{
    rootParam       = apvts.getRawParameterValue ("root");
    scaleParam      = apvts.getRawParameterValue ("scale");
    patternParam    = apvts.getRawParameterValue ("pattern");
    octaveParam     = apvts.getRawParameterValue ("octave");
    syncModeParam   = apvts.getRawParameterValue ("syncMode");
    copyMelParam    = apvts.getRawParameterValue ("copyMel");
    turnaroundParam = apvts.getRawParameterValue ("turnaround");
    vocalVolParam   = apvts.getRawParameterValue ("vocalVol");
    pianoVolParam   = apvts.getRawParameterValue ("pianoVol");
    gateDbParam     = apvts.getRawParameterValue ("gateDb");
    freeBpmParam    = apvts.getRawParameterValue ("freeBpm");

    for (int i = 0; i < kMaxBars; ++i)
    {
        const size_t idx = static_cast<size_t> (i);
        barChords[idx].store (0u, std::memory_order_relaxed);
        barRefIdx[idx].store (-1, std::memory_order_relaxed);
        barManualDeg[idx].store (-1, std::memory_order_relaxed);
        barTop3[idx][0].store (0, std::memory_order_relaxed);
        barTop3[idx][1].store (3, std::memory_order_relaxed);
        barTop3[idx][2].store (4, std::memory_order_relaxed);

        for (int pc = 0; pc < 12; ++pc)
            savedBarHist[idx][static_cast<size_t> (pc)].store (0.0f, std::memory_order_relaxed);
        for (int q = 0; q < 4; ++q)
            savedBeatDom[idx][static_cast<size_t> (q)].store (-1, std::memory_order_relaxed);
        savedFirstStrong[idx].store (-1, std::memory_order_relaxed);
        savedDominant[idx].store (-1, std::memory_order_relaxed);
        savedTotalW[idx].store (0.0f, std::memory_order_relaxed);
        savedVoicedFrames[idx].store (0, std::memory_order_relaxed);
    }
    for (int pc = 0; pc < 12; ++pc)
        globalKeyHist[static_cast<size_t> (pc)].store (0.0f, std::memory_order_relaxed);
}

juce::AudioProcessorValueTreeState::ParameterLayout VocalChordAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "root", 1 },
        "Root Key",
        juce::StringArray { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" },
        0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "scale", 1 },
        "Scale",
        juce::StringArray {
            "Major (Bilawal)",
            "Minor (Asavari)",
            "Harmonic Minor",
            "Dorian (Kafi)",
            "Phrygian (Bhairavi)",
            "Lydian (Kalyan)",
            "Mixolydian (Khamaj)"
        },
        1)); // Default Natural Minor (easy G/A/C/D minor workflows)

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "pattern", 1 },
        "1-3-5 Pattern",
        juce::StringArray { "Block 1-3-5", "Arp 1-3-5", "Pulse 1-3-5" },
        0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "octave", 1 },
        "Piano Octave",
        juce::StringArray { "C3 (Warm)", "C4 (Mid)", "C5 (Bright)" },
        0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { "syncMode", 1 },
        "Clock Mode",
        juce::StringArray { "DAW Sync", "Free Run" },
        0));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "copyMel", 1 },
        "Same-Melody Copy",
        true));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { "turnaround", 1 },
        "Phrase-End Turnaround",
        true));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "vocalVol", 1 },
        "Vocal Level",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
        100.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "pianoVol", 1 },
        "Piano Level",
        juce::NormalisableRange<float> (0.0f, 100.0f, 1.0f),
        70.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "gateDb", 1 },
        "Vocal Gate",
        juce::NormalisableRange<float> (-70.0f, -20.0f, 1.0f),
        -48.0f));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { "freeBpm", 1 },
        "Free BPM",
        juce::NormalisableRange<float> (60.0f, 180.0f, 1.0f),
        120.0f));

    return { params.begin(), params.end() };
}

void VocalChordAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    juce::ignoreUnused (samplesPerBlock);
    currentSampleRate = (sampleRate > 8000.0) ? sampleRate : 44100.0;
    dsp.prepare (currentSampleRate);
    piano.prepare (currentSampleRate);
    resetBarAccumulator();
    activeBarIdx        = -1;
    lastStepInBar       = -1;
    wasTransportPlaying = false;
    soundingNotes.fill (-1);
    soundingCount       = 0;
    setLatencySamples (0);
}

void VocalChordAudioProcessor::releaseResources()
{
    dsp.resetTracker();
    piano.allNotesOff();
    soundingNotes.fill (-1);
    soundingCount = 0;
}

bool VocalChordAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto mainIn  = layouts.getMainInputChannelSet();
    const auto mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono() && mainOut != juce::AudioChannelSet::stereo())
        return false;

    return mainIn == mainOut;
}

void VocalChordAudioProcessor::resetBarAccumulator() noexcept
{
    curBarHist.fill (0.0f);
    for (auto& bh : curBeatHist)
        bh.fill (0.0f);
    curBarTotalWeight   = 0.0f;
    curBarVoicedFrames  = 0;
    curBarFirstStrongPc = -1;
    barEarlyPeekDone    = false;
}

void VocalChordAudioProcessor::saveAccumulatorToBar (int barIdx) noexcept
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;

    const size_t idx = static_cast<size_t> (barIdx);
    int bestPc = -1;
    float bestW = 0.0f;

    for (int pc = 0; pc < 12; ++pc)
    {
        const float w = curBarHist[static_cast<size_t> (pc)];
        savedBarHist[idx][static_cast<size_t> (pc)].store (w, std::memory_order_relaxed);
        if (w > bestW)
        {
            bestW = w;
            bestPc = pc;
        }
    }

    for (int q = 0; q < 4; ++q)
    {
        int qBestPc = -1;
        float qBestW = 0.2f; // require minimal energy in quarter segment
        for (int pc = 0; pc < 12; ++pc)
        {
            const float qw = curBeatHist[static_cast<size_t> (q)][static_cast<size_t> (pc)];
            if (qw > qBestW)
            {
                qBestW = qw;
                qBestPc = pc;
            }
        }
        savedBeatDom[idx][static_cast<size_t> (q)].store (static_cast<int8_t> (qBestPc), std::memory_order_relaxed);
    }

    savedFirstStrong[idx].store (static_cast<int8_t> (curBarFirstStrongPc), std::memory_order_relaxed);
    savedDominant[idx].store    (static_cast<int8_t> (bestPc), std::memory_order_relaxed);
    savedTotalW[idx].store      (curBarTotalWeight, std::memory_order_relaxed);
    savedVoicedFrames[idx].store (curBarVoicedFrames, std::memory_order_relaxed);
}

VocalChordDSP::BarAnalysis VocalChordAudioProcessor::loadBarAnalysis (int barIdx) const noexcept
{
    VocalChordDSP::BarAnalysis ba;
    if (barIdx < 0 || barIdx >= kMaxBars)
        return ba;

    const size_t idx = static_cast<size_t> (barIdx);
    for (int pc = 0; pc < 12; ++pc)
        ba.hist[static_cast<size_t> (pc)] = savedBarHist[idx][static_cast<size_t> (pc)].load (std::memory_order_relaxed);
    for (int q = 0; q < 4; ++q)
        ba.beatDomPc[static_cast<size_t> (q)] = static_cast<int> (savedBeatDom[idx][static_cast<size_t> (q)].load (std::memory_order_relaxed));

    ba.firstStrongPc = static_cast<int> (savedFirstStrong[idx].load (std::memory_order_relaxed));
    ba.dominantPc    = static_cast<int> (savedDominant[idx].load (std::memory_order_relaxed));
    ba.totalWeight   = savedTotalW[idx].load (std::memory_order_relaxed);
    ba.voicedFrames  = savedVoicedFrames[idx].load (std::memory_order_relaxed);
    return ba;
}

void VocalChordAudioProcessor::storeSolveResults (const std::vector<VocalChordDSP::BarSolveInfo>& solved) noexcept
{
    const int limit = std::min (kMaxBars, static_cast<int> (solved.size()));
    for (int i = 0; i < limit; ++i)
    {
        const size_t idx = static_cast<size_t> (i);
        const auto& info = solved[idx];
        barChords[idx].store (info.chord.pack(), std::memory_order_relaxed);
        barRefIdx[idx].store (static_cast<int8_t> (std::clamp (info.refBarIdx, -1, 127)), std::memory_order_relaxed);
        barTop3[idx][0].store (static_cast<uint8_t> (std::clamp (info.topDegrees[0], 0, 6)), std::memory_order_relaxed);
        barTop3[idx][1].store (static_cast<uint8_t> (std::clamp (info.topDegrees[1], 0, 6)), std::memory_order_relaxed);
        barTop3[idx][2].store (static_cast<uint8_t> (std::clamp (info.topDegrees[2], 0, 6)), std::memory_order_relaxed);
    }
    refreshBarCounts();
}

void VocalChordAudioProcessor::refreshBarCounts() noexcept
{
    int vocalCnt = 0;
    int copyCnt  = 0;
    int turnCnt  = 0;
    for (int i = 0; i < kMaxBars; ++i)
    {
        const auto c = VocalChordDSP::BarChord::unpack (barChords[static_cast<size_t> (i)].load (std::memory_order_relaxed));
        if (c.status == VocalChordDSP::StatusVocal || c.status == VocalChordDSP::StatusManual) ++vocalCnt;
        else if (c.status == VocalChordDSP::StatusCopy)                                        ++copyCnt;
        else if (c.status == VocalChordDSP::StatusTurnaround)                                  ++turnCnt;
    }
    uiTotalVocalBars.store (vocalCnt, std::memory_order_relaxed);
    uiCopyBars.store       (copyCnt,  std::memory_order_relaxed);
    uiTurnBars.store       (turnCnt,  std::memory_order_relaxed);
}

void VocalChordAudioProcessor::updateActiveChordTelemetry (const VocalChordDSP::BarChord& c, int refIdx) noexcept
{
    uiActiveChord.store  (c.pack(), std::memory_order_relaxed);
    uiActiveRefIdx.store (refIdx,   std::memory_order_relaxed);
}

void VocalChordAudioProcessor::stopActiveNotes (juce::MidiBuffer& midiOut, int sampleOffset)
{
    for (int i = 0; i < soundingCount; ++i)
    {
        const int n = soundingNotes[static_cast<size_t> (i)];
        if (n >= 0)
        {
            piano.noteOff (n);
            midiOut.addEvent (juce::MidiMessage::noteOff (1, n), sampleOffset);
        }
        soundingNotes[static_cast<size_t> (i)] = -1;
    }
    soundingCount = 0;
}

void VocalChordAudioProcessor::triggerPatternStep (int stepInBar,
                                                   int totalSteps,
                                                   int patternMode,
                                                   const VocalChordDSP::BarChord& chord,
                                                   juce::MidiBuffer& midiOut,
                                                   int sampleOffset)
{
    if (! chord.isValid())
        return;

    const int notes[3] = {
        static_cast<int> (chord.note1),
        static_cast<int> (chord.note3),
        static_cast<int> (chord.note5)
    };

    if (patternMode == VocalChordDSP::PatternArp)
    {
        stopActiveNotes (midiOut, sampleOffset);
        static constexpr int kArpIdx[4] = { 0, 1, 2, 1 };
        const int n = notes[kArpIdx[stepInBar % 4]];
        const float velF = (stepInBar == 0) ? 0.88f : 0.72f;
        const auto velM  = static_cast<juce::uint8> (std::lround (velF * 112.0f));
        piano.noteOn (n, velF);
        midiOut.addEvent (juce::MidiMessage::noteOn (1, n, velM), sampleOffset);
        soundingNotes[0] = n;
        soundingCount    = 1;
    }
    else if (patternMode == VocalChordDSP::PatternPulse)
    {
        stopActiveNotes (midiOut, sampleOffset);
        const float velF = (stepInBar == 0) ? 0.86f : ((stepInBar == totalSteps / 2) ? 0.74f : 0.60f);
        const auto velM  = static_cast<juce::uint8> (std::lround (velF * 110.0f));
        for (int i = 0; i < 3; ++i)
        {
            piano.noteOn (notes[i], velF);
            midiOut.addEvent (juce::MidiMessage::noteOn (1, notes[i], velM), sampleOffset);
            soundingNotes[static_cast<size_t> (i)] = notes[i];
        }
        soundingCount = 3;
    }
    else // PatternBlock: pure 3-note 1-3-5 triad held cleanly through the bar
    {
        if (stepInBar == 0)
        {
            stopActiveNotes (midiOut, sampleOffset);
            const float velF = 0.82f;
            const auto velM  = static_cast<juce::uint8> (92);
            for (int i = 0; i < 3; ++i)
            {
                piano.noteOn (notes[i], velF);
                midiOut.addEvent (juce::MidiMessage::noteOn (1, notes[i], velM), sampleOffset);
                soundingNotes[static_cast<size_t> (i)] = notes[i];
            }
            soundingCount = 3;
        }
    }
}

void VocalChordAudioProcessor::finalizeCurrentBar (int barIdx, int rootPc, int scaleIdx, int octave,
                                                   bool sameMelOn, bool turnOn)
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;

    const size_t idx = static_cast<size_t> (barIdx);
    highestBarTouched = std::max (highestBarTouched, barIdx);

    const int manDeg = static_cast<int> (barManualDeg[idx].load (std::memory_order_relaxed));
    if (manDeg >= 0)
    {
        if (curBarVoicedFrames >= 12 && curBarTotalWeight >= 1.2f)
            saveAccumulatorToBar (barIdx);
        lastVocalDegree    = manDeg;
        consecutiveGapBars = 0;
        return;
    }

    // Did this bar contain clean, reliable vocal singing?
    if (curBarVoicedFrames >= 12 && curBarTotalWeight >= 1.2f)
    {
        saveAccumulatorToBar (barIdx);
        const auto ba = loadBarAnalysis (barIdx);

        std::array<float, 7> scores {};
        std::array<int, 3>   top3 {};
        std::array<uint8_t, 7> matchPcts {};
        VocalChordDSP::scoreDegreesForBar (ba, rootPc, scaleIdx, lastVocalDegree, scores, top3, matchPcts);

        int chosenDeg        = top3[0];
        uint8_t chosenStatus = VocalChordDSP::StatusVocal;
        int refIdx           = -1;

        // Live Rule A: Same-Melody Copy check against previous vocal bars (prefer i-2, i-4, i-8)
        if (sameMelOn && barIdx >= 2)
        {
            float bestSim = 0.0f;
            int   bestRef = -1;

            auto checkRef = [&] (int j)
            {
                if (j < 0 || j >= barIdx) return;
                const auto rc = getBarChord (j);
                if (! rc.isVocalAnchor()) return;
                if (rc.status == VocalChordDSP::StatusTurnaround && ((barIdx % 4) != 3)) return;
                const auto rba = loadBarAnalysis (j);
                if (! rba.hasVocal()) return;

                float sim = VocalChordDSP::computeMelodySimilarity (ba, rba);
                if ((barIdx - j) == 2 || (barIdx - j) == 4 || (barIdx - j) == 8)
                    sim += 0.03f;

                if (sim >= 0.80f && sim > bestSim)
                {
                    bestSim = sim;
                    bestRef = j;
                }
            };

            checkRef (barIdx - 2);
            checkRef (barIdx - 4);
            checkRef (barIdx - 8);
            for (int j = 0; j < barIdx; ++j)
                checkRef (j);

            if (bestRef >= 0)
            {
                const int refDeg = static_cast<int> (getBarChord (bestRef).degree);
                if (matchPcts[static_cast<size_t> (refDeg)] >= 42)
                {
                    chosenDeg    = refDeg;
                    chosenStatus = VocalChordDSP::StatusCopy;
                    refIdx       = bestRef;
                }
            }
        }

        // Live Rule B: Phrase-End Turnaround Variation (Bar 4, 8, 12, ... -> prefer v/V if repeating VI/IV)
        if (turnOn && ((barIdx % 4) == 3))
        {
            const int twoAgoDeg = (barIdx >= 2 && getBarChord (barIdx - 2).isVocalAnchor())
                ? static_cast<int> (getBarChord (barIdx - 2).degree)
                : -1;
            const int domDeg = 4;
            const float bestSc = scores[static_cast<size_t> (chosenDeg)];
            const float domSc  = scores[static_cast<size_t> (domDeg)];

            const bool repeatsNonTonic = (twoAgoDeg >= 0 && twoAgoDeg != 0 && chosenDeg == twoAgoDeg);
            const bool domFitsWell     = (matchPcts[static_cast<size_t> (domDeg)] >= 52)
                                      && (bestSc <= 1.0e-5f || domSc >= bestSc * 0.72f);

            if ((repeatsNonTonic && domFitsWell) || (chosenDeg == domDeg && chosenStatus == VocalChordDSP::StatusVocal))
            {
                chosenDeg    = domDeg;
                chosenStatus = VocalChordDSP::StatusTurnaround;
                refIdx       = -1;
            }
        }

        const auto triad = VocalChordDSP::buildTriad (
            rootPc, scaleIdx, chosenDeg, octave, chosenStatus, matchPcts[static_cast<size_t> (chosenDeg)]);
        barChords[idx].store (triad.pack(), std::memory_order_relaxed);
        barRefIdx[idx].store (static_cast<int8_t> (std::clamp (refIdx, -1, 127)), std::memory_order_relaxed);
        barTop3[idx][0].store (static_cast<uint8_t> (top3[0]), std::memory_order_relaxed);
        barTop3[idx][1].store (static_cast<uint8_t> (top3[1]), std::memory_order_relaxed);
        barTop3[idx][2].store (static_cast<uint8_t> (top3[2]), std::memory_order_relaxed);

        lastVocalDegree    = chosenDeg;
        consecutiveGapBars = 0;
    }
    else
    {
        // Silent/empty gap bar -> keep existing vocal anchor if already analyzed on earlier pass
        const auto existing = getBarChord (barIdx);
        if (! existing.isVocalAnchor())
        {
            ++consecutiveGapBars;
            const int fillDeg = VocalChordDSP::chooseLiveGapDegree (lastVocalDegree, consecutiveGapBars);
            const auto fillTriad = VocalChordDSP::buildTriad (
                rootPc, scaleIdx, fillDeg, octave, VocalChordDSP::StatusAutoFill, 0);
            barChords[idx].store (fillTriad.pack(), std::memory_order_relaxed);
            barRefIdx[idx].store (-1, std::memory_order_relaxed);
        }
    }

    refreshBarCounts();
}

void VocalChordAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ScopedNoDenormals noDenormals;

    const int numInCh  = getTotalNumInputChannels();
    const int numOutCh = getTotalNumOutputChannels();
    const int numSamp  = buffer.getNumSamples();

    for (int ch = numInCh; ch < numOutCh; ++ch)
        buffer.clear (ch, 0, numSamp);

    if (numInCh == 0 || numOutCh == 0 || numSamp == 0)
        return;

    if (pendingClearReset.exchange (false, std::memory_order_relaxed))
    {
        resetBarAccumulator();
        activeBarIdx       = -1;
        lastStepInBar      = -1;
        highestBarTouched  = -1;
        lastVocalDegree    = -1;
        consecutiveGapBars = 0;
        currentLiveChord   = VocalChordDSP::BarChord{};
        currentLiveRefIdx  = -1;
        stopActiveNotes (midiMessages, 0);
        updateActiveChordTelemetry (currentLiveChord, -1);
    }

    const int   rootPc      = static_cast<int> (std::lround (rootParam->load()));
    const int   scaleIdx    = static_cast<int> (std::lround (scaleParam->load()));
    const int   patternMode = static_cast<int> (std::lround (patternParam->load()));
    const int   octave      = 3 + static_cast<int> (std::lround (octaveParam->load()));
    const bool  freeRunMode = (static_cast<int> (std::lround (syncModeParam->load())) == 1);
    const bool  sameMelOn   = (copyMelParam->load() >= 0.5f);
    const bool  turnOn      = (turnaroundParam->load() >= 0.5f);
    const float vocalVol    = vocalVolParam->load() * 0.01f;
    const float pianoVol    = pianoVolParam->load() * 0.01f;
    const float gateDb      = gateDbParam->load();
    const double freeBpm    = static_cast<double> (freeBpmParam->load());

    if (rootPc != lastRootPc || scaleIdx != lastScaleIdx || octave != lastOctave)
    {
        lastRootPc   = rootPc;
        lastScaleIdx = scaleIdx;
        lastOctave   = octave;
        if (currentLiveChord.isValid())
        {
            currentLiveChord = VocalChordDSP::buildTriad (
                rootPc, scaleIdx, currentLiveChord.degree, octave, currentLiveChord.status, currentLiveChord.confPct);
            updateActiveChordTelemetry (currentLiveChord, currentLiveRefIdx);
        }
    }

    // Read DAW PlayHead (FL Studio 20 sync)
    bool   isPlaying  = freeRunMode;
    double bpm        = freeBpm;
    int    timeSigNum = 4;
    int    timeSigDen = 4;
    double ppqStart   = freeRunPpq;
    bool   hasHostPpq = false;

    if (! freeRunMode)
    {
        if (auto* ph = getPlayHead())
        {
            if (auto pos = ph->getPosition())
            {
                isPlaying = pos->getIsPlaying();
                if (auto bpmOpt = pos->getBpm(); bpmOpt.hasValue() && *bpmOpt >= 30.0)
                    bpm = *bpmOpt;
                if (auto tsOpt = pos->getTimeSignature(); tsOpt.hasValue() && tsOpt->numerator > 0 && tsOpt->denominator > 0)
                {
                    timeSigNum = std::clamp (tsOpt->numerator, 2, 12);
                    timeSigDen = std::clamp (tsOpt->denominator, 2, 16);
                }
                if (auto ppqOpt = pos->getPpqPosition(); ppqOpt.hasValue() && *ppqOpt >= 0.0)
                {
                    ppqStart   = *ppqOpt;
                    hasHostPpq = true;
                }
            }
        }
    }

    const double beatsPerBar  = static_cast<double> (timeSigNum) * (4.0 / static_cast<double> (timeSigDen));
    const double ppqPerSample = bpm / (60.0 * currentSampleRate);
    const int    totalSteps   = std::max (2, timeSigNum);

    uiCurrentBpm.store (bpm,        std::memory_order_relaxed);
    uiTimeSigNum.store (timeSigNum, std::memory_order_relaxed);
    uiTimeSigDen.store (timeSigDen, std::memory_order_relaxed);
    uiIsPlaying.store  (isPlaying,  std::memory_order_relaxed);

    if (wasTransportPlaying && ! isPlaying)
    {
        if (activeBarIdx >= 0 && curBarVoicedFrames >= 12)
            finalizeCurrentBar (activeBarIdx, rootPc, scaleIdx, octave, sameMelOn, turnOn);
        stopActiveNotes (midiMessages, 0);
        resetBarAccumulator();
        lastStepInBar = -1;
    }
    wasTransportPlaying = isPlaying;

    const float* inL = buffer.getReadPointer (0);
    const float* inR = (numInCh >= 2) ? buffer.getReadPointer (1) : nullptr;
    float* outL = buffer.getWritePointer (0);
    float* outR = (numOutCh >= 2) ? buffer.getWritePointer (1) : nullptr;

    double samplePpq = ppqStart;

    for (int i = 0; i < numSamp; ++i)
    {
        const float xL     = inL[i];
        const float xR     = (inR != nullptr) ? inR[i] : xL;
        const float monoIn = 0.5f * (xL + xR);

        VocalChordDSP::YinFrame yf;
        const bool newFrame = dsp.processDetectionSample (monoIn, gateDb, yf);

        if (isPlaying && (hasHostPpq || freeRunMode))
        {
            const int barIdx = std::clamp (static_cast<int> (std::floor (samplePpq / beatsPerBar)), 0, kMaxBars - 1);
            const double beatInBar = std::fmod (samplePpq, beatsPerBar);
            const float  barProg   = static_cast<float> (std::clamp (beatInBar / beatsPerBar, 0.0, 1.0));
            const int    stepInBar = std::clamp (static_cast<int> (std::floor (barProg * static_cast<double> (totalSteps))),
                                                 0, totalSteps - 1);

            if (barIdx != activeBarIdx)
            {
                if (activeBarIdx >= 0 && (barIdx == activeBarIdx + 1 || curBarVoicedFrames >= 12))
                    finalizeCurrentBar (activeBarIdx, rootPc, scaleIdx, octave, sameMelOn, turnOn);

                activeBarIdx  = barIdx;
                lastStepInBar = -1;
                resetBarAccumulator();

                const auto existing = getBarChord (barIdx);
                const int exRef     = getBarRefIdx (barIdx);

                if (existing.isValid())
                {
                    currentLiveChord  = VocalChordDSP::buildTriad (
                        rootPc, scaleIdx, existing.degree, octave, existing.status, existing.confPct);
                    currentLiveRefIdx = exRef;
                    if (existing.isVocalAnchor())
                        lastVocalDegree = existing.degree;
                }
                else
                {
                    const int contDeg = VocalChordDSP::chooseLiveGapDegree (lastVocalDegree, consecutiveGapBars + 1);
                    currentLiveChord  = VocalChordDSP::buildTriad (
                        rootPc, scaleIdx, contDeg, octave, VocalChordDSP::StatusAutoFill, 0);
                    currentLiveRefIdx = -1;
                }

                updateActiveChordTelemetry (currentLiveChord, currentLiveRefIdx);
            }

            // Accumulate ONLY clean, confident, stable voiced frames (rejects breaths, sibilance & transient glitches)
            if (newFrame && yf.voiced && yf.confidence >= 0.25f && yf.stableRun >= 2)
            {
                const int roundedMidi  = static_cast<int> (std::lround (yf.midi));
                const int pc           = ((roundedMidi % 12) + 12) % 12;
                const float centsOff   = std::abs ((yf.midi - static_cast<float> (roundedMidi)) * 100.0f);
                const float tuneWeight = std::exp (-(centsOff * centsOff) / (38.0f * 38.0f));
                const float sustainB   = std::clamp (1.0f + 0.08f * static_cast<float> (std::min (10, yf.stableRun)), 1.0f, 1.8f);

                float beatWeight = 1.0f;
                if (beatInBar < 0.65)
                    beatWeight = 2.2f;
                else if (totalSteps >= 4 && beatInBar >= 2.0 && beatInBar < 2.65)
                    beatWeight = 1.6f;

                const float w = yf.confidence * tuneWeight * sustainB * beatWeight;
                curBarHist[static_cast<size_t> (pc)] += w;

                const int qIdx = std::clamp (static_cast<int> (std::floor (barProg * 4.0f)), 0, 3);
                curBeatHist[static_cast<size_t> (qIdx)][static_cast<size_t> (pc)] += w;

                curBarTotalWeight += w;
                ++curBarVoicedFrames;

                if (curBarFirstStrongPc < 0 && yf.stableRun >= 3)
                    curBarFirstStrongPc = pc;

                // Global histogram for AUTO KEY detection
                const float prevG = globalKeyHist[static_cast<size_t> (pc)].load (std::memory_order_relaxed);
                globalKeyHist[static_cast<size_t> (pc)].store (prevG + w, std::memory_order_relaxed);

                // Early vocal peek (~100 ms of stable singing in a fresh/auto-filled bar)
                const auto existing = getBarChord (barIdx);
                if (! barEarlyPeekDone && curBarVoicedFrames >= 18 && curBarTotalWeight >= 2.0f
                    && ! existing.isVocalAnchor())
                {
                    barEarlyPeekDone = true;
                    VocalChordDSP::BarAnalysis peekBa;
                    peekBa.hist          = curBarHist;
                    peekBa.firstStrongPc = curBarFirstStrongPc;
                    peekBa.totalWeight   = curBarTotalWeight;
                    peekBa.voicedFrames  = curBarVoicedFrames;

                    std::array<float, 7> sc {};
                    std::array<int, 3>   top3 {};
                    std::array<uint8_t, 7> pcts {};
                    VocalChordDSP::scoreDegreesForBar (peekBa, rootPc, scaleIdx, lastVocalDegree, sc, top3, pcts);

                    if (pcts[static_cast<size_t> (top3[0])] >= 45)
                    {
                        currentLiveChord = VocalChordDSP::buildTriad (
                            rootPc, scaleIdx, top3[0], octave, VocalChordDSP::StatusVocal, pcts[static_cast<size_t> (top3[0])]);
                        currentLiveRefIdx = -1;
                        barChords[static_cast<size_t> (barIdx)].store (currentLiveChord.pack(), std::memory_order_relaxed);
                        barRefIdx[static_cast<size_t> (barIdx)].store (-1, std::memory_order_relaxed);
                        if (patternMode == VocalChordDSP::PatternBlock)
                            triggerPatternStep (0, totalSteps, patternMode, currentLiveChord, midiMessages, i);
                        updateActiveChordTelemetry (currentLiveChord, -1);
                    }
                }
            }

            if (stepInBar != lastStepInBar)
            {
                lastStepInBar = stepInBar;
                triggerPatternStep (stepInBar, totalSteps, patternMode, currentLiveChord, midiMessages, i);
                updateActiveChordTelemetry (currentLiveChord, currentLiveRefIdx);
            }

            uiCurrentBar.store  (barIdx,  std::memory_order_relaxed);
            uiBarProgress.store (barProg, std::memory_order_relaxed);

            samplePpq += ppqPerSample;
            if (freeRunMode && samplePpq >= static_cast<double> (kMaxBars) * beatsPerBar)
                samplePpq = 0.0;
        }

        float pL = 0.0f, pR = 0.0f;
        piano.processStereoSample (pL, pR);

        outL[i] = xL * vocalVol + pL * pianoVol;
        if (outR != nullptr)
            outR[i] = xR * vocalVol + pR * pianoVol;
    }

    if (freeRunMode)
        freeRunPpq = samplePpq;

    uiDetectedMidi.store (dsp.getDetectedMidi(), std::memory_order_relaxed);
    uiConfidence.store   (dsp.getConfidence(),   std::memory_order_relaxed);
    uiIsVoiced.store     (dsp.isVoiced(),        std::memory_order_relaxed);
}

// ============================================================================
// Thread-Safe UI Commands
// ============================================================================
VocalChordDSP::BarChord VocalChordAudioProcessor::getBarChord (int barIdx) const noexcept
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return {};
    return VocalChordDSP::BarChord::unpack (barChords[static_cast<size_t> (barIdx)].load (std::memory_order_relaxed));
}

int VocalChordAudioProcessor::getBarRefIdx (int barIdx) const noexcept
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return -1;
    return static_cast<int> (barRefIdx[static_cast<size_t> (barIdx)].load (std::memory_order_relaxed));
}

std::array<int, 3> VocalChordAudioProcessor::getBarTop3Degrees (int barIdx) const noexcept
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return { 0, 3, 4 };
    const size_t idx = static_cast<size_t> (barIdx);
    return {
        static_cast<int> (barTop3[idx][0].load (std::memory_order_relaxed)),
        static_cast<int> (barTop3[idx][1].load (std::memory_order_relaxed)),
        static_cast<int> (barTop3[idx][2].load (std::memory_order_relaxed))
    };
}

int VocalChordAudioProcessor::getBarManualDegree (int barIdx) const noexcept
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return -1;
    return static_cast<int> (barManualDeg[static_cast<size_t> (barIdx)].load (std::memory_order_relaxed));
}

bool VocalChordAudioProcessor::hasBarVocalData (int barIdx) const noexcept
{
    return loadBarAnalysis (barIdx).hasVocal();
}

std::array<uint8_t, 7> VocalChordAudioProcessor::getBarMatchPcts (int barIdx, int rootPc, int scaleIdx) const noexcept
{
    std::array<uint8_t, 7> pcts {};
    const auto ba = loadBarAnalysis (barIdx);
    if (! ba.hasVocal())
        return pcts;

    std::array<float, 7> scores {};
    std::array<int, 3> top3 {};
    VocalChordDSP::scoreDegreesForBar (ba, rootPc, scaleIdx, -1, scores, top3, pcts);
    return pcts;
}

bool VocalChordAudioProcessor::hasAnyBarChord() const noexcept
{
    return getValidBarCount() > 0;
}

int VocalChordAudioProcessor::getValidBarCount() const noexcept
{
    int lastValid = -1;
    for (int i = kMaxBars - 1; i >= 0; --i)
    {
        if (getBarChord (i).isValid())
        {
            lastValid = i;
            break;
        }
    }
    return (lastValid >= 0) ? (lastValid + 1) : 0;
}

juce::String VocalChordAudioProcessor::getSuggestedMidiFileName (bool withUniqueTag) const
{
    const int rootPc   = static_cast<int> (std::lround (rootParam->load()));
    const int scaleIdx = static_cast<int> (std::lround (scaleParam->load()));
    const int barCount = std::max (1, getValidBarCount());

    juce::String keyTok = juce::String (VocalChordDSP::getNoteName (rootPc)).replace ("#", "s");
    keyTok += (scaleIdx == 0 || scaleIdx == 5 || scaleIdx == 6) ? "Maj" : "Min";

    juce::String name = "VocalChord_" + keyTok + "_" + juce::String (barCount) + "bars";
    if (withUniqueTag)
        name += "_" + juce::String (juce::Time::currentTimeMillis() % 1000000);
    return name + ".mid";
}

void VocalChordAudioProcessor::setBarManualChord (int barIdx, int degree)
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;

    const int rootPc   = static_cast<int> (std::lround (rootParam->load()));
    const int scaleIdx = static_cast<int> (std::lround (scaleParam->load()));
    const int octave   = 3 + static_cast<int> (std::lround (octaveParam->load()));
    const int safeDeg  = ((degree % 7) + 7) % 7;

    const size_t idx = static_cast<size_t> (barIdx);
    barManualDeg[idx].store (static_cast<int8_t> (safeDeg), std::memory_order_relaxed);
    const auto c = VocalChordDSP::buildTriad (rootPc, scaleIdx, safeDeg, octave, VocalChordDSP::StatusManual, 100);
    barChords[idx].store (c.pack(), std::memory_order_relaxed);
    barRefIdx[idx].store (-1, std::memory_order_relaxed);
    refreshBarCounts();
}

void VocalChordAudioProcessor::cycleBarCandidate (int barIdx)
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;

    const auto cur = getBarChord (barIdx);
    const auto top3 = getBarTop3Degrees (barIdx);
    if (! hasBarVocalData (barIdx))
    {
        const int nextDeg = cur.isValid() ? ((static_cast<int> (cur.degree) + 1) % 7) : 0;
        setBarManualChord (barIdx, nextDeg);
        return;
    }

    int pos = 0;
    for (int k = 0; k < 3; ++k)
    {
        if (top3[static_cast<size_t> (k)] == static_cast<int> (cur.degree))
        {
            pos = k;
            break;
        }
    }
    const int nextDeg = top3[static_cast<size_t> ((pos + 1) % 3)];
    setBarManualChord (barIdx, nextDeg);
}

void VocalChordAudioProcessor::unlockBarToVocal (int barIdx)
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;
    barManualDeg[static_cast<size_t> (barIdx)].store (-1, std::memory_order_relaxed);
    runFullSongReanalyze();
}

void VocalChordAudioProcessor::clearSingleBar (int barIdx)
{
    if (barIdx < 0 || barIdx >= kMaxBars)
        return;
    const size_t idx = static_cast<size_t> (barIdx);
    barChords[idx].store (0u, std::memory_order_relaxed);
    barRefIdx[idx].store (-1, std::memory_order_relaxed);
    barManualDeg[idx].store (-1, std::memory_order_relaxed);
    for (int pc = 0; pc < 12; ++pc)
        savedBarHist[idx][static_cast<size_t> (pc)].store (0.0f, std::memory_order_relaxed);
    for (int q = 0; q < 4; ++q)
        savedBeatDom[idx][static_cast<size_t> (q)].store (-1, std::memory_order_relaxed);
    savedFirstStrong[idx].store (-1, std::memory_order_relaxed);
    savedDominant[idx].store (-1, std::memory_order_relaxed);
    savedTotalW[idx].store (0.0f, std::memory_order_relaxed);
    savedVoicedFrames[idx].store (0, std::memory_order_relaxed);
    refreshBarCounts();
}

void VocalChordAudioProcessor::clearAllBars()
{
    for (int i = 0; i < kMaxBars; ++i)
        clearSingleBar (i);
    for (int pc = 0; pc < 12; ++pc)
        globalKeyHist[static_cast<size_t> (pc)].store (0.0f, std::memory_order_relaxed);
    freeRunPpq = 0.0;
    uiCurrentBar.store (0, std::memory_order_relaxed);
    uiBarProgress.store (0.0f, std::memory_order_relaxed);
    pendingClearReset.store (true, std::memory_order_relaxed);
}

void VocalChordAudioProcessor::runFullSongReanalyze()
{
    const int rootPc   = static_cast<int> (std::lround (rootParam->load()));
    const int scaleIdx = static_cast<int> (std::lround (scaleParam->load()));
    const int octave   = 3 + static_cast<int> (std::lround (octaveParam->load()));
    runFullSongReanalyze (rootPc, scaleIdx, octave);
}

void VocalChordAudioProcessor::runFullSongReanalyze (int rootPc, int scaleIdx, int octave)
{
    const bool sameMelOn = (copyMelParam->load() >= 0.5f);
    const bool turnOn    = (turnaroundParam->load() >= 0.5f);

    std::vector<VocalChordDSP::BarAnalysis> data (kMaxBars);
    std::vector<int> manual (kMaxBars, -1);

    int horizon = highestBarTouched;
    for (int i = 0; i < kMaxBars; ++i)
    {
        data[static_cast<size_t> (i)]   = loadBarAnalysis (i);
        manual[static_cast<size_t> (i)] = getBarManualDegree (i);
        if (data[static_cast<size_t> (i)].hasVocal() || manual[static_cast<size_t> (i)] >= 0 || getBarChord (i).isValid())
            horizon = std::max (horizon, i);
    }

    std::vector<VocalChordDSP::BarSolveInfo> solved;
    VocalChordDSP::solveSongChords (data, manual, rootPc, scaleIdx, octave, sameMelOn, turnOn, horizon, solved);
    storeSolveResults (solved);
}

void VocalChordAudioProcessor::runSmartFillGaps()
{
    // Re-running the full Kurfaat solver preserves all vocal anchors & manual locks while cleanly bridging every gap
    runFullSongReanalyze();
}

bool VocalChordAudioProcessor::runAutoKeyDetect (int& outRootPc, int& outScaleIdx)
{
    std::array<float, 12> hist {};
    for (int pc = 0; pc < 12; ++pc)
        hist[static_cast<size_t> (pc)] = globalKeyHist[static_cast<size_t> (pc)].load (std::memory_order_relaxed);

    if (! VocalChordDSP::detectKeyFromHistogram (hist, outRootPc, outScaleIdx))
        return false;

    if (auto* rp = apvts.getParameter ("root"))
    {
        rp->beginChangeGesture();
        rp->setValueNotifyingHost (rp->convertTo0to1 (static_cast<float> (outRootPc)));
        rp->endChangeGesture();
    }
    if (auto* sp = apvts.getParameter ("scale"))
    {
        sp->beginChangeGesture();
        sp->setValueNotifyingHost (sp->convertTo0to1 (static_cast<float> (outScaleIdx)));
        sp->endChangeGesture();
    }

    const int octave = 3 + static_cast<int> (std::lround (octaveParam->load()));
    runFullSongReanalyze (outRootPc, outScaleIdx, octave);
    return true;
}

std::vector<uint8_t> VocalChordAudioProcessor::buildExportMidiBytes()
{
    runFullSongReanalyze();

    std::vector<VocalChordDSP::BarChord> snapshot (kMaxBars);
    for (int i = 0; i < kMaxBars; ++i)
        snapshot[static_cast<size_t> (i)] = getBarChord (i);

    const double bpm  = uiCurrentBpm.load (std::memory_order_relaxed);
    const int num     = uiTimeSigNum.load (std::memory_order_relaxed);
    const int den     = uiTimeSigDen.load (std::memory_order_relaxed);
    const int pattern = static_cast<int> (std::lround (patternParam->load()));

    return MidiExporter::buildMidiFileBytes (snapshot, bpm, num, den, pattern);
}

juce::AudioProcessorEditor* VocalChordAudioProcessor::createEditor()
{
    return new VocalChordAudioProcessorEditor (*this);
}

void VocalChordAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    if (xml == nullptr)
        return;

    auto* barsXml = xml->createNewChildElement ("BARS");
    for (int i = 0; i < kMaxBars; ++i)
    {
        const uint32_t packed = barChords[static_cast<size_t> (i)].load (std::memory_order_relaxed);
        const int manDeg      = getBarManualDegree (i);
        const auto ba         = loadBarAnalysis (i);

        if (packed != 0u || manDeg >= 0 || ba.hasVocal())
        {
            auto* b = barsXml->createNewChildElement ("B");
            b->setAttribute ("idx", i);
            b->setAttribute ("val", static_cast<int> (packed));
            b->setAttribute ("ref", getBarRefIdx (i));
            b->setAttribute ("man", manDeg);
            if (ba.hasVocal())
            {
                juce::String hStr;
                for (int pc = 0; pc < 12; ++pc)
                    hStr += juce::String (ba.hist[static_cast<size_t> (pc)], 3) + (pc < 11 ? "," : "");
                b->setAttribute ("h", hStr);

                juce::String qStr;
                for (int q = 0; q < 4; ++q)
                    qStr += juce::String (ba.beatDomPc[static_cast<size_t> (q)]) + (q < 3 ? "," : "");
                b->setAttribute ("q", qStr);

                b->setAttribute ("fpc", ba.firstStrongPc);
                b->setAttribute ("dpc", ba.dominantPc);
                b->setAttribute ("tw",  static_cast<double> (ba.totalWeight));
                b->setAttribute ("vf",  ba.voicedFrames);
            }
        }
    }

    copyXmlToBinary (*xml, destData);
}

void VocalChordAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xml (getXmlFromBinary (data, sizeInBytes));
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    apvts.replaceState (juce::ValueTree::fromXml (*xml));

    for (int i = 0; i < kMaxBars; ++i)
        clearSingleBar (i);

    if (auto* barsXml = xml->getChildByName ("BARS"))
    {
        for (auto* b : barsXml->getChildIterator())
        {
            const int idx = b->getIntAttribute ("idx", -1);
            if (idx < 0 || idx >= kMaxBars)
                continue;
            const size_t sIdx = static_cast<size_t> (idx);

            barChords[sIdx].store (static_cast<uint32_t> (b->getIntAttribute ("val", 0)), std::memory_order_relaxed);
            barRefIdx[sIdx].store (static_cast<int8_t> (b->getIntAttribute ("ref", -1)), std::memory_order_relaxed);
            barManualDeg[sIdx].store (static_cast<int8_t> (b->getIntAttribute ("man", -1)), std::memory_order_relaxed);

            if (b->hasAttribute ("h"))
            {
                auto hTok = juce::StringArray::fromTokens (b->getStringAttribute ("h"), ",", "");
                for (int pc = 0; pc < 12 && pc < hTok.size(); ++pc)
                    savedBarHist[sIdx][static_cast<size_t> (pc)].store (hTok[pc].getFloatValue(), std::memory_order_relaxed);

                auto qTok = juce::StringArray::fromTokens (b->getStringAttribute ("q"), ",", "");
                for (int q = 0; q < 4 && q < qTok.size(); ++q)
                    savedBeatDom[sIdx][static_cast<size_t> (q)].store (static_cast<int8_t> (qTok[q].getIntValue()), std::memory_order_relaxed);

                savedFirstStrong[sIdx].store (static_cast<int8_t> (b->getIntAttribute ("fpc", -1)), std::memory_order_relaxed);
                savedDominant[sIdx].store    (static_cast<int8_t> (b->getIntAttribute ("dpc", -1)), std::memory_order_relaxed);
                savedTotalW[sIdx].store      (static_cast<float> (b->getDoubleAttribute ("tw", 0.0)), std::memory_order_relaxed);
                savedVoicedFrames[sIdx].store (b->getIntAttribute ("vf", 0), std::memory_order_relaxed);
            }
        }
    }

    for (int pc = 0; pc < 12; ++pc)
        globalKeyHist[static_cast<size_t> (pc)].store (0.0f, std::memory_order_relaxed);
    for (int i = 0; i < kMaxBars; ++i)
    {
        const size_t sIdx = static_cast<size_t> (i);
        for (int pc = 0; pc < 12; ++pc)
        {
            const float w = savedBarHist[sIdx][static_cast<size_t> (pc)].load (std::memory_order_relaxed);
            if (w > 0.0f)
            {
                const float g = globalKeyHist[static_cast<size_t> (pc)].load (std::memory_order_relaxed);
                globalKeyHist[static_cast<size_t> (pc)].store (g + w, std::memory_order_relaxed);
            }
        }
    }

    refreshBarCounts();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalChordAudioProcessor();
}
