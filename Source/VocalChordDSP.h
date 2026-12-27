#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

// Pure C++17 Vocal Analysis & Diatonic 1-3-5 Chord Engine
// Implements Kurfaat-style vocal chord workflow:
//   1. Lock Scale first (all chords strictly from the 7 diatonic scale notes)
//   2. Count 1-3-5 diatonically inside the scale (skip 2 & 4 in scale, not semitones)
//   3. Weighted bar-by-bar vocal pitch analysis (CMND confidence + stability + strong-beat weights)
//   4. Same-melody detection (copy chord when a bar repeats an earlier bar's vocal melody)
//   5. Phrase-end turnaround variation (avoid repeating VI/IV at bar 4/8 when v/V fits)
//   6. Smart two-sided gap fill for intro/middle/outro silences + instant vocal re-analysis
class VocalChordDSP
{
public:
    static constexpr int kMaxBars = 256;

    enum BarStatus : uint8_t
    {
        StatusEmpty      = 0,
        StatusVocal      = 1,
        StatusCopy       = 2,
        StatusTurnaround = 3,
        StatusAutoFill   = 4,
        StatusManual     = 5
    };

    enum ChordPattern : int
    {
        PatternBlock = 0, // Classic 1-3-5 triad held across the bar
        PatternArp   = 1, // 1 -> 3 -> 5 -> 3 broken piano arpeggio
        PatternPulse = 2  // 1-3-5 gentle rhythmic hits per beat
    };

    struct BarChord
    {
        uint8_t status = StatusEmpty; // 0..5 (3 bits)
        uint8_t degree = 0;           // 0..6 (3 bits: I..VII)
        uint8_t note1  = 48;          // Root "1" MIDI note (7 bits)
        uint8_t note3  = 52;          // Third "3" MIDI note (7 bits)
        uint8_t note5  = 55;          // Fifth "5" MIDI note (7 bits)
        uint8_t confPct = 0;          // 0..100 match confidence (packed as 5 bits)

        bool isValid() const noexcept { return status != StatusEmpty; }

        bool isVocalAnchor() const noexcept
        {
            return status == StatusVocal
                || status == StatusCopy
                || status == StatusTurnaround
                || status == StatusManual;
        }

        uint32_t pack() const noexcept
        {
            const uint32_t d  = static_cast<uint32_t> (degree & 0x07u);
            const uint32_t s  = static_cast<uint32_t> (status & 0x07u);
            const uint32_t n1 = static_cast<uint32_t> (note1  & 0x7Fu);
            const uint32_t n3 = static_cast<uint32_t> (note3  & 0x7Fu);
            const uint32_t n5 = static_cast<uint32_t> (note5  & 0x7Fu);
            const uint32_t cq = static_cast<uint32_t> (std::clamp (static_cast<int> (std::lround (confPct * 31.0f / 100.0f)), 0, 31));
            return d | (s << 3) | (n1 << 6) | (n3 << 13) | (n5 << 20) | (cq << 27);
        }

        static BarChord unpack (uint32_t v) noexcept
        {
            BarChord c;
            c.degree  = static_cast<uint8_t> ( v        & 0x07u);
            c.status  = static_cast<uint8_t> ((v >> 3)  & 0x07u);
            c.note1   = static_cast<uint8_t> ((v >> 6)  & 0x7Fu);
            c.note3   = static_cast<uint8_t> ((v >> 13) & 0x7Fu);
            c.note5   = static_cast<uint8_t> ((v >> 20) & 0x7Fu);
            const uint32_t cq = (v >> 27) & 0x1Fu;
            c.confPct = static_cast<uint8_t> (std::clamp (static_cast<int> (std::lround (cq * 100.0f / 31.0f)), 0, 100));
            return c;
        }
    };

    struct BarAnalysis
    {
        std::array<float, 12> hist {};             // Weighted 12-bin vocal pitch-class energy
        std::array<int, 4>    beatDomPc { -1, -1, -1, -1 }; // Dominant pitch class per beat quarter
        int   firstStrongPc = -1;                  // First stable voiced note in the bar
        int   dominantPc    = -1;                  // Strongest pitch class in the bar
        float totalWeight   = 0.0f;                // Total reliability-weighted energy
        int   voicedFrames  = 0;                   // Number of stable voiced frames

        bool hasVocal() const noexcept { return voicedFrames >= 12 && totalWeight >= 1.2f; }

        void clear() noexcept
        {
            hist.fill (0.0f);
            beatDomPc.fill (-1);
            firstStrongPc = -1;
            dominantPc    = -1;
            totalWeight   = 0.0f;
            voicedFrames  = 0;
        }
    };

    struct BarSolveInfo
    {
        BarChord chord {};
        int refBarIdx = -1; // >= 0 when StatusCopy points to an earlier bar
        std::array<int, 3> topDegrees { 0, 3, 4 };
    };

