#pragma once
#include <JuceHeader.h>
#include <vector>
#include <array>
#include <cmath>
#include <algorithm>

namespace swar
{

enum class Genre
{
    Auto = 0,
    DanceItem = 1,
    Romantic = 2,
    SadDard = 3,
    DesiFolk = 4
};

enum class PianoStyle
{
    GenrePattern = 0,
    BasicBlock = 1,
    BasicTwoBeat = 2
};

enum class SectionType
{
    Intro = 0,
    Vocal = 1,
    Mid = 2,
    Outro = 3
};

struct NoteEvent
{
    double startBeat = 0.0;
    double durationBeats = 1.0;
    int midiNote = 60;
    float velocity = 0.8f;
    int track = 0; // 0=Piano, 1=Bass, 2=Pad, 3=Hook
};

struct BarInfo
{
    int barIndex = 0;
    SectionType section = SectionType::Intro;
    int chordDegree = 0;
    juce::String chordName = "C";
    float energy = 0.0f;
};

struct ThaatDef
{
    const char* name;
    std::array<int, 7> intervals;
    bool isMinorLike;
};

static const std::array<ThaatDef, 7> kIndianThaats = {{
    { "Bilawal (Major)",        {0, 2, 4, 5, 7, 9, 11}, false },
    { "Asavari (Minor)",        {0, 2, 3, 5, 7, 8, 10}, true  },
    { "Harmonic Minor (Filmy)", {0, 2, 3, 5, 7, 8, 11}, true  },
    { "Kafi (Dorian)",          {0, 2, 3, 5, 7, 9, 10}, true  },
    { "Khamaj (Mixolydian)",    {0, 2, 4, 5, 7, 9, 10}, false },
    { "Kalyan (Lydian)",        {0, 2, 4, 6, 7, 9, 11}, false },
    { "Bhairavi (Phrygian)",    {0, 1, 3, 5, 7, 8, 10}, true  }
}};

static const std::array<const char*, 12> kNoteNames = {
    "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"
};

struct AnalysisFrame
{
    double timeSec = 0.0;
    float rms = 0.0f;
    int pitchClass = -1; // 0..11 or -1 if unvoiced
    bool isOnset = false;
};

struct ArrangementData
{
    int rootNote = 0;       // 0 = C
    int thaatIndex = 0;     // Index in kIndianThaats
    double bpm = 110.0;
    Genre activeGenre = Genre::Romantic;
    PianoStyle pianoStyle = PianoStyle::GenrePattern;
    int totalBars = 16;
    std::vector<BarInfo> bars;
    std::vector<NoteEvent> notes;

    juce::String getScaleName() const
    {
        return juce::String(kNoteNames[rootNote % 12]) + " " + kIndianThaats[thaatIndex % 7].name;
    }

    juce::String getGenreName() const
    {
        switch (activeGenre)
        {
            case Genre::DanceItem: return "Dance / Item Song";
            case Genre::Romantic:  return "Romantic Ballad";
            case Genre::SadDard:   return "Sad / Dard";
            case Genre::DesiFolk:  return "Desi Folk";
            default:               return "Auto";
        }
    }
};

class IndianMusicEngine
{
public:
    void resetAnalysis(double sampleRate)
    {
        currentSampleRate = sampleRate > 0.0 ? sampleRate : 44100.0;
        frames.clear();
        ringBuffer.assign(2048, 0.0f);
        ringWritePos = 0;
        samplesSinceLastFrame = 0;
        totalAnalyzedSamples = 0;
        prevRms = 0.0f;
    }

    void pushAudioBlock(const float* monoData, int numSamples)
    {
        for (int i = 0; i < numSamples; ++i)
        {
            ringBuffer[ringWritePos] = monoData[i];
            ringWritePos = (ringWritePos + 1) % (int)ringBuffer.size();
            ++samplesSinceLastFrame;
            ++totalAnalyzedSamples;

            if (samplesSinceLastFrame >= 1024)
            {
                samplesSinceLastFrame = 0;
                analyzeWindow();
            }
        }
    }

