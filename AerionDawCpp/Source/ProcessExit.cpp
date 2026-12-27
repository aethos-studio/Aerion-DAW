#include "ProcessExit.h"
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

#if defined (_WIN32)
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#else
 #include <unistd.h>
#endif

void ProcessExit::endNow (int exitCode)
{
    std::fflush (nullptr);

   #if defined (_WIN32)
    // ExitProcess, exit, _exit and _Exit all make the last call to every DLL.
    TerminateProcess (GetCurrentProcess(), (UINT) exitCode);
    for (;;)
        Sleep (INFINITE);   // not reached
   #else
    _exit (exitCode);
   #endif
}

void ProcessExit::endAfter (int milliseconds, std::function<void()> beforeEnding)
{
    static std::atomic<bool> started { false };
    if (started.exchange (true))
        return;

    std::thread ([milliseconds, last = std::move (beforeEnding)]
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (milliseconds));
        if (last)
            last();
        endNow (0);
    }).detach();
}
