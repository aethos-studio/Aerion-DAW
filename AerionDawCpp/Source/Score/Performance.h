#pragma once
#include "ScoreTrack.h"
#include "Technique.h"

namespace Aerion::Score
{
    /** What the notes of a clip play when some have techniques. Nothing when none
        has: Tracktion's own sequence is right then. `forFile`: in plain MIDI, whatever the track's instrument
        understands. Message thread. */
    std::optional<juce::MidiMessageSequence> performClip (const tracktion::MidiList&, tracktion::MidiClip&, tracktion::MidiList::TimeBase, bool mpe, bool forFile = false);
    /** Whether a track's instrument is one of Aerion's that understand Touch.h. */
    bool playsTouches (tracktion::Track*);
}
