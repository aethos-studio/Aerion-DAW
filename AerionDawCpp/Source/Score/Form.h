#pragma once
#include "ScoreTrack.h"

// How a song is put together: repeats, endings, segno and coda. The Timeline holds
// every bar as it is played; the form says which of them are the same bar again,
// so that the Score can show them once, with repeat signs.
namespace Aerion::Score
{
    struct FormBar
    {
        int numerator = 4, denominator = 4;
        bool opens = false;
        int repeats = 0;                  // at its end: how many more times
        int endings = 0;                  // bit n: played the (n + 1)th time

        bool operator== (const FormBar& o) const { return numerator == o.numerator && denominator == o.denominator && opens == o.opens && repeats == o.repeats && endings == o.endings; }
        bool operator!= (const FormBar& o) const { return ! (*this == o); }
    };

    struct Form
    {
        enum Sign { coda, doubleCoda, segno, segnoSegno, fine };
        double start = 0.0;               // Tracktion's beat of the first bar
        std::vector<FormBar> bars;        // as written
        std::array<int, 5> signs { -1, -1, -1, -1, -1 };   // the bars they stand at
        /** Da Capo, D.C. al Coda, al Double Coda, al Fine; the same four Dal Segno, then
            Dal Segno Segno; To Coda, To Double Coda. At the end of these bars. */
        std::array<int, 14> jumps { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

        /** The bars as they are played. */
        std::vector<int> order() const;
        /** Nothing is played twice. */
        bool isPlain() const;
        juce::String toText() const;
        static std::optional<Form> fromText (const juce::String&);
        static const char* jumpName (int);

        /** The project's own, if it still fits the Timeline's bars. */
        static std::optional<Form> of (tracktion::Edit&);
        void store (tracktion::Edit&) const;   // part of the current undo step
        /** Every bar of the Timeline up to this beat, played once. */
        static Form plain (tracktion::Edit&, double endBeat);

        /** A bar was put in before this one: the signs behind move along. */
        void insertBar (int index, const FormBar&);
    };

    /** The project's time as the Score writes it. Without a form to fold this is the
        BeatMap; with one, a bar that is played again has one place in the Score, so
        several moments of the song lie on the same spot. */
    class SongMap
    {
    public:
        SongMap (tracktion::Edit&, bool fold);

        bool isFolded() const                       { return ! played.empty(); }
        const std::optional<Form>& getForm() const  { return form; }

        /** The Tracktion beats the form fills. */
        double playedFrom() const                   { return played.empty() ? 0.0 : played.front().beat; }
        double playedTo() const                     { return beatEnd; }
        /** Where a stretch of the song that ends at this beat ends in the Score. */
        Ticks endTicks (double beat) const          { return isFolded() && beat < beatEnd - 1.0e-6 ? writtenEnd : toTicks (beat); }

        double toTicksExact (double beat) const;
        Ticks toTicks (double beat) const           { return (Ticks) std::llround (toTicksExact (beat)); }
        /** The first time this place of the Score is played. */
        double toBeat (Ticks) const;
        /** How long a stretch from here lasts, in Tracktion's beats, played straight on. */
        double beatsFor (Ticks from, Ticks length) const;
        /** Where a note that is played from..to ends in the Score: at the latest where the song jumps. */
        double endOf (double startBeat, double endBeat) const;
        /** 0: the first time a bar is played, 1: the second... */
        int passAt (double beat) const;
        /** The beats at which this bar of the Score starts, each time it is played. */
        std::vector<double> timesOf (const Bar&) const;

        std::vector<Bar> bars (Ticks from, Ticks to, int* firstNumber = nullptr) const;
        /** The bar of the form written at this place, or -1. */
        int formBarAt (Ticks) const;

    private:
        struct Played { double beat = 0.0, end = 0.0; Ticks at = 0, length = 0, written = 0; int bar = 0, pass = 0; };
        const Played* playedAt (double beat) const;
        const Played* firstOf (Ticks written) const;

        BeatMap map;
        std::optional<Form> form;
        std::vector<Played> played;       // every bar of the form as it is played
        std::vector<int> firsts;          // of these, the first of each written bar, in the order written
        std::vector<Bar> writtenBars;
        Ticks timeEnd = 0, writtenEnd = 0;   // of the form
        double beatEnd = 0.0;
    };

    //== Triplet feel ==========================================================
    /** From this beat on, straight eighths (8) or sixteenths (16) are played long and short; 0: as written. */
    struct Feel { double beat = 0.0; int kind = 0; };
    std::vector<Feel> feelsOf (tracktion::Edit&);
    void storeFeels (tracktion::Edit&, std::vector<Feel>);
    int feelAt (const std::vector<Feel>&, double beat);
    /** Where something written at this place is played. */
    Ticks swing (Ticks fromBarStart, int kind);
    /** Moves the notes of a clip's playback sequence; `sequence` is in seconds from the
        clip's start, or in beats of its contents. */
    void swingSequence (juce::MidiMessageSequence& sequence, tracktion::MidiClip&, bool inBeats);

    //== Changing the form =====================================================
    /** Makes the Timeline play what `to` says: bars that are played again are written
        out, on every track, and bars no longer repeated are taken out. `sources` has,
        for each bar of `to`, the bar of `from` it is or is copied from. Part of the
        current undo step. When it cannot be done, nothing changes and the reason,
        for the user, is returned. */
    juce::String applyForm (AudioEngineManager&, const Form& from, const Form& to, const std::vector<int>& sources);

    //== Lyrics ================================================================
    /** "Hel-lo my + friend" as syllables, one per note: "Hel-", "lo", "my", "", "friend".
        [Words in brackets] are left out, as in Guitar Pro; "a+b" stands on one note. */
    juce::StringArray syllables (const juce::String&);
}
