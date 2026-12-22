#include "InferenceService.h"

namespace Aerion::AI
{
    class InferenceService::Worker final : public juce::Thread
    {
    public:
        explicit Worker (InferenceService& o) : juce::Thread ("Aerion Local AI"), owner (o) {}

        void run() override
        {
            auto idleSince = juce::Time::getMillisecondCounter();

            for (;;)
            {
                Job::Ptr job;
                {
                    std::scoped_lock sl (owner.lock);
                    if (! owner.queue.isEmpty())
                    {
                        job = owner.queue.removeAndReturn (0);
                        owner.running = job;
                    }
                    else if (threadShouldExit()
                             || juce::Time::getMillisecondCounter() - idleSince >= (juce::uint32) owner.idleTimeoutMs.load())
                    {
                        // Decided under the lock, so submit() either sees the
                        // worker alive (and this loop takes its job) or starts a new one.
                        owner.workerAlive = false;
                        return;
                    }
                }

                if (job == nullptr)
                {
                    wait (200);
                    continue;
                }

                owner.execute (*job);

                {
                    std::scoped_lock sl (owner.lock);
                    owner.running = nullptr;
                }
                idleSince = juce::Time::getMillisecondCounter();
            }
        }

    private:
        InferenceService& owner;
    };

    //==============================================================================
    InferenceService::InferenceService() = default;

    InferenceService::~InferenceService()
    {
        cancelAll();
        if (worker != nullptr)
            worker->stopThread (10000);
        masterReference.clear();
    }

    Job::Ptr InferenceService::submit (Job::Ptr job)
    {
        JUCE_ASSERT_MESSAGE_THREAD
        jassert (job != nullptr && job->getState() == Job::State::queued);

        job->progress.onChange = [ref = self]
        {
            // Any thread; sendChangeMessage() posts to the message thread.
            if (auto* s = ref.get())
                s->notifyListeners();
        };

        bool startWorker = false;
        {
            std::scoped_lock sl (lock);
            queue.add (job);
            if (! workerAlive)
            {
                workerAlive = true;
                startWorker = true;
            }
        }

        if (startWorker)
        {
            if (worker != nullptr)
                worker->stopThread (5000);   // the old one has decided to end; let it
            worker = std::make_unique<Worker> (*this);
            worker->startThread (juce::Thread::Priority::low);
        }
        else if (worker != nullptr)
        {
            worker->notify();
        }

        notifyListeners();
        return job;
    }

    void InferenceService::cancelAll()
    {
        for (auto* j : getJobs())
            j->cancel();
        if (worker != nullptr)
            worker->notify();
    }

    void InferenceService::projectChanged()
    {
        for (auto* j : getJobs())
            if (j->cancelsWithProject())
                j->cancel();
    }

    juce::ReferenceCountedArray<Job> InferenceService::getJobs() const
    {
        std::scoped_lock sl (lock);
        juce::ReferenceCountedArray<Job> all;
        if (running != nullptr)
            all.add (running);
        all.addArray (queue);
        return all;
    }

    Job::Ptr InferenceService::getRunningJob() const
    {
        std::scoped_lock sl (lock);
        return running;
    }

    bool InferenceService::isWorkerRunning() const
    {
        return worker != nullptr && worker->isThreadRunning();
    }

    bool InferenceService::waitUntilIdle (int timeoutMs) const
    {
        const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
        for (;;)
        {
            {
                std::scoped_lock sl (lock);
                if (queue.isEmpty() && running == nullptr)
                    return true;
            }
            if (juce::Time::getMillisecondCounter() >= end)
                return false;
            juce::Thread::sleep (5);
        }
    }

    void InferenceService::execute (Job& job)
    {
        juce::String error;
        Job::State outcome = Job::State::cancelled;

        if (! job.progress.shouldCancel())
        {
            job.state.store (Job::State::running);
            notifyListeners();

            auto result = juce::Result::ok();
            try
            {
                result = job.run (job.progress);
            }
            catch (const std::exception& e)
            {
                result = juce::Result::fail (e.what());
            }
            catch (...)
            {
                result = juce::Result::fail ("Unknown error");
            }

            if (job.progress.shouldCancel())
                outcome = Job::State::cancelled;
            else if (result.wasOk())
                outcome = Job::State::succeeded;
            else
            {
                outcome = Job::State::failed;
                error = result.getErrorMessage();
                juce::Logger::writeToLog ("Local AI: " + job.getName() + " failed: " + error);
            }
        }

        job.state.store (outcome);

        Job::Ptr keep (&job);
        juce::MessageManager::callAsync ([ref = self, keep, outcome, error]
        {
            if (auto* s = ref.get())
            {
                keep->finished (outcome, error);
                s->notifyListeners();
            }
        });
    }
}
