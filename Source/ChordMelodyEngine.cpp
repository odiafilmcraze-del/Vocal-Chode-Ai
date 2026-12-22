#include "ChordMelodyEngine.h"
#include <algorithm>
#include <cmath>
#include <random>

namespace VocalAI
{

namespace
{
int positiveMod (int a, int m)
{
    const int r = a % m;
    return r < 0 ? r + m : r;
}

int degreeToMidi (int rootPc, const ScaleDef& sc, int absDegree)
{
    const int n = sc.count;
    int q = absDegree / n;
    int r = absDegree % n;
    if (r < 0)
    {
        r += n;
        --q;
    }
    return rootPc + q * 12 + sc.intervals[static_cast<size_t> (r)];
}

juce::String classifyTriadSuffix (int rootMidi, int thirdMidi, int fifthMidi)
{
    const int i3 = thirdMidi - rootMidi;
    const int i5 = fifthMidi - rootMidi;

    if (i3 == 4 && i5 == 7)  return "";      // Major
    if (i3 == 3 && i5 == 7)  return "m";     // Minor
    if (i3 == 3 && i5 == 6)  return "dim";   // Diminished
    if (i3 == 4 && i5 == 8)  return "aug";   // Augmented
    if (i3 == 2 && i5 == 7)  return "sus2";
    if (i3 == 5 && i5 == 7)  return "sus4";
    return "5";
}

int snapMidiToScale (int targetMidi, int rootPc, const ScaleDef& sc)
{
    int bestNote = targetMidi;
    int bestDist = 100;
    for (int oct = 2; oct <= 7; ++oct)
    {
        for (int i = 0; i < sc.count; ++i)
        {
            const int cand = rootPc + oct * 12 + sc.intervals[static_cast<size_t> (i)];
            const int dist = std::abs (cand - targetMidi);
            if (dist < bestDist)
            {
                bestDist = dist;
                bestNote = cand;
            }
        }
    }
    return std::clamp (bestNote, 36, 96);
}
} // namespace

GeneratedArrangement ChordMelodyEngine::generate (const VocalAnalysisResult& analysis,
                                                  int rootPc,
                                                  int scaleIndex,
                                                  int numBars,
                                                  int styleIndex,
                                                  float humanizeAmount,
                                                  float strumMs,
                                                  float melodyDensity,
                                                  int variationSeed)
{
    GeneratedArrangement out;
    out.rootPc = positiveMod (rootPc, 12);
    out.scaleIndex = std::clamp (scaleIndex, 0, static_cast<int> (kScales.size()) - 1);
    out.numBars = (numBars == 8) ? 8 : 4;
    out.bpm = analysis.valid ? analysis.detectedBpm : 120.0;

    const auto& sc = kScales[static_cast<size_t> (out.scaleIndex)];
    std::mt19937 rng (static_cast<uint32_t> (variationSeed * 7919 + out.rootPc * 131 + out.scaleIndex * 17 + styleIndex * 37));
    std::uniform_real_distribution<float> uniSigned (-1.0f, 1.0f);
    std::uniform_real_distribution<float> uni01 (0.0f, 1.0f);

    // Precompute diatonic/raga chord candidates for each scale degree
    struct CandidateChord
    {
        int degreeIdx = 0;
        int chordRootPc = 0;
        juce::String label;
        juce::String swara;
        std::array<int, 4> notes{};
        int count = 3;
    };

    std::vector<CandidateChord> candidates;
    for (int d = 0; d < sc.count; ++d)
    {
        CandidateChord c;
        c.degreeIdx = d;
        const int n1 = degreeToMidi (out.rootPc, sc, d);
        const int n3 = degreeToMidi (out.rootPc, sc, d + 2);
        const int n5 = degreeToMidi (out.rootPc, sc, d + 4);
        c.chordRootPc = positiveMod (n1, 12);

        const int relSwara = positiveMod (c.chordRootPc - out.rootPc, 12);
        c.swara = kSwaraShort[static_cast<size_t> (relSwara)];
        c.label = juce::String (kRootNames[static_cast<size_t> (c.chordRootPc)]) + classifyTriadSuffix (n1, n3, n5);

        // Place chord in warm mid-register (C3..B3 root + bass octave below)
        int baseRoot = 48 + c.chordRootPc;
        if (baseRoot > 57)
            baseRoot -= 12;

        c.notes[0] = baseRoot - 12;                       // Bass note (C2..A2)
        c.notes[1] = baseRoot;                            // Root
        c.notes[2] = baseRoot + (n3 - n1);                // 3rd
        c.notes[3] = baseRoot + (n5 - n1);                // 5th
        c.count = 4;
        candidates.push_back (c);
    }

    // Step 1: Select best chord per bar matching the vocal notes sung in that bar
    int prevDegree = -1;
    for (int bar = 0; bar < out.numBars; ++bar)
    {
        std::array<float, 12> barPitchWeights{};
        float barVoicedSum = 0.0f;

        if (analysis.valid)
        {
            const int sStart = (bar * VocalAnalysisResult::kNumSlices) / out.numBars;
            const int sEnd   = ((bar + 1) * VocalAnalysisResult::kNumSlices) / out.numBars;
            for (int s = sStart; s < sEnd; ++s)
            {
                barVoicedSum += analysis.sliceVoicedRatio[static_cast<size_t> (s)];
                for (int pc = 0; pc < 12; ++pc)
                    barPitchWeights[static_cast<size_t> (pc)] += analysis.slicePitchWeights[static_cast<size_t> (s)][static_cast<size_t> (pc)];
            }
        }
        else
        {
            // Default fallback tonic weight when no vocal loaded yet
            barPitchWeights[static_cast<size_t> (out.rootPc)] = 1.0f;
        }

        int bestCandIdx = 0;
        float bestChordScore = -1e9f;

        for (int ci = 0; ci < static_cast<int> (candidates.size()); ++ci)
        {
            const auto& cand = candidates[static_cast<size_t> (ci)];
            const int pc1 = positiveMod (cand.notes[1], 12);
            const int pc3 = positiveMod (cand.notes[2], 12);
            const int pc5 = positiveMod (cand.notes[3], 12);

            float score = 0.0f;

            // Harmonic fit against actual vocal pitches sung in this bar
            for (int pc = 0; pc < 12; ++pc)
            {
                const float w = barPitchWeights[static_cast<size_t> (pc)];
                if (w <= 0.0001f)
                    continue;

                if (pc == pc1)
                    score += w * 3.2f;
                else if (pc == pc3 || pc == pc5)
                    score += w * 2.5f;
                else if (positiveMod (pc - pc1, 12) == 1 || positiveMod (pc1 - pc, 12) == 1)
                    score -= w * 2.4f; // Penalize harsh minor-2nd clash with chord root
                else if (positiveMod (pc - pc3, 12) == 1)
                    score -= w * 1.6f; // Penalize b9 clash against chord 3rd
                else
                    score += w * 0.4f; // Passing / color tone
            }

            // Cadence & progression flow rules
            if (bar == 0 && cand.degreeIdx == 0)
                score += 1.4f; // Strong tonic start
            if (bar == out.numBars - 1 && (cand.degreeIdx == 0 || cand.degreeIdx == 4 || cand.degreeIdx == 3))
                score += 0.9f; // Natural phrase turnaround/resolution

            // Avoid repeating exact same chord back-to-back unless vocal is a static drone
            if (cand.degreeIdx == prevDegree && styleIndex != 4)
                score -= 1.85f;
            if (styleIndex == 4 && (cand.degreeIdx == 0 || cand.degreeIdx == 4))
                score += 1.5f; // Sufi / Raga drone favors Sa & Pa anchors

            // Style emotional bias
            const bool isMinorTriad = cand.label.endsWith ("m");
            if (styleIndex == 1 && isMinorTriad)         // Emotional / Sad
                score += 0.85f;
            else if (styleIndex == 2 && (cand.degreeIdx == 0 || cand.degreeIdx == 3 || cand.degreeIdx == 5)) // Romantic
                score += 0.65f;
            else if (styleIndex == 3 && !isMinorTriad)   // Uplifting / Pop
                score += 0.80f;

            // Controlled variation jitter so "Regenerate" explores tasteful alternatives
            if (variationSeed > 0)
                score += uniSigned (rng) * 0.45f;

            if (score > bestChordScore)
            {
                bestChordScore = score;
                bestCandIdx = ci;
            }
        }

        const auto& chosen = candidates[static_cast<size_t> (bestCandIdx)];
        prevDegree = chosen.degreeIdx;

        BarChordInfo info;
        info.barIndex = bar;
        info.degreeIndex = chosen.degreeIdx;
        info.chordRootPc = chosen.chordRootPc;
        info.chordName = chosen.label;
        info.swaraLabel = chosen.swara;
        info.midiNotes = chosen.notes;
        info.noteCount = chosen.count;
        out.chords.push_back (info);

        // Emit Chord MIDI Notes (Channel 1) with natural human strum + velocity contour
        const double barStartBeats = bar * 4.0;
        const double beatsPerSec = out.bpm / 60.0;
        const double strumStepBeats = (static_cast<double> (strumMs) * 0.001) * beatsPerSec;

        for (int ni = 0; ni < info.noteCount; ++ni)
        {
            const double timingJitter = static_cast<double> (uniSigned (rng) * humanizeAmount * 0.032);
            const double startB = std::max (0.0, barStartBeats + ni * strumStepBeats + timingJitter);
            const double durJitter = static_cast<double> (uniSigned (rng) * humanizeAmount * 0.08);
            const double durB = std::clamp (3.82 + durJitter - ni * strumStepBeats, 1.5, 3.96);

            // Natural voicing balance: warm bass & top note, slightly softer inner voices
            int baseVel = (ni == 0) ? 88 : (ni == info.noteCount - 1 ? 84 : 74);
            if (bar == 0)
                baseVel += 5;
            const int velJitter = static_cast<int> (std::lround (uniSigned (rng) * humanizeAmount * 14.0f));

            GeneratedNote gn;
            gn.startBeats = startB;
            gn.durationBeats = durB;
            gn.midiNote = std::clamp (info.midiNotes[static_cast<size_t> (ni)], 24, 108);
            gn.velocity = std::clamp (baseVel + velJitter, 35, 122);
            gn.channel = 1;
            out.notes.push_back (gn);
        }
    }

    // Step 2: Generate Suitable Counter-Melody (Channel 2) around the vocal contour
    if (melodyDensity > 0.04f)
    {
        const int stepsPerBar = 8; // 8th-note grid
        const int totalSteps = out.numBars * stepsPerBar;
        int lastMelodyNote = out.chords[0].midiNotes[3] + 12; // Start near upper chord 5th

        for (int step = 0; step < totalSteps; ++step)
        {
            const int bar = step / stepsPerBar;
            const int stepInBar = step % stepsPerBar;
            const auto& chord = out.chords[static_cast<size_t> (bar)];

            const int sliceIdx = std::clamp ((step * VocalAnalysisResult::kNumSlices) / totalSteps,
                                             0, VocalAnalysisResult::kNumSlices - 1);
            const float vocalActivity = analysis.valid ? analysis.sliceVoicedRatio[static_cast<size_t> (sliceIdx)] : 0.0f;
            const float vocalMidi = analysis.valid ? analysis.sliceAvgMidi[static_cast<size_t> (sliceIdx)] : -1.0f;

            // Play more expressive fills in vocal pauses; stay sparse & supportive when vocal is singing
            const bool isVocalGap = (vocalActivity < 0.28f);
            float triggerProb = isVocalGap ? (0.35f + melodyDensity * 0.55f)
                                           : (0.08f + melodyDensity * 0.24f);

            if (stepInBar == 0 || stepInBar == 4)
                triggerProb += 0.18f;

            if (uni01 (rng) > triggerProb)
                continue;

            // Pick a target pitch from chord tones or stepwise scale motion
            int targetMidi = lastMelodyNote;
            if (stepInBar == 0 || stepInBar == 4)
            {
                // Anchor on chord 3rd or 5th in upper octave
                const int toneSlot = (uni01 (rng) < 0.55f) ? 2 : 3;
                targetMidi = chord.midiNotes[static_cast<size_t> (toneSlot)] + 12;
            }
            else
            {
                const int stepMove = (uni01 (rng) < 0.5f) ? 2 : -2;
                targetMidi = lastMelodyNote + stepMove;
            }

            int note = snapMidiToScale (targetMidi, out.rootPc, sc);

            // Keep counter-melody separated from lead vocal pitch so they harmonize instead of colliding
            if (vocalMidi > 0.0f && std::abs (static_cast<float> (note) - vocalMidi) < 2.5f)
            {
                note = snapMidiToScale (note + (note >= vocalMidi ? 4 : -4), out.rootPc, sc);
            }

            note = std::clamp (note, 60, 88);
            lastMelodyNote = note;

            const double stepStart = step * 0.5;
            const double humanOffset = static_cast<double> (uniSigned (rng) * humanizeAmount * 0.045);
            const double noteStart = std::max (0.0, stepStart + humanOffset);
            const double maxRemInBar = (bar + 1) * 4.0 - noteStart;
            const double baseDur = isVocalGap ? 0.85 : 1.35;
            const double noteDur = std::clamp (baseDur + uniSigned (rng) * 0.2, 0.35, std::max (0.35, maxRemInBar - 0.05));

            // Phrase arch velocity + human touch
            const float phraseArc = std::sin (static_cast<float> (stepInBar) / 7.0f * 3.14159f);
            const int baseVel = static_cast<int> (std::lround (68.0f + phraseArc * 20.0f + (isVocalGap ? 8.0f : -4.0f)));
            const int velJitter = static_cast<int> (std::lround (uniSigned (rng) * humanizeAmount * 15.0f));

            GeneratedNote mn;
            mn.startBeats = noteStart;
            mn.durationBeats = noteDur;
            mn.midiNote = note;
            mn.velocity = std::clamp (baseVel + velJitter, 35, 118);
            mn.channel = 2;
            out.notes.push_back (mn);

            // Skip next 8th-note slot when note sustains longer so melody breathes naturally
            if (noteDur > 0.75)
                ++step;
        }
    }

    std::sort (out.notes.begin(), out.notes.end(),
               [] (const GeneratedNote& a, const GeneratedNote& b) { return a.startBeats < b.startBeats; });

    return out;
}

bool ChordMelodyEngine::writeMidiFile (const GeneratedArrangement& arrangement,
                                       const juce::File& destinationFile,
                                       bool includeChords,
                                       bool includeMelody)
{
    constexpr int tpq = 480;
    juce::MidiFile midiFile;
    midiFile.setTicksPerQuarterNote (tpq);

    // Track 0: Tempo & Time Signature
    juce::MidiMessageSequence metaTrack;
    const int mpqn = static_cast<int> (std::llround (60000000.0 / std::clamp (arrangement.bpm, 40.0, 240.0)));
    metaTrack.addEvent (juce::MidiMessage::tempoMetaEvent (mpqn), 0.0);
    metaTrack.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    metaTrack.updateMatchedPairs();
    midiFile.addTrack (metaTrack);

    // Track 1: Chords (Channel 1)
    if (includeChords)
    {
        juce::MidiMessageSequence chordTrack;
        for (const auto& n : arrangement.notes)
        {
            if (n.channel != 1)
                continue;
            const double startTick = std::max (0.0, n.startBeats * tpq);
            const double endTick   = std::max (startTick + 30.0, (n.startBeats + n.durationBeats) * tpq);
            chordTrack.addEvent (juce::MidiMessage::noteOn (1, n.midiNote, static_cast<juce::uint8> (n.velocity)), startTick);
            chordTrack.addEvent (juce::MidiMessage::noteOff (1, n.midiNote), endTick);
        }
        chordTrack.updateMatchedPairs();
        midiFile.addTrack (chordTrack);
    }

    // Track 2: Counter-Melody (Channel 2)
    if (includeMelody)
    {
        juce::MidiMessageSequence melodyTrack;
        for (const auto& n : arrangement.notes)
        {
            if (n.channel != 2)
                continue;
            const double startTick = std::max (0.0, n.startBeats * tpq);
            const double endTick   = std::max (startTick + 30.0, (n.startBeats + n.durationBeats) * tpq);
            melodyTrack.addEvent (juce::MidiMessage::noteOn (2, n.midiNote, static_cast<juce::uint8> (n.velocity)), startTick);
            melodyTrack.addEvent (juce::MidiMessage::noteOff (2, n.midiNote), endTick);
        }
        melodyTrack.updateMatchedPairs();
        midiFile.addTrack (melodyTrack);
    }

    if (destinationFile.existsAsFile())
        destinationFile.deleteFile();

    juce::FileOutputStream stream (destinationFile);
    if (!stream.openedOk())
        return false;

    return midiFile.writeTo (stream);
}

} // namespace VocalAI
