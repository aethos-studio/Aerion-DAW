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