    ArrangementData buildArrangement(double hostBpm, int bpmMode, double manualBpm,
                                     Genre requestedGenre, int preIntroBars, int outroBars,
                                     PianoStyle requestedPianoStyle = PianoStyle::GenrePattern)
    {
        ArrangementData out;
        out.pianoStyle = requestedPianoStyle;

        // 1. Detect Overall Indian Scale / Thaat
        std::array<float, 12> globalChroma {};
        int voicedFrames = 0;
        std::vector<double> onsetTimes;

        for (const auto& f : frames)
        {
            if (f.pitchClass >= 0 && f.pitchClass < 12 && f.rms > 0.012f)
            {
                globalChroma[f.pitchClass] += f.rms;
                ++voicedFrames;
            }
            if (f.isOnset)
                onsetTimes.push_back(f.timeSec);
        }

        if (voicedFrames > 5)
        {
            float bestScore = -1.0f;
            for (int root = 0; root < 12; ++root)
            {
                for (int t = 0; t < (int)kIndianThaats.size(); ++t)
                {
                    float score = 0.0f;
                    for (int idx = 0; idx < 7; ++idx)
                    {
                        int pc = (root + kIndianThaats[t].intervals[idx]) % 12;
                        float weight = (idx == 0) ? 1.45f : (idx == 4 ? 1.25f : 1.0f);
                        score += globalChroma[pc] * weight;
                    }
                    if (score > bestScore)
                    {
                        bestScore = score;
                        out.rootNote = root;
                        out.thaatIndex = t;
                    }
                }
            }
        }
        else
        {
            out.rootNote = 9;    // A
            out.thaatIndex = 1;  // Asavari (Natural Minor)
        }

        // 2. Determine BPM (0=Host Sync, 1=Auto Vocal, 2=Manual)
        double detectedBpm = estimateBpm(onsetTimes);
        if (bpmMode == 0)
            out.bpm = (hostBpm >= 50.0 && hostBpm <= 220.0) ? hostBpm : 110.0;
        else if (bpmMode == 1)
            out.bpm = detectedBpm;
        else
            out.bpm = std::clamp(manualBpm, 60.0, 180.0);

        // 3. Determine Genre
        if (requestedGenre != Genre::Auto)
        {
            out.activeGenre = requestedGenre;
        }
        else
        {
            double totalSec = frames.empty() ? 0.0 : frames.back().timeSec;
            double onsetRate = totalSec > 1.0 ? (double)onsetTimes.size() / totalSec : 1.5;
            bool minorLike = kIndianThaats[out.thaatIndex].isMinorLike;

            if (out.bpm >= 115.0 || onsetRate > 2.8)
                out.activeGenre = Genre::DanceItem;
            else if (out.bpm >= 95.0 && !minorLike)
                out.activeGenre = Genre::DesiFolk;
            else if (minorLike && out.bpm < 98.0)
                out.activeGenre = Genre::SadDard;
            else
                out.activeGenre = Genre::Romantic;
        }

        // 4. Segment Vocal into Intro / Vocal / Mid / Outro + Bar-by-Bar Chroma
        double secPerBar = (60.0 / out.bpm) * 4.0;
        int vocalBarsCount = 0;

        if (!frames.empty())
            vocalBarsCount = std::max(4, (int)std::ceil(frames.back().timeSec / secPerBar));

        std::vector<std::array<float, 12>> perBarChroma;
        std::vector<bool> barHasVocalNotes;

        if (vocalBarsCount < 4)
        {
            // Fallback demo structure if Generate clicked before recording vocal
            out.totalBars = preIntroBars + 12 + outroBars;
            out.bars.resize(out.totalBars);
            perBarChroma.assign(out.totalBars, {});
            barHasVocalNotes.assign(out.totalBars, false);

            for (int b = 0; b < out.totalBars; ++b)
            {
                out.bars[b].barIndex = b;
                if (b < preIntroBars)
                    out.bars[b].section = SectionType::Intro;
                else if (b < preIntroBars + 4)
                    out.bars[b].section = SectionType::Vocal;
                else if (b < preIntroBars + 8)
                    out.bars[b].section = SectionType::Mid;
                else if (b < preIntroBars + 12)
                    out.bars[b].section = SectionType::Vocal;
                else
                    out.bars[b].section = SectionType::Outro;
            }
        }
        else
        {
            std::vector<float> barEnergies(vocalBarsCount, 0.0f);
            std::vector<int> barCounts(vocalBarsCount, 0);
            std::vector<std::array<float, 12>> vocalBarChroma(vocalBarsCount);
            std::vector<int> vocalBarVoicedCount(vocalBarsCount, 0);

            for (const auto& f : frames)
            {
                int vb = std::clamp((int)(f.timeSec / secPerBar), 0, vocalBarsCount - 1);
                barEnergies[vb] += f.rms;
                barCounts[vb]++;

                if (f.pitchClass >= 0 && f.pitchClass < 12 && f.rms > 0.012f)
                {
                    vocalBarChroma[vb][f.pitchClass] += f.rms;
                    vocalBarVoicedCount[vb]++;
                }
            }

            float maxBarEnergy = 0.001f;
            for (int vb = 0; vb < vocalBarsCount; ++vb)
            {
                if (barCounts[vb] > 0)
                    barEnergies[vb] /= (float)barCounts[vb];
                maxBarEnergy = std::max(maxBarEnergy, barEnergies[vb]);
            }

            float activeThresh = std::max(0.012f, maxBarEnergy * 0.22f);
            int firstVocal = -1, lastVocal = -1;

            for (int vb = 0; vb < vocalBarsCount; ++vb)
            {
                if (barEnergies[vb] >= activeThresh)
                {
                    if (firstVocal == -1) firstVocal = vb;
                    lastVocal = vb;
                }
            }

            out.totalBars = preIntroBars + vocalBarsCount + outroBars;
            out.bars.resize(out.totalBars);
            perBarChroma.assign(out.totalBars, {});
            barHasVocalNotes.assign(out.totalBars, false);

            for (int b = 0; b < out.totalBars; ++b)
            {
                out.bars[b].barIndex = b;
                if (b < preIntroBars)
                {
                    out.bars[b].section = SectionType::Intro;
                }
                else if (b >= preIntroBars + vocalBarsCount)
                {
                    out.bars[b].section = SectionType::Outro;
                }
                else
                {
                    int vb = b - preIntroBars;
                    out.bars[b].energy = barEnergies[vb];
                    perBarChroma[b] = vocalBarChroma[vb];
                    barHasVocalNotes[b] = (vocalBarVoicedCount[vb] >= 3);

                    if (firstVocal == -1)
                        out.bars[b].section = SectionType::Mid;
                    else if (vb < firstVocal)
                        out.bars[b].section = SectionType::Intro;
                    else if (vb > lastVocal)
                        out.bars[b].section = SectionType::Outro;
                    else if (barEnergies[vb] >= activeThresh)
                        out.bars[b].section = SectionType::Vocal;
                    else
                        out.bars[b].section = SectionType::Mid; // Khali jagah
                }
            }
        }

        // 5. Assign Exact Vocal-Matched Chords Bar-by-Bar
        assignBarChords(out, perBarChroma, barHasVocalNotes);

        // 6. Generate Piano, Bass, Pad & Hook Notes
        generateAllTracks(out);
        return out;
    }

