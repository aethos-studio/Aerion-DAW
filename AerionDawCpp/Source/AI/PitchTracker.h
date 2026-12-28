#pragma once
#include <JuceHeader.h>

// The sound part of the Pitch + Timing Editor: finds the pitch of a recording of
// one voice or instrument, cuts it into notes, and renders it with those notes
// moved, stretched or corrected. Plain data in, plain data out; no Tracktion, so
// it is tested on synthetic tones. ClipPitch puts it on clips.
//
// Times are seconds in the audio file, pitches MIDI note numbers with cents as
// fractions (69 = A, 440 Hz).
namespace Aerion::AI
{
    class Progress;

    struct PitchCurve
    {
        double step = 0.0;            // seconds between two values
        double length = 0.0;          // of the file
        std::vector<float> midi;      // 0 where there is no pitch
        std::vector<float> level;     // loudness at the same places, 0 to 1
        float unpitched = 0.0f;       // how much of the loud part has no clear pitch, 0 to 1

        bool isValid() const noexcept   { return step > 0.0 && ! midi.empty(); }
        float at (double seconds) const noexcept
        {
            const auto i = (int) std::lround (seconds / step);
            return i >= 0 && i < (int) midi.size() ? midi[(size_t) i] : 0.0f;
        }

        /** Chords, a full mix or drums: there is no single line of notes to edit. */
        bool looksPolyphonic() const noexcept   { return unpitched > 0.6f; }

        bool save (const juce::File&) const;
        static PitchCurve load (const juce::File&);   // not valid when unreadable
    };

    /** A note found in the recording and what the user wants of it. */
    struct PitchNote
    {
        double start = 0.0, end = 0.0;          // in the recording
        float  centre = 60.0f;                  // in the recording

        double newStart = 0.0, newEnd = 0.0;    // where it plays
        float  shift = 0.0f;                    // semitones
        float  drift = 0.0f;                    // how much slow wandering is taken out, 0 to 1
        float  vibrato = 1.0f;                  // 0 none, 1 as sung, 2 twice as deep
        float  transition = 0.03f;              // seconds to glide into the next note
        float  gainDb = 0.0f;

        float  pitch() const noexcept      { return centre + shift; }
        bool   isMoved() const noexcept    { return std::abs (newStart - start) > 1.0e-6 || std::abs (newEnd - end) > 1.0e-6; }
        bool   isRepitched() const noexcept{ return std::abs (shift) > 1.0e-4f || drift > 1.0e-4f || std::abs (vibrato - 1.0f) > 1.0e-4f; }
        bool   isEdited() const noexcept   { return isMoved() || isRepitched() || std::abs (gainDb) > 1.0e-3f; }
        void   reset() noexcept;
    };

    using PitchNotes = std::vector<PitchNote>;   // in order, never overlapping

    namespace PitchTracker
    {
        inline constexpr double minNote = 0.05;   // seconds

        /** Finds the pitch. Empty when cancelled. */
        PitchCurve track (const juce::AudioBuffer<float>&, double sampleRate, Progress* = nullptr);

        /** The curve cut into notes, none of them edited. */
        PitchNotes findNotes (const PitchCurve&);

        /** The recording with the edits. As long as the recording; whatever no edit
            touches is copied sample by sample. Empty when cancelled. */
        juce::AudioBuffer<float> render (const juce::AudioBuffer<float>&, double sampleRate,
                                         const PitchCurve&, const PitchNotes&, Progress* = nullptr);

        //== editing ============================================================
        bool anyEdited (const PitchNotes&);

        /** Moves these notes in time by up to `seconds`. They stop at their
            neighbours; a neighbour that touches one is stretched along. Returns
            how far the first of them moved. */
        double moveInTime (PitchNotes&, const std::vector<int>& which, double seconds, double fileLength);

        /** Moves one edge of a note, taking a touching neighbour's edge along. */
        void moveEdge (PitchNotes&, int note, bool startEdge, double toSeconds, double fileLength);

        /** Cuts a note in two at a place in the edited sound. False when too short. */
        bool split (PitchNotes&, int note, double atSeconds, const PitchCurve&);

        /** Joins neighbours from `first` to `last` into one note, with the edits of the first. */
        bool join (PitchNotes&, int first, int last, const PitchCurve&);

        /** Pulls notes to `target (pitch, seconds)`. Strength and speed 0 to 1: a
            fast correction also takes out drift and jumps between notes. */
        void correct (PitchNotes&, const std::vector<int>& which, float strength, float speed,
                      const std::function<double (double pitch, double seconds)>& target);

        /** Where a place in the recording plays, and back. */
        double toNewTime    (const PitchNotes&, double seconds, double fileLength);
        double toSourceTime (const PitchNotes&, double seconds, double fileLength);

        /** The pitch curve of a note as it will sound, at a place in the recording. 0: none. */
        float editedPitchAt (const PitchCurve&, const PitchNote&, double sourceSeconds);
    }
}
