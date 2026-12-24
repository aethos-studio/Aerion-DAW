#include "GlobalKeys.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #include <windows.h>
#endif

namespace Aerion::GlobalKeys
{
    bool isGlobalKey (const juce::KeyPress& key)
    {
        if (! key.isValid())
            return false;
        const auto mods = key.getModifiers();
        const int code = key.getKeyCode();

        if (mods.isCommandDown() || mods.isCtrlDown() || mods.isAltDown())
        {
            const bool clipboard = ! mods.isAltDown() && ! mods.isShiftDown()
                                   && (code == 'C' || code == 'V' || code == 'X' || code == 'A'
                                       || code == 'c' || code == 'v' || code == 'x' || code == 'a');
            return ! clipboard;
        }

        if (code == juce::KeyPress::spaceKey || code == juce::KeyPress::homeKey || code == juce::KeyPress::endKey
            || code == juce::KeyPress::pageUpKey || code == juce::KeyPress::pageDownKey)
            return true;

        for (int f : { juce::KeyPress::F1Key, juce::KeyPress::F2Key, juce::KeyPress::F3Key, juce::KeyPress::F4Key,
                       juce::KeyPress::F5Key, juce::KeyPress::F6Key, juce::KeyPress::F7Key, juce::KeyPress::F8Key,
                       juce::KeyPress::F9Key, juce::KeyPress::F10Key, juce::KeyPress::F11Key, juce::KeyPress::F12Key })
            if (code == f)
                return true;
        return false;
    }

   #if JUCE_WINDOWS
    namespace
    {
        HHOOK hook = nullptr;
        // JUCE's flag for the extended keys on Windows (juce_Windowing_windows.cpp).
        constexpr int extendedKeyModifier = 0x10000;
        std::function<bool (const juce::KeyPress&, bool)> handler;

        bool isJuceWindow (HWND h)
        {
            for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i)
                if (auto* peer = juce::ComponentPeer::getPeer (i); peer != nullptr && (HWND) peer->getNativeHandle() == h)
                    return true;
            return false;
        }

        /** The key as JUCE names it: on Windows JUCE marks the keys of the
            extended block (Home, arrows, F-keys, the number pad) with its
            extended-key flag, and uses the virtual key code for the rest. */
        juce::KeyPress toKeyPress (WPARAM vk)
        {
            int code = (int) vk;
            switch (vk)
            {
                case VK_PRIOR: case VK_NEXT: case VK_END: case VK_HOME: case VK_LEFT: case VK_UP: case VK_RIGHT:
                case VK_DOWN: case VK_INSERT: case VK_DELETE:
                case VK_NUMPAD0: case VK_NUMPAD1: case VK_NUMPAD2: case VK_NUMPAD3: case VK_NUMPAD4:
                case VK_NUMPAD5: case VK_NUMPAD6: case VK_NUMPAD7: case VK_NUMPAD8: case VK_NUMPAD9:
                case VK_MULTIPLY: case VK_ADD: case VK_SEPARATOR: case VK_SUBTRACT: case VK_DECIMAL: case VK_DIVIDE:
                    code |= extendedKeyModifier;
                    break;
                default:
                    if (vk >= VK_F1 && vk <= VK_F24)
                        code |= extendedKeyModifier;
                    break;
            }

            int mods = 0;
            if (GetKeyState (VK_SHIFT)   & 0x8000) mods |= juce::ModifierKeys::shiftModifier;
            if (GetKeyState (VK_CONTROL) & 0x8000) mods |= juce::ModifierKeys::ctrlModifier;
            if (GetKeyState (VK_MENU)    & 0x8000) mods |= juce::ModifierKeys::altModifier;
            return juce::KeyPress (code, juce::ModifierKeys (mods), 0);
        }

        LRESULT CALLBACK onMessage (int code, WPARAM removing, LPARAM lParam)
        {
            if (code == HC_ACTION && removing == PM_REMOVE && handler)
            {
                auto* msg = reinterpret_cast<MSG*> (lParam);
                if ((msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) && msg->hwnd != nullptr
                    && msg->wParam != VK_SHIFT && msg->wParam != VK_CONTROL && msg->wParam != VK_MENU
                    && ! isJuceWindow (msg->hwnd)                                  // Aerion's own: JUCE handles it
                    && isJuceWindow (GetAncestor (msg->hwnd, GA_ROOT)))            // inside one of Aerion's windows
                {
                    const auto key = toKeyPress (msg->wParam);
                    const bool repeat = (msg->lParam & (1 << 30)) != 0;
                    if (isGlobalKey (key) && handler (key, repeat))
                        msg->message = WM_NULL;   // the plugin never sees it, and no character follows
                }
            }
            return CallNextHookEx (hook, code, removing, lParam);
        }
    }

    void install (std::function<bool (const juce::KeyPress&, bool)> h)
    {
        handler = std::move (h);
        if (hook == nullptr)
            hook = SetWindowsHookExW (WH_GETMESSAGE, onMessage, nullptr, GetCurrentThreadId());
    }

    void remove()
    {
        if (hook != nullptr)
            UnhookWindowsHookEx (hook);
        hook = nullptr;
        handler = nullptr;
    }
   #else
    void install (std::function<bool (const juce::KeyPress&, bool)>) {}
    void remove() {}
   #endif
}
