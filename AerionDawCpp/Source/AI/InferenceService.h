#pragma once
#include <JuceHeader.h>
#include "Job.h"

#include <mutex>

namespace Aerion::AI
{
    /** Runs Local AI jobs one at a time on a low-priority worker thread.

        The thread does not exist until the first job and ends after
        `idleTimeoutMs` without work, so an idle Aerion has no AI thread and uses
        no CPU for it. It is never the audio thread. Outcomes come back on the
        message thread through Job::finished(). Listeners (a ChangeBroadcaster)
        are told, asynchronously, when jobs are added, progress, or end. */
    class InferenceService : public juce::ChangeBroadcaster
    {
    public:
        InferenceService();
        ~InferenceService() override;

        /** Message thread. Queues the job and starts the worker if needed. */
        Job::Ptr submit (Job::Ptr job);

        /** Cancels queued and running jobs. */
        void cancelAll();

        /** Another project was opened: cancels the jobs that work on the old one
            (Job::cancelsWithProject). Model downloads go on. */
        void projectChanged();

        /** Queued and running jobs, oldest first. Any thread. */
        juce::ReferenceCountedArray<Job> getJobs() const;

        /** The running job, or nullptr. Any thread. */
        Job::Ptr getRunningJob() const;

        /** Whether the worker thread exists right now. */
        bool isWorkerRunning() const;

        /** How long the worker waits for more work before it ends. */
        void setIdleTimeoutMs (int ms)   { idleTimeoutMs.store (juce::jmax (0, ms)); }

        /** For tests: blocks until no job is queued or running, or the timeout
            passes. Does not run the message loop, so finished() callbacks are
            still pending when it returns. */
        bool waitUntilIdle (int timeoutMs) const;

    private:
        class Worker;

        void execute (Job&);
        void notifyListeners()   { sendChangeMessage(); }

        mutable std::mutex lock;
        juce::ReferenceCountedArray<Job> queue;
        Job::Ptr running;
        bool workerAlive = false;
        std::unique_ptr<Worker> worker;
        std::atomic<int> idleTimeoutMs { 30000 };

        JUCE_DECLARE_WEAK_REFERENCEABLE (InferenceService)
        juce::WeakReference<InferenceService> self { this };   // made here, copied from the worker

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InferenceService)
    };
}
