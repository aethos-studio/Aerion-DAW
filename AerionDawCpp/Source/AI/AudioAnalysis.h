#pragma once
#include <JuceHeader.h>
#include "Job.h"

// Tempo and key detection (Milestone 7, step 4). No model and no download:
// tempo is Aerion's own beat analysis (onset strength, autocorrelation, beat
// grid); key is Aerion's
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

        /** Per frame, for naming chords: the notes with their overtones taken
            off (an E's third harmonic is a B, which would read as a major
            seventh over C), peak 1, linear. Empty: use `frames`. */
        std::vector<Chroma> harmony;

        /** Per frame: 1 at the pitch class of the lowest clear note (the bass),
            0 elsewhere; all 0 when there is none. Empty: the bass is unknown. */
        std::vector<Chroma> bass;
    };

    /** Mono, and halved in rate (low-passed first) while the rate is 32 kHz or
        more: analysis needs nothing above 8 kHz, and half the samples is half
        the work. `rate` is set to the rate of the result. */
    std::vector<float> analysisMono (const juce::AudioBuffer<float>& audio, int numSamples, double& rate);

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

    /** Every chord type Detect Chords names (Milestone 7, step 7): triads,
        suspended and power chords, sixths, sevenths, added notes, ninths,
        elevenths, thirteenths and the common altered dominants. */
    enum class ChordQuality : int
    {
        major = 0, minor, diminished, augmented, sus2, sus4, power,
        sixth, minorSixth, dominant7, major7, minor7, minorMajor7, diminished7, halfDiminished7,
        dominant7sus4, augmented7, augmentedMajor7, dominant7flat5,
        add9, minorAdd9, sixNine, minorSixNine,
        dominant9, major9, minor9, dominant9sus4, dominant7flat9, dominant7sharp9,
        dominant7sharp11, major7sharp11, minor11, dominant13, major13, minor13,
        count
    };

    constexpr int numChordQualities = (int) ChordQuality::count;

    /** "", "m", "dim", "aug", "sus2", "sus4", "5", "6", "m6", "7", "maj7", "m7",
        "m(maj7)", "dim7", "m7b5", "7sus4", "7#5", "maj7#5", "7b5", "add9",
        "madd9", "6/9", "m6/9", "9", "maj9", "m9", "9sus4", "7b9", "7#9", "7#11",
        "maj7#11", "m11", "13", "maj13", "m13". */
    juce::String chordSuffix (ChordQuality);

    /** The chord's notes as semitones above the root, bit n for n semitones:
        `required` must sound; `optional` may (the fifth of a seventh, the
        ninth of a thirteenth), and counts when it does. */
    struct ChordShape { int required = 0, optional = 0; };
    ChordShape chordShape (ChordQuality);

    /** A minor third and no major third: m, m6, m7, m(maj7), dim, m7b5, ... */
    bool isMinorQuality (ChordQuality);

    struct ChordSegment
    {
        double start = 0.0, end = 0.0;   // seconds, in the time of the frames
        int    root  = -1;               // 0 = C .. 11 = B; -1 = no chord
        ChordQuality quality = ChordQuality::major;
        int    bass  = -1;               // pitch class of the bass note when it is not the root (C/E); -1 = the root
        float  score = 0.0f;             // mean match with the chord's notes, 0..1

        bool isChord() const noexcept    { return root >= 0; }
        bool sameChord (const ChordSegment& o) const noexcept
        {
            return root == o.root && (root < 0 || (quality == o.quality && bass == o.bass));
        }
    };

    /** The best name for one span of music: `notes` is how much of each pitch
        class sounds (any scale; measured against the third loudest, so a
        doubled root does not count extra), `bassPitchClass` the lowest note
        or -1. Every chord type on every root is scored by how well its
        notes are present and the rest absent, with simpler chords preferred
        on a near tie and the root in the bass preferred over an inversion.
        `root` is -1 when nothing sounds. `bass` is set only for an inversion
        whose bass note belongs to the chord. */
    ChordSegment nameChord (const Chroma& notes, int bassPitchClass, int preferredRoot = -1);

    /** Chords over time (Milestone 7, step 7). Two passes:
        1. Where chords change: each frame is matched against triads, suspended
           chords and the three common sevenths on all roots, plus "no chord",
           and a Viterbi pass picks the path that changes chord only when the
           music clearly does. Segments shorter than `minSeconds` are joined
           to the one before.
        2. What each chord is: how much of the segment each note sounds for
           (each frame capped at a typical chord note, so loudness does not
           count) and its most common bass are named with nameChord, so a
           melody note on one beat does not turn a triad into an add9. */
    std::vector<ChordSegment> chordsFromChroma (const ChromaFrames& frames, double minSeconds = 0.6);

    /** "Am", "F#", "Bb"; "N.C." for no chord. */
    juce::String chordName (int root, bool minor);

    /** "Cmaj7", "F#m7b5", "C/E", "Am7/G"; "N.C." for no chord. */
    juce::String chordName (int root, ChordQuality quality, int bass = -1);
    juce::String chordName (const ChordSegment&);

    /** The reverse of chordName, with the usual other spellings: "CM7",
        "C-7", "Bbmin7", "F#ø", "Eb+", "Gsus", "A#o7", "D7(b9)/F#". Only root,
        quality and bass are set; root -1 is "N.C.". Empty if it is no chord. */
    std::optional<ChordSegment> parseChord (const juce::String& name);

    /** MIDI notes to play the chord with: the bass around octave 2, the rest
        close together around middle C, extensions on top. */
    std::vector<int> chordNotes (const ChordSegment&);

    /** The seven triads or sevenths of a key, from its first degree up. A
        minor key's fifth degree has the major third players use there. */
    std::vector<ChordSegment> chordsOfKey (int root, bool minor, bool sevenths);

    struct TempoResult
    {
        double bpm  = 0.0;     // 0 = no tempo found
        bool   sure = false;   // the beat grid lands clearly on the onsets, at 60–200 BPM
    };

    /** Tempo of a whole piece of audio (any channel count, any rate), to a
        hundredth of a BPM. A value within 0.2 BPM of a whole number is rounded
        to it, since most music is made at whole-number tempos. */
    TempoResult detectTempo (const juce::AudioBuffer<float>& audio, double sampleRate, Progress* progress = nullptr);
}
