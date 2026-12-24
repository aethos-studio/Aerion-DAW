#pragma once
#include <JuceHeader.h>
#include "Job.h"

// Tempo and key detection (Milestone 7, step 4). No model and no download:
// tempo is Tracktion's TempoDetect (SoundTouch's BPMDetect); key is Aerion's
// own chroma with the Krumhansl–Kessler key profiles. Pure functions on
// buffers, so they run on any thread and can be tested without an Edit.
namespace Aerion::AI::Analysis
{
    /** Energy per pitch class, C = 0 .. B = 11. */
    using Chroma = std::array<float, 12>;

    struct ChromaFrames
    {
        double hopSeconds = 0.0;
        double firstCentre = 0.0;     // seconds: the middle of frame 0's window
        std::vector<Chroma> frames;   // each normalised to a peak of 1; silent frames are all 0
    };

    /** Chroma over time for mono audio at any sample rate (about 0.37 s
        windows, 4 per window). Only 65 Hz – 2.1 kHz counts, where harmony is. */
    ChromaFrames chromaFrames (const float* mono, int numSamples, double sampleRate, Progress* progress = nullptr);

    /** The frames added up: the input for keyFromChroma. */
    Chroma total (const ChromaFrames& frames);

    struct Note
    {
        int    pitch    = 60;    // MIDI note number
        double length   = 1.0;   // any unit, used as weight
        float  velocity = 1.0f;  // 0..1
    };

    /** Chroma straight from notes (a MIDI clip): duration times velocity. */
    Chroma chromaFromNotes (const std::vector<Note>& notes);

    struct KeyResult
    {
        int   root  = -1;          // 0 = C .. 11 = B; -1 = nothing to go on
        bool  minor = false;
        float score = 0.0f;        // correlation with the key's profile, -1..1

        int   altRoot  = -1;       // the next best key
        bool  altMinor = false;
        float altScore = 0.0f;

        bool isValid() const noexcept   { return root >= 0; }

        /** The best and the next best key share their notes (A minor / C major)
            and score almost the same, so only the user can tell. */
        bool isRelativeAmbiguous() const noexcept;
    };

    /** The best of the 24 major and minor keys (Krumhansl–Kessler profiles,
        Pearson correlation). */
    KeyResult keyFromChroma (const Chroma& chroma);

    /** "A minor", "F# major". */
    juce::String keyName (int root, bool minor);

    struct TimedNote
    {
        int    pitch    = 60;    // MIDI note number
        double start    = 0.0;   // seconds
        double length   = 0.5;   // seconds
        float  velocity = 1.0f;  // 0..1
    };

    /** Chroma over time from notes (a MIDI clip), `hopSeconds` per frame, in
        the same form as chromaFrames gives for audio. */
    ChromaFrames chromaFramesFromNotes (const std::vector<TimedNote>& notes, double hopSeconds = 0.1);

    struct ChordSegment
    {
        double start = 0.0, end = 0.0;   // seconds, in the time of the frames
        int    root  = -1;               // 0 = C .. 11 = B; -1 = no chord
        bool   minor = false;
        float  score = 0.0f;             // mean match with the chord's notes, 0..1

        bool isChord() const noexcept    { return root >= 0; }
    };

    /** Major and minor triads over time (Milestone 7, step 7): each frame is
        matched against the 24 chords and "no chord", then a Viterbi pass picks
        the path that changes chord only when the music clearly does. Segments
        shorter than `minSeconds` are joined to the one before. */
    std::vector<ChordSegment> chordsFromChroma (const ChromaFrames& frames, double minSeconds = 0.6);

    /** "Am", "F#", "Bb"; "N.C." for no chord. */
    juce::String chordName (int root, bool minor);

    struct TempoResult
    {
        double bpm  = 0.0;     // 0 = no tempo found
        bool   sure = false;   // inside the range SoundTouch is reliable for (29–200 BPM)
    };

    /** Tempo of a whole piece of audio (any channel count, any rate). A value
        within 0.3 BPM of a whole number is rounded to it, since most music is
        made at whole-number tempos. */
    TempoResult detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, Progress* progress = nullptr);
}