    struct YinFrame
    {
        float midi       = -1.0f;
        float confidence = 0.0f; // 0..1 harmonic clarity (CMND dip quality)
        float rms        = 0.0f;
        int   stableRun  = 0;    // Consecutive voiced frames within ~1.6 semitones
        bool  voiced     = false;
    };

    // 7 diatonic scales: every degree (0..6) produces an exact 1-3-5 triad
    static constexpr int kNumScales = 7;

    static const std::array<int, 7>& getScaleIntervals (int scaleIdx) noexcept
    {
        static constexpr std::array<std::array<int, 7>, kNumScales> kScales = {{
            { 0, 2, 4, 5, 7, 9, 11 }, // 0: Major (Bilawal)
            { 0, 2, 3, 5, 7, 8, 10 }, // 1: Natural Minor (Asavari)
            { 0, 2, 3, 5, 7, 8, 11 }, // 2: Harmonic Minor
            { 0, 2, 3, 5, 7, 9, 10 }, // 3: Dorian (Kafi)
            { 0, 1, 3, 5, 7, 8, 10 }, // 4: Phrygian (Bhairavi)
            { 0, 2, 4, 6, 7, 9, 11 }, // 5: Lydian (Kalyan)
            { 0, 2, 4, 5, 7, 9, 10 }  // 6: Mixolydian (Khamaj)
        }};
        const int idx = std::clamp (scaleIdx, 0, kNumScales - 1);
        return kScales[static_cast<size_t> (idx)];
    }

    static const char* getNoteName (int pc) noexcept
    {
        // Sharp spellings matching FL Studio Piano Roll (e.g. A#, D#, G#)
        static const char* const kNames[12] = {
            "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
        };
        return kNames[((pc % 12) + 12) % 12];
    }

    static int getTriadQuality (int pc1, int pc3, int pc5) noexcept
    {
        const int third = ((pc3 - pc1) % 12 + 12) % 12;
        const int fifth = ((pc5 - pc1) % 12 + 12) % 12;
        if (third == 4 && fifth == 7) return 0; // Major
        if (third == 3 && fifth == 7) return 1; // Minor
        if (third == 3 && fifth == 6) return 2; // Diminished
        if (third == 4 && fifth == 8) return 3; // Augmented
        return (third <= 3) ? 1 : 0;
    }

    static const char* getRomanNumeral (int degree, int quality) noexcept
    {
        static const char* const kMaj[7] = { "I", "II", "III", "IV", "V", "VI", "VII" };
        static const char* const kMin[7] = { "i", "ii", "iii", "iv", "v", "vi", "vii" };
        static const char* const kDim[7] = { "i*", "ii*", "iii*", "iv*", "v*", "vi*", "vii*" };
        static const char* const kAug[7] = { "I+", "II+", "III+", "IV+", "V+", "VI+", "VII+" };
        const int d = std::clamp (degree, 0, 6);
        if (quality == 0) return kMaj[d];
        if (quality == 1) return kMin[d];
        if (quality == 2) return kDim[d];
        return kAug[d];
    }

    static std::string getChordSymbol (const BarChord& c)
    {
        if (! c.isValid())
            return "--";
        const int q = getTriadQuality (c.note1 % 12, c.note3 % 12, c.note5 % 12);
        std::string s = getNoteName (c.note1 % 12);
        if (q == 1)      s += "m";
        else if (q == 2) s += "dim";
        else if (q == 3) s += "aug";
        return s;
    }

    static std::string getChordNotesText (const BarChord& c)
    {
        if (! c.isValid())
            return "--";
        return std::string (getNoteName (c.note1)) + "-"
             + std::string (getNoteName (c.note3)) + "-"
             + std::string (getNoteName (c.note5));
    }

    static int getChordDegreeForPc (int pc, int rootPc, int scaleIdx) noexcept
    {
        const auto& iv = getScaleIntervals (scaleIdx);
        const int normPc = ((pc % 12) + 12) % 12;
        for (int d = 0; d < 7; ++d)
        {
            if (((rootPc + iv[static_cast<size_t> (d)]) % 12) == normPc)
                return d;
        }
        return -1;
    }

