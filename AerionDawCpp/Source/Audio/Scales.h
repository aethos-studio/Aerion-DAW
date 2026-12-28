#pragma once

#include <JuceHeader.h>

// The scales a key can have. Tracktion stores the ones it knows on the key
// itself; the added ones (pentatonics, blues, chromatic) are stored beside it
// under their id, with Tracktion's nearest scale in its place.
namespace Aerion::Scales
{
    struct Scale
    {
        const char* id;          // saved in projects: never change it
        const char* name;
        const char* shortName;   // follows the root: "C dor"
        int notes;               // bit n = n semitones above the root
        tracktion::Scale::ScaleType engineScale;
        bool added;              // not one of Tracktion's
    };

    constexpr int notes (std::initializer_list<int> semitones)
    {
        int m = 0;
        for (int s : semitones)
            m |= 1 << s;
        return m;
    }

    using Engine = tracktion::Scale;
    inline constexpr Scale all[] {
        { "major",           "Major",            "",       notes ({ 0, 2, 4, 5, 7, 9, 11 }), Engine::major,         false },
        { "minor",           "Minor",            "m",      notes ({ 0, 2, 3, 5, 7, 8, 10 }), Engine::minor,         false },
        { "harmonicMinor",   "Harmonic Minor",   " harm",  notes ({ 0, 2, 3, 5, 7, 8, 11 }), Engine::harmonicMinor, false },
        { "melodicMinor",    "Melodic Minor",    " mel",   notes ({ 0, 2, 3, 5, 7, 9, 11 }), Engine::melodicMinor,  false },
        { "dorian",          "Dorian",           " dor",   notes ({ 0, 2, 3, 5, 7, 9, 10 }), Engine::dorian,        false },
        { "phrygian",        "Phrygian",         " phr",   notes ({ 0, 1, 3, 5, 7, 8, 10 }), Engine::phrygian,      false },
        { "lydian",          "Lydian",           " lyd",   notes ({ 0, 2, 4, 6, 7, 9, 11 }), Engine::lydian,        false },
        { "mixolydian",      "Mixolydian",       " mix",   notes ({ 0, 2, 4, 5, 7, 9, 10 }), Engine::mixolydian,    false },
        { "locrian",         "Locrian",          " loc",   notes ({ 0, 1, 3, 5, 6, 8, 10 }), Engine::locrian,       false },
        { "majorPentatonic", "Major Pentatonic", " pent",  notes ({ 0, 2, 4, 7, 9 }),        Engine::major,         true },
        { "minorPentatonic", "Minor Pentatonic", "m pent", notes ({ 0, 3, 5, 7, 10 }),       Engine::minor,         true },
        { "blues",           "Blues",            " blues", notes ({ 0, 3, 5, 6, 7, 10 }),    Engine::minor,         true },
        { "chromatic",       "Chromatic",        " chrom", 0xfff,                            Engine::major,         true },
    };
    inline constexpr int count = (int) std::size (all);

    inline int find (const juce::String& id)
    {
        for (int i = 0; i < count; ++i)
            if (id == all[i].id)
                return i;
        return -1;
    }

    /** Tracktion also has Ionian and Aeolian: major and minor by other names. */
    inline int fromEngine (Engine::ScaleType type)
    {
        for (int i = 0; i < count; ++i)
            if (! all[i].added && all[i].engineScale == type)
                return i;
        return type == Engine::aeolian ? 1 : 0;
    }

    /** A key: a root and a scale. */
    struct Key
    {
        Key() = default;
        Key (int r, bool isMinor) : root (r), minor (isMinor), scale (isMinor ? 1 : 0) {}

        static Key of (int root, int scale)
        {
            Key k;
            k.root  = ((root % 12) + 12) % 12;
            k.scale = juce::jlimit (0, count - 1, scale);
            k.minor = (all[k.scale].notes & notes ({ 3, 4 })) == notes ({ 3 });
            return k;
        }

        int  root  = 0;       // 0 = C .. 11 = B
        bool minor = false;   // the scale has a minor third
        int  scale = 0;       // index into `all`

        bool operator== (const Key& o) const noexcept   { return root == o.root && scale == o.scale; }

        bool contains (int note) const noexcept   { return (all[scale].notes >> (((note - root) % 12 + 12) % 12) & 1) != 0; }

        /** The nearest note of the scale; of two equally near, the lower. */
        int nearest (int note) const noexcept
        {
            for (int d = 0; d < 12; ++d)
            {
                if (note - d >= 0 && contains (note - d))     return note - d;
                if (note + d <= 127 && contains (note + d))   return note + d;
            }
            return note;
        }

        /** The next note of the scale above (+1) or below (-1), or `note` at the end of the range. */
        int step (int note, int direction) const noexcept
        {
            for (int n = note + direction; n >= 0 && n <= 127; n += direction)
                if (contains (n))
                    return n;
            return note;
        }

        /** "9 dorian" */
        juce::String toText() const   { return juce::String (root) + " " + all[scale].id; }

        static std::optional<Key> fromText (const juce::String& text)
        {
            const int s = find (text.fromFirstOccurrenceOf (" ", false, false));
            const auto r = text.upToFirstOccurrenceOf (" ", false, false);
            if (s < 0 || r.isEmpty() || ! r.containsOnly ("0123456789") || r.getIntValue() > 11)
                return {};
            return of (r.getIntValue(), s);
        }
    };
}
