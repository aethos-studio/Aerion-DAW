#pragma once
#include <JuceHeader.h>

// Turns notes with free starts and lengths into written music: bars, voices,
// note values, rests, ties, tuplets and beams. Knows nothing of Tracktion or the
// screen, and never changes the notes themselves.
namespace Aerion::Score
{
    using Ticks = juce::int64;
    /** Per quarter note: 256th notes and tuplets of 3, 5, 7 and 9 are whole numbers. */
    constexpr Ticks kQuarter = 20160;

    inline Ticks toTicks (double beats)    { return (Ticks) std::llround (beats * (double) kQuarter); }
    inline double toBeats (Ticks t)        { return (double) t / (double) kQuarter; }

    /** value: 0 = whole, 1 = half, 2 = quarter ... 6 = 64th. */
    inline Ticks lengthOf (int value, int dots = 0)
    {
        const Ticks plain = (kQuarter * 4) >> value;
        return dots == 0 ? plain : dots == 1 ? plain * 3 / 2 : plain * 7 / 4;
    }

    /** A note as it is played. Beats are quarter notes from the start of the song. */
    struct Note
    {
        double start = 0.0, length = 1.0;
        int pitch = 60;
        int voice = -1;   // 0, 1, or -1: Aerion decides
    };

    struct Bar
    {
        Ticks start = 0, length = 4 * kQuarter;
        int numerator = 4, denominator = 4;
        int fifths = 0;                   // the key signature: sharps, or flats below 0

        Ticks end() const                 { return start + length; }
        bool isCompound() const           { return denominator >= 8 && numerator % 3 == 0 && numerator > 3; }
        /** What the bar is counted in. */
        Ticks beat() const                { return isCompound() ? kQuarter * 12 / denominator : kQuarter * 4 / denominator; }
    };

    /** A chord, a note or a rest. */
    struct Symbol
    {
        Ticks start = 0, length = 0;      // as shown
        int value = 2, dots = 0;
        std::vector<int> notes;           // indices of the notes; none: a rest
        bool tiedBack = false, tiedOn = false;
        bool wholeBar = false;            // a rest for the whole bar
        bool hidden = false;              // a rest of the second voice that nobody asked for
        int tuplet = -1;                  // index into VoiceBar::tuplets
        int beam = -1;                    // symbols with the same number are joined

        bool isRest() const               { return notes.empty(); }
        Ticks end() const                 { return start + length; }
        int beams() const                 { return isRest() ? 0 : juce::jmax (0, value - 2); }
    };

    struct Tuplet { int number = 3; int first = 0, last = 0; };

    struct VoiceBar
    {
        std::vector<Symbol> symbols;
        std::vector<Tuplet> tuplets;
        bool isEmpty() const              { return symbols.empty(); }
    };

    struct WrittenBar
    {
        Bar bar;
        std::array<VoiceBar, 2> voices;
        /** What is written differs from what is played by more than a listener
            would forgive: notes were moved, cut or joined to make it readable. */
        bool simplified = false;
    };

    struct Options
    {
        /** Played notes are written no finer than this many per quarter note (4 =
            sixteenths). Notes that lie exactly on a finer value keep it. */
        int finest = 4;
        bool triplets = true;             // may played notes become triplets?
        bool drums = false;               // lengths mean nothing: notes last to the next one
    };

    std::vector<WrittenBar> write (const std::vector<Note>& notes, const std::vector<Bar>& bars, const Options& options);

    /** Voices for the notes that have none, by bar. For tests. */
    std::vector<int> assignVoices (const std::vector<Note>& notes, const std::vector<Bar>& bars, bool drums);

    //== Spelling ==============================================================
    struct Spelling
    {
        int step = 28;                    // octave * 7 + C..B; middle C is 28
        int alter = 0;                    // -2 .. 2
    };
    Spelling spell (int pitch, int fifths);
    /** The pitch of a line or space in this key. */
    int pitchOf (int step, int fifths);
    /** What the key signature does to a step: -1, 0 or 1. */
    int alterInKey (int step, int fifths);
    /** The signature with the notes of a scale: its major or natural minor relative. */
    int fifthsFor (int root, int scaleNotes, bool minor);

    //== Drums =================================================================
    enum class Head { normal, cross, circledCross, diamond, triangle };
    struct DrumSign { int pitch; const char* name; int step; Head head; bool feet; };
    /** General MIDI drums, from the bottom of the staff up. */
    const std::vector<DrumSign>& drumSigns();
    DrumSign drumSign (int pitch);

    //== Fingering =============================================================
    struct Tuning
    {
        const char* name;
        std::vector<int> strings;         // open strings, lowest first
        bool bass = false;
    };
    const std::vector<Tuning>& tunings();
    /** "E2 A2 D3" or "40 45 50", lowest first; empty when it cannot be read. */
    std::vector<int> parseTuning (const juce::String&);
    juce::String tuningText (const std::vector<int>& strings);

    constexpr int kFrets = 24;
    /** Chooses strings for the notes: comfortable, near where the hand already is,
        and never two notes on one string at once. `fixed` holds the string of notes
        that have one, or -1. Strings count from 0, the lowest. Returns -1 for notes
        that cannot be played. */
    std::vector<int> assignStrings (const std::vector<Note>& notes, const std::vector<int>& fixed, const std::vector<int>& openStrings);
}
