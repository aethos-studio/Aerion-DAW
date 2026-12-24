#pragma once
#include <JuceHeader.h>
#include "AudioAnalysis.h"
#include "AnalysisCache.h"
#include "InferenceService.h"
#include "ClipToMidi.h"

// Analyse › Detect Tempo / Detect Key on a clip: the job, the cache, and what
// the clip changes about the answer (its speed and its pitch).
namespace Aerion::AI
{
    enum class ClipAnalysisKind { tempo, key, chords };

    struct ClipAnalysisResult
    {
        ClipAnalysisKind kind = ClipAnalysisKind::tempo;
        tracktion::EditItemID clipID;
        juce::String clipName;
        bool fromCache = false;
        juce::String error;                // set when nothing could be detected

        Analysis::TempoResult tempo;       // of the audio file
        double playedSpeed = 1.0;          // the clip's speed ratio when it does not follow the tempo
        double playedBpm() const noexcept  { return tempo.bpm * playedSpeed; }

        Analysis::KeyResult key;           // as heard: the clip's pitch change is included

        /** Detect Chords: from analyseAudioFile, in the file's seconds without the
            clip's pitch change; for a MIDI clip, in seconds from the clip's start. */
        std::vector<Analysis::ChordSegment> chords;

        struct PlacedChord { double start = 0.0, end = 0.0; juce::String name; };
        /** The chords as the clip plays them: timeline seconds, cut to the clip,
            pitch change applied. Set by start(). */
        std::vector<PlacedChord> placedChords;
    };

    class ClipAnalysis
    {
    public:
        ClipAnalysis (InferenceService& service, AnalysisCache& cache);

        /** Starts the analysis on the Local AI worker; `done` gets the result on
            the message thread. A MIDI clip's key is worked out at once. Only
            audio clips have a tempo. Returns false when the clip has nothing to
            analyse (e.g. an audio clip whose file is missing). */
        bool start (tracktion::Clip& clip, ClipAnalysisKind kind,
                    std::function<void (const ClipAnalysisResult&)> done);

        /** What is already known for the clip, without reading audio: the
            cache key is remembered per file. For the Inspector. */
        std::optional<Analysis::TempoResult> cachedTempo (tracktion::WaveAudioClip& clip);
        std::optional<Analysis::KeyResult>   cachedKey   (tracktion::WaveAudioClip& clip);

        static juce::var toVar (const Analysis::TempoResult&);
        static juce::var toVar (const Analysis::KeyResult&);
        static std::optional<Analysis::TempoResult> tempoFrom (const juce::var&);
        static std::optional<Analysis::KeyResult>   keyFrom (const juce::var&);
        static juce::var toVar (const std::vector<Analysis::ChordSegment>&);
        static std::optional<std::vector<Analysis::ChordSegment>> chordsFrom (const juce::var&);

        /** Chords in a clip's own time (`toClipSeconds` maps a chord time to
            seconds from the clip's start) to the timeline: cut to the clip,
            transposed, equal neighbours joined; "no chord" between chords kept
            as N.C., at the edges dropped. */
        static std::vector<ClipAnalysisResult::PlacedChord> place (const std::vector<Analysis::ChordSegment>& chords,
                                                                   const std::function<double (double)>& toClipSeconds,
                                                                   double clipStart, double clipLength, float pitchSemitones);

        /** The work of a job, on the calling thread: reads the file (or the
            cache), detects, stores the result. `cacheKey` receives the file's key.
            Fills kind, fromCache, error and tempo or key (with the pitch change
            applied); the clip fields are left as they are. */
        static void analyseAudioFile (const juce::File& file, ClipAnalysisKind kind, float pitchSemitones,
                                      AnalysisCache& cache, Progress& progress, ClipAnalysisResult& result,
                                      juce::String* cacheKey = nullptr);

        /** At most this much audio is read (10 minutes). */
        static constexpr double maxSeconds = 600.0;

    private:
        InferenceService& service;
        AnalysisCache& cache;

        struct KnownKey { juce::int64 size = 0, modified = 0; juce::String key; };
        std::map<juce::String, KnownKey> knownKeys;   // message thread only
        juce::String knownKeyFor (const juce::File& file);
    };
}