    static bool exportMidiFile(const ArrangementData& arr, int trackFilter, const juce::File& targetFile)
    {
        juce::MidiFile midiFile;
        const int tpq = 480;
        midiFile.setTicksPerQuarterNote(tpq);

        juce::MidiMessageSequence seq;
        int mpqn = (int)std::round(60000000.0 / std::clamp(arr.bpm, 40.0, 240.0));
        seq.addEvent(juce::MidiMessage::tempoMetaEvent(mpqn), 0.0);

        for (const auto& n : arr.notes)
        {
            if (trackFilter >= 0 && n.track != trackFilter)
                continue;

            int channel = (trackFilter >= 0) ? 1 : (n.track + 1);
            double startTick = n.startBeat * tpq;
            double endTick = (n.startBeat + std::max(0.05, n.durationBeats)) * tpq;
            juce::uint8 vel = (juce::uint8)std::clamp((int)(n.velocity * 127.0f), 1, 127);

            seq.addEvent(juce::MidiMessage::noteOn(channel, n.midiNote, vel), startTick);
            seq.addEvent(juce::MidiMessage::noteOff(channel, n.midiNote), endTick);
        }

        seq.sort();
        seq.updateMatchedPairs();
        midiFile.addTrack(seq);

        if (targetFile.existsAsFile())
            targetFile.deleteFile();

        juce::FileOutputStream stream(targetFile);
        if (!stream.openedOk())
            return false;

        return midiFile.writeTo(stream);
    }

private:
    double currentSampleRate = 44100.0;
    std::vector<float> ringBuffer;
    int ringWritePos = 0;
    int samplesSinceLastFrame = 0;
    int64_t totalAnalyzedSamples = 0;
    float prevRms = 0.0f;
    std::vector<AnalysisFrame> frames;

