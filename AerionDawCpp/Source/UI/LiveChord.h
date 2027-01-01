#pragma once
#include "../AI/AudioAnalysis.h"
#include <bitset>

namespace Aerion
{
/** Names the chord that is being played, for the Transport. */
class LiveChord
{
public:
    using Notes = std::bitset<128>;

    /** The chord these notes make, or nothing: only when every note belongs to
        it and none is missing. Two notes can only be a power chord. */
    static juce::String nameOf (const Notes& held)
    {
        namespace A = AI::Analysis;
        A::Chroma sounding {};
        int lowest = -1, notes = 0;
        for (int n = 0; n < 128; ++n)
            if (held[(size_t) n])
            {
                if (lowest < 0) lowest = n % 12;
                sounding[(size_t) (n % 12)] = 1.0f;
                notes |= 1 << (n % 12);
            }
        if (juce::countNumberOfBits ((juce::uint32) notes) < 2) return {};

        const auto chord = A::nameChord (sounding, lowest);
        if (! chord.isChord()) return {};
        const auto shape = A::chordShape (chord.quality);
        int heard = 0;
        for (int i = 0; i < 12; ++i) if ((notes >> ((chord.root + i) % 12)) & 1) heard |= 1 << i;
        const bool fits = (heard & shape.required) == shape.required && (heard & ~(shape.required | shape.optional)) == 0;
        return fits ? A::chordName (chord) : juce::String();
    }

    /** What is held now; true when there is something else to show. The name
        follows new notes only, so letting go of a chord does not rename it. */
    bool update (const Notes& held, double seconds)
    {
        const auto oldName = name;
        const bool wasHeld = isHeld;
        if ((held & ~before).any()) changed = seconds;
        if (changed >= 0 && seconds - changed >= kSettle) { name = nameOf (held); changed = -1; }
        before = held;
        isHeld = held.any();
        if (isHeld) released = seconds;
        else if (seconds - released > kStays) name.clear();
        return name != oldName || isHeld != wasHeld;
    }

    const juce::String& getName() const noexcept   { return name; }
    bool isSounding() const noexcept               { return isHeld; }

    static constexpr double kSettle = 0.05;   // the fingers do not land all at once
    static constexpr double kStays = 10.0;    // long enough to reach for the mouse

private:
    Notes before;
    juce::String name;
    double changed = -1, released = -1.0e9;
    bool isHeld = false;
};
}
