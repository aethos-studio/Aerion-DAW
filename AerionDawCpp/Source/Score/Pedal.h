#pragma once
#include "ScoreTrack.h"

// The sustain pedal (controller 64) as the Score writes it: pressed here, lifted there.
namespace Aerion::Score
{
    struct Press { double from = 0.0, to = 0.0; };    // beats of the clip's contents

    constexpr int kPedal = 64, kPedalDown = 127 << 7;  // Tracktion keeps 14 bits
    /** A new press right after a lift: long enough for the dampers to stop the strings. */
    constexpr double kRetake = 0.08;
    inline bool isDown (int value)              { return value >= 64 << 7; }

    inline std::vector<Press> pressesOf (const tracktion::MidiList& list, double end)
    {
        std::vector<Press> out;
        double from = -1.0;
        for (auto* e : list.getControllerEvents())       // in order
        {
            if (e->getType() != kPedal) continue;
            const double at = e->getBeatPosition().inBeats();
            const bool down = isDown (e->getControllerValue());
            if (down && from < 0.0) from = at;
            else if (! down && from >= 0.0) { if (at > from) out.push_back ({ from, at }); from = -1.0; }
        }
        if (from >= 0.0 && from < end) out.push_back ({ from, end });
        return out;
    }

    /** Lifts the pedal from `from` to `to`, whatever it did there. Before and after, it does what it did. */
    inline void liftPedal (tracktion::MidiList& list, double from, double to, juce::UndoManager* um)
    {
        int before = 0, after = 0;
        for (auto* e : list.getControllerEvents())
            if (e->getType() == kPedal)
            {
                if (e->getBeatPosition().inBeats() < from - 1.0e-4)  before = e->getControllerValue();
                if (e->getBeatPosition().inBeats() <= to + 1.0e-4)   after = e->getControllerValue();
            }
        using Beat = tracktion::BeatPosition;
        list.removeControllersBetween (kPedal, Beat::fromBeats (from - 1.0e-4), Beat::fromBeats (to + 1.0e-4), um);
        if (isDown (before)) list.addControllerEvent (Beat::fromBeats (from), kPedal, 0, um);
        if (isDown (after))  list.addControllerEvent (Beat::fromBeats (to + kRetake), kPedal, after, um);
    }

    inline void pressPedal (tracktion::MidiList& list, double from, double to, juce::UndoManager* um)
    {
        liftPedal (list, from, to, um);
        using Beat = tracktion::BeatPosition;
        bool again = false;                     // lifted only just now
        for (auto* e : list.getControllerEvents())
            again = again || (e->getType() == kPedal && ! isDown (e->getControllerValue()) && std::abs (e->getBeatPosition().inBeats() - from) < kRetake * 0.5);
        list.addControllerEvent (Beat::fromBeats (again ? juce::jmin (from + kRetake, (from + to) * 0.5) : from), kPedal, kPedalDown, um);
        list.addControllerEvent (Beat::fromBeats (to), kPedal, 0, um);
    }
}