    void analyzeWindow()
    {
        const int N = (int)ringBuffer.size();
        std::vector<float> win(N);
        double sumSq = 0.0;

        for (int i = 0; i < N; ++i)
        {
            float s = ringBuffer[(ringWritePos + i) % N];
            win[i] = s;
            sumSq += (double)s * (double)s;
        }

        float rms = (float)std::sqrt(sumSq / (double)N);
        bool onset = (rms > 0.02f) && (rms > prevRms * 1.45f + 0.008f);
        prevRms = rms * 0.7f + prevRms * 0.3f;

        int pc = -1;
        if (rms > 0.015f)
        {
            float freq = detectPitchAutocorr(win);
            if (freq >= 80.0f && freq <= 850.0f)
            {
                int midi = (int)std::round(69.0 + 12.0 * std::log2(freq / 440.0));
                pc = ((midi % 12) + 12) % 12;
            }
        }

        AnalysisFrame f;
        f.timeSec = (double)totalAnalyzedSamples / currentSampleRate;
        f.rms = rms;
        f.pitchClass = pc;
        f.isOnset = onset;
        frames.push_back(f);
    }

    float detectPitchAutocorr(const std::vector<float>& x) const
    {
        const int N = (int)x.size();
        int minLag = std::max(20, (int)(currentSampleRate / 800.0));
        int maxLag = std::min(N / 2 - 1, (int)(currentSampleRate / 85.0));

        float bestCorr = 0.0f;
        int bestLag = -1;

        for (int lag = minLag; lag <= maxLag; ++lag)
        {
            float num = 0.0f, e1 = 0.0f, e2 = 0.0f;
            for (int i = 0; i < N - lag; i += 2)
            {
                num += x[i] * x[i + lag];
                e1 += x[i] * x[i];
                e2 += x[i + lag] * x[i + lag];
            }
            float denom = std::sqrt(e1 * e2) + 1e-9f;
            float corr = num / denom;
            if (corr > bestCorr)
            {
                bestCorr = corr;
                bestLag = lag;
            }
        }

        if (bestLag > 0 && bestCorr > 0.55f)
            return (float)(currentSampleRate / (double)bestLag);
        return 0.0f;
    }

    double estimateBpm(const std::vector<double>& onsetTimes) const
    {
        if (onsetTimes.size() < 4)
            return 110.0;

        std::vector<double> bpms;
        for (size_t i = 1; i < onsetTimes.size(); ++i)
        {
            double dt = onsetTimes[i] - onsetTimes[i - 1];
            if (dt > 0.18 && dt < 1.5)
            {
                double b = 60.0 / dt;
                while (b < 72.0) b *= 2.0;
                while (b > 152.0) b *= 0.5;
                bpms.push_back(b);
            }
        }

        if (bpms.empty())
            return 110.0;

        std::sort(bpms.begin(), bpms.end());
        return std::round(bpms[bpms.size() / 2]);
    }

    int scaleNote(int root, int thaatIdx, int degree, int octave) const
    {
        int d = degree;
        int octShift = 0;
        while (d < 0) { d += 7; octShift--; }
        while (d >= 7) { d -= 7; octShift++; }
        int semitone = kIndianThaats[thaatIdx % 7].intervals[d];
        return 12 * (octave + octShift) + (root % 12) + semitone;
    }

    juce::String getChordName(int root, int thaatIdx, int degree) const
    {
        int cRoot = scaleNote(root, thaatIdx, degree, 4);
        int c3rd  = scaleNote(root, thaatIdx, degree + 2, 4);
        int c5th  = scaleNote(root, thaatIdx, degree + 4, 4);
        int int3 = (c3rd - cRoot + 12) % 12;
        int int5 = (c5th - cRoot + 12) % 12;

        juce::String name = kNoteNames[cRoot % 12];
        if (int3 == 3 && int5 == 6)      name += "dim";
        else if (int3 == 3)              name += "m";
        else if (int3 == 4 && int5 == 8) name += "aug";
        return name;
    }

