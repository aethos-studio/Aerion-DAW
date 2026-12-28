#pragma once
#include <JuceHeader.h>

namespace Aerion
{
    /** Every undo step in Aerion begins here, so that a macro can make one step
        of everything it does. Message thread. */
    struct UndoStep
    {
        static void begin (juce::UndoManager& um, const juce::String& name = {})
        {
            if (held() == 0) um.beginNewTransaction (name);
        }

        /** While one exists, nothing begins a step of its own. */
        struct Hold
        {
            Hold()  { ++held(); }
            ~Hold() { --held(); }
            JUCE_DECLARE_NON_COPYABLE (Hold)
        };

    private:
        static int& held()   { static int count = 0; return count; }
    };
}
