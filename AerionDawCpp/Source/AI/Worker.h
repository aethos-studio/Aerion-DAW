#pragma once
#include <JuceHeader.h>

#include <functional>

namespace Aerion::AI
{
    /** Helps a Local AI job with a second thread: runs `work` at low priority, so
        it never takes CPU from the audio or the UI, and waits for it when destroyed.
        `work` must not throw. If no thread can be started, it runs in the
        destructor instead. */
    class Worker final : private juce::Thread
    {
    public:
        explicit Worker (std::function<void()> w) : juce::Thread ("Aerion Local AI helper"), work (std::move (w))
        {
            started = startThread (Priority::low);
        }

        ~Worker() override   { wait(); }

        /** Returns when the work is done. */
        void wait()
        {
            if (! started)
            {
                started = true;
                work();
            }
            waitForThreadToExit (-1);
        }

    private:
        void run() override   { work(); }

        std::function<void()> work;
        bool started = false;
    };
}
