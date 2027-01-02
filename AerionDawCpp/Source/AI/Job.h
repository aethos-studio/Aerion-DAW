#pragma once
#include <JuceHeader.h>

#include <atomic>
#include <functional>
#include <map>
#include <mutex>

// Local AI jobs (Milestone 7, Documentation/MILESTONE_7.md). A job runs once on
// the InferenceService worker thread, never on the audio or message thread, and
// reports its progress and outcome back to the message thread.
namespace Aerion::AI
{
    /** A job's progress and cancel flag. set() and shouldCancel() are called by
        the job on the worker; cancel() and the getters from any thread. */
    class Progress
    {
    public:
        /** fraction 0..1, or a negative value when the job cannot tell. */
        void set (double fraction, const juce::String& text = {})
        {
            bool changed = false;
            {
                std::scoped_lock sl (mutex);
                if (std::abs (fraction - lastNotified) >= 0.005 || (text.isNotEmpty() && text != statusText))
                {
                    lastNotified = fraction;
                    changed = true;
                }
                if (text.isNotEmpty())
                    statusText = text;
            }
            this->fraction.store (fraction);
            if (changed && onChange)
                onChange();
        }

        double getFraction() const noexcept       { return fraction.load(); }
        juce::String getText() const              { std::scoped_lock sl (mutex); return statusText; }

        bool shouldCancel() const noexcept        { return cancelled.load(); }

        /** Asks the job to stop. Also calls the hook a running step registered,
            such as ONNX Runtime's terminate flag, so a long inference call ends
            early instead of at the next check. */
        void cancel()
        {
            cancelled.store (true);
            std::scoped_lock sl (hookMutex);
            for (auto& [id, hook] : cancelHooks)
                hook();
        }

        /** While it exists, cancel() also calls `hook`. Made around a blocking
            call; several threads of one job may each have one. If the job is already
            cancelled, the hook is called at once. It is never called after the
            destructor returns, and must not make or destroy another one itself. */
        class ScopedCancelHook
        {
        public:
            ScopedCancelHook (Progress* p, std::function<void()> hook) : progress (p)
            {
                if (progress == nullptr)
                    return;
                std::scoped_lock sl (progress->hookMutex);
                if (progress->shouldCancel())
                    hook();
                id = ++progress->lastHook;
                progress->cancelHooks.emplace (id, std::move (hook));
            }

            ~ScopedCancelHook()
            {
                if (progress == nullptr)
                    return;
                std::scoped_lock sl (progress->hookMutex);
                progress->cancelHooks.erase (id);
            }

        private:
            Progress* progress;
            int id = 0;
            JUCE_DECLARE_NON_COPYABLE (ScopedCancelHook)
        };

        /** Set by InferenceService: called from the worker when the shown
            progress changes (at most every 0.5 % or on a new text). */
        std::function<void()> onChange;

    private:
        std::atomic<double> fraction { -1.0 };
        std::atomic<bool>   cancelled { false };
        mutable std::mutex  mutex;
        juce::String        statusText;
        double              lastNotified = -2.0;
        std::mutex          hookMutex;
        std::map<int, std::function<void()>> cancelHooks;
        int                 lastHook = 0;
    };

    class Job : public juce::ReferenceCountedObject
    {
    public:
        using Ptr = juce::ReferenceCountedObjectPtr<Job>;

        enum class State { queued, running, succeeded, failed, cancelled };

        /** cancelOnProjectChange: the job works on the open project (a clip, the
            Edit) and is cancelled when another project is opened. Model downloads
            pass false. */
        explicit Job (juce::String jobName, bool cancelOnProjectChange = true)
            : name (std::move (jobName)), cancelsOnProjectChange (cancelOnProjectChange) {}

        /** Worker thread. Check progress.shouldCancel() between steps; a job that
            returns after a cancel counts as cancelled whatever it returns.
            Exceptions are caught and reported as a failure. */
        virtual juce::Result run (Progress& progress) = 0;

        /** Message thread, once, after run() (or instead of it, if the job was
            cancelled while queued). Not called if the InferenceService is gone. */
        virtual void finished (State, const juce::String& error)   { juce::ignoreUnused (error); }

        const juce::String& getName() const noexcept   { return name; }
        State getState() const noexcept                { return state.load(); }
        bool isDone() const noexcept                   { auto s = getState(); return s != State::queued && s != State::running; }
        Progress& getProgress() noexcept               { return progress; }
        void cancel()                                  { progress.cancel(); }
        bool cancelsWithProject() const noexcept       { return cancelsOnProjectChange; }

        /** A job from two functions: `work` on the worker, `done` on the message
            thread (may be empty). */
        static Ptr create (juce::String name,
                           std::function<juce::Result (Progress&)> work,
                           std::function<void (State, const juce::String&)> done = {},
                           bool cancelOnProjectChange = true);

    private:
        friend class InferenceService;
        const juce::String name;
        const bool cancelsOnProjectChange;
        std::atomic<State> state { State::queued };
        Progress progress;
    };

    namespace detail
    {
        class LambdaJob final : public Job
        {
        public:
            LambdaJob (juce::String n, std::function<juce::Result (Progress&)> w,
                       std::function<void (State, const juce::String&)> d, bool cancelWithProject)
                : Job (std::move (n), cancelWithProject), work (std::move (w)), done (std::move (d)) {}

            juce::Result run (Progress& p) override      { return work ? work (p) : juce::Result::ok(); }
            void finished (State s, const juce::String& e) override { if (done) done (s, e); }

        private:
            std::function<juce::Result (Progress&)> work;
            std::function<void (State, const juce::String&)> done;
        };
    }

    inline Job::Ptr Job::create (juce::String n, std::function<juce::Result (Progress&)> work,
                                 std::function<void (State, const juce::String&)> done, bool cancelOnProjectChange)
    {
        return new detail::LambdaJob (std::move (n), std::move (work), std::move (done), cancelOnProjectChange);
    }
}