    // Builds pure diatonic 1-3-5 triad (counting 1, skip 2, 3, skip 4, 5 inside the scale)
    static BarChord buildTriad (int rootPc, int scaleIdx, int degree, int octave,
                                uint8_t status, uint8_t confPct = 0) noexcept
    {
        const auto& intervals = getScaleIntervals (scaleIdx);
        const int d = ((degree % 7) + 7) % 7;
        const int baseMidi = std::clamp ((octave + 1) * 12, 24, 84); // octave 3 => C3 (48)

        const int iv1  = intervals[static_cast<size_t> (d)];
        const int raw3 = intervals[static_cast<size_t> ((d + 2) % 7)] + (((d + 2) >= 7) ? 12 : 0);
        const int raw5 = intervals[static_cast<size_t> ((d + 4) % 7)] + (((d + 4) >= 7) ? 12 : 0);

        int n1 = baseMidi + ((rootPc % 12) + 12) % 12 + iv1;
        while (n1 >= baseMidi + 12) n1 -= 12;
        while (n1 < baseMidi)       n1 += 12;

        const int n3 = std::clamp (n1 + (raw3 - iv1), 24, 108);
        const int n5 = std::clamp (n1 + (raw5 - iv1), 24, 108);

        BarChord c;
        c.status  = status;
        c.degree  = static_cast<uint8_t> (d);
        c.note1   = static_cast<uint8_t> (std::clamp (n1, 24, 108));
        c.note3   = static_cast<uint8_t> (n3);
        c.note5   = static_cast<uint8_t> (n5);
        c.confPct = static_cast<uint8_t> (std::min<int> (100, confPct));
        return c;
    }

    static int countCommonPitchClasses (int rootPc, int scaleIdx, int degA, int degB) noexcept
    {
        if (degA < 0 || degB < 0) return 0;
        const auto& iv = getScaleIntervals (scaleIdx);
        const std::array<int, 3> a = {
            (rootPc + iv[static_cast<size_t> (degA % 7)]) % 12,
            (rootPc + iv[static_cast<size_t> ((degA + 2) % 7)]) % 12,
            (rootPc + iv[static_cast<size_t> ((degA + 4) % 7)]) % 12
        };
        const std::array<int, 3> b = {
            (rootPc + iv[static_cast<size_t> (degB % 7)]) % 12,
            (rootPc + iv[static_cast<size_t> ((degB + 2) % 7)]) % 12,
            (rootPc + iv[static_cast<size_t> ((degB + 4) % 7)]) % 12
        };
        int common = 0;
        for (int x : a)
            for (int y : b)
                if (x == y) ++common;
        return common;
    }

    // Ranks all 7 diatonic 1-3-5 chords against a bar's analyzed vocal histogram
    static void scoreDegreesForBar (const BarAnalysis& bar,
                                    int rootPc,
                                    int scaleIdx,
                                    int prevDegree,
                                    std::array<float, 7>& outScores,
                                    std::array<int, 3>& outTop3,
                                    std::array<uint8_t, 7>& outMatchPct) noexcept
    {
        outScores.fill (-1.0e9f);
        outMatchPct.fill (0);
        outTop3 = { 0, 3, 4 };

        float totalW = 0.0f;
        for (float v : bar.hist) totalW += v;
        if (totalW <= 1.0e-5f)
            return;

        const auto& iv = getScaleIntervals (scaleIdx);
        std::array<int, 7> order = { 0, 1, 2, 3, 4, 5, 6 };

        for (int d = 0; d < 7; ++d)
        {
            const int pc1 = (rootPc + iv[static_cast<size_t> (d)]) % 12;
            const int pc3 = (rootPc + iv[static_cast<size_t> ((d + 2) % 7)]) % 12;
            const int pc5 = (rootPc + iv[static_cast<size_t> ((d + 4) % 7)]) % 12;

            const float h1 = bar.hist[static_cast<size_t> (pc1)];
            const float h3 = bar.hist[static_cast<size_t> (pc3)];
            const float h5 = bar.hist[static_cast<size_t> (pc5)];
            const float inChord  = h1 + h3 + h5;
            const float outChord = std::max (0.0f, totalW - inChord);

            // Base match % = share of weighted vocal energy landing inside this 1-3-5 triad
            const float coverage = inChord / totalW;
            const float rootBias = h1 / totalW;
            const float matchPctF = std::clamp ((coverage * 0.85f + rootBias * 0.35f) * 100.0f, 0.0f, 100.0f);
            outMatchPct[static_cast<size_t> (d)] = static_cast<uint8_t> (std::lround (matchPctF));

            // Harmony scoring: Root > Third > Fifth, penalize clashing vocal notes
            float score = 1.45f * h1 + 1.22f * h3 + 1.08f * h5 - 0.55f * outChord;

            // Anchor bonuses for downbeat strong note & bar dominant note
            if (bar.firstStrongPc >= 0)
            {
                if (bar.firstStrongPc == pc1)      score += 0.28f * totalW;
                else if (bar.firstStrongPc == pc3) score += 0.16f * totalW;
                else if (bar.firstStrongPc == pc5) score += 0.13f * totalW;
            }
            if (bar.dominantPc >= 0)
            {
                if (bar.dominantPc == pc1)         score += 0.20f * totalW;
                else if (bar.dominantPc == pc3)    score += 0.11f * totalW;
                else if (bar.dominantPc == pc5)    score += 0.09f * totalW;
            }

            // Musical song prior (favors classic chords, avoids random dim chords unless clearly sung)
            const int qual = getTriadQuality (pc1, pc3, pc5);
            if (d == 0)
                score += 0.12f * totalW;
            else if (d == 3 || d == 4 || d == 5)
                score += 0.09f * totalW;
            else if (d == 2 || d == 1)
                score += 0.02f * totalW;

            if (qual == 2 && coverage < 0.88f)
                score -= 0.28f * totalW;

            // Smooth voice leading (common notes reward: e.g. Gm -> D# shares G & A#!)
            if (prevDegree >= 0)
            {
                const int common = countCommonPitchClasses (rootPc, scaleIdx, prevDegree, d);
                score += static_cast<float> (common) * 0.045f * totalW;
                const int diff = (d - prevDegree + 7) % 7;
                if (diff == 3 || diff == 4) // strong fourth/fifth root motion
                    score += 0.04f * totalW;
            }

            outScores[static_cast<size_t> (d)] = score;
        }

        // Sort degrees descending by score to extract top-3 vocal-matched candidates
        std::sort (order.begin(), order.end(), [&outScores] (int a, int b)
        {
            return outScores[static_cast<size_t> (a)] > outScores[static_cast<size_t> (b)];
        });
        outTop3 = { order[0], order[1], order[2] };
    }

