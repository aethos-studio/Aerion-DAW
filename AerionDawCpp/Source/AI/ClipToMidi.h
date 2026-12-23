#pragma once
#include <JuceHeader.h>
#include "BasicPitch.h"
#include "AnalysisCache.h"
#include "InferenceService.h"
#include "../AudioEngine.h"

// Analyse > Convert to MIDI on an audio clip (Milestone 7, step 5): runs Basic
// Pitch over the clip's file once (the model's output is cached with the
// file's other analysis results), then places the notes the way the clip plays
// the file: its offset, speed or Follow Tempo, warp markers, reverse and pitch.
namespace Aerion::AI
{
    /** How a clip plays its file, taken on the message thread so the notes can
        be placed later without touching the clip. */
    struct ClipTiming
    {
        double clipStart = 0.0, clipLength = 0.0;   // timeline seconds
        double offset = 0.0;                         // the clip's offset, in clip seconds
        double speed = 1.0;                          // file seconds per clip second
        bool   reversed = false;
        double sourceLength = 0.0;                   // file seconds
        float  pitch = 0.0f;                         // semitones
        std::vector<std::pair<double, double>> warp; // (source, warped) seconds, when warped

        static ClipTiming of (tracktion::WaveAudioClip&);

        /** A time in the file to seconds from the clip's start (may fall outside it). */
        double toClipTime (double fileSeconds) const;
    };

    struct MidiConversion
    {
        tracktion::EditItemID clipID, trackID;
        juce::String clipName;
        juce::String error;                    // set when nothing could be converted
        bool fromCache = false;
        ClipTiming timing;
        std::shared_ptr<const BasicPitch::Activations> activations;

        /** The notes for these settings, placed on the clip: times from the
            clip's start, cut to the clip, pitch change applied. */
        std::vector<AudioEngineManager::ConvertedNote> notes (const BasicPitch::Settings&) const;
    };

    class ClipToMidi
    {
    public:
        ClipToMidi (InferenceService& service, AnalysisCache& cache);

        /** Message thread. Starts the conversion on the Local AI worker; `done`
            gets the result on the message thread (not if cancelled). Returns an
            empty string, or why the clip cannot be converted. `model`: the
            Basic Pitch model file and its version (part of the cache name). */
        juce::String start (tracktion::WaveAudioClip& clip, const juce::File& model, const juce::String& modelVersion,
                            std::function<void (const MidiConversion&)> done);

        /** The work of a job, on the calling thread: the cached activations of
            `file`, or the model run over it (then cached). Sets error on failure. */
        static void convertFile (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                 AnalysisCache& cache, Progress& progress, MidiConversion& result);

        static constexpr double maxSeconds = 600.0;   // as ClipAnalysis

    private:
        InferenceService& service;
        AnalysisCache& cache;
    };
}
