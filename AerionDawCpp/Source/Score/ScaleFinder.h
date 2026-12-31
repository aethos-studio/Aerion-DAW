#pragma once
#include "../Audio/Scales.h"

// Which scales a melody or riff is made of.
namespace Aerion::Score
{
    struct NamedScale
    {
        const char* id;
        const char* name;
        int notes;          // bit n = n semitones above the root
        int key;            // index into Scales::all, or -1: a project's key cannot have it
    };

    inline const std::vector<NamedScale>& namedScales()
    {
        static const auto list = []
        {
            std::vector<NamedScale> out;
            for (int i = 0; i < Scales::count; ++i)
                if (Scales::all[i].notes != 0xfff)
                    out.push_back ({ Scales::all[i].id, Scales::all[i].name, Scales::all[i].notes, i });
            using Scales::notes;
            for (const NamedScale& s : std::initializer_list<NamedScale> {
                     { "majorBlues",       "Major Blues",             notes ({ 0, 2, 3, 4, 7, 9 }), -1 },
                     { "phrygianDominant", "Phrygian Dominant",       notes ({ 0, 1, 4, 5, 7, 8, 10 }), -1 },
                     { "lydianDominant",   "Lydian Dominant",         notes ({ 0, 2, 4, 6, 7, 9, 10 }), -1 },
                     { "altered",          "Altered",                 notes ({ 0, 1, 3, 4, 6, 8, 10 }), -1 },
                     { "hungarianMinor",   "Hungarian Minor",         notes ({ 0, 2, 3, 6, 7, 8, 11 }), -1 },
                     { "doubleHarmonic",   "Double Harmonic",         notes ({ 0, 1, 4, 5, 7, 8, 11 }), -1 },
                     { "neapolitanMinor",  "Neapolitan Minor",        notes ({ 0, 1, 3, 5, 7, 8, 11 }), -1 },
                     { "wholeTone",        "Whole Tone",              notes ({ 0, 2, 4, 6, 8, 10 }), -1 },
                     { "diminishedWhole",  "Diminished (Whole-Half)", notes ({ 0, 2, 3, 5, 6, 8, 9, 11 }), -1 },
                     { "diminishedHalf",   "Diminished (Half-Whole)", notes ({ 0, 1, 3, 4, 6, 7, 9, 10 }), -1 },
                     { "hirajoshi",        "Hirajoshi",               notes ({ 0, 2, 3, 7, 8 }), -1 },
                     { "inSen",            "In Sen",                  notes ({ 0, 1, 5, 7, 10 }), -1 } })
                out.push_back (s);
            return out;
        }();
        return list;
    }

    /** A scale on a root: what the fretboard shows. */
    struct RootedScale
    {
        int root = 0, scale = -1;          // index into namedScales(); -1: none

        bool isValid() const               { return scale >= 0 && scale < (int) namedScales().size(); }
        bool contains (int pitch) const    { return isValid() && (namedScales()[(size_t) scale].notes >> (((pitch - root) % 12 + 12) % 12) & 1) != 0; }
        bool operator== (const RootedScale& o) const { return root == o.root && scale == o.scale; }

        juce::String toText() const        { return isValid() ? juce::String (root) + " " + namedScales()[(size_t) scale].id : juce::String(); }
        static RootedScale fromText (const juce::String& t)
        {
            RootedScale r;
            const auto id = t.fromFirstOccurrenceOf (" ", false, false);
            for (int i = 0; i < (int) namedScales().size(); ++i) if (id == namedScales()[(size_t) i].id) r.scale = i;
            r.root = juce::jlimit (0, 11, t.getIntValue());
            return r;
        }
    };

    struct ScaleMatch { RootedScale scale; int outside = 0; double score = 0.0; };   // outside: different notes that are not in it

    /** The scales that fit best, best first. `weights`: how long each of the twelve notes sounds;
        `first`, `last`: the notes the music begins and ends on, or -1. */
    inline std::vector<ScaleMatch> findScales (const std::array<double, 12>& weights, int first = -1, int last = -1, int most = 12)
    {
        double total = 0.0;
        for (double w : weights) total += w;
        std::vector<ScaleMatch> out;
        if (total <= 0.0) return out;
        for (int s = 0; s < (int) namedScales().size(); ++s)
            for (int root = 0; root < 12; ++root)
            {
                ScaleMatch m;
                m.scale = { root, s };
                double inside = 0.0;
                int unheard = 0;
                for (int n = 0; n < 12; ++n)
                {
                    const bool in = m.scale.contains (n), heard = weights[(size_t) n] > 0.0;
                    if (in) inside += weights[(size_t) n];
                    m.outside += heard && ! in ? 1 : 0;
                    unheard += in && ! heard ? 1 : 0;
                }
                if (weights[(size_t) root] <= 0.0) continue;   // a root nobody plays helps no one
                const auto id = juce::String (namedScales()[(size_t) s].id);
                const bool everyday = id == "major" || id == "minor" || id.endsWith ("Pentatonic") || id == "blues";
                m.score = inside / total - 0.03 * m.outside - 0.035 * unheard + 0.12 * weights[(size_t) root] / total
                        + (root == first ? 0.05 : 0.0) + (root == last ? 0.06 : 0.0) + (everyday ? 0.03 : namedScales()[(size_t) s].key >= 0 ? 0.01 : 0.0);
                out.push_back (m);
            }
        std::stable_sort (out.begin(), out.end(), [] (const ScaleMatch& a, const ScaleMatch& b) { return a.score > b.score; });
        if ((int) out.size() > most) out.resize ((size_t) most);
        return out;
    }
}
