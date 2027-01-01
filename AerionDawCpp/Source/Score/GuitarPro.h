#pragma once
#include <JuceHeader.h>
#include "Technique.h"
#include "Form.h"

class AudioEngineManager;

// Reads Guitar Pro files: versions 3 to 5 (GuitarPro.cpp) and 6 to 8 (GuitarPro7.cpp).
namespace Aerion::GuitarPro
{
    struct Note
    {
        int string = 1;                   // 1 is the highest
        int fret = 0, velocity = 95;
        bool tied = false, dead = false;
        int pitch = -1;                   // in files that say it; string 0 then means none is known
        Score::Technique technique;
    };
    struct Beat
    {
        double start = 0.0, length = 1.0; // quarter notes from the start of the bar
        std::vector<Note> notes;
        juce::String chord;               // its name, when a chord diagram stands here
        std::vector<int> frets;           // of the diagram, lowest string first; -1: not played
        juce::StringArray words;          // sung here, by verse
    };
    struct Bar
    {
        int numerator = 4, denominator = 4, key = 0;   // sharps, or flats below 0
        bool minor = false, opens = false;
        int repeats = 0;                  // at its end: how many more times
        int endings = 0;                  // bit n: played the (n + 1)th time
        int feel = 0;                     // 8 or 16: played long and short
        juce::String marker;
        double length() const             { return numerator * 4.0 / denominator; }
    };
    struct Foot { int bar = 0; double at = 0.0; bool down = false; };   // the sustain pedal
    struct Track
    {
        juce::String name;
        std::vector<int> strings;         // open strings, highest first
        int capo = 0, program = 24;
        bool drums = false;
        juce::Colour colour;
        juce::String clef;                // treble, bass or grand; empty: by the notes
        std::vector<std::array<std::vector<Beat>, 2>> bars;   // by bar and voice
        std::vector<Foot> pedal;          // in order
    };
    struct Tempo { int bar; double beat; int bpm; };
    struct Chord { int bar; double at; juce::String name; std::vector<int> frets; };
    struct Lyrics { int bar = 0; juce::String text; };   // from this bar on
    struct Song
    {
        juce::String title, artist;
        std::vector<Bar> bars;
        std::vector<Track> tracks;
        std::vector<Tempo> tempos;        // in order; the first is the song's
        std::vector<Chord> chords;        // that stand over the bars, not at a beat of a track
        bool showDynamics = true;
        int lyricTrack = -1;
        std::vector<Lyrics> lyrics;       // up to five lines
        size_t unread = 0;                // bytes behind the last bar: some programs write a few
        std::array<int, 5> signs { -1, -1, -1, -1, -1 };   // Coda, Double Coda, Segno, Segno Segno, Fine: bars from 0
        std::array<int, 14> jumps { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
        Score::Form form() const;
        std::vector<int> order() const;   // the bars as they are played, repeats written out
    };

    /** What can hold notes, by its extension alone, for lists of files. */
    inline constexpr const char* kNoteFiles = "mid;midi;gp3;gp4;gp5;gpx;gp;musicxml;mxl;tab";

    bool isFile (const juce::File&);
    /** Nothing when the data is not a Guitar Pro file of a version Aerion reads, or
        is damaged; `problem` then says so in words for the user. */
    std::optional<Song> read (const juce::MemoryBlock&, juce::String& problem);
    /** The same for version 6 and later, which read() asks when the data is one. */
    bool isPacked (const juce::MemoryBlock&);
    std::optional<Song> readPacked (const juce::MemoryBlock&, juce::String& problem);

    /** A Guitar Pro, MusicXML or ASCII tab file, by its name and, where that could
        mean anything (.xml, .txt), by what is in it. */
    bool isScoreFile (const juce::File&);

    /** Adds the file's tracks, as one undo step. In a project without clips the song's
        tempo, time signatures and keys are taken over too; otherwise the notes start
        at the bar nearest to `start`, in seconds. Returns the first clip. */
    tracktion::MidiClip* import (AudioEngineManager&, const juce::File&, double start, juce::String& problem);
}
