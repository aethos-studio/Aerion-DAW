#pragma once
#include <JuceHeader.h>
#include "AnalysisCache.h"
#include "AudioAnalysis.h"
#include "ClipToMidi.h"
#include "InferenceService.h"
#include "OnnxRuntime.h"
#include "../Assistant/MixMeasurement.h"

// Analyse > Break Down Song on an audio clip: how a finished recording is put
// together. HTDemucs splits it into drums, bass, other and vocals; EfficientAT
// (MIT, Johannes Kepler University Linz) names the instruments in each; Aerion
// measures every part and finds where the arrangement changes, its tempo and
// its key. All of it runs on this computer.
//
// It describes what can be heard and measured. It cannot tell which plugins
// were used, and the names are a model's guesses, so each says how sure it is.
namespace Aerion::AI
{
    using Seconds = juce::Range<double>;   // in the audio file

    struct HeardSound
    {
        juce::String name;              // "Electric guitar"
        float score = 0.0f;             // 0..1, the model's own
        std::vector<Seconds> when;      // to within about 5 seconds

        /** "clearly", "probably" or "maybe". */
        juce::String certainty() const   { return score >= 0.5f ? "clearly" : score >= 0.25f ? "probably" : "maybe"; }
    };

    struct SongPart
    {
        juce::String name;              // Drums, Bass, Other, Vocals
        std::vector<Seconds> plays;     // empty: not in this song
        std::vector<HeardSound> sounds; // the surest first
        Assistant::MixStats stats;
    };

    struct SongSection
    {
        Seconds time;
        juce::StringArray parts;        // that play for most of it
        double loudnessDb = 0.0;        // against the whole song
    };

    struct SongBreakdown
    {
        tracktion::EditItemID clipID;
        juce::String clipName, fileName;
        juce::String error;             // set when there is no breakdown
        bool fromCache = false;
        ClipTiming timing;              // from the file's seconds to the song's

        double length = 0.0;
        double bpm = 0.0;               // 0: no clear tempo
        Analysis::KeyResult key;
        std::vector<HeardSound> styles; // of the whole mix: "Rock music"
        Assistant::MixStats mix;
        std::vector<SongPart> parts;
        std::vector<SongSection> sections;

        /** For the window and the clipboard. Plain text. */
        juce::String toText() const;
        /** For the assistant: compact, with the times in the open project. */
        juce::var forAssistant() const;

        juce::var toVar() const;        // for the cache
        static std::optional<SongBreakdown> fromVar (const juce::var&);
    };

    namespace Listening
    {
        constexpr double sampleRate = 32000.0;   // the model's
        constexpr double window     = 10.0;      // seconds: what it was trained on
        constexpr double hop        = 5.0;
        constexpr int    numClasses = 527;       // AudioSet

        /** The model's scores for each window of a part. */
        struct Scores { std::vector<std::array<float, numClasses>> windows; std::vector<Seconds> times; };

        enum class Kind { drums, bass, other, vocals, mix };
        /** What was heard, out of the sounds that can be in that kind of part.
            The times are cut to `plays`, when given. */
        std::vector<HeardSound> identify (const Scores&, Kind, const std::vector<Seconds>& plays = {});

        /** Loudness of a part second by second, in dBFS. */
        std::vector<float> levels (const juce::AudioBuffer<float>&, double rate);
        /** Where a part plays; what leaks in from other parts does not count. `songDb`: the mix's loud seconds. */
        std::vector<Seconds> playing (const std::vector<float>& levels, float songDb);
        /** Where the arrangement changes. */
        std::vector<SongSection> sections (const juce::StringArray& names, const std::vector<std::vector<float>>& partLevels,
                                           const std::vector<std::vector<Seconds>>& plays, const std::vector<float>& mixLevels);

       #if AERION_LOCAL_AI
        /** Runs the model over the windows in which the part plays. Worker thread. */
        Scores listen (OnnxSession&, const juce::AudioBuffer<float>&, double rate, const std::vector<Seconds>& plays, Progress&);
       #endif
    }

    class SongListener
    {
    public:
        SongListener (InferenceService& s, AnalysisCache& c) : service (s), cache (c) {}

        struct Models { juce::File stems; juce::String stemsVersion; juce::File instruments; };

        /** Message thread. `done` gets the breakdown there; when it was cancelled,
            one with an error. Returns why it cannot start, or an empty string. */
        juce::String start (tracktion::WaveAudioClip&, const Models&, std::function<void (const SongBreakdown&)> done);

        /** The work, on the calling thread. */
        static void breakDown (const juce::File&, const Models&, AnalysisCache&, Progress&, SongBreakdown&);

    private:
        InferenceService& service;
        AnalysisCache& cache;
    };
}
