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

int quantizeMidiToScale (float rawMidi, int rootPc, const ScaleDef& scale, int minMidi, int maxMidi)
{
    int base = static_cast<int> (std::round (rawMidi));
    base = std::clamp (base, minMidi, maxMidi);

    int bestNote = base;
    int bestDist = 999;

    for (int cand = std::max (minMidi, base - 6); cand <= std::min (maxMidi, base + 6); ++cand)
    {
        const int rel = positiveMod (cand - rootPc, 12);
        bool inScale = false;
        for (int i = 0; i < scale.count; ++i)
        {
            if (scale.intervals[static_cast<size_t> (i)] == rel)
            {
                inScale = true;
                break;
            }
        }
        if (inScale)
        {
            const int d = std::abs (cand - base);
            if (d < bestDist)
            {
                bestDist = d;
                bestNote = cand;
            }
        }
    }
    return bestNote;
}

struct TriadVoicing
{
    int degree = 0;
    int rootPc = 0;
    std::array<int, 4> pcs{};
    int count = 3;
    juce::String quality;
};

TriadVoicing buildDiatonicChord (int rootPc, const ScaleDef& scale, int degreeIdx, bool addSeventh)
{
    TriadVoicing tv;
    tv.degree = positiveMod (degreeIdx, scale.count);

    const int i0 = scale.intervals[static_cast<size_t> (tv.degree)];
    const int i2 = scale.intervals[static_cast<size_t> ((tv.degree + 2) % scale.count)];
    const int i4 = scale.intervals[static_cast<size_t> ((tv.degree + 4) % scale.count)];
    const int i6 = scale.intervals[static_cast<size_t> ((tv.degree + 6) % scale.count)];

    tv.rootPc = positiveMod (rootPc + i0, 12);
    const int thirdPc = positiveMod (rootPc + i2, 12);
    const int fifthPc = positiveMod (rootPc + i4, 12);
    const int seventhPc = positiveMod (rootPc + i6, 12);

    tv.pcs[0] = tv.rootPc;
    tv.pcs[1] = thirdPc;
    tv.pcs[2] = fifthPc;
    tv.count = 3;

    if (addSeventh && scale.count >= 6)
    {
        tv.pcs[3] = seventhPc;
        tv.count = 4;
    }

    const int thirdInt = positiveMod (thirdPc - tv.rootPc, 12);
    const int fifthInt = positiveMod (fifthPc - tv.rootPc, 12);

    if (thirdInt == 4 && fifthInt == 7)       tv.quality = addSeventh ? "maj7" : "";
    else if (thirdInt == 3 && fifthInt == 7)  tv.quality = addSeventh ? "m7" : "m";
    else if (thirdInt == 3 && fifthInt == 6)  tv.quality = "dim";
    else if (thirdInt == 4 && fifthInt == 8)  tv.quality = "aug";
    else if (thirdInt == 2 || thirdInt == 5)  tv.quality = "sus";
    else                                      tv.quality = "";

    return tv;
}

// Smooth voice-leading around MIDI 52..68 (warm piano mid-register)
std::array<int, 4> voiceChordSmoothly (const TriadVoicing& tv, int prevCenterMidi, int& outCount)
{
    std::array<int, 4> notes{};
    outCount = tv.count;

    // Bass / root in octave 3 (48..59)
    int bass = 48 + tv.pcs[0];
    if (bass > 55) bass -= 12;
    notes[0] = bass;

    // Upper voices voice-led near prevCenterMidi (default 60)
    for (int k = 1; k < tv.count; ++k)
    {
        int bestNote = 60 + tv.pcs[static_cast<size_t> (k)];
        int bestDist = 999;
        for (int oct = 3; oct <= 5; ++oct)
        {
            const int cand = oct * 12 + tv.pcs[static_cast<size_t> (k)];
            if (cand < 53 || cand > 74)
                continue;
            const int d = std::abs (cand - prevCenterMidi);
            if (d < bestDist)
            {
                bestDist = d;
                bestNote = cand;
            }
        }
        notes[static_cast<size_t> (k)] = bestNote;
    }

    std::sort (notes.begin() + 1, notes.begin() + tv.count);
    return notes;
}

} // namespace

