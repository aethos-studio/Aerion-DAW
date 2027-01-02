#pragma once
#include <JuceHeader.h>
#include "AnalysisCache.h"
#include "InferenceService.h"

// Analyse > Separate Stems on an audio clip (Milestone 7, step 6): runs
// HTDemucs over the clip's whole file once and keeps the four stems as WAV
// files next to the file's other analysis results, so a second request (or
// another clip of the same file) needs no model run. The stems have the
// file's sample rate and length, so a copy of the clip that points at a stem
// plays it exactly as the clip plays the file.
namespace Aerion::AI
{
    struct StemResult
    {
        tracktion::EditItemID clipID, trackID;
        juce::String clipName;
        juce::String error;            // set when nothing could be separated
        bool fromCache = false;
        juce::StringArray names;       // Drums, Bass, Other, Vocals
        juce::Array<juce::File> files; // one per name
        std::vector<juce::AudioBuffer<float>> audio;   // instead of files: a quick separation, at 44.1 kHz
    };

    class ClipStems
    {
    public:
        ClipStems (InferenceService& service, AnalysisCache& cache);

        /** Message thread. Starts the separation on the Local AI worker; `done`
            gets the result on the message thread (not if cancelled). Returns an
            empty string, or why the clip cannot be separated. */
        juce::String start (tracktion::WaveAudioClip& clip, const juce::File& model, const juce::String& modelVersion,
                            std::function<void (const StemResult&)> done);

        /** The work of a job, on the calling thread: the cached stems of `file`,
            or the model run over it (then written to the cache). A cancelled or
            failed run leaves no files behind. Sets error on failure. */
        static void separateFile (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                  AnalysisCache& cache, Progress& progress, StemResult& result);

        /** For listening only: the cached stems if there are any, or else a faster
            separation that is left in result.audio and not written anywhere, so
            Separate Stems never gets its slightly rougher stems. */
        static void separateForListening (const juce::File& file, const juce::File& model, const juce::String& modelVersion,
                                          AnalysisCache& cache, Progress& progress, StemResult& result);

        static juce::StringArray stemNames()   { return { "Drums", "Bass", "Other", "Vocals" }; }
        static juce::String folderName (const juce::String& modelVersion)   { return "stems-htdemucs-" + modelVersion; }

        static constexpr double maxSeconds = 600.0;   // as ClipAnalysis and ClipToMidi
        static constexpr int    minMemoryMB = 7500;   // "8 GB" machines report a little less

    private:
        static void separate (const juce::File&, const juce::File& model, const juce::String& modelVersion,
                              AnalysisCache&, Progress&, StemResult&, bool quick);

        InferenceService& service;
        AnalysisCache& cache;
    };
}