    int pickBestVocalChordDegree(int root, int thaatIdx,
                                 const std::array<float, 12>& barChroma,
                                 int prevDegree) const
    {
        int bestDeg = 0;
        float bestScore = -1.0f;

        for (int deg = 0; deg < 7; ++deg)
        {
            int cRoot = scaleNote(root, thaatIdx, deg, 4);
            int c2nd  = scaleNote(root, thaatIdx, deg + 1, 4);
            int c3rd  = scaleNote(root, thaatIdx, deg + 2, 4);
            int c5th  = scaleNote(root, thaatIdx, deg + 4, 4);

            int pcR = cRoot % 12;
            int pc2 = c2nd % 12;
            int pc3 = c3rd % 12;
            int pc5 = c5th % 12;

            // Vocal notes fitting Root, 3rd, 5th (and Sus2) score highest
            float score = barChroma[pcR] * 1.35f
                        + barChroma[pc3] * 1.15f
                        + barChroma[pc5] * 1.00f
                        + barChroma[pc2] * 0.40f;

            // Penalize harsh diminished/augmented triads so Indian piano stays smooth
            int int5 = (c5th - cRoot + 12) % 12;
            if (int5 == 6 || int5 == 8)
                score *= 0.45f;

            // Slight musical preference for Indian pillar chords (Sa=0, Ma=3, Pa=4, Dha=5)
            if (deg == 0 || deg == 3 || deg == 4 || deg == 5)
                score *= 1.08f;

            // Gentle continuity bias so chords don't jump randomly on weak notes
            if (deg == prevDegree)
                score *= 1.05f;

            if (score > bestScore)
            {
                bestScore = score;
                bestDeg = deg;
            }
        }

        return bestDeg;
    }

    void assignBarChords(ArrangementData& arr,
                         const std::vector<std::array<float, 12>>& perBarChroma,
                         const std::vector<bool>& barHasVocalNotes) const
    {
        const int r = arr.rootNote;
        const int t = arr.thaatIndex;
        const bool isMinor = kIndianThaats[t].isMinorLike;

        // Fallback progression for Intro / Mid / Outro (non-vocal bars)
        std::array<int, 4> prog = { 0, 5, 3, 4 }; // I - vi - IV - V
        if (arr.activeGenre == Genre::DanceItem)
            prog = isMinor ? std::array<int, 4>{ 0, 6, 5, 4 } : std::array<int, 4>{ 0, 3, 4, 0 };
        else if (arr.activeGenre == Genre::SadDard)
            prog = { 0, 5, 2, 4 };
        else if (arr.activeGenre == Genre::DesiFolk)
            prog = { 0, 3, 4, 0 };

        int prevDeg = 0;
        for (int b = 0; b < arr.totalBars; ++b)
        {
            auto& bar = arr.bars[b];
            int deg = prog[b % 4];

            if (bar.section == SectionType::Vocal && barHasVocalNotes[b])
            {
                // Exact vocal-matched chord for this specific bar!
                deg = pickBestVocalChordDegree(r, t, perBarChroma[b], prevDeg);
            }
            else if (bar.section == SectionType::Outro && b == arr.totalBars - 1)
            {
                deg = 0; // Resolve cleanly on Sa (Root)
            }
            else if (bar.section == SectionType::Outro && b == arr.totalBars - 2)
            {
                deg = 4; // Dominant (Pa) -> Sa cadence
            }

            bar.chordDegree = deg;
            bar.chordName = getChordName(r, t, deg);
            prevDeg = deg;
        }
    }

