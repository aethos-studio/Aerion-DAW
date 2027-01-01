#pragma once
#include <JuceHeader.h>
#include <vector>

/** Beats & Riffs: ready-made MIDI patterns for the instruments of the Aetheris
    Suite, by style. All written for Aerion, so a song made with them owes nobody
    anything. The patterns are in Riffs.cpp, in a short notation. */
namespace Devices::Riffs
{
struct Note { double beat, length; int note; float velocity; };

struct Riff
{
    juce::String instrument;   // the plugin it is written for: "drums", "bass", "guitar", "synth", "celtic", "soundscape", "piano"
    juce::String style, name;
    int bpm = 120, bars = 4;
    double beatsPerBar = 4;    // in quarter notes
    int root = -1;             // 0 = C ... 11 = B; -1 for drums
    std::vector<Note> notes;

    double beats() const   { return bars * beatsPerBar; }
    juce::String title() const;
    /** The same riff from another root, moved by at most half an octave; a
        bass is never moved below its lowest string. */
    Riff inKey (int newRoot) const;
    juce::MidiFile midi() const;
    bool writeTo (const juce::File&) const;
};

const std::vector<Riff>& all();
/** What a plugin's window offers: a Sampler plays the Synth's riffs. */
juce::String listFor (const juce::String& deviceId);
juce::String folderName (const juce::String& instrument);

/** The patterns as MIDI files, for the Browser and for other programs: written
    on first use, and again when a new version of Aerion has other ones. */
juce::File libraryFolder();
inline juce::File otherFolder;   // for tests: used in its place
juce::File writeLibrary();
juce::File writeLibrary (const juce::File& folder);
/** One riff as a file, to drag or add. In its own key it is the library's file. */
juce::File fileFor (const Riff&);
/** The plugin a library file is written for, or nothing. */
juce::String instrumentFor (const juce::File&);

/** The sound that suits a style, for a new track. */
juce::String presetFor (const juce::String& instrument, const juce::String& style);
/** Slips in the notation: bars whose steps do not fit. For tests. */
juce::StringArray mistakes();

/** Set by the program the plugin runs in: puts a MIDI file on the track the
    plugin is on. Message thread. */
inline std::function<bool (juce::AudioProcessor&, const juce::File&)> addToTrack;
}
