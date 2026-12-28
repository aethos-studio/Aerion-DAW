#pragma once
#include <JuceHeader.h>
#include "PitchTracker.h"
#include "AnalysisCache.h"
#include "InferenceService.h"

#include <map>
#include <set>

// Pitch + Timing edits on audio clips.
//
// The edits are data in the clip (undo, copy and save with it). The recording is
// never written to: a file with the edits, as long as the recording and at its
// sample rate, is made in the background and becomes the clip's source, so its
// offset, speed, warp, loop and reverse go on working. Playback and export use
// that same file; the audio thread does no pitch work. The recording's path
// stays on the clip, and turning the edits off puts it back.
namespace Aerion::AI
{
    class ClipPitch
    {
    public:
        ClipPitch (InferenceService&, AnalysisCache&);
        ~ClipPitch();

        using Curve = std::shared_ptr<const PitchCurve>;

        std::function<tracktion::Edit*()> getEdit;                             // the open project
        std::function<void (tracktion::WaveAudioClip&)> onSourceChanged;       // it plays another file now
        std::function<void()> onProgress;                                      // a render began or ended
        std::function<void (const juce::String&)> onProblem;

        //== the clip's data (message thread) ===================================
        /** The file as recorded, whatever the clip plays now. */
        static juce::File recordingOf (tracktion::WaveAudioClip&);
        static void setRecording (tracktion::WaveAudioClip&, const juce::File&);   // the same file in another place
        /** Why this clip cannot be edited; empty when it can. */
        static juce::String problemWith (tracktion::WaveAudioClip&);

        static bool hasEdits (const tracktion::Clip&);            // notes that differ from the recording
        static bool isOn (const tracktion::Clip&);
        static void setOn (tracktion::Clip&, bool, juce::UndoManager*);
        static PitchNotes notesOf (const tracktion::Clip&);       // empty before the first edit
        static void setNotes (tracktion::Clip&, const PitchNotes&, juce::UndoManager*);
        static void removeEdits (tracktion::Clip&, juce::UndoManager*);

        /** For a copy of a clip that will play something else (a stem). */
        static void forget (juce::ValueTree clipState);

        //== work ===============================================================
        /** Finds the clip's pitch on the worker, or takes it from the cache. */
        juce::String analyse (tracktion::WaveAudioClip&, std::function<void (Curve, const juce::String& error)> done);
        /** The curve if it is in memory. */
        Curve known (tracktion::WaveAudioClip&);

        /** Makes every clip play what its edits say: after a change, an undo, a
            load. Cheap when nothing changed. */
        void update();

        bool isUpdating (tracktion::WaveAudioClip&);   // it still plays the sound from before
        bool isUpdating() const                        { return ! pending.empty(); }

        /** A job's work, on the calling thread. */
        static juce::Result analyseFile (const juce::File&, AnalysisCache&, Progress&, PitchCurve&);
        static juce::Result renderFile (const juce::File& recording, const PitchNotes&, const juce::String& name, AnalysisCache&, Progress&);

        static constexpr double maxSeconds = 600.0;   // as the other analyses

    private:
        juce::String keyFor (const juce::File&);
        juce::String wantedName (tracktion::WaveAudioClip&, const juce::File& recording);
        void setSource (tracktion::WaveAudioClip&, const juce::File&);

        InferenceService& service;
        AnalysisCache& cache;
        std::map<juce::String, Curve> curves;            // by key
        struct Known { juce::int64 size, time; juce::String key; };
        std::map<juce::String, Known> keys;              // by path
        std::map<juce::String, Job::Ptr> pending;        // by name of the file being made
        std::set<juce::String> failed;

        JUCE_DECLARE_WEAK_REFERENCEABLE (ClipPitch)
        JUCE_DECLARE_NON_COPYABLE (ClipPitch)
    };
}