    // Cosine + beat-contour similarity between two vocal bars (Kurfaat "same melody = copy chord" rule)
    static float computeMelodySimilarity (const BarAnalysis& a, const BarAnalysis& b) noexcept
    {
        float dot = 0.0f, normA = 0.0f, normB = 0.0f;
        for (int pc = 0; pc < 12; ++pc)
        {
            const float va = a.hist[static_cast<size_t> (pc)];
            const float vb = b.hist[static_cast<size_t> (pc)];
            dot   += va * vb;
            normA += va * va;
            normB += vb * vb;
        }
        const float denom = std::sqrt (normA * normB);
        if (denom <= 1.0e-6f)
            return 0.0f;
        const float cosSim = dot / denom;

        // Beat-by-beat melodic contour comparison
        int comparedBeats = 0;
        float matchBeats  = 0.0f;
        for (int q = 0; q < 4; ++q)
        {
            const int pa = a.beatDomPc[static_cast<size_t> (q)];
            const int pb = b.beatDomPc[static_cast<size_t> (q)];
            if (pa >= 0 && pb >= 0)
            {
                ++comparedBeats;
                int dist = std::abs (pa - pb);
                if (dist > 6) dist = 12 - dist;
                if (dist == 0)      matchBeats += 1.0f;
                else if (dist == 1) matchBeats += 0.55f;
            }
        }

        if (comparedBeats >= 2)
        {
            const float contourSim = matchBeats / static_cast<float> (comparedBeats);
            return 0.62f * cosSim + 0.38f * contourSim;
        }
        return cosSim;
    }

