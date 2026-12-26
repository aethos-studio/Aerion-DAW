#include "WindowFrame.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
 #include <dwmapi.h>
 #pragma comment (lib, "dwmapi.lib")
#endif

namespace Aerion::WindowFrame
{
   #if JUCE_WINDOWS
    namespace
    {
        HWINEVENTHOOK titleBarHook = nullptr;
        COLORREF titleBarBackground = 0, titleBarText = 0, titleBarBorder = 0;

        COLORREF toColorRef (juce::Colour c)   { return RGB (c.getRed(), c.getGreen(), c.getBlue()); }

        // True for a JUCE window that draws its own title bar.
        bool drawsItsOwnTitleBar (HWND hwnd)
        {
            for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i)
                if (auto* peer = juce::ComponentPeer::getPeer (i))
                    if ((HWND) peer->getNativeHandle() == hwnd)
                        return (peer->getStyleFlags() & juce::ComponentPeer::windowHasTitleBar) == 0;
            return false;
        }

        // Runs on the message thread, for windows shown by any thread.
        void CALLBACK onWindowShown (HWINEVENTHOOK, DWORD, HWND hwnd, LONG object, LONG, DWORD, DWORD)
        {
            if (object != OBJID_WINDOW || hwnd == nullptr || GetAncestor (hwnd, GA_ROOT) != hwnd
                || (GetWindowLongW (hwnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION
                || drawsItsOwnTitleBar (hwnd))
                return;

            // 20: DWMWA_USE_IMMERSIVE_DARK_MODE (Windows 10 2004). 34, 35 and 36:
            // the border, caption and text colours (Windows 11). Where one
            // doesn't exist, the call fails and nothing changes.
            const BOOL dark = TRUE;
            DwmSetWindowAttribute (hwnd, 20, &dark, sizeof (dark));
            DwmSetWindowAttribute (hwnd, 34, &titleBarBorder, sizeof (titleBarBorder));
            DwmSetWindowAttribute (hwnd, 35, &titleBarBackground, sizeof (titleBarBackground));
            DwmSetWindowAttribute (hwnd, 36, &titleBarText, sizeof (titleBarText));
        }
    }
   #endif

    void startColouringSystemTitleBars (juce::Colour background, juce::Colour text, juce::Colour border)
    {
       #if JUCE_WINDOWS
        titleBarBackground = toColorRef (background);
        titleBarText       = toColorRef (text);
        titleBarBorder     = toColorRef (border);
        if (titleBarHook == nullptr)
            titleBarHook = SetWinEventHook (EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, onWindowShown,
                                            GetCurrentProcessId(), 0, WINEVENT_OUTOFCONTEXT);
       #else
        juce::ignoreUnused (background, text, border);
       #endif
    }

    void stopColouringSystemTitleBars()
    {
       #if JUCE_WINDOWS
        if (titleBarHook != nullptr)
            UnhookWinEvent (titleBarHook);
        titleBarHook = nullptr;
       #endif
    }

    void setSystemBorder (juce::Component& window, bool show, juce::Colour colour)
    {
       #if JUCE_WINDOWS
        auto* peer = window.getPeer();
        if (peer == nullptr)
            return;
        auto hwnd = (HWND) peer->getNativeHandle();
        if (hwnd == nullptr)
            return;

        // DWMWA_BORDER_COLOR (34) exists from Windows 11; on Windows 10 the
        // call fails and nothing changes. 0xFFFFFFFE is DWMWA_COLOR_NONE.
        constexpr DWORD borderColour = 34;
        const COLORREF value = show ? RGB (colour.getRed(), colour.getGreen(), colour.getBlue())
                                    : (COLORREF) 0xFFFFFFFE;
        DwmSetWindowAttribute (hwnd, borderColour, &value, sizeof (value));
       #else
        juce::ignoreUnused (window, show, colour);
       #endif
    }
}