    void generateAllTracks(ArrangementData& arr) const
    {
        arr.notes.clear();
        const int r = arr.rootNote;
        const int t = arr.thaatIndex;

        for (int b = 0; b < arr.totalBars; ++b)
        {
            const auto& bar = arr.bars[b];
            double barStart = (double)b * 4.0;
            int deg = bar.chordDegree;

            int cRoot = scaleNote(r, t, deg, 4);
            int c2nd  = scaleNote(r, t, deg + 1, 4);
            int c3rd  = scaleNote(r, t, deg + 2, 4);
            int c5th  = scaleNote(r, t, deg + 4, 4);
            int cOct  = cRoot + 12;
            int c9th  = c2nd + 12;
            int bassN = scaleNote(r, t, deg, 2);

            bool isVocal = (bar.section == SectionType::Vocal);
            bool isOutroEnd = (bar.section == SectionType::Outro && b == arr.totalBars - 1);
            float dyn = isVocal ? 0.70f : 0.88f;

            // ---------------- TRACK 0: INDIAN PIANO CHORDS ----------------
            if (arr.pianoStyle == PianoStyle::BasicBlock)
            {
                // Clean, pure Basic Piano Chords (Left hand root + Right hand triad)
                arr.notes.push_back({ barStart + 0.00, 3.85, cRoot - 12, dyn * 0.90f, 0 });
                arr.notes.push_back({ barStart + 0.02, 3.83, cRoot,      dyn * 0.85f, 0 });
                arr.notes.push_back({ barStart + 0.04, 3.81, c3rd,       dyn * 0.82f, 0 });
                arr.notes.push_back({ barStart + 0.06, 3.79, c5th,       dyn * 0.80f, 0 });
            }
            else if (arr.pianoStyle == PianoStyle::BasicTwoBeat)
            {
                // Soft 2-Beat Clean Piano Chords (Beat 1 & Beat 3)
                for (int hit = 0; hit < 2; ++hit)
                {
                    double pos = barStart + hit * 2.0;
                    float v = (hit == 0) ? dyn * 0.88f : dyn * 0.72f;
                    arr.notes.push_back({ pos + 0.00, 1.85, cRoot - 12, v,        0 });
                    arr.notes.push_back({ pos + 0.02, 1.83, cRoot,      v * 0.92f, 0 });
                    arr.notes.push_back({ pos + 0.04, 1.81, c3rd,       v * 0.88f, 0 });
                    arr.notes.push_back({ pos + 0.06, 1.79, c5th,       v * 0.86f, 0 });
                }
            }
            else if (isOutroEnd)
            {
                // Emotional resolving Indian chord (Sus2 -> Add9 swell)
                arr.notes.push_back({ barStart,        3.8, cRoot - 12, 0.75f, 0 });
                arr.notes.push_back({ barStart + 0.08, 3.7, c5th - 12,  0.65f, 0 });
                arr.notes.push_back({ barStart + 0.16, 3.6, cRoot,      0.72f, 0 });
                arr.notes.push_back({ barStart + 0.24, 3.5, c3rd,       0.70f, 0 });
                arr.notes.push_back({ barStart + 0.32, 3.4, c9th,       0.68f, 0 });
            }
            else if (arr.activeGenre == Genre::DanceItem)
            {
                // Punchy syncopated Indian Dance / Item Song piano stabs
                const std::array<double, 5> hits = { 0.0, 0.75, 1.5, 2.5, 3.25 };
                for (double h : hits)
                {
                    float v = (h == 0.0 || h == 2.5) ? dyn : dyn * 0.82f;
                    arr.notes.push_back({ barStart + h, 0.35, cRoot, v, 0 });
                    arr.notes.push_back({ barStart + h, 0.35, c3rd,  v * 0.92f, 0 });
                    arr.notes.push_back({ barStart + h, 0.35, c5th,  v * 0.92f, 0 });
                    if (!isVocal)
                        arr.notes.push_back({ barStart + h, 0.35, cOct, v * 0.80f, 0 });
                }
            }
            else if (arr.activeGenre == Genre::Romantic)
            {
                // Indian Filmy Rolling Arpeggio
                const std::array<int, 8> arp = {
                    cRoot - 12, c5th - 12, cRoot, c2nd, c3rd, c2nd, cRoot, c5th - 12
                };
                for (int step = 0; step < 8; ++step)
                {
                    float v = (step == 0 || step == 4) ? dyn : dyn * 0.76f;
                    arr.notes.push_back({ barStart + step * 0.5, 0.65, arp[step], v, 0 });
                }
                if (!isVocal)
                    arr.notes.push_back({ barStart, 2.0, c9th, dyn * 0.65f, 0 });
            }
            else if (arr.activeGenre == Genre::SadDard)
            {
                // Emotional slow broken Sus2 / Minor chords
                arr.notes.push_back({ barStart + 0.0, 2.0, cRoot - 12, dyn, 0 });
                arr.notes.push_back({ barStart + 0.5, 1.5, c5th - 12,  dyn * 0.80f, 0 });
                arr.notes.push_back({ barStart + 1.0, 1.5, cRoot,      dyn * 0.85f, 0 });
                arr.notes.push_back({ barStart + 1.5, 1.5, c2nd,       dyn * 0.78f, 0 });
                arr.notes.push_back({ barStart + 2.5, 1.5, c3rd,       dyn * 0.82f, 0 });
                arr.notes.push_back({ barStart + 3.0, 1.0, c5th,       dyn * 0.75f, 0 });
            }
            else // DesiFolk
            {
                const std::array<double, 4> hits = { 0.0, 1.0, 1.5, 2.5 };
                for (double h : hits)
                {
                    arr.notes.push_back({ barStart + h, 0.45, cRoot, dyn, 0 });
                    arr.notes.push_back({ barStart + h, 0.45, c3rd,  dyn * 0.90f, 0 });
                    arr.notes.push_back({ barStart + h, 0.45, c5th,  dyn * 0.90f, 0 });
                }
            }

            // ---------------- TRACK 1: BASSLINE ----------------
            if (arr.activeGenre == Genre::DanceItem)
            {
                for (int step = 0; step < 8; ++step)
                {
                    int n = (step % 2 == 0) ? bassN : (bassN + 12);
                    arr.notes.push_back({ barStart + step * 0.5, 0.35, n, dyn * 0.95f, 1 });
                }
            }
            else if (arr.activeGenre == Genre::DesiFolk)
            {
                arr.notes.push_back({ barStart + 0.0, 1.2, bassN,     dyn * 0.90f, 1 });
                arr.notes.push_back({ barStart + 1.5, 0.8, bassN + 7, dyn * 0.80f, 1 });
                arr.notes.push_back({ barStart + 2.5, 1.2, bassN,     dyn * 0.85f, 1 });
            }
            else
            {
                arr.notes.push_back({ barStart + 0.0, 2.5, bassN, dyn * 0.85f, 1 });
                arr.notes.push_back({ barStart + 2.5, 1.4, scaleNote(r, t, deg + 4, 2), dyn * 0.72f, 1 });
            }

            // ---------------- TRACK 2: WARM STRINGS / PAD ----------------
            float padVel = (arr.activeGenre == Genre::DanceItem) ? 0.35f : 0.52f;
            arr.notes.push_back({ barStart, 3.9, cRoot, padVel, 2 });
            arr.notes.push_back({ barStart, 3.9, c5th,  padVel * 0.90f, 2 });
            if (!isVocal)
                arr.notes.push_back({ barStart, 3.9, c3rd + 12, padVel * 0.80f, 2 });

            // ---------------- TRACK 3: INTRO / MID / OUTRO HOOK MELODY ----------------
            if (!isVocal && !isOutroEnd)
            {
                if (arr.activeGenre == Genre::DanceItem)
                {
                    const std::array<int, 8> pat = { 0, 2, 3, 2, 4, 3, 2, 1 };
                    const std::array<double, 8> pos = { 0.0, 0.5, 0.75, 1.25, 2.0, 2.5, 3.0, 3.5 };
                    for (int k = 0; k < 8; ++k)
                    {
                        int mn = scaleNote(r, t, deg + pat[k], 5);
                        arr.notes.push_back({ barStart + pos[k], 0.35, mn, 0.88f, 3 });
                    }
                }
                else if (arr.activeGenre == Genre::Romantic)
                {
                    const std::array<int, 5> pat = { 4, 5, 4, 2, 0 };
                    const std::array<double, 5> pos = { 0.0, 0.75, 1.5, 2.5, 3.25 };
                    const std::array<double, 5> dur = { 0.7, 0.7, 0.9, 0.7, 0.7 };
                    for (int k = 0; k < 5; ++k)
                    {
                        int mn = scaleNote(r, t, deg + pat[k], 5);
                        arr.notes.push_back({ barStart + pos[k], dur[k], mn, 0.78f, 3 });
                    }
                }
                else if (arr.activeGenre == Genre::SadDard)
                {
                    const std::array<int, 4> pat = { 2, 1, 0, -1 };
                    const std::array<double, 4> pos = { 0.0, 1.0, 2.0, 3.0 };
                    for (int k = 0; k < 4; ++k)
                    {
                        int mn = scaleNote(r, t, deg + pat[k], 5);
                        arr.notes.push_back({ barStart + pos[k], 0.95, mn, 0.74f, 3 });
                    }
                }
                else // DesiFolk
                {
                    const std::array<int, 6> pat = { 0, 2, 4, 2, 3, 1 };
                    const std::array<double, 6> pos = { 0.0, 0.5, 1.0, 2.0, 2.5, 3.0 };
                    for (int k = 0; k < 6; ++k)
                    {
                        int mn = scaleNote(r, t, deg + pat[k], 5);
                        arr.notes.push_back({ barStart + pos[k], 0.45, mn, 0.82f, 3 });
                    }
                }
            }
        }
    }
};

} // namespace swar
