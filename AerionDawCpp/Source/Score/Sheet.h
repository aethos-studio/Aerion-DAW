#pragma once
#include "GuitarPro.h"
#include "Notation.h"
#include "ChordShapes.h"

// The written score as other programs get it, and the files that hold one.
namespace Aerion::Score
{
    struct SheetNote
    {
        int pitch = 60, velocity = 95;
        int string = -1, fret = 0;        // string 0 is the lowest
        bool dead = false;
        Technique technique;
        int next = -1;                    // the note after it on its string
    };
    struct SheetStaff
    {
        juce::String clef;                // treble, treble8, bass, bass8 or drums
        std::vector<int> notes;           // what the symbols' numbers mean: indices of the part's notes
        std::vector<WrittenBar> bars;
    };
    struct SheetPart
    {
        juce::String name;
        Instrument instrument;
        bool tabOnly = false;
        std::vector<SheetNote> notes;
        std::vector<SheetStaff> staves;
        std::map<Ticks, juce::StringArray> lyrics;   // a line for each time the bar is played
        std::map<Ticks, int> loudness;               // 0 = ppp .. 7 = fff
        std::vector<std::pair<Ticks, Ticks>> pedals;  // pressed, lifted

        std::vector<int> open() const     { return instrument.openPitches(); }
        int program() const               // General MIDI, from 0
        {
            if (instrument.drums || instrument.strings.empty()) return 0;
            return *std::max_element (instrument.strings.begin(), instrument.strings.end()) < 50 ? 33 : 25;
        }
    };
    struct Sheet
    {
        struct Mark { Ticks at = 0; juce::String text; };
        struct Chord { Ticks at = 0; juce::String name; ChordFrets shape; };
        struct FeelMark { Ticks at = 0; int kind = 0; };
        struct Speed { Ticks at = 0; int bpm = 120; };

        juce::String title, artist;
        std::vector<Bar> bars;
        std::vector<bool> minor;                     // of the key, by bar
        std::vector<FormBar> form;                   // by bar
        std::array<int, 5> signs { -1, -1, -1, -1, -1 };   // bars of this sheet, as in Form
        std::array<int, 14> jumps { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
        std::vector<Mark> sections;
        std::vector<Speed> tempos;
        std::vector<FeelMark> feels;
        std::vector<Chord> chords;
        std::vector<SheetPart> parts;
    };

    //== MusicXML ==============================================================
    juce::String toMusicXml (const Sheet&);
    /** .musicxml or .xml text, or a zipped .mxl. */
    std::optional<GuitarPro::Song> readMusicXml (const juce::MemoryBlock&, juce::String& problem);

    //== ASCII tablature =======================================================
    /** The parts with strings or drums; empty when there is none. */
    juce::String toAsciiTab (const Sheet&);
    std::optional<GuitarPro::Song> readAsciiTab (const juce::String&, juce::String& problem);
    bool looksLikeTab (const juce::String&);

    //== MIDI ==================================================================
    /** Every track with MIDI clips as it is played, techniques and triplet feel
        included, with the song's tempo, time signatures, keys and markers. */
    juce::MidiFile toMidiFile (AudioEngineManager&);
}
