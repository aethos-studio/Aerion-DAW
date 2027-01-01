#pragma once
#include <JuceHeader.h>

namespace IDs
{
    #define DECLARE_ID(name) const juce::Identifier name (#name);
    DECLARE_ID (Project);
    DECLARE_ID (Tracks);
    DECLARE_ID (Track);
    DECLARE_ID (AuxTracks);
    DECLARE_ID (AuxTrack);
    DECLARE_ID (Regions);
    DECLARE_ID (Region);
    DECLARE_ID (Inserts);
    DECLARE_ID (Insert);
    DECLARE_ID (Sends);
    DECLARE_ID (Send);

    DECLARE_ID (MixSnapshots);
    DECLARE_ID (Snapshot);
    DECLARE_ID (Data);
    
    DECLARE_ID (id);
    DECLARE_ID (name);
    DECLARE_ID (color);
    DECLARE_ID (type);
    DECLARE_ID (level);
    DECLARE_ID (pan);
    DECLARE_ID (mute);
    DECLARE_ID (solo);
    DECLARE_ID (armed);

    DECLARE_ID (start);
    DECLARE_ID (width);

    DECLARE_ID (snapEnabled);
    DECLARE_ID (snapInterval);
    DECLARE_ID (snapAdaptive);        // bool: the grid follows the zoom; snapInterval is then the Timeline's current step
    DECLARE_ID (quantizeInterval);    // beats; 0 = the grid
    DECLARE_ID (quantizeStrength);    // percent
    DECLARE_ID (quantizeSwing);       // percent; 50 = straight
    DECLARE_ID (humanizeAmount);      // index into Aerion::Grid::looseness
    DECLARE_ID (autoCrossfadeEnabled);
    DECLARE_ID (autoCrossfadeMaxMs);

    DECLARE_ID (countInMode);
    DECLARE_ID (metronomeAccent);
    DECLARE_ID (punchEnabled);
    DECLARE_ID (pdcEnabled);
    DECLARE_ID (trackInputDeviceIdx);
    DECLARE_ID (midiInputDevice);
    DECLARE_ID (monitorMode);
    DECLARE_ID (laneHeight);          // int: Timeline lane height in px, on the Tracktion track state

    DECLARE_ID (isMidiTrack);
    DECLARE_ID (aerionScale);         // String: on a key (PITCH), a scale Tracktion does not know (Audio/Scales.h)
    DECLARE_ID (clipKey);             // String: "9 dorian" on a MIDI clip that has its own key
    DECLARE_ID (scaleOnDrums);        // bool: on a drum clip whose Piano Roll uses the scale anyway
    DECLARE_ID (scoreTuning);         // String on a track: "40 45 50 55 59 64" (open strings, lowest first), "drums" or "none"; absent: from its instrument
    DECLARE_ID (scoreCapo);           // int on a track: the fret of its capo
    DECLARE_ID (scoreView);           // String on a track: "tab" or "staff"; absent: both
    DECLARE_ID (scoreClef);           // String on a track: "treble", "bass" or "grand"; absent: by its notes
    DECLARE_ID (scoreFinest);         // int on a track: played notes are written in values down to this many per quarter note
    DECLARE_ID (scoreTriplets);       // bool on a track: played notes can become triplets
    DECLARE_ID (scoreString);         // int on a NOTE: the string it is played on, 1 = the highest
    DECLARE_ID (scoreVoice);          // int on a NOTE: 1 = the second voice
    DECLARE_ID (scoreTechnique);      // String on a NOTE: how it is played, "pm vib:1 bend:0/0,30/200" (Score/Technique.h); absent: plainly
    DECLARE_ID (scoreDynamics);       // bool on a track: loudness is written under the staff
    DECLARE_ID (scoreLyric);          // String on a NOTE: the syllable sung on it, "Hel-"
    DECLARE_ID (scoreShape);          // String on a chord's MarkerClip: its frets, "x 3 2 0 1 0", lowest string first
    DECLARE_ID (scoreDiagrams);       // bool on a track: chord diagrams stand over its score; absent: on a guitar's
    DECLARE_ID (scoreForm);           // String on the project: its repeats and jumps (Score/Form.h)
    DECLARE_ID (scoreTitle);          // String on the project: over the printed score
    DECLARE_ID (scoreArtist);
    DECLARE_ID (scoreFeel);           // String on the project: triplet feel from these beats on, "0:8 16:0"
    DECLARE_ID (scoreDead);           // bool on a NOTE: a muted string, an x in the tab
    DECLARE_ID (chordMarker);         // bool: on a MarkerClip that Detect Chords wrote

    DECLARE_ID (frozen);              // bool: whether track is frozen
    DECLARE_ID (preFreeze);           // ValueTree child: serialized pre-freeze clip state
    DECLARE_ID (freezeFile);          // String: path to the freeze WAV
    DECLARE_ID (preFreezeClipType);   // String: "audio" or "midi" for each saved clip
    DECLARE_ID (preFreezeClipState);  // ValueTree blob for MIDI sequence

    /** Stored on `MidiClip::state` — int controller number (0–127) or -1 for pitch bend. */
    DECLARE_ID (pianoRollCC);
    /** Project-level: show K-14 reference ticks on the master meter in the Console. */
    DECLARE_ID (masterKMeter);
}

class ProjectData
{
public:
    ProjectData();
    ~ProjectData() = default;

    juce::ValueTree&       getProjectTree()       { return projectTree; }
    const juce::ValueTree& getProjectTree() const { return projectTree; }
    
    juce::ValueTree getTrackTree (int id) const;
    juce::ValueTree getTrackTree (const juce::String& id) const;

    // Syncs the ProjectData tree with the live Tracktion Engine state
    void syncWithEngine (tracktion::Edit& edit);

    // Legacy design/demo seed data. Runtime startup uses an empty tree and syncs from the engine.
    void createMockData();

private:
    juce::ValueTree projectTree { IDs::Project };
};
