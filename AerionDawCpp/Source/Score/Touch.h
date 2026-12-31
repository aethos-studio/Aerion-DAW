#pragma once
#include <JuceHeader.h>
#include <array>

// How a single note is played, told to Aerion's string instruments right before the
// note: eight bytes of system exclusive (the number for private use), which fit
// into a MidiMessage without memory of their own. Other plugins never get them.
namespace Aerion::Touch
{
    enum Kind { shape, from, pitch, lift };
    enum Flags
    {
        palm = 1, dead = 2,
        soft = 4,                         // sounded by the fretting hand; `from` falls silent
        carry = 8,                        // no new sound: the string of `from` goes on at this note
        slap = 16, pop = 32,
        pure = 64, squeal = 128,          // harmonics
        swell = 256,
        vibrato = 512, wide = 1024
    };
    constexpr float kPitchSteps = 341.0f; // per semitone, up to 24 of them

    inline juce::MidiMessage message (int note, Kind kind, int value)
    {
        const juce::uint8 d[] { 0xf0, 0x7d, 0x41, (juce::uint8) (note & 127), (juce::uint8) kind, (juce::uint8) ((value >> 7) & 127), (juce::uint8) (value & 127), 0xf7 };
        return juce::MidiMessage (d, (int) sizeof (d));
    }
    inline juce::MidiMessage pitchMessage (int note, float semitones)
    {
        return message (note, pitch, juce::jlimit (0, 16383, 8192 + juce::roundToInt (semitones * kPitchSteps)));
    }

    struct Note
    {
        int flags = 0, from = -1, lift = 0;
        float pitch = 0.0f;               // semitones away from the note, now
        bool has (int f) const noexcept   { return (flags & f) != 0; }
    };

    /** What has been said about notes that are still to come. Audio thread. */
    struct Pending
    {
        std::array<Note, 128> notes {};

        /** True for a message of this kind. `sounding` gets pitches meant for a held note, or returns false. */
        template <typename Sounding>
        bool receive (const juce::MidiMessage& m, Sounding&& sounding)
        {
            const auto* d = m.getRawData();
            if (m.getRawDataSize() != 8 || d[0] != 0xf0 || d[1] != 0x7d || d[2] != 0x41) return false;
            auto& n = notes[(size_t) (d[3] & 127)];
            const int value = (d[5] & 127) * 128 + (d[6] & 127);
            switch (d[4])
            {
                case shape: n.flags = value; break;
                case from:  n.from = value & 127; break;
                case lift:  n.lift = value & 127; break;
                case pitch: if (const float p = (float) (value - 8192) / kPitchSteps; ! sounding (d[3] & 127, p)) n.pitch = p; break;
                default:    break;
            }
            return true;
        }
        Note take (int note) noexcept     { return std::exchange (notes[(size_t) (note & 127)], {}); }
        void clear() noexcept             { notes.fill ({}); }
    };
}
