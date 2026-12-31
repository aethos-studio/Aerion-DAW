#pragma once
#include <JuceHeader.h>
#include "../AI/AudioAnalysis.h"

// Chords as they are fingered on a guitar, bass or any other fretted instrument.
namespace Aerion::Score
{
    struct ChordFrets
    {
        std::vector<int> frets;           // lowest string first; -1: not played

        bool isEmpty() const              { return std::none_of (frets.begin(), frets.end(), [] (int f) { return f >= 0; }); }
        int lowest() const;               // of the fretted ones, 0 when all are open
        int highest() const;
        juce::String toText() const;      // "x 3 2 0 1 0"
        static ChordFrets fromText (const juce::String&);
        /** The notes that sound, by string; -1 where none does. */
        std::vector<int> pitches (const std::vector<int>& openStrings) const;
        bool operator== (const ChordFrets& o) const { return frets == o.frets; }
    };

    /** Ways to play a chord, the most usual first. `openStrings`: lowest first, up to 8. */
    std::vector<ChordFrets> findShapes (const AI::Analysis::ChordSegment& chord, const std::vector<int>& openStrings, int most = 12);

    /** Its strings, dots, and signs for open and muted strings, inside `area`. */
    void drawChordDiagram (juce::Graphics&, juce::Rectangle<float> area, const ChordFrets&, juce::Colour ink, juce::Font font);
}
