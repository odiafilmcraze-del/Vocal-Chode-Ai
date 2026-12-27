#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "VocalChordDSP.h"

// Pure C++ Standard MIDI File (SMF Format 0) exporter for drag-and-drop into FL Studio 20 Piano Roll
class MidiExporter
{
public:
    static std::vector<uint8_t> buildMidiFileBytes (const std::vector<VocalChordDSP::BarChord>& bars,
                                                    double bpm,
                                                    int timeSigNum,
                                                    int timeSigDen,
                                                    int patternMode)
    {
        constexpr uint32_t kPpq = 480;
        const double safeBpm = std::clamp (bpm, 40.0, 240.0);
        const int safeNum = std::clamp (timeSigNum, 2, 12);
        const int safeDen = (timeSigDen == 2 || timeSigDen == 4 || timeSigDen == 8 || timeSigDen == 16) ? timeSigDen : 4;
        const double beatsPerBar = static_cast<double> (safeNum) * (4.0 / static_cast<double> (safeDen));
        const uint32_t barTicks = static_cast<uint32_t> (std::max (120.0, std::round (beatsPerBar * static_cast<double> (kPpq))));

        struct RawEvent
        {
            uint32_t tick;
            uint8_t  order; // 0 = meta, 1 = noteOff, 2 = noteOn
            std::vector<uint8_t> bytes;
        };

        std::vector<RawEvent> events;

        // 1. Track Name
        const std::string trackName = "VocalChord 1-3-5";
        {
            std::vector<uint8_t> b = { 0xFF, 0x03, static_cast<uint8_t> (trackName.size()) };
            for (char ch : trackName) b.push_back (static_cast<uint8_t> (ch));
            events.push_back ({ 0u, 0u, std::move (b) });
        }

        // 2. Tempo Meta Event (microseconds per quarter note)
        const uint32_t usPerQuarter = static_cast<uint32_t> (std::round (60000000.0 / safeBpm));
        events.push_back ({
            0u, 0u,
            { 0xFF, 0x51, 0x03,
              static_cast<uint8_t> ((usPerQuarter >> 16) & 0xFFu),
              static_cast<uint8_t> ((usPerQuarter >> 8)  & 0xFFu),
              static_cast<uint8_t> ( usPerQuarter        & 0xFFu) }
        });

        // 3. Time Signature Meta Event
        uint8_t denLog2 = 2; // 4 => 2^2
        if (safeDen == 2) denLog2 = 1;
        else if (safeDen == 8) denLog2 = 3;
        else if (safeDen == 16) denLog2 = 4;
        events.push_back ({
            0u, 0u,
            { 0xFF, 0x58, 0x04, static_cast<uint8_t> (safeNum), denLog2, 24, 8 }
        });

        // Find last valid bar
        int lastBar = -1;
        for (int i = static_cast<int> (bars.size()) - 1; i >= 0; --i)
        {
            if (bars[static_cast<size_t> (i)].isValid())
            {
                lastBar = i;
                break;
            }
        }

        auto addNote = [&events] (uint32_t startTick, uint32_t lenTicks, uint8_t note, uint8_t vel)
        {
            const uint32_t safeLen = std::max<uint32_t> (60u, lenTicks);
            events.push_back ({ startTick, 2u, { 0x90, static_cast<uint8_t> (note & 0x7Fu), vel } });
            events.push_back ({ startTick + safeLen, 1u, { 0x80, static_cast<uint8_t> (note & 0x7Fu), 0 } });
        };

        // 4. Generate exact 1-3-5 piano chord note events bar by bar
        for (int b = 0; b <= lastBar; ++b)
        {
            const auto& c = bars[static_cast<size_t> (b)];
            if (! c.isValid())
                continue;

            const uint32_t barStart = static_cast<uint32_t> (b) * barTicks;
            const uint8_t notes[3]  = { c.note1, c.note3, c.note5 };

            if (patternMode == VocalChordDSP::PatternArp)
            {
                const int steps = std::max (3, safeNum);
                const uint32_t stepTicks = barTicks / static_cast<uint32_t> (steps);
                static constexpr int kArpIdx[4] = { 0, 1, 2, 1 }; // 1 -> 3 -> 5 -> 3
                for (int s = 0; s < steps; ++s)
                {
                    const uint8_t vel = (s == 0) ? 96 : 78;
                    addNote (barStart + static_cast<uint32_t> (s) * stepTicks,
                             stepTicks - 12u,
                             notes[kArpIdx[s % 4]],
                             vel);
                }
            }
            else if (patternMode == VocalChordDSP::PatternPulse)
            {
                const int steps = std::max (2, safeNum);
                const uint32_t stepTicks = barTicks / static_cast<uint32_t> (steps);
                for (int s = 0; s < steps; ++s)
                {
                    const uint8_t vel = (s == 0) ? 94 : ((s == steps / 2) ? 80 : 66);
                    for (uint8_t note : notes)
                        addNote (barStart + static_cast<uint32_t> (s) * stepTicks, stepTicks - 18u, note, vel);
                }
            }
            else // PatternBlock: classic 1-3-5 piano triad held through the bar
            {
                for (uint8_t note : notes)
                    addNote (barStart, barTicks - 20u, note, 92);
            }
        }

        // Sort strictly by tick, meta before noteOff before noteOn
        std::sort (events.begin(), events.end(), [] (const RawEvent& a, const RawEvent& b)
        {
            if (a.tick != b.tick) return a.tick < b.tick;
            return a.order < b.order;
        });

        // Encode Track bytes with variable-length delta times
        std::vector<uint8_t> track;
        uint32_t prevTick = 0;
        for (const auto& ev : events)
        {
            const uint32_t delta = (ev.tick >= prevTick) ? (ev.tick - prevTick) : 0u;
            prevTick = ev.tick;
            writeVarLen (track, delta);
            track.insert (track.end(), ev.bytes.begin(), ev.bytes.end());
        }
        // End of Track
        writeVarLen (track, 0u);
        track.push_back (0xFF);
        track.push_back (0x2F);
        track.push_back (0x00);

        // Build complete SMF Format 0 file
        std::vector<uint8_t> out;
        out.reserve (14 + 8 + track.size());

        // MThd
        out.insert (out.end(), { 'M', 'T', 'h', 'd', 0, 0, 0, 6, 0, 0, 0, 1 });
        out.push_back (static_cast<uint8_t> ((kPpq >> 8) & 0xFFu));
        out.push_back (static_cast<uint8_t> ( kPpq       & 0xFFu));

        // MTrk
        out.insert (out.end(), { 'M', 'T', 'r', 'k' });
        const uint32_t trkLen = static_cast<uint32_t> (track.size());
        out.push_back (static_cast<uint8_t> ((trkLen >> 24) & 0xFFu));
        out.push_back (static_cast<uint8_t> ((trkLen >> 16) & 0xFFu));
        out.push_back (static_cast<uint8_t> ((trkLen >> 8)  & 0xFFu));
        out.push_back (static_cast<uint8_t> ( trkLen        & 0xFFu));
        out.insert (out.end(), track.begin(), track.end());

        return out;
    }

private:
    static void writeVarLen (std::vector<uint8_t>& dst, uint32_t val)
    {
        uint32_t buf = val & 0x7Fu;
        while ((val >>= 7u) != 0u)
        {
            buf <<= 8u;
            buf |= ((val & 0x7Fu) | 0x80u);
        }
        while (true)
        {
            dst.push_back (static_cast<uint8_t> (buf & 0xFFu));
            if (buf & 0x80u) buf >>= 8u;
            else break;
        }
    }
};