GeneratedArrangement ChordMelodyEngine::generate (const VocalAnalysisResult& analysis,
                                                  int rootPc,
                                                  int scaleIndex,
                                                  double bpm,
                                                  int numBars,
                                                  int styleIndex,
                                                  float humanizeAmount,
                                                  float strumMs,
                                                  float melodyDensity,
                                                  int variationSeed)
{
    GeneratedArrangement arr;
    arr.rootPc = positiveMod (rootPc, 12);
    arr.scaleIndex = std::clamp (scaleIndex, 0, static_cast<int> (kScales.size()) - 1);
    arr.bpm = std::clamp (bpm, 50.0, 200.0);
    arr.numBars = std::clamp (numBars, 4, 128);
    arr.styleIndex = std::clamp (styleIndex, 0, static_cast<int> (kStyleNames.size()) - 1);

    const auto& scale = kScales[static_cast<size_t> (arr.scaleIndex)];
    const bool isBasicChordsOnly = (arr.styleIndex == 1);
    const bool isRomanticChorus  = (arr.styleIndex == 0);
    const bool isEmotional       = (arr.styleIndex == 3);
    const bool isUplifting       = (arr.styleIndex == 4);
    const bool isSufiDrone       = (arr.styleIndex == 5);

    // Deterministic per-vocal + per-seed RNG so every vocal gets a unique pattern
    uint32_t vocalHash = static_cast<uint32_t> (variationSeed * 2654435761u) ^ 0x9E3779B9u;
    if (analysis.valid)
    {
        for (int i = 0; i < 12; ++i)
            vocalHash ^= static_cast<uint32_t> (analysis.globalChroma[static_cast<size_t> (i)] * 10000.0f) + (vocalHash << 6) + (vocalHash >> 2);
    }
    std::mt19937 rng (vocalHash);
    std::uniform_real_distribution<float> uni01 (0.0f, 1.0f);
    std::uniform_real_distribution<float> uniSigned (-1.0f, 1.0f);

    // Pick a romantic arpeggio pattern variant per vocal (0..3)
    const int arpPatternVariant = static_cast<int> (vocalHash % 4u);

    // Default fallback progressions (in scale degrees)
    std::vector<int> fallbackProg = { 0, 5, 3, 4 }; // I - vi - IV - V
    if (isEmotional)      fallbackProg = { 0, 5, 3, 4 };
    else if (isUplifting) fallbackProg = { 0, 4, 5, 3 };
    else if (isSufiDrone) fallbackProg = { 0, 0, 3, 0 };

    const double strumBeats = (static_cast<double> (strumMs) / 1000.0) * (arr.bpm / 60.0);
    int prevCenterMidi = 62;
    int prevDegree = -1;

    arr.chords.reserve (static_cast<size_t> (arr.numBars));

    for (int bar = 0; bar < arr.numBars; ++bar)
    {
        // Map this bar to the vocal's normalized slice range
        int chosenDegree = fallbackProg[static_cast<size_t> (bar % static_cast<int> (fallbackProg.size()))];

        if (analysis.valid)
        {
            const int s0 = std::clamp ((bar * VocalAnalysisResult::kNumSlices) / arr.numBars, 0, VocalAnalysisResult::kNumSlices - 1);
            const int s1 = std::clamp (((bar + 1) * VocalAnalysisResult::kNumSlices) / arr.numBars, s0 + 1, VocalAnalysisResult::kNumSlices);

            std::array<float, 12> barChroma{};
            float voicedSum = 0.0f;
            for (int s = s0; s < s1; ++s)
            {
                voicedSum += analysis.sliceVoicedRatio[static_cast<size_t> (s)];
                for (int pc = 0; pc < 12; ++pc)
                    barChroma[static_cast<size_t> (pc)] += analysis.slicePitchWeights[static_cast<size_t> (s)][static_cast<size_t> (pc)];
            }

            if (voicedSum > 0.12f * static_cast<float> (s1 - s0))
            {
                float bestScore = -1e9f;
                int bestDeg = chosenDegree;

                for (int deg = 0; deg < scale.count; ++deg)
                {
                    const auto tv = buildDiatonicChord (arr.rootPc, scale, deg, false);
                    float score = barChroma[static_cast<size_t> (tv.pcs[0])] * 1.45f
                                + barChroma[static_cast<size_t> (tv.pcs[1])] * 1.15f
                                + barChroma[static_cast<size_t> (tv.pcs[2])] * 1.05f;

                    // Cadence preference: Bar 0 prefers tonic (I), last bar prefers V or I
                    if (bar == 0 && deg == 0) score += 0.45f;
                    if (bar == arr.numBars - 1 && (deg == 0 || deg == 4)) score += 0.30f;

                    // Avoid boring static repeats unless Sufi Drone
                    if (!isSufiDrone && deg == prevDegree) score *= 0.84f;

                    // Gentle preference for strong pop/romantic degrees (I, IV, V, vi)
                    if (deg == 0 || deg == 3 || deg == 4 || deg == 5) score += 0.12f;

                    if (score > bestScore)
                    {
                        bestScore = score;
                        bestDeg = deg;
                    }
                }
                chosenDegree = bestDeg;
            }
        }

        prevDegree = chosenDegree;
        const bool useSeventh = (isRomanticChorus || isEmotional) && (bar % 2 == 1) && (scale.count >= 7);
        const auto tv = buildDiatonicChord (arr.rootPc, scale, chosenDegree, useSeventh);

        BarChordInfo info;
        info.barIndex = bar;
        info.degreeIndex = chosenDegree;
        info.chordRootPc = tv.rootPc;
        info.chordName = juce::String (kRootNames[static_cast<size_t> (tv.rootPc)]) + tv.quality;
        info.swaraLabel = kSwaraShort[static_cast<size_t> (positiveMod (tv.rootPc - arr.rootPc, 12))];
        info.midiNotes = voiceChordSmoothly (tv, prevCenterMidi, info.noteCount);

        int sumUpper = 0;
        for (int k = 1; k < info.noteCount; ++k) sumUpper += info.midiNotes[static_cast<size_t> (k)];
        if (info.noteCount > 1) prevCenterMidi = sumUpper / (info.noteCount - 1);

        arr.chords.push_back (info);

        const double barStart = static_cast<double> (bar) * 4.0;
        auto jitterTime = [&] () { return static_cast<double> (uniSigned (rng) * humanizeAmount * 0.035f); };
        auto jitterVel  = [&] (int baseVel) {
            const int v = baseVel + static_cast<int> (std::round (uniSigned (rng) * humanizeAmount * 14.0f));
            return std::clamp (v, 36, 122);
        };

        // --------------------------------------------------------------------
        // 1. CHORDS LAYER (Channel 1)
        // --------------------------------------------------------------------
        if (isBasicChordsOnly)
        {
            // Clean, warm sustained piano chords (one full-bar chord per bar)
            for (int k = 0; k < info.noteCount; ++k)
            {
                GeneratedNote n;
                n.startBeats = std::max (0.0, barStart + static_cast<double> (k) * strumBeats + jitterTime());
                n.durationBeats = std::max (0.5, 3.88 - static_cast<double> (k) * strumBeats);
                n.midiNote = info.midiNotes[static_cast<size_t> (k)];
                n.velocity = jitterVel (k == 0 ? 84 : 76);
                n.channel = 1;
                arr.notes.push_back (n);
            }
        }
        else if (isRomanticChorus)
        {
            // Bata Chalu Chalu inspired flowing romantic piano arpeggio + warm bass
            const int rootBass = info.midiNotes[0];
            const int fifthNote = (info.noteCount >= 3) ? info.midiNotes[2] : (rootBass + 7);
            const int thirdNote = (info.noteCount >= 2) ? info.midiNotes[1] : (rootBass + 4);
            const int topNote   = (info.noteCount >= 4) ? info.midiNotes[3] : (rootBass + 12);

            // Sustained warm left-hand bass on beat 0 and soft re-articulation on beat 2
            {
                GeneratedNote bass1;
                bass1.startBeats = std::max (0.0, barStart + jitterTime());
                bass1.durationBeats = 3.85;
                bass1.midiNote = rootBass;
                bass1.velocity = jitterVel (82);
                bass1.channel = 1;
                arr.notes.push_back (bass1);
            }

            // 8th-note broken chord rolling pattern (adapts per vocal via arpPatternVariant)
            std::array<int, 8> arpSeq{};
            if (arpPatternVariant == 0)
                arpSeq = { rootBass, fifthNote, rootBass + 12, thirdNote, fifthNote, thirdNote, topNote, fifthNote };
            else if (arpPatternVariant == 1)
                arpSeq = { rootBass, thirdNote, fifthNote, topNote, fifthNote, thirdNote, fifthNote, topNote };
            else if (arpPatternVariant == 2)
                arpSeq = { rootBass, fifthNote, thirdNote, fifthNote, topNote, fifthNote, thirdNote, fifthNote };
            else
                arpSeq = { rootBass, fifthNote, topNote, thirdNote, fifthNote, topNote, thirdNote, fifthNote };

            for (int step = 0; step < 8; ++step)
            {
                // Keep step 0 subtle since bass1 already plays it
                if (step == 0) continue;

                GeneratedNote n;
                n.startBeats = std::max (0.0, barStart + static_cast<double> (step) * 0.5 + jitterTime());
                n.durationBeats = (step == 7) ? 0.48 : 0.85; // overlapping pedal-like sustain
                n.midiNote = std::clamp (arpSeq[static_cast<size_t> (step)], 48, 76);
                const int baseVel = (step % 2 == 0) ? 74 : 62;
                n.velocity = jitterVel (baseVel);
                n.channel = 1;
                arr.notes.push_back (n);
            }
        }
        else if (isSufiDrone)
        {
            // Sustained root + 5th drone with gentle mid-bar swell
            for (int k = 0; k < std::min (3, info.noteCount); ++k)
            {
                GeneratedNote n;
                n.startBeats = std::max (0.0, barStart + static_cast<double> (k) * strumBeats);
                n.durationBeats = 3.92;
                n.midiNote = info.midiNotes[static_cast<size_t> (k)];
                n.velocity = jitterVel (k == 0 ? 86 : 70);
                n.channel = 1;
                arr.notes.push_back (n);
            }
        }
        else
        {
            // Auto Vocal-Fit / Emotional / Uplifting: expressive split-bar piano chords
            const std::array<double, 2> hits = isUplifting ? std::array<double, 2> { 0.0, 2.5 }
                                                           : std::array<double, 2> { 0.0, 2.0 };
            for (size_t h = 0; h < hits.size(); ++h)
            {
                const double dur = (h == 0) ? (hits[1] - 0.1) : (3.9 - hits[1]);
                for (int k = 0; k < info.noteCount; ++k)
                {
                    GeneratedNote n;
                    n.startBeats = std::max (0.0, barStart + hits[h] + static_cast<double> (k) * strumBeats + jitterTime());
                    n.durationBeats = std::max (0.35, dur);
                    n.midiNote = info.midiNotes[static_cast<size_t> (k)];
                    n.velocity = jitterVel (h == 0 ? 84 : 70);
                    n.channel = 1;
                    arr.notes.push_back (n);
                }
            }
        }

        // --------------------------------------------------------------------
        // 2. CHORUS-TRACKING / LYRICAL MELODY LAYER (Channel 2)
        //    Disabled in "Basic Chords Only" mode or when melodyDensity == 0
        // --------------------------------------------------------------------
        if (!isBasicChordsOnly && melodyDensity > 0.05f)
        {
            const int stepsPerBar = 8; // 8th-note grid
            for (int step = 0; step < stepsPerBar; ++step)
            {
                // Density gate (stronger on beat 0, 2, 3.5 for romantic phrasing)
                const bool isAccentStep = (step == 0 || step == 2 || step == 4 || step == 6);
                const float prob = melodyDensity * (isAccentStep ? 0.92f : 0.48f);
                if (uni01 (rng) > prob)
                    continue;

                float targetMidi = static_cast<float> (info.midiNotes[static_cast<size_t> (info.noteCount - 1)] + 12);

                if (analysis.valid)
                {
                    const int globalSlice = std::clamp (
                        ((bar * stepsPerBar + step) * VocalAnalysisResult::kNumSlices) / (arr.numBars * stepsPerBar),
                        0, VocalAnalysisResult::kNumSlices - 1);

                    const float vocalMidi = analysis.sliceAvgMidi[static_cast<size_t> (globalSlice)];
                    const float vocalVoiced = analysis.sliceVoicedRatio[static_cast<size_t> (globalSlice)];

                    if (isRomanticChorus)
                    {
                        // Lock onto the vocal's main chorus motif & echo/harmonize it in upper piano register
                        const int motifIdx = (bar * stepsPerBar + step) % 16;
                        const float chorusMidi = analysis.chorusMotifMidi[static_cast<size_t> (motifIdx)];

                        if (vocalVoiced > 0.2f && vocalMidi > 36.0f)
                        {
                            // Follow the vocal's live contour in a lyrical upper octave
                            targetMidi = vocalMidi + 12.0f;
                        }
                        else if (chorusMidi > 36.0f)
                        {
                            // During vocal breaths/gaps, play the main chorus motif as a romantic piano fill!
                            targetMidi = chorusMidi + 12.0f;
                        }
                    }
                    else if (vocalVoiced > 0.2f && vocalMidi > 36.0f)
                    {
                        targetMidi = vocalMidi + 12.0f;
                    }
                }

                // Quantize strictly to the chosen Root Key & Scale in piano right-hand range (67..86)
                while (targetMidi < 67.0f) targetMidi += 12.0f;
                while (targetMidi > 86.0f) targetMidi -= 12.0f;
                const int quantizedNote = quantizeMidiToScale (targetMidi, arr.rootPc, scale, 67, 86);

                GeneratedNote mel;
                mel.startBeats = std::max (0.0, barStart + static_cast<double> (step) * 0.5 + jitterTime());
                mel.durationBeats = isAccentStep ? 0.85 : 0.45;
                mel.midiNote = quantizedNote;
                mel.velocity = jitterVel (isAccentStep ? 86 : 72);
                mel.channel = 2;
                arr.notes.push_back (mel);
            }
        }
    }

    // Sort all notes chronologically
    std::sort (arr.notes.begin(), arr.notes.end(), [] (const GeneratedNote& a, const GeneratedNote& b)
    {
        if (std::abs (a.startBeats - b.startBeats) > 1e-6)
            return a.startBeats < b.startBeats;
        return a.midiNote < b.midiNote;
    });

    return arr;
}

