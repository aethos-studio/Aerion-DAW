#pragma once
#include <JuceHeader.h>

namespace Aerion
{
    /** Declared between members, it logs how long the ones before it took to
        build, if that was long enough to notice. */
    struct StartupMark
    {
        explicit StartupMark (const char* whatWasBuilt)
        {
            const double now = juce::Time::getMillisecondCounterHiRes();
            if (last() > 0 && now - last() >= 20.0)
                juce::Logger::writeToLog ("Startup: " + juce::String (whatWasBuilt) + " took " + juce::String (now - last(), 1) + " ms");
            last() = now;
        }
        static double& last()   { static double t = 0; return t; }
    };
}
