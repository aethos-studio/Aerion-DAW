#pragma once
#include <functional>

/** Ending the process so that nothing a plugin left behind can keep it alive.

    A normal exit gives every loaded DLL a last call after Windows has already
    ended all other threads. A library that waits for one of its threads there
    waits forever: ni-platform.dll, which Ozone 12 Elements loads, does. Such a
    process shows no window, cannot be ended even from Task Manager, and keeps
    Aerion's program file locked, so an update cannot install. */
namespace ProcessExit
{
    /** Ends the process at once: no static destructors, no atexit functions and
        no last call to DLLs. Everything that must be saved has to be saved. */
    [[noreturn]] void endNow (int exitCode);

    /** Ends the process after `milliseconds` if it has not ended by then, for a
        plugin that hangs while it is being closed. `beforeEnding` runs first, on
        a background thread. Only the first call counts. */
    void endAfter (int milliseconds, std::function<void()> beforeEnding = {});
}
