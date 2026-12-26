#pragma once
#include <functional>

/** Runs the message loop until `done` or for `timeoutMs`, as often as wanted.
    JUCE's own can be stopped only once: after stopDispatchLoop() it drops every
    message, so nothing that waits for one would happen any more. */
bool pumpMessagesUntil (const std::function<bool()>& done, int timeoutMs);
inline void pumpMessages (int ms)   { pumpMessagesUntil ([] { return false; }, ms); }