    // Full-song solver implementing ALL Kurfaat rules + smart two-sided gap filling
    static void solveSongChords (const std::vector<BarAnalysis>& barData,
                                 const std::vector<int>& manualDegrees, // -1 if not manually locked
                                 int rootPc,
                                 int scaleIdx,
                                 int octave,
                                 bool enableSameMelodyCopy,
                                 bool enableTurnaround,
                                 int activeBarHorizon, // last bar played/touched (-1 = infer)
                                 std::vector<BarSolveInfo>& outBars)
    {
        const int n = static_cast<int> (barData.size());
        outBars.assign (static_cast<size_t> (n), BarSolveInfo{});

        int prevDeg = -1;
        int lastActiveBar = activeBarHorizon;

        // Pass 1: Vocal bars & Manual locks + Same-Melody Copy + Phrase-End Turnaround
        for (int i = 0; i < n; ++i)
        {
            auto& dst = outBars[static_cast<size_t> (i)];
            const int manDeg = (i < static_cast<int> (manualDegrees.size())) ? manualDegrees[static_cast<size_t> (i)] : -1;

            if (manDeg >= 0)
            {
                dst.chord = buildTriad (rootPc, scaleIdx, manDeg, octave, StatusManual, 100);
                dst.refBarIdx = -1;
                if (barData[static_cast<size_t> (i)].hasVocal())
                {
                    std::array<float, 7> sc {};
                    std::array<uint8_t, 7> pct {};
                    scoreDegreesForBar (barData[static_cast<size_t> (i)], rootPc, scaleIdx, prevDeg, sc, dst.topDegrees, pct);
                }
                else
                {
                    dst.topDegrees = { manDeg, (manDeg + 3) % 7, (manDeg + 4) % 7 };
                }
                prevDeg = manDeg;
                lastActiveBar = std::max (lastActiveBar, i);
                continue;
            }

            const auto& ba = barData[static_cast<size_t> (i)];
            if (! ba.hasVocal())
                continue;

            lastActiveBar = std::max (lastActiveBar, i);

            // Always compute top-3 vocal match candidates for bar auditioning
            std::array<float, 7> scores {};
            std::array<uint8_t, 7> matchPcts {};
            scoreDegreesForBar (ba, rootPc, scaleIdx, prevDeg, scores, dst.topDegrees, matchPcts);

            int chosenDeg = dst.topDegrees[0];
            uint8_t chosenStatus = StatusVocal;
            int refIdx = -1;

            // Rule A: Same-Melody Copy (prefer structural echoes i-2, i-4, i-8 first!)
            if (enableSameMelodyCopy && i >= 2)
            {
                float bestSim = 0.0f;
                int   bestRef = -1;

                // Structural offset check order: phrase mirror (2, 4, 8), then any earlier vocal bar
                auto considerRef = [&] (int j)
                {
                    if (j < 0 || j >= i) return;
                    const auto& refBar = outBars[static_cast<size_t> (j)].chord;
                    if (! refBar.isVocalAnchor()) return;
                    // Don't copy a bar whose chord was specifically tweaked to a turnaround
                    if (refBar.status == StatusTurnaround && ((i % 4) != 3)) return;
                    if (! barData[static_cast<size_t> (j)].hasVocal()) return;

                    float sim = computeMelodySimilarity (ba, barData[static_cast<size_t> (j)]);
                    if ((i - j) == 2 || (i - j) == 4 || (i - j) == 8)
                        sim += 0.03f; // slight structural preference

                    if (sim >= 0.80f && sim > bestSim)
                    {
                        bestSim = sim;
                        bestRef = j;
                    }
                };

                considerRef (i - 2);
                considerRef (i - 4);
                considerRef (i - 8);
                for (int j = 0; j < i; ++j)
                    considerRef (j);

                if (bestRef >= 0)
                {
                    const int refDeg = static_cast<int> (outBars[static_cast<size_t> (bestRef)].chord.degree);
                    // Only copy if it doesn't badly clash with the current bar's sung notes
                    if (matchPcts[static_cast<size_t> (refDeg)] >= 42)
                    {
                        chosenDeg    = refDeg;
                        chosenStatus = StatusCopy;
                        refIdx       = bestRef;
                    }
                }
            }

            // Rule B: Phrase-End Turnaround Variation (Bar 4, 8, 12, ... -> prefer v/V if repeating VI/IV)
            if (enableTurnaround && ((i % 4) == 3))
            {
                const int barTwoAgo = (i >= 2 && outBars[static_cast<size_t> (i - 2)].chord.isVocalAnchor())
                    ? static_cast<int> (outBars[static_cast<size_t> (i - 2)].chord.degree)
                    : -1;
                const int domDeg = 4; // v in Minor (e.g. Dm in G Minor), V in Major (e.g. G in C Major)
                const float bestScore = scores[static_cast<size_t> (chosenDeg)];
                const float domScore  = scores[static_cast<size_t> (domDeg)];

                const bool repeatsNonTonic = (barTwoAgo >= 0 && barTwoAgo != 0 && chosenDeg == barTwoAgo);
                const bool domFitsWell     = (matchPcts[static_cast<size_t> (domDeg)] >= 52)
                                          && (bestScore <= 1.0e-5f || domScore >= bestScore * 0.72f);

                if ((repeatsNonTonic && domFitsWell) || (chosenDeg == domDeg && chosenStatus == StatusVocal))
                {
                    chosenDeg    = domDeg;
                    chosenStatus = StatusTurnaround;
                    refIdx       = -1;
                }
            }

            dst.chord = buildTriad (rootPc, scaleIdx, chosenDeg, octave, chosenStatus, matchPcts[static_cast<size_t> (chosenDeg)]);
            dst.refBarIdx = refIdx;
            prevDeg = chosenDeg;
        }

        // Pass 2: Smart Two-Sided Gap Fill (Intro, Middle breaks, Outro)
        if (lastActiveBar < 0)
            return;

        auto pickBridge = [] (int leftDeg, int rightDeg) noexcept -> int
        {
            if (leftDeg == rightDeg) return leftDeg;
            if (leftDeg == 0 && rightDeg == 5) return 4;
            if (leftDeg == 5 && rightDeg == 0) return 4;
            if (leftDeg == 3 && rightDeg == 0) return 4;
            if (leftDeg == 0 && rightDeg == 3) return 0;
            if (leftDeg == 1 && rightDeg == 0) return 4;
            if (leftDeg == 4 && rightDeg == 5) return 3;
            return leftDeg;
        };

        int i = 0;
        while (i <= lastActiveBar)
        {
            if (outBars[static_cast<size_t> (i)].chord.isVocalAnchor())
            {
                ++i;
                continue;
            }

            const int gapStart = i;
            while (i <= lastActiveBar && ! outBars[static_cast<size_t> (i)].chord.isVocalAnchor())
                ++i;
            const int gapEnd = i - 1;
            const int gapLen = gapEnd - gapStart + 1;

            const int leftDeg = (gapStart > 0 && outBars[static_cast<size_t> (gapStart - 1)].chord.isVocalAnchor())
                ? static_cast<int> (outBars[static_cast<size_t> (gapStart - 1)].chord.degree) : -1;
            const int rightDeg = (gapEnd + 1 <= lastActiveBar && outBars[static_cast<size_t> (gapEnd + 1)].chord.isVocalAnchor())
                ? static_cast<int> (outBars[static_cast<size_t> (gapEnd + 1)].chord.degree) : -1;

            for (int k = 0; k < gapLen; ++k)
            {
                int deg = 0;
                if (leftDeg < 0 && rightDeg >= 0)
                {
                    if (gapLen == 1)      deg = 0;
                    else if (gapLen == 2) deg = (k == 0) ? 0 : (rightDeg == 0 ? 4 : 3);
                    else
                    {
                        static constexpr int kIntro[4] = { 0, 5, 3, 4 };
                        deg = kIntro[k % 4];
                    }
                }
                else if (leftDeg >= 0 && rightDeg < 0)
                {
                    if (gapLen == 1 || k == gapLen - 1) deg = 0;
                    else if (k == gapLen - 2 && leftDeg != 4) deg = 4;
                    else deg = (k == 0) ? leftDeg : 3;
                }
                else if (leftDeg >= 0 && rightDeg >= 0)
                {
                    if (gapLen == 1)      deg = pickBridge (leftDeg, rightDeg);
                    else if (gapLen == 2) deg = (k == 0) ? leftDeg : (rightDeg == 0 ? 4 : 3);
                    else
                    {
                        if (k == gapLen - 1)
                            deg = (rightDeg == 0 || rightDeg == 5) ? 4 : 3;
                        else
                        {
                            static constexpr int kMid[4] = { 0, 3, 5, 4 };
                            deg = (k == 0) ? leftDeg : kMid[k % 4];
                        }
                    }
                }

                auto& dst = outBars[static_cast<size_t> (gapStart + k)];
                dst.chord = buildTriad (rootPc, scaleIdx, deg, octave, StatusAutoFill, 0);
                dst.refBarIdx = -1;
                dst.topDegrees = { deg, 0, 4 };
            }
        }
    }

