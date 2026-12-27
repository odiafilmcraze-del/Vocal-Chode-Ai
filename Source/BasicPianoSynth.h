#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Ultra-lightweight polyphonic acoustic/electric piano synthesizer (zero samples, ~0.2% CPU)
class BasicPianoSynth
{
public:
    static constexpr int kMaxVoices = 8;

    void prepare (double newSampleRate)
    {
        sampleRate = (newSampleRate > 8000.0) ? newSampleRate : 44100.0;
        // Very fast click-free attack (~4 ms) and natural piano ring/release
        attCoeff     = makeCoeffMs (4.0,   sampleRate);
        relCoeff     = makeCoeffMs (110.0, sampleRate);
        decaySlow    = static_cast<float> (std::exp (-1.0 / (1.85 * sampleRate)));
        decayHarm    = static_cast<float> (std::exp (-1.0 / (0.55 * sampleRate)));
        decayHammer  = static_cast<float> (std::exp (-1.0 / (0.014 * sampleRate)));
        // Gentle warm body lowpass coefficient (smooth felt piano tone)
        toneFilterA  = makeCoeffHz (2400.0, sampleRate);
        reset();
    }

    void reset() noexcept
    {
        for (auto& v : voices)
            v = Voice{};
        ageCounter = 0;
    }

    void noteOn (int midiNote, float velocity) noexcept
    {
        const int clampedNote = std::clamp (midiNote, 24, 108);
        const float vel = std::clamp (velocity, 0.05f, 1.0f);

        // Reuse existing voice on same note, otherwise find free or oldest voice
        int target = -1;
        for (int i = 0; i < kMaxVoices; ++i)
        {
            if (voices[static_cast<size_t> (i)].active && voices[static_cast<size_t> (i)].midiNote == clampedNote)
            {
                target = i;
                break;
            }
        }
        if (target < 0)
        {
            for (int i = 0; i < kMaxVoices; ++i)
            {
                if (! voices[static_cast<size_t> (i)].active)
                {
                    target = i;
                    break;
                }
            }
        }
        if (target < 0)
        {
            uint32_t oldestAge = 0xFFFFFFFFu;
            target = 0;
            for (int i = 0; i < kMaxVoices; ++i)
            {
                if (voices[static_cast<size_t> (i)].age < oldestAge)
                {
                    oldestAge = voices[static_cast<size_t> (i)].age;
                    target = i;
                }
            }
        }

        auto& v = voices[static_cast<size_t> (target)];
        const double freqHz = 440.0 * std::pow (2.0, (static_cast<double> (clampedNote) - 69.0) / 12.0);
        v.active    = true;
        v.releasing = false;
        v.midiNote  = clampedNote;
        v.velocity  = vel;
        v.phaseInc  = static_cast<float> (2.0 * 3.14159265358979323846 * freqHz / sampleRate);
        v.phase     = 0.0f;
        v.phase2    = 0.0f;
        v.env       = 0.0f;
        v.bodyDecay = 1.0f;
        v.harmDecay = 1.0f;
        v.hamDecay  = 1.0f;
        v.age       = ++ageCounter;
    }

    void noteOff (int midiNote) noexcept
    {
        for (auto& v : voices)
        {
            if (v.active && v.midiNote == midiNote)
                v.releasing = true;
        }
    }

    void allNotesOff() noexcept
    {
        for (auto& v : voices)
        {
            if (v.active)
                v.releasing = true;
        }
    }

    void processStereoSample (float& outL, float& outR) noexcept
    {
        float sumL = 0.0f;
        float sumR = 0.0f;

        for (int i = 0; i < kMaxVoices; ++i)
        {
            auto& v = voices[static_cast<size_t> (i)];
            if (! v.active)
                continue;

            // Envelope
            if (! v.releasing)
            {
                v.env += attCoeff * (1.0f - v.env);
                v.bodyDecay *= decaySlow;
                v.harmDecay *= decayHarm;
                v.hamDecay  *= decayHammer;
            }
            else
            {
                v.env += relCoeff * (0.0f - v.env);
                if (v.env < 0.0005f)
                {
                    v.active = false;
                    continue;
                }
            }

            // Warm piano harmonic blend (slightly detuned 2nd harmonic + gentle 3rd + soft hammer)
            const float f1 = std::sin (v.phase);
            const float f2 = std::sin (v.phase2) * 0.36f * v.harmDecay;
            const float f3 = std::sin (v.phase * 3.0f) * 0.14f * v.harmDecay * v.harmDecay;
            const float hammer = std::sin (v.phase * 5.0f) * 0.08f * v.hamDecay * v.velocity;

            const float raw = (f1 + f2 + f3 + hammer) * v.env * v.bodyDecay * v.velocity * 0.24f;
            v.lpState += toneFilterA * (raw - v.lpState);

            // Subtle stereo piano panning (lower notes slightly left, higher notes slightly right)
            const float pan = std::clamp ((static_cast<float> (v.midiNote) - 54.0f) / 36.0f, -0.45f, 0.45f);
            const float gL = 0.7071f * (1.0f - pan * 0.45f);
            const float gR = 0.7071f * (1.0f + pan * 0.45f);
            sumL += v.lpState * gL;
            sumR += v.lpState * gR;

            v.phase  += v.phaseInc;
            v.phase2 += v.phaseInc * 2.0012f; // slight acoustic piano unison shimmer
            constexpr float kTwoPi = 6.28318530717958647692f;
            if (v.phase  >= kTwoPi) v.phase  -= kTwoPi;
            if (v.phase2 >= kTwoPi) v.phase2 -= kTwoPi;
        }

        // Gentle soft ceiling prevents clipping even on dense overlapping chords
        outL = std::tanh (sumL);
        outR = std::tanh (sumR);
    }

private:
    struct Voice
    {
        bool     active    = false;
        bool     releasing = false;
        int      midiNote  = 60;
        float    velocity  = 0.8f;
        float    phase     = 0.0f;
        float    phase2    = 0.0f;
        float    phaseInc  = 0.0f;
        float    env       = 0.0f;
        float    bodyDecay = 1.0f;
        float    harmDecay = 1.0f;
        float    hamDecay  = 1.0f;
        float    lpState   = 0.0f;
        uint32_t age       = 0;
    };

    static float makeCoeffMs (double ms, double sr) noexcept
    {
        if (ms <= 0.05) return 1.0f;
        return static_cast<float> (1.0 - std::exp (-1.0 / (0.001 * ms * sr)));
    }

    static float makeCoeffHz (double freqHz, double sr) noexcept
    {
        const double fc = std::clamp (freqHz, 80.0, sr * 0.45);
        return static_cast<float> (1.0 - std::exp (-2.0 * 3.14159265358979323846 * fc / sr));
    }

    double sampleRate  = 44100.0;
    float  attCoeff    = 0.005f;
    float  relCoeff    = 0.0002f;
    float  decaySlow   = 0.9999f;
    float  decayHarm   = 0.9999f;
    float  decayHammer = 0.998f;
    float  toneFilterA = 0.25f;

    std::array<Voice, kMaxVoices> voices {};
    uint32_t ageCounter = 0;
};
