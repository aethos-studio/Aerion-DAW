#if defined (__APPLE__)
 #include <CoreFoundation/CoreFoundation.h>
#endif
#include "MessagePump.h"
#include <juce_events/juce_events.h>

#if ! JUCE_MAC
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
#endif

bool pumpMessagesUntil (const std::function<bool()>& done, int timeoutMs)
{
    const auto start = juce::Time::getMillisecondCounter();
    while (! done())
    {
        if (juce::Time::getMillisecondCounter() - start >= (juce::uint32) timeoutMs)
            return false;
       #if JUCE_MAC
        CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
       #else
        if (! juce::detail::dispatchNextMessageOnSystemQueue (true))
            juce::Thread::sleep (1);
       #endif
    }
    return true;
}
