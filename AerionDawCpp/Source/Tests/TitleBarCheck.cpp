#include <JuceHeader.h>
#include "../UI/WindowFrame.h"
#include "../UI/ThemeTokens.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dwmapi.h>

namespace
{
    void pump (int milliseconds)
    {
        const auto end = GetTickCount64() + (ULONGLONG) milliseconds;
        while (GetTickCount64() < end)
        {
            MSG msg;
            while (PeekMessageW (&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage (&msg);
                DispatchMessageW (&msg);
            }
            Sleep (2);
        }
    }

    // The colour in the middle of the window's title bar, as Windows draws it.
    COLORREF titleBarColour (HWND hwnd)
    {
        RECT r {};
        GetWindowRect (hwnd, &r);
        auto* screen = GetDC (nullptr);
        auto* dc     = CreateCompatibleDC (screen);
        auto* bitmap = CreateCompatibleBitmap (screen, r.right - r.left, r.bottom - r.top);
        auto* old    = SelectObject (dc, bitmap);
        PrintWindow (hwnd, dc, 2 /* PW_RENDERFULLCONTENT */);
        const auto colour = GetPixel (dc, (r.right - r.left) * 2 / 3, 14);
        SelectObject (dc, old);
        DeleteObject (bitmap);
        DeleteDC (dc);
        ReleaseDC (nullptr, screen);
        return colour;
    }
}

/** Opens windows as a plugin would, with a normal and a small title bar, and
    checks that Windows draws the bars in Aerion's colour. Returns the failures. */
int runTitleBarCheck()
{
    Aerion::WindowFrame::startColouringSystemTitleBars (Theme::bgPanel, Theme::textMain, Theme::border);
    const auto expected = RGB (Theme::bgPanel.getRed(), Theme::bgPanel.getGreen(), Theme::bgPanel.getBlue());
    int failures = 0;

    for (const bool tool : { false, true })
    {
        auto* hwnd = CreateWindowExW (tool ? WS_EX_TOOLWINDOW : 0, L"Static", L"Plugin window", WS_POPUP | WS_CAPTION | WS_SYSMENU,
                                      200, 200, 420, 160, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        const COLORREF systemDefault = 0xffffffff;
        const bool supported = SUCCEEDED (DwmSetWindowAttribute (hwnd, 35, &systemDefault, sizeof (systemDefault)));
        ShowWindow (hwnd, SW_SHOWNOACTIVATE);
        pump (500);
        const auto colour = titleBarColour (hwnd);
        DestroyWindow (hwnd);

        const bool ok = ! supported || colour == expected;
        std::cout << "  " << juce::String (tool ? "plugin tool window title bar" : "plugin window title bar").paddedRight (' ', 40)
                  << (! supported ? "skipped (needs Windows 11)" : ok ? "ok" : "FAILED")
                  << " (" << juce::String::toHexString ((int) colour) << ")" << std::endl;
        failures += ok ? 0 : 1;
    }
    Aerion::WindowFrame::stopColouringSystemTitleBars();
    return failures;
}
#else
int runTitleBarCheck()   { return 0; }
#endif