bool ChordMelodyEngine::writeMidiFile (const GeneratedArrangement& arrangement,
                                       const juce::File& destinationFile,
                                       bool includeChords,
                                       bool includeMelody)
{
    juce::MidiFile midiFile;
    constexpr int ticksPerQuarter = 960;
    midiFile.setTicksPerQuarterNote (ticksPerQuarter);

    // Track 0: Tempo & Time Signature (FL Studio reads this for exact BPM sync)
    juce::MidiMessageSequence metaTrack;
    const int microsPerQuarter = static_cast<int> (std::round (60000000.0 / std::clamp (arrangement.bpm, 50.0, 200.0)));
    metaTrack.addEvent (juce::MidiMessage::tempoMetaEvent (microsPerQuarter), 0.0);
    metaTrack.addEvent (juce::MidiMessage::timeSignatureMetaEvent (4, 4), 0.0);
    metaTrack.addEvent (juce::MidiMessage::textMetaEvent (3, "VocalChord AI"), 0.0);
    metaTrack.sort();
    midiFile.addTrack (metaTrack);

    juce::MidiMessageSequence chordsTrack;
    juce::MidiMessageSequence melodyTrack;
    chordsTrack.addEvent (juce::MidiMessage::textMetaEvent (3, "Piano Chords"), 0.0);
    melodyTrack.addEvent (juce::MidiMessage::textMetaEvent (3, "Chorus Melody"), 0.0);

    bool hasChords = false;
    bool hasMelody = false;

    for (const auto& n : arrangement.notes)
    {
        if (n.channel == 1 && !includeChords) continue;
        if (n.channel == 2 && !includeMelody) continue;

        const double startTick = std::max (0.0, n.startBeats * static_cast<double> (ticksPerQuarter));
        const double endTick   = startTick + std::max (60.0, n.durationBeats * static_cast<double> (ticksPerQuarter));
        const int noteNum      = std::clamp (n.midiNote, 24, 108);
        const juce::uint8 vel  = static_cast<juce::uint8> (std::clamp (n.velocity, 1, 127));

        auto& targetSeq = (n.channel == 2) ? melodyTrack : chordsTrack;
        if (n.channel == 2) hasMelody = true; else hasChords = true;

        targetSeq.addEvent (juce::MidiMessage::noteOn (1, noteNum, vel), startTick);
        targetSeq.addEvent (juce::MidiMessage::noteOff (1, noteNum), endTick);
    }

    if (hasChords)
    {
        chordsTrack.sort();
        chordsTrack.updateMatchedPairs();
        midiFile.addTrack (chordsTrack);
    }

    if (hasMelody)
    {
        melodyTrack.sort();
        melodyTrack.updateMatchedPairs();
        midiFile.addTrack (melodyTrack);
    }

    destinationFile.getParentDirectory().createDirectory();
    if (destinationFile.existsAsFile())
        destinationFile.deleteFile();

    juce::FileOutputStream outStream (destinationFile);
    if (!outStream.openedOk())
        return false;

    return midiFile.writeTo (outStream, 1); // Format 1 (multi-track, standard for FL Studio)
}

} // namespace VocalAI
