#pragma once
#include <JuceHeader.h>

namespace Aerion
{
/** How many threads work out the sound, the audio callback's own included.

    On Linux they run at realtime priority, above everything on the desktop, so
    they must never fill the processor: a render whose own thread is an ordinary
    one stood still for up to a second. Half of it, and at most 8, is also the
    fastest (AerionBench --audio): with one on every hardware thread the worst
    blocks took three times as long. */
inline int numAudioThreads (int cpus = juce::SystemStats::getNumCpus())
{
   #if JUCE_LINUX
    return juce::jlimit (1, 8, cpus / 2);
   #else
    return juce::jmax (1, cpus);
   #endif
}
}
