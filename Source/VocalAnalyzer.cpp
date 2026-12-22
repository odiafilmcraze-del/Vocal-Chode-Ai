#include "VocalAnalyzer.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace VocalAI
{

namespace
{
int positiveMod (int a, int m)
{
    const int r = a % m;
    return r < 0 ? r + m : r;
}

// YIN pitch detector for monophonic vocal frames
float detectYinPitchHz (const float* frame, int frameSize, double sampleRate)
{
    const int halfW = frameSize / 2;
    const int tauMin = std::max (2, static_cast<int> (sampleRate / 950.0));
    const int tauMax = std::min (halfW - 1, static_cast<int> (sampleRate / 65.0));

    if (tauMax <= tauMin + 2)
        return -1.0f;

    std::vector<float> diff (static_cast<size_t> (tauMax + 1), 0.0f);
    std::vector<float> cmnd (static_cast<size_t> (tauMax + 1), 1.0f);

    for (int tau = 1; tau <= tauMax; ++tau)
    {
        double sum = 0.0;
        for (int j = 0; j < halfW; ++j)
        {
            const double delta = static_cast<double> (frame[j]) - static_cast<double> (frame[j + tau]);
            sum += delta * delta;
        }
        diff[static_cast<size_t> (tau)] = static_cast<float> (sum);
    }

    double runningSum = 0.0;
    for (int tau = 1; tau <= tauMax; ++tau)
    {
        runningSum += diff[static_cast<size_t> (tau)];
        if (runningSum > 1e-12)
            cmnd[static_cast<size_t> (tau)] = static_cast<float> (diff[static_cast<size_t> (tau)] * tau / runningSum);
    }

    constexpr float threshold = 0.18f;
    int bestTau = -1;

    for (int tau = tauMin; tau < tauMax; ++tau)
    {
        if (cmnd[static_cast<size_t> (tau)] < threshold)
        {
            while (tau + 1 < tauMax && cmnd[static_cast<size_t> (tau + 1)] < cmnd[static_cast<size_t> (tau)])
                ++tau;
            bestTau = tau;
            break;
        }
    }

    if (bestTau < 0)
    {
        float minVal = 1.0f;
        for (int tau = tauMin; tau < tauMax; ++tau)
        {
            if (cmnd[static_cast<size_t> (tau)] < minVal)
            {
                minVal = cmnd[static_cast<size_t> (tau)];
                bestTau = tau;
            }
        }
        if (minVal > 0.36f)
            return -1.0f;
    }

    // Parabolic interpolation around bestTau
    float betterTau = static_cast<float> (bestTau);
    if (bestTau > tauMin && bestTau + 1 <= tauMax)
    {
        const float s0 = cmnd[static_cast<size_t> (bestTau - 1)];
        const float s1 = cmnd[static_cast<size_t> (bestTau)];
        const float s2 = cmnd[static_cast<size_t> (bestTau + 1)];
        const float denom = 2.0f * (2.0f * s1 - s2 - s0);
        if (std::abs (denom) > 1e-6f)
            betterTau += (s2 - s0) / denom;
    }

    if (betterTau <= 1.0f)
        return -1.0f;

    return static_cast<float> (sampleRate / static_cast<double> (betterTau));
}

double estimateTempoBpm (const std::vector<float>& mono, double sampleRate)
{
    const int hop = std::max (1, static_cast<int> (std::llround (sampleRate * 0.01))); // 10 ms
    const int numFrames = static_cast<int> (mono.size()) / hop;
    if (numFrames < 120)
        return 120.0;

    std::vector<float> env (static_cast<size_t> (numFrames), 0.0f);
    for (int i = 0; i < numFrames; ++i)
    {
        double sum = 0.0;
        const int start = i * hop;
        const int end = std::min (static_cast<int> (mono.size()), start + hop);
        for (int j = start; j < end; ++j)
            sum += static_cast<double> (mono[static_cast<size_t> (j)]) * mono[static_cast<size_t> (j)];
        env[static_cast<size_t> (i)] = static_cast<float> (std::sqrt (sum / std::max (1, end - start)));
    }

    std::vector<float> flux (static_cast<size_t> (numFrames), 0.0f);
    for (int i = 1; i < numFrames; ++i)
        flux[static_cast<size_t> (i)] = std::max (0.0f, env[static_cast<size_t> (i)] - env[static_cast<size_t> (i - 1)]);

    // Autocorrelate between 72 BPM and 156 BPM (100 Hz envelope rate -> 6000 / bpm)
    const int minLag = 38; // ~157 BPM
    const int maxLag = 83; // ~72 BPM
    double bestScore = -1.0;
    int bestLag = 50; // 120 BPM

    for (int lag = minLag; lag <= maxLag; ++lag)
    {
        double ac = 0.0;
        const int limit = numFrames - lag;
        for (int i = 0; i < limit; ++i)
            ac += static_cast<double> (flux[static_cast<size_t> (i)]) * flux[static_cast<size_t> (i + lag)];

        const double candBpm = 6000.0 / static_cast<double> (lag);
        // Gentle perceptual weighting toward 85-132 BPM range
        const double distFrom108 = (candBpm - 108.0) / 48.0;
        const double weight = std::exp (-0.5 * distFrom108 * distFrom108);
        const double score = ac * weight;

        if (score > bestScore)
        {
            bestScore = score;
            bestLag = lag;
        }
    }

    const double rawBpm = 6000.0 / static_cast<double> (bestLag);
    return std::clamp (std::round (rawBpm), 70.0, 160.0);
}
} // namespace

VocalAnalyzer::VocalAnalyzer()
{
    formatManager.registerBasicFormats();
}

VocalAnalysisResult VocalAnalyzer::analyzeFile (const juce::File& file) const
{
    VocalAnalysisResult res;
    res.fileName = file.getFileName();
    res.sliceAvgMidi.fill (-1.0f);
    res.pitchContourNorm.fill (-1.0f);

    if (!file.existsAsFile())
    {
        res.errorMessage = "File not found.";
        return res;
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formatManager.createReaderFor (file));
    if (reader == nullptr)
    {
        res.errorMessage = "Unsupported audio format (use WAV, MP3, FLAC, OGG, AIFF).";
        return res;
    }

    const double sampleRate = reader->sampleRate > 0.0 ? reader->sampleRate : 44100.0;
    // Cap analysis at 90 seconds so long acapellas stay instant on mobile CPUs
    const juce::int64 maxSamples = static_cast<juce::int64> (sampleRate * 90.0);
    const int numSamples = static_cast<int> (std::min (reader->lengthInSamples, maxSamples));

    if (numSamples < 2048 || reader->numChannels == 0)
    {
        res.errorMessage = "Audio file is too short or invalid.";
        return res;
    }

    juce::AudioBuffer<float> buffer (static_cast<int> (reader->numChannels), numSamples);
    reader->read (&buffer, 0, numSamples, 0, true, true);

    std::vector<float> mono (static_cast<size_t> (numSamples), 0.0f);
    const int numCh = buffer.getNumChannels();
    for (int ch = 0; ch < numCh; ++ch)
    {
        const float* src = buffer.getReadPointer (ch);
        for (int i = 0; i < numSamples; ++i)
            mono[static_cast<size_t> (i)] += src[i] / static_cast<float> (numCh);
    }

    // Trim leading/trailing silence so Bar 1 starts right where singing begins
    float peakAbs = 0.0f;
    for (float s : mono)
        peakAbs = std::max (peakAbs, std::abs (s));

    if (peakAbs < 1e-4f)
    {
        res.errorMessage = "Audio file appears silent.";
        return res;
    }

    const float gateAmp = peakAbs * 0.035f;
    int firstActive = 0;
    int lastActive = numSamples - 1;
    while (firstActive < numSamples - 1 && std::abs (mono[static_cast<size_t> (firstActive)]) < gateAmp)
        ++firstActive;
    while (lastActive > firstActive + 2048 && std::abs (mono[static_cast<size_t> (lastActive)]) < gateAmp)
        --lastActive;

    const int activeLen = lastActive - firstActive + 1;
    res.durationSeconds = static_cast<double> (activeLen) / sampleRate;
    res.detectedBpm = estimateTempoBpm (mono, sampleRate);

    // Frame-based YIN pitch tracking
    const int frameSize = 2048;
    const int hopSize = 512;
    const int numFrames = std::max (1, (activeLen - frameSize) / hopSize + 1);

    std::vector<float> frameMidi (static_cast<size_t> (numFrames), -1.0f);
    std::vector<float> frameRms (static_cast<size_t> (numFrames), 0.0f);

    for (int f = 0; f < numFrames; ++f)
    {
        const int offset = firstActive + f * hopSize;
        if (offset + frameSize > numSamples)
            break;

        double sqSum = 0.0;
        for (int i = 0; i < frameSize; ++i)
        {
            const double v = mono[static_cast<size_t> (offset + i)];
            sqSum += v * v;
        }
        const float rms = static_cast<float> (std::sqrt (sqSum / frameSize));
        frameRms[static_cast<size_t> (f)] = rms;

        if (rms > peakAbs * 0.025f)
        {
            const float hz = detectYinPitchHz (mono.data() + offset, frameSize, sampleRate);
            if (hz >= 65.0f && hz <= 950.0f)
                frameMidi[static_cast<size_t> (f)] = 69.0f + 12.0f * std::log2 (hz / 440.0f);
        }
    }

    // 5-frame median filter to clean octave spikes
    std::vector<float> cleanMidi = frameMidi;
    for (int f = 2; f < numFrames - 2; ++f)
    {
        std::array<float, 5> win{};
        int validCount = 0;
        for (int k = -2; k <= 2; ++k)
        {
            const float m = frameMidi[static_cast<size_t> (f + k)];
            if (m > 0.0f)
                win[static_cast<size_t> (validCount++)] = m;
        }
        if (validCount >= 3)
        {
            std::sort (win.begin(), win.begin() + validCount);
            cleanMidi[static_cast<size_t> (f)] = win[static_cast<size_t> (validCount / 2)];
        }
        else if (validCount <= 1)
        {
            cleanMidi[static_cast<size_t> (f)] = -1.0f;
        }
    }

    // Populate global chroma & 64 time slices
    std::array<int, VocalAnalysisResult::kNumSlices> sliceTotalFrames{};
    std::array<int, VocalAnalysisResult::kNumSlices> sliceVoicedFrames{};
    std::array<float, VocalAnalysisResult::kNumSlices> sliceMidiSum{};

    float minDetectedMidi = 127.0f;
    float maxDetectedMidi = 0.0f;
    int totalVoiced = 0;

    for (int f = 0; f < numFrames; ++f)
    {
        const int sliceIdx = std::clamp ((f * VocalAnalysisResult::kNumSlices) / numFrames,
                                         0, VocalAnalysisResult::kNumSlices - 1);
        sliceTotalFrames[static_cast<size_t> (sliceIdx)]++;

        const float m = cleanMidi[static_cast<size_t> (f)];
        if (m > 0.0f)
        {
            const int noteInt = static_cast<int> (std::lround (m));
            const int pc = positiveMod (noteInt, 12);
            const float weight = std::max (0.01f, frameRms[static_cast<size_t> (f)] / peakAbs);

            res.globalChroma[static_cast<size_t> (pc)] += weight;
            res.slicePitchWeights[static_cast<size_t> (sliceIdx)][static_cast<size_t> (pc)] += weight;
            sliceVoicedFrames[static_cast<size_t> (sliceIdx)]++;
            sliceMidiSum[static_cast<size_t> (sliceIdx)] += m;

            minDetectedMidi = std::min (minDetectedMidi, m);
            maxDetectedMidi = std::max (maxDetectedMidi, m);
            ++totalVoiced;
        }
    }

    for (int s = 0; s < VocalAnalysisResult::kNumSlices; ++s)
    {
        const int tot = std::max (1, sliceTotalFrames[static_cast<size_t> (s)]);
        const int vox = sliceVoicedFrames[static_cast<size_t> (s)];
        res.sliceVoicedRatio[static_cast<size_t> (s)] = static_cast<float> (vox) / static_cast<float> (tot);
        if (vox > 0)
            res.sliceAvgMidi[static_cast<size_t> (s)] = sliceMidiSum[static_cast<size_t> (s)] / static_cast<float> (vox);
    }

    // Populate UI waveform & pitch contour bins
    const float pitchSpan = std::max (12.0f, maxDetectedMidi - minDetectedMidi);
    for (int b = 0; b < VocalAnalysisResult::kDisplayBins; ++b)
    {
        const int sStart = firstActive + (b * activeLen) / VocalAnalysisResult::kDisplayBins;
        const int sEnd   = firstActive + ((b + 1) * activeLen) / VocalAnalysisResult::kDisplayBins;
        float maxW = 0.0f;
        for (int i = sStart; i < std::min (numSamples, sEnd); ++i)
            maxW = std::max (maxW, std::abs (mono[static_cast<size_t> (i)]));
        res.waveformPeaks[static_cast<size_t> (b)] = std::clamp (maxW / peakAbs, 0.0f, 1.0f);

        const int fIdx = std::clamp ((b * numFrames) / VocalAnalysisResult::kDisplayBins, 0, numFrames - 1);
        if (cleanMidi[static_cast<size_t> (fIdx)] > 0.0f && totalVoiced > 0)
        {
            res.pitchContourNorm[static_cast<size_t> (b)] =
                std::clamp ((cleanMidi[static_cast<size_t> (fIdx)] - minDetectedMidi) / pitchSpan, 0.05f, 0.95f);
        }
    }

    // Detect best Root Key (Sa) and Scale / Indian Raga via normalized chroma matching
    float chromaNorm = 0.0f;
    for (float c : res.globalChroma)
        chromaNorm += c * c;
    chromaNorm = std::sqrt (std::max (1e-6f, chromaNorm));

    float bestScore = -1e9f;
    float secondBestScore = -1e9f;
    int bestRoot = 0;
    int bestScale = 0;

    // Emphasize starting & ending pitch classes (Sa / Pa stability in vocals)
    int startPc = -1;
    int endPc = -1;
    for (int f = 0; f < numFrames; ++f)
    {
        if (cleanMidi[static_cast<size_t> (f)] > 0.0f)
        {
            startPc = positiveMod (static_cast<int> (std::lround (cleanMidi[static_cast<size_t> (f)])), 12);
            break;
        }
    }
    for (int f = numFrames - 1; f >= 0; --f)
    {
        if (cleanMidi[static_cast<size_t> (f)] > 0.0f)
        {
            endPc = positiveMod (static_cast<int> (std::lround (cleanMidi[static_cast<size_t> (f)])), 12);
            break;
        }
    }

    for (int root = 0; root < 12; ++root)
    {
        for (int scIdx = 0; scIdx < static_cast<int> (kScales.size()); ++scIdx)
        {
            const auto& sc = kScales[static_cast<size_t> (scIdx)];
            std::array<bool, 12> inScale{};
            for (int i = 0; i < sc.count; ++i)
                inScale[static_cast<size_t> (positiveMod (root + sc.intervals[static_cast<size_t> (i)], 12))] = true;

            float inEnergy = 0.0f;
            float outEnergy = 0.0f;
            for (int pc = 0; pc < 12; ++pc)
            {
                const float w = res.globalChroma[static_cast<size_t> (pc)] / chromaNorm;
                if (inScale[static_cast<size_t> (pc)])
                    inEnergy += w;
                else
                    outEnergy += w;
            }

            // Bonus for tonic (Sa) and fifth (Pa) energy + cadence landing on Sa
            const float saEnergy = res.globalChroma[static_cast<size_t> (root)] / chromaNorm;
            const float paEnergy = res.globalChroma[static_cast<size_t> (positiveMod (root + 7, 12))] / chromaNorm;
            float cadenceBonus = 0.0f;
            if (endPc == root)
                cadenceBonus += 0.22f;
            if (startPc == root || startPc == positiveMod (root + 7, 12))
                cadenceBonus += 0.10f;

            // Slight regularization so 7-note scales don't lose unfairly to 5-note subsets unless 2 notes are truly absent
            const float sizeFactor = 1.0f / std::sqrt (static_cast<float> (sc.count));
            const float score = (inEnergy - 1.45f * outEnergy) * sizeFactor + 0.30f * saEnergy + 0.16f * paEnergy + cadenceBonus;

            if (score > bestScore)
            {
                secondBestScore = bestScore;
                bestScore = score;
                bestRoot = root;
                bestScale = scIdx;
            }
            else if (score > secondBestScore)
            {
                secondBestScore = score;
            }
        }
    }


    // Detect the most active / expressive 16-slice region as the main vocal chorus
    {
        constexpr int win = 16;
        float bestChorusScore = -1.0f;
        int bestStart = 0;

        for (int start = 0; start <= VocalAnalysisResult::kNumSlices - win; ++start)
        {
            float voicedSum = 0.0f;
            float pitchVar = 0.0f;
            float prevMidi = -1.0f;
            int voicedCount = 0;

            for (int k = 0; k < win; ++k)
            {
                const int idx = start + k;
                const float vr = res.sliceVoicedRatio[static_cast<size_t> (idx)];
                const float midi = res.sliceAvgMidi[static_cast<size_t> (idx)];
                voicedSum += vr;
                if (vr > 0.15f && midi > 20.0f)
                {
                    ++voicedCount;
                    if (prevMidi > 20.0f)
                        pitchVar += std::abs (midi - prevMidi);
                    prevMidi = midi;
                }
            }

            // Favor middle/latter chorus sections with strong singing & melodic movement
            const float posWeight = (start >= 8 && start <= 44) ? 1.15f : 1.0f;
            const float score = (voicedSum * 2.0f + std::min (pitchVar * 0.15f, 4.0f) + static_cast<float> (voicedCount) * 0.1f) * posWeight;
            if (score > bestChorusScore)
            {
                bestChorusScore = score;
                bestStart = start;
            }
        }

        res.chorusStartSlice = bestStart;
        res.chorusEndSlice = std::min (VocalAnalysisResult::kNumSlices, bestStart + win);
        for (int k = 0; k < win; ++k)
        {
            const int idx = std::min (VocalAnalysisResult::kNumSlices - 1, bestStart + k);
            res.chorusMotifMidi[static_cast<size_t> (k)] = res.sliceAvgMidi[static_cast<size_t> (idx)];
        }
    }

    res.detectedRootPc = bestRoot;
    res.detectedScaleIndex = bestScale;
    res.keyConfidence = std::clamp ((bestScore - secondBestScore) * 3.5f + 0.45f, 0.15f, 0.99f);
    res.valid = true;
    return res;
}

} // namespace VocalAI