    // Live gap-fill continuation during streaming playback before future bars exist
    static int chooseLiveGapDegree (int prevDeg, int consecutiveGapCount) noexcept
    {
        if (prevDeg < 0) return 0;
        if (consecutiveGapCount <= 1) return prevDeg;
        static constexpr int kLoop[7] = { 3, 4, 5, 4, 0, 3, 0 };
        return kLoop[std::clamp (prevDeg, 0, 6)];
    }

    // Krumhansl-Schmuckler major/minor Auto Key detector from global vocal histogram
    static bool detectKeyFromHistogram (const std::array<float, 12>& hist, int& outRootPc, int& outScaleIdx) noexcept
    {
        float sum = 0.0f;
        for (float v : hist) sum += v;
        if (sum < 8.0f)
            return false;

        static constexpr float kMajorProfile[12] = {
            6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f
        };
        static constexpr float kMinorProfile[12] = {
            6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f
        };

        auto corr = [&hist] (const float prof[12], int root) -> float
        {
            float meanH = 0.0f, meanP = 0.0f;
            for (int i = 0; i < 12; ++i)
            {
                meanH += hist[static_cast<size_t> (i)];
                meanP += prof[i];
            }
            meanH /= 12.0f;
            meanP /= 12.0f;

            float num = 0.0f, denH = 0.0f, denP = 0.0f;
            for (int i = 0; i < 12; ++i)
            {
                const float dh = hist[static_cast<size_t> ((i + root) % 12)] - meanH;
                const float dp = prof[i] - meanP;
                num  += dh * dp;
                denH += dh * dh;
                denP += dp * dp;
            }
            const float den = std::sqrt (denH * denP);
            return (den > 1.0e-8f) ? (num / den) : -1.0f;
        };

        float bestCorr = -2.0f;
        int bestRoot = 0;
        int bestScale = 0;

        for (int r = 0; r < 12; ++r)
        {
            const float cmaj = corr (kMajorProfile, r);
            if (cmaj > bestCorr) { bestCorr = cmaj; bestRoot = r; bestScale = 0; }
            const float cmin = corr (kMinorProfile, r);
            if (cmin > bestCorr) { bestCorr = cmin; bestRoot = r; bestScale = 1; }
        }

        outRootPc = bestRoot;
        outScaleIdx = bestScale;
        return true;
    }

