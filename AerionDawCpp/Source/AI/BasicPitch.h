#pragma once
#include <JuceHeader.h>
#include "Job.h"
#include "OnnxRuntime.h"   // AERION_LOCAL_AI

// Convert to MIDI (Milestone 7, step 5): Spotify's Basic Pitch (Apache-2.0,
// ICASSP 2022 model "nmp.onnx"), run through ONNX Runtime.
//
// The model turns mono 22.05 kHz audio into three activation maps, about 86
// frames a second: note (88 piano keys), onset (88) and contour (264, a third
// of a semitone per bin). extractNotes() turns them into notes; it is a port of
// basic_pitch.note_creation.output_to_notes_polyphonic and get_pitch_bends,
// and needs no model, so the Convert to MIDI dialog re-runs it live as its
// sliders move.
namespace Aerion::AI::BasicPitch
{
    constexpr double sampleRate     = 22050.0;
    constexpr int    hop            = 256;           // samples per frame
    constexpr int    windowSamples  = 43844;         // 2 s minus one hop
    constexpr int    windowFrames   = 172;
    constexpr int    overlapFrames  = 30;            // between neighbouring windows
    constexpr int    keptFrames     = windowFrames - overlapFrames;    // 142 per window
    constexpr int    windowHop      = windowSamples - overlapFrames * hop;   // 36164
    constexpr int    numPitches     = 88;            // MIDI 21 (A0) .. 108 (C8)
    constexpr int    lowestPitch    = 21;
    constexpr int    contourBins    = 264;

    /** The model's output for a whole file, frame by frame. */
    struct Activations
    {
        int numFrames = 0;
        std::vector<float> note;      // numFrames * 88
        std::vector<float> onset;     // numFrames * 88
        std::vector<float> contour;   // numFrames * 264

        bool isEmpty() const noexcept   { return numFrames <= 0; }

        /** The time of a frame in seconds from the start of the audio. Exact for
            the windowing infer() uses (Basic Pitch's own approximates it). */
        static double frameTime (int frame) noexcept
        {
            const int w = frame / keptFrames, j = frame % keptFrames;
            return ((double) w * windowHop + (double) j * hop) / sampleRate;
        }

        bool save (const juce::File&) const;
        static Activations load (const juce::File&);   // empty when missing or damaged
    };

    struct Settings
    {
        float  onsetThreshold = 0.5f;     // how sure the model must be that a note starts
        float  frameThreshold = 0.3f;     // how much energy keeps a note sounding
        double minNoteMs      = 127.7;    // shorter notes are dropped
        int    lowestNote     = lowestPitch;
        int    highestNote    = lowestPitch + numPitches - 1;
        bool   inferOnsets    = true;     // also start notes where the energy jumps
        bool   melodiaTrick   = true;     // also pick up notes the onsets missed
        bool   pitchBends     = false;    // compute bends from the contour
    };

    struct Note
    {
        int    startFrame = 0, endFrame = 0;
        double start = 0.0, end = 0.0;    // seconds in the audio
        int    pitch = 60;                // MIDI
        float  amplitude = 0.0f;          // 0..1, the mean note activation
        std::vector<int> bends;           // per frame from startFrame, in 1/3 semitones (pitchBends)

        int velocity() const noexcept   { return juce::jlimit (1, 127, juce::roundToInt (127.0f * amplitude)); }
    };

    /** Notes in time order (by start, then pitch). Pure; any thread. */
    std::vector<Note> extractNotes (const Activations&, const Settings&);

    /** Mono audio at 22.05 kHz from any buffer and rate (channels averaged,
        low-passed before downsampling). */
    std::vector<float> toModelRate (const juce::AudioBuffer<float>& audio, int numSamples, double rate);

   #if AERION_LOCAL_AI
    /** Runs the model over mono 22.05 kHz audio, a few windows per call. Worker
        thread. Throws on a model error; returns empty activations if cancelled. */
    Activations infer (const std::vector<float>& audio, const juce::File& modelFile, Progress& progress);
   #endif
}
