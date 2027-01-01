#pragma once
#include "Notation.h"
#include "../AudioEngine.h"
#include "../ProjectData.h"

// What the Score needs to know of a project: its bars, and what a track plays.
namespace Aerion::Score
{
    /** Tracktion counts beats in the lower number of the time signature, so that a
        6/8 bar has six of them; written music is measured in quarter notes. */
    class BeatMap
    {
    public:
        explicit BeatMap (tracktion::Edit& edit)
        {
            Ticks at = 0;
            for (auto* s : edit.tempoSequence.getTimeSigs())
            {
                const double beat = parts.empty() ? 0.0 : s->getStartBeat().inBeats();
                if (! parts.empty()) at += (Ticks) std::llround ((beat - parts.back().beat) * parts.back().ticksPerBeat);
                parts.push_back ({ beat, at, kQuarter * 4.0 / juce::jmax (1, s->denominator.get()), s->numerator.get(), s->denominator.get() });
            }
            if (parts.empty()) parts.push_back ({});
        }

        double toTicksExact (double beat) const
        {
            size_t i = parts.size() - 1;
            while (i > 0 && parts[i].beat > beat + 1.0e-9) --i;
            return (double) parts[i].at + (beat - parts[i].beat) * parts[i].ticksPerBeat;
        }
        Ticks toTicks (double beat) const       { return (Ticks) std::llround (toTicksExact (beat)); }
        double toBeat (Ticks t) const
        {
            size_t i = parts.size() - 1;
            while (i > 0 && parts[i].at > t) --i;
            return parts[i].beat + (double) (t - parts[i].at) / parts[i].ticksPerBeat;
        }

        /** The song's bars that touch from..to, at least one. A new time signature
            always starts a bar. */
        std::vector<Bar> bars (Ticks from, Ticks to, int* firstNumber = nullptr) const
        {
            std::vector<Bar> out;
            int number = 1;
            for (size_t i = 0; i < parts.size(); ++i)
            {
                const auto& p = parts[i];
                const Ticks end = i + 1 < parts.size() ? parts[i + 1].at : juce::jmax (to, p.at + 1);
                const Ticks length = juce::jmax ((Ticks) 1, (Ticks) std::llround (p.ticksPerBeat * juce::jmax (1, p.numerator)));
                Ticks at = p.at;
                if (from > at + length)                      // straight to where the clip is
                {
                    const Ticks skip = juce::jmin (from - at, end - at) / length;
                    at += skip * length;
                    number += (int) skip;
                }
                for (; at < end; at += length, ++number)
                {
                    Bar b;
                    b.start = at;
                    b.length = i + 1 < parts.size() ? juce::jmin (length, end - at) : length;
                    b.numerator = p.numerator; b.denominator = p.denominator;
                    if (b.end() <= from) continue;
                    if (b.start >= to && ! out.empty()) return out;
                    if (out.empty() && firstNumber != nullptr) *firstNumber = number;
                    out.push_back (b);
                }
            }
            return out;
        }

    private:
        struct Part { double beat = 0.0; Ticks at = 0; double ticksPerBeat = (double) kQuarter; int numerator = 4, denominator = 4; };
        std::vector<Part> parts;
    };

    /** What a track's notes are played on. */
    struct Instrument
    {
        std::vector<int> strings;         // open strings, lowest first; empty: no tablature
        int capo = 0;
        bool drums = false;
        bool piano = false;               // two staves, unless the user chose a clef
        bool chosen = false;              // by the user or a file, not from the track's instrument

        std::vector<int> openPitches() const
        {
            auto s = strings;
            for (auto& p : s) p += capo;
            return s;
        }

        static Instrument of (tracktion::Track* track)
        {
            Instrument i;
            if (track == nullptr) return i;
            i.capo = juce::jlimit (0, 24, (int) track->state.getProperty (IDs::scoreCapo, 0));
            const auto text = track->state[IDs::scoreTuning].toString();
            i.chosen = text.isNotEmpty();
            if (text == "none") return i;
            if (text == "drums") { i.drums = true; return i; }
            i.strings = parseTuning (text);
            if (! i.strings.empty()) return i;
            i.chosen = false;
            if (AudioEngineManager::isDrumTrack (track)) { i.drums = true; return i; }
            for (auto* p : track->pluginList)
                if (auto* external = dynamic_cast<tracktion::ExternalPlugin*> (p); external != nullptr && external->isSynth())
                {
                    const auto name = external->getName();
                    if (name.containsIgnoreCase ("Thunderhide")) { i.drums = true; return i; }
                    if (name.containsIgnoreCase ("Ivorygrave"))  { i.piano = true; return i; }
                    if (name.containsIgnoreCase ("Ravenstring") || name.containsIgnoreCase ("guitar")) { i.strings = tunings()[0].strings; return i; }
                    if (name.containsIgnoreCase ("Grimroot"))    { i.strings = { 28, 33, 38, 43 }; return i; }
                }
            return i;
        }
    };
}