    // =========================================================================
    // Real-Time Lightweight Decimated YIN Vocal Pitch Detector
    // =========================================================================
    void prepare (double newSampleRate)
    {
        sampleRate    = (newSampleRate > 8000.0) ? newSampleRate : 44100.0;
        decimFactor   = std::clamp (static_cast<int> (std::round (sampleRate / 12000.0)), 1, 8);
        effSampleRate = sampleRate / static_cast<double> (decimFactor);

        tauMin = std::max (4, static_cast<int> (std::floor (effSampleRate / 850.0)));
        tauMax = std::clamp (static_cast<int> (std::ceil (effSampleRate / 75.0)), tauMin + 4, kMaxAllowedLag);

        decimBuf.assign (static_cast<size_t> (kDecimBufLen), 0.0f);
        workBuf.assign  (static_cast<size_t> (kWinSize + tauMax + 2), 0.0f);
        diffBuf.assign  (static_cast<size_t> (tauMax + 2), 0.0f);
        cmndBuf.assign  (static_cast<size_t> (tauMax + 2), 1.0f);

        hpf.setHighPass (sampleRate, 85.0,   0.7071);
        lpf.setLowPass  (sampleRate, 1000.0, 0.7071);

        resetTracker();
    }

    void resetTracker() noexcept
    {
        std::fill (decimBuf.begin(), decimBuf.end(), 0.0f);
        hpf.reset();
        lpf.reset();

        decimWriteIdx   = 0;
        decimTick       = 0;
        decimHopCounter = 0;
        medianIdx       = 0;
        medianCount     = 0;
        midiHist.fill (60.0f);
        prevStableMidi  = -1.0f;
        stableStreak    = 0;
        lastFrame       = YinFrame{};
    }

    // Feeds one mono vocal sample; returns true whenever a new YIN frame completes (~5.5 ms)
    bool processDetectionSample (float monoSample, float gateDb, YinFrame& outFrame)
    {
        const float lp = lpf.process (hpf.process (monoSample));

        if (++decimTick < decimFactor)
            return false;
        decimTick = 0;

        decimBuf[static_cast<size_t> (decimWriteIdx)] = lp;
        decimWriteIdx = (decimWriteIdx + 1) % kDecimBufLen;

        if (++decimHopCounter < kDecimHop)
            return false;
        decimHopCounter = 0;

        const float gateLin = std::pow (10.0f, gateDb / 20.0f);
        lastFrame = runYinFrame (gateLin);
        outFrame = lastFrame;
        return true;
    }

    float getDetectedMidi() const noexcept { return lastFrame.voiced ? lastFrame.midi : -1.0f; }
    bool  isVoiced()        const noexcept { return lastFrame.voiced; }
    float getConfidence()   const noexcept { return lastFrame.voiced ? lastFrame.confidence : 0.0f; }

private:
    static constexpr int kWinSize       = 256;
    static constexpr int kMaxAllowedLag = 240;
    static constexpr int kDecimBufLen   = 512;
    static constexpr int kDecimHop      = 64;

    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f;
        float z1 = 0.0f, z2 = 0.0f;

        void reset() noexcept { z1 = 0.0f; z2 = 0.0f; }

        void setHighPass (double sr, double freq, double q) noexcept
        {
            const double omega = 2.0 * 3.14159265358979323846 * freq / sr;
            const double cosw  = std::cos (omega);
            const double alpha = std::sin (omega) / (2.0 * q);
            const double a0    = 1.0 + alpha;
            b0 = static_cast<float> (((1.0 + cosw) * 0.5) / a0);
            b1 = static_cast<float> (-(1.0 + cosw) / a0);
            b2 = static_cast<float> (((1.0 + cosw) * 0.5) / a0);
            a1 = static_cast<float> ((-2.0 * cosw) / a0);
            a2 = static_cast<float> ((1.0 - alpha) / a0);
        }

        void setLowPass (double sr, double freq, double q) noexcept
        {
            const double omega = 2.0 * 3.14159265358979323846 * freq / sr;
            const double cosw  = std::cos (omega);
            const double alpha = std::sin (omega) / (2.0 * q);
            const double a0    = 1.0 + alpha;
            b0 = static_cast<float> (((1.0 - cosw) * 0.5) / a0);
            b1 = static_cast<float> ((1.0 - cosw) / a0);
            b2 = static_cast<float> (((1.0 - cosw) * 0.5) / a0);
            a1 = static_cast<float> ((-2.0 * cosw) / a0);
            a2 = static_cast<float> ((1.0 - alpha) / a0);
        }

