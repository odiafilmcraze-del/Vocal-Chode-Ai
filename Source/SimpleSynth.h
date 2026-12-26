#pragma once
#include <JuceHeader.h>
#include <array>
#include <cmath>

namespace swar
{

class SimpleSynth
{
public:
    void prepare(double sr)
    {
        sampleRate = sr > 0.0 ? sr : 44100.0;
        allNotesOff();
    }

    void allNotesOff()
    {
        for (auto& v : voices)
            v.active = false;
    }

    void noteOn(int track, int midiNote, float velocity)
    {
        int chosen = 0;
        double maxAge = -1.0;
        for (int i = 0; i < (int)voices.size(); ++i)
        {
            if (!voices[i].active) { chosen = i; break; }
            if (voices[i].ageSec > maxAge) { maxAge = voices[i].ageSec; chosen = i; }
        }

        auto& v = voices[chosen];
        v.active = true;
        v.released = false;
        v.track = track;
        v.midiNote = midiNote;
        v.velocity = velocity;
        v.freq = 440.0 * std::pow(2.0, (midiNote - 69) / 12.0);
        v.phase = 0.0;
        v.phase2 = 0.0;
        v.env = 0.0f;
        v.ageSec = 0.0;
    }

    void noteOff(int track, int midiNote)
    {
        for (auto& v : voices)
        {
            if (v.active && !v.released && v.track == track && v.midiNote == midiNote)
                v.released = true;
        }
    }

    void renderAdd(juce::AudioBuffer<float>& buffer,
                   float pianoGain, float bassGain, float padGain, float hookGain)
    {
        const int numSamples = buffer.getNumSamples();
        const int numChannels = buffer.getNumChannels();
        const double invSr = 1.0 / sampleRate;
        const double twoPi = juce::MathConstants<double>::twoPi;

        float gains[4] = { pianoGain * 0.28f, bassGain * 0.32f, padGain * 0.16f, hookGain * 0.22f };

        for (int s = 0; s < numSamples; ++s)
        {
            float mix = 0.0f;

            for (auto& v : voices)
            {
                if (!v.active) continue;

                v.ageSec += invSr;
                double inc = twoPi * v.freq * invSr;
                v.phase += inc;
                v.phase2 += inc * 1.004;
                if (v.phase > twoPi) v.phase -= twoPi;
                if (v.phase2 > twoPi) v.phase2 -= twoPi;

                float sample = 0.0f;
                float attackRate = 0.02f;
                float decayRate = 0.99992f;
                float releaseRate = 0.9985f;

                if (v.track == 0) // Indian Piano-like harmonic decay
                {
                    float h1 = (float)std::sin(v.phase);
                    float h2 = 0.42f * (float)std::sin(v.phase * 2.0) * (float)std::exp(-v.ageSec * 2.2);
                    float h3 = 0.18f * (float)std::sin(v.phase * 3.0) * (float)std::exp(-v.ageSec * 4.5);
                    sample = (h1 + h2 + h3) * 0.65f;
                    attackRate = 0.06f;
                    decayRate = 0.99993f;
                    releaseRate = 0.9990f;
                }
                else if (v.track == 1) // Deep Warm Bass
                {
                    sample = 0.78f * (float)std::sin(v.phase) + 0.22f * (float)std::sin(v.phase * 2.0);
                    attackRate = 0.03f;
                    decayRate = 0.99995f;
                    releaseRate = 0.9985f;
                }
                else if (v.track == 2) // Warm Strings / Pad
                {
                    sample = 0.55f * (float)std::sin(v.phase) + 0.45f * (float)std::sin(v.phase2);
                    attackRate = 0.0005f;
                    decayRate = 0.99999f;
                    releaseRate = 0.9995f;
                }
                else // Desi Hook / Pluck Lead
                {
                    float bright = (float)std::sin(v.phase) + 0.5f * (float)std::sin(v.phase * 2.0)
                                 + 0.25f * (float)std::sin(v.phase * 3.0);
                    sample = bright * 0.55f;
                    attackRate = 0.05f;
                    decayRate = 0.99988f;
                    releaseRate = 0.9985f;
                }

                if (!v.released)
                {
                    if (v.env < 1.0f && v.ageSec < 0.25)
                        v.env = std::min(1.0f, v.env + attackRate);
                    else
                        v.env *= decayRate;
                }
                else
                {
                    v.env *= releaseRate;
                    if (v.env < 0.0005f)
                        v.active = false;
                }

                mix += sample * v.env * v.velocity * gains[v.track % 4];
            }

            mix = std::tanh(mix);

            for (int ch = 0; ch < numChannels; ++ch)
                buffer.addSample(ch, s, mix);
        }
    }

private:
    struct Voice
    {
        bool active = false;
        bool released = false;
        int track = 0;
        int midiNote = 60;
        float velocity = 0.8f;
        double freq = 440.0;
        double phase = 0.0;
        double phase2 = 0.0;
        float env = 0.0f;
        double ageSec = 0.0;
    };

    double sampleRate = 44100.0;
    std::array<Voice, 40> voices;
};

} // namespace swar
