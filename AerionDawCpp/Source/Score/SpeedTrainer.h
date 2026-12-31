#pragma once
#include <JuceHeader.h>

namespace Aerion::Score
{
    /** Plays a passage again and again, a little faster each time. Speeds are in per cent. */
    class SpeedTrainer
    {
    public:
        struct Plan
        {
            int from = 60, to = 100, step = 5, every = 1;   // faster after this many times

            Plan limited() const
            {
                return { juce::jlimit (25, 150, from), juce::jlimit (25, 150, to), juce::jlimit (1, 50, std::abs (step)), juce::jlimit (1, 32, every) };
            }
        };

        void start (Plan p)               { plan = p.limited(); speed = plan.from; passes = 0; running = true; last = -1.0; }
        void stop()                       { running = false; }
        bool isRunning() const            { return running; }
        int getSpeed() const              { return speed; }
        const Plan& getPlan() const       { return plan; }
        bool isAtGoal() const             { return speed == plan.to; }
        /** How often it still plays at this speed, the time that is playing included. */
        int timesLeft() const             { return plan.every - passes; }

        /** Call often with the playhead while it plays. True when the speed changed. */
        bool update (double seconds, double loopStart, double loopEnd)
        {
            if (! running || loopEnd <= loopStart) return false;
            const double length = loopEnd - loopStart, before = last;
            last = seconds;
            // Round the loop: from near its end to near its start. Any other jump back is the user's.
            const bool wrapped = before >= loopEnd - length * 0.35 && before <= loopEnd + 0.05 && seconds >= loopStart - 0.05 && seconds < loopStart + length * 0.35;
            return wrapped && passed();
        }

        /** The passage was played once more. */
        bool passed()
        {
            if (! running || isAtGoal() || ++passes < plan.every) return false;
            passes = 0;
            speed = speed < plan.to ? juce::jmin (plan.to, speed + plan.step) : juce::jmax (plan.to, speed - plan.step);
            return true;
        }

    private:
        Plan plan;
        int speed = 100, passes = 0;
        bool running = false;
        double last = -1.0;
    };
}