        float process (float x) noexcept
        {
            const float out = b0 * x + z1;
            z1 = b1 * x - a1 * out + z2;
            z2 = b2 * x - a2 * out;
            return out;
        }
    };

    static float median3 (float a, float b, float c) noexcept
    {
        if (a > b) std::swap (a, b);
        if (b > c) std::swap (b, c);
        if (a > b) std::swap (a, b);
        return b;
    }

    YinFrame runYinFrame (float gateLin)
    {
        YinFrame f;

        const int totalLen = kWinSize + tauMax;
        const int startIdx = (decimWriteIdx - totalLen + kDecimBufLen) % kDecimBufLen;
        for (int i = 0; i < totalLen; ++i)
            workBuf[static_cast<size_t> (i)] = decimBuf[static_cast<size_t> ((startIdx + i) % kDecimBufLen)];

        float energy = 0.0f;
        for (int j = tauMax; j < totalLen; ++j)
        {
            const float v = workBuf[static_cast<size_t> (j)];
            energy += v * v;
        }
        f.rms = std::sqrt (energy / static_cast<float> (kWinSize));
        if (f.rms < gateLin)
        {
            medianCount    = 0;
            prevStableMidi = -1.0f;
            stableStreak    = 0;
            return f;
        }

        diffBuf[0] = 0.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            float sum = 0.0f;
            for (int j = 0; j < kWinSize; ++j)
            {
                const float d = workBuf[static_cast<size_t> (j)] - workBuf[static_cast<size_t> (j + tau)];
                sum += d * d;
            }
            diffBuf[static_cast<size_t> (tau)] = sum;
        }

        cmndBuf[0] = 1.0f;
        float runningSum = 0.0f;
        for (int tau = 1; tau <= tauMax; ++tau)
        {
            runningSum += diffBuf[static_cast<size_t> (tau)];
            cmndBuf[static_cast<size_t> (tau)] = (runningSum > 1.0e-12f)
                ? (diffBuf[static_cast<size_t> (tau)] * static_cast<float> (tau) / runningSum)
                : 1.0f;
        }

        constexpr float kYinThresh = 0.16f;
        int   tauFound = -1;
        float bestVal  = 1.0f;

        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (cmndBuf[static_cast<size_t> (tau)] < kYinThresh)
            {
                while (tau + 1 < tauMax && cmndBuf[static_cast<size_t> (tau + 1)] < cmndBuf[static_cast<size_t> (tau)])
                    ++tau;
                tauFound = tau;
                bestVal  = cmndBuf[static_cast<size_t> (tau)];
                break;
            }
        }

        if (tauFound < 0)
        {
            int bestTau = tauMin;
            bestVal = cmndBuf[static_cast<size_t> (tauMin)];
            for (int tau = tauMin + 1; tau < tauMax; ++tau)
            {
                if (cmndBuf[static_cast<size_t> (tau)] < bestVal)
                {
                    bestVal = cmndBuf[static_cast<size_t> (tau)];
                    bestTau = tau;
                }
            }
            if (bestVal < 0.28f)
                tauFound = bestTau;
        }

        if (tauFound < tauMin)
        {
            stableStreak = 0;
            return f;
        }

        const float x0    = cmndBuf[static_cast<size_t> (tauFound - 1)];
        const float x1    = cmndBuf[static_cast<size_t> (tauFound)];
        const float x2    = cmndBuf[static_cast<size_t> (tauFound + 1)];
        const float denom = x0 - 2.0f * x1 + x2;
        const float off   = (std::abs (denom) > 1.0e-9f)
            ? std::clamp (0.5f * (x0 - x2) / denom, -1.0f, 1.0f)
            : 0.0f;

        const float refinedTau = static_cast<float> (tauFound) + off;
        if (refinedTau <= 1.0f)
        {
            stableStreak = 0;
            return f;
        }

        const float freqHz = static_cast<float> (effSampleRate) / refinedTau;
        if (freqHz < 70.0f || freqHz > 900.0f)
        {
            stableStreak = 0;
            return f;
        }

        const float rawMidi = 69.0f + 12.0f * std::log2 (freqHz / 440.0f);
        midiHist[static_cast<size_t> (medianIdx)] = rawMidi;
        medianIdx = (medianIdx + 1) % 3;
        if (medianCount < 3) ++medianCount;

        const float stableMidi = (medianCount == 3)
            ? median3 (midiHist[0], midiHist[1], midiHist[2])
            : rawMidi;

        if (prevStableMidi > 0.0f && std::abs (stableMidi - prevStableMidi) <= 1.6f)
            stableStreak = std::min (60, stableStreak + 1);
        else
            stableStreak = 1;

        prevStableMidi = stableMidi;

        f.midi       = stableMidi;
        f.confidence = std::clamp ((0.30f - bestVal) / 0.28f, 0.0f, 1.0f);
        f.stableRun  = stableStreak;
        f.voiced     = true;
        return f;
    }

    double sampleRate    = 44100.0;
    double effSampleRate = 11025.0;
    int    decimFactor   = 4;
    int    tauMin        = 13;
    int    tauMax        = 160;

    std::vector<float> decimBuf;
    std::vector<float> workBuf;
    std::vector<float> diffBuf;
    std::vector<float> cmndBuf;

    Biquad hpf;
    Biquad lpf;

    int   decimWriteIdx   = 0;
    int   decimTick       = 0;
    int   decimHopCounter = 0;
    int   medianIdx       = 0;
    int   medianCount     = 0;
    std::array<float, 3> midiHist { 60.0f, 60.0f, 60.0f };
    float prevStableMidi  = -1.0f;
    int   stableStreak    = 0;
    YinFrame lastFrame {};
};
