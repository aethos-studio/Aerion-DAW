#ifdef __linux__   // before JUCE, which has classes of the same names
 #include <X11/Xlib.h>
 #include <X11/XKBlib.h>
 #include <X11/keysym.h>
 #undef KeyPress
 #undef None
 #undef Bool
 #undef Status
 #undef True
 #undef False
 #undef Success
 #undef Always
 #undef Complex
 #undef Convex
 #undef Unsorted
#endif
#include "GlobalKeys.h"
#include <set>
#include <vector>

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

    void install (std::function<bool (const juce::KeyPress&, bool)> h, std::function<bool (const juce::KeyPress&)>)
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
   #elif JUCE_LINUX
    namespace
    {
        constexpr int keyPressEvent = 2;           // X11's KeyPress
        constexpr unsigned long noWindow = 0;      // and None

        /** The functions of libX11 used here. JUCE loads the library while
            running too, so Aerion does not need it to be there to start. */
        struct X11
        {
            juce::DynamicLibrary library;
            bool ok = library.open ("libX11.so.6");

           #define AERION_X11(name) decltype (&::name) name = reinterpret_cast<decltype (&::name)> (find (#name));
            AERION_X11 (XOpenDisplay)       AERION_X11 (XCloseDisplay)     AERION_X11 (XConnectionNumber)
            AERION_X11 (XPending)           AERION_X11 (XNextEvent)        AERION_X11 (XSelectInput)
            AERION_X11 (XQueryTree)         AERION_X11 (XFree)             AERION_X11 (XGetInputFocus)
            AERION_X11 (XGetWindowAttributes)                              AERION_X11 (XGrabKey)
            AERION_X11 (XUngrabKey)         AERION_X11 (XFlush)            AERION_X11 (XDefaultRootWindow)
            AERION_X11 (XInternAtom)        AERION_X11 (XDisplayKeycodes)  AERION_X11 (XkbKeycodeToKeysym)
            AERION_X11 (XkbSetDetectableAutoRepeat)                        AERION_X11 (XRefreshKeyboardMapping)
           #undef AERION_X11

        private:
            void* find (const char* name)
            {
                auto* f = ok ? library.getFunction (name) : nullptr;
                ok = ok && f != nullptr;
                return f;
            }
        };

        /** Watches, on a connection of its own, which window has the focus.
            While it is a plugin's, inside one of Aerion's windows, the bound
            global keys are grabbed there: X then sends them here instead. */
        class Grabber final : private juce::FocusChangeListener
        {
        public:
            Grabber (std::function<bool (const juce::KeyPress&, bool)> h, std::function<bool (const juce::KeyPress&)> b)
                : handler (std::move (h)), isBound (std::move (b))
            {
                if (x.ok)
                    display = x.XOpenDisplay (nullptr);
                if (display == nullptr)
                    return;

                x.XkbSetDetectableAutoRepeat (display, 1, nullptr);   // a held key: presses only
                activeWindow = x.XInternAtom (display, "_NET_ACTIVE_WINDOW", 0);
                x.XSelectInput (display, x.XDefaultRootWindow (display), PropertyChangeMask);
                juce::Desktop::getInstance().addFocusChangeListener (this);
                juce::LinuxEventLoop::registerFdCallback (x.XConnectionNumber (display), [this] (int) { readEvents(); });
                changed = true;
                readEvents();
            }

            ~Grabber() override
            {
                if (display == nullptr)
                    return;
                juce::Desktop::getInstance().removeFocusChangeListener (this);
                juce::LinuxEventLoop::unregisterFdCallback (x.XConnectionNumber (display));
                x.XCloseDisplay (display);   // its grabs go with it
            }

        private:
            void globalFocusChanged (juce::Component*) override   { changed = true; readEvents(); }

            void readEvents()
            {
                // Asking X something can bring in more events, which the
                // connection then no longer announces.
                while (changed || x.XPending (display) > 0)
                {
                    while (x.XPending (display) > 0)
                    {
                        XEvent e;
                        x.XNextEvent (display, &e);
                        handle (e);
                    }
                    if (std::exchange (changed, false))
                        update();
                }
            }

            void handle (XEvent& e)
            {
                switch (e.type)
                {
                    case keyPressEvent:
                    {
                        const bool repeat = ! held.insert (e.xkey.keycode).second;
                        const auto key = toKeyPress (e.xkey.keycode, e.xkey.state);
                        // Later: the key may close the window, or Aerion.
                        if (key.isValid())
                            juce::MessageManager::callAsync ([h = handler, key, repeat] { h (key, repeat); });
                        break;
                    }
                    case KeyRelease:       held.erase (e.xkey.keycode); break;
                    case PropertyNotify:   changed = changed || e.xproperty.atom == activeWindow; break;
                    case MappingNotify:
                        x.XRefreshKeyboardMapping (&e.xmapping);
                        release();
                        changed = true;
                        break;
                    case FocusIn: case FocusOut: case CreateNotify: case ReparentNotify:
                        changed = true;
                        break;
                    default: break;
                }
            }

            void update()
            {
                // Focus changes are told to the windows passed on the way, so
                // Aerion's windows and what is directly in them are enough.
                std::set<::Window> peers, now;
                for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i)
                    if (auto* peer = juce::ComponentPeer::getPeer (i))
                        peers.insert ((::Window) peer->getNativeHandle());
                for (auto peer : peers)
                {
                    now.insert (peer);
                    if (! watched.contains (peer))
                        x.XSelectInput (display, peer, FocusChangeMask | SubstructureNotifyMask);
                    ::Window parent = noWindow;
                    for (auto child : childrenOf (peer, parent))
                    {
                        now.insert (child);
                        if (! watched.contains (child))
                            x.XSelectInput (display, child, FocusChangeMask);
                    }
                }
                watched = std::move (now);
                if (! peers.contains (grabbed))
                    grabbed = noWindow;   // closed, and its grabs with it

                const auto wanted = windowAroundFocusedPlugin (peers);
                if (wanted != grabbed)
                {
                    release();
                    if (wanted != noWindow)
                        grab (wanted);
                }
                x.XFlush (display);
            }

            std::vector<::Window> childrenOf (::Window w, ::Window& parent)
            {
                ::Window root = noWindow, *list = nullptr;
                unsigned int n = 0;
                std::vector<::Window> out;
                parent = noWindow;
                if (x.XQueryTree (display, w, &root, &parent, &list, &n) != 0 && list != nullptr)
                {
                    out.assign (list, list + n);
                    x.XFree (list);
                }
                return out;
            }

            /** Aerion's window with a plugin's window in it that has the focus, or none. */
            ::Window windowAroundFocusedPlugin (const std::set<::Window>& peers)
            {
                ::Window focus = noWindow;
                int revert = 0;
                x.XGetInputFocus (display, &focus, &revert);
                if (focus == noWindow || focus == (::Window) PointerRoot || peers.contains (focus))
                    return noWindow;

                auto w = focus;
                for (int depth = 0; depth < 32; ++depth)
                {
                    ::Window parent = noWindow;
                    childrenOf (w, parent);
                    if (parent == noWindow)
                        return noWindow;
                    if (peers.contains (parent))
                    {
                        // JUCE's own stand-in for its keyboard focus is an
                        // invisible child of the window.
                        XWindowAttributes a {};
                        const bool juceOwn = w == focus && (x.XGetWindowAttributes (display, w, &a) == 0 || a.c_class == InputOnly);
                        return juceOwn ? noWindow : parent;
                    }
                    w = parent;
                }
                return noWindow;
            }

            void grab (::Window w)
            {
                int first = 8, last = 255;
                x.XDisplayKeycodes (display, &first, &last);
                for (int code = first; code <= last; ++code)
                    for (unsigned int mods : { 0u, (unsigned) ShiftMask, (unsigned) ControlMask, (unsigned) Mod1Mask, (unsigned) (ControlMask | ShiftMask),
                                               (unsigned) (Mod1Mask | ShiftMask), (unsigned) (ControlMask | Mod1Mask), (unsigned) (ControlMask | Mod1Mask | ShiftMask) })
                        if (const auto key = toKeyPress ((unsigned) code, mods); isGlobalKey (key) && isBound (key))
                            for (unsigned int locks : { 0u, (unsigned) LockMask, (unsigned) Mod2Mask, (unsigned) (LockMask | Mod2Mask) })   // Caps Lock, Num Lock
                                x.XGrabKey (display, code, mods | locks, w, 0, GrabModeAsync, GrabModeAsync);
                grabbed = w;
            }

            void release()
            {
                if (grabbed != noWindow)
                    x.XUngrabKey (display, AnyKey, AnyModifier, grabbed);
                grabbed = noWindow;
                held.clear();
            }

            /** The key as JUCE names it on Linux (juce_XWindowSystem_linux.cpp).
                The number pad stays with the plugin. */
            juce::KeyPress toKeyPress (unsigned int keycode, unsigned int state)
            {
                constexpr int extendedKeyModifier = 0x10000000;
                const auto sym = x.XkbKeycodeToKeysym (display, (::KeyCode) keycode, 0, (state & ShiftMask) != 0 ? 1 : 0);

                int code = 0;
                if (sym >= 0x20 && sym <= 0xff)
                    code = (int) sym;
                else if (sym == XK_Tab || sym == XK_ISO_Left_Tab)
                    code = XK_Tab & 0xff;
                else if (sym == XK_Return || sym == XK_Escape || sym == XK_BackSpace)
                    code = (int) (sym & 0xff);
                else if ((sym >= XK_Home && sym <= XK_End) || sym == XK_Insert || sym == XK_Delete || (sym >= XK_F1 && sym <= XK_F35))
                    code = (int) (sym & 0xff) | extendedKeyModifier;
                if (code == 0)
                    return {};

                int mods = 0;
                if ((state & ShiftMask) != 0)   mods |= juce::ModifierKeys::shiftModifier;
                if ((state & ControlMask) != 0) mods |= juce::ModifierKeys::ctrlModifier;
                if ((state & Mod1Mask) != 0)    mods |= juce::ModifierKeys::altModifier;
                return juce::KeyPress (code, juce::ModifierKeys (mods), 0);
            }

            X11 x;
            ::Display* display = nullptr;
            std::function<bool (const juce::KeyPress&, bool)> handler;
            std::function<bool (const juce::KeyPress&)> isBound;
            std::set<::Window> watched;
            std::set<unsigned int> held;
            ::Window grabbed = noWindow;
            ::Atom activeWindow = 0;
            bool changed = false;
        };

        std::unique_ptr<Grabber> grabber;
    }

    void install (std::function<bool (const juce::KeyPress&, bool)> h, std::function<bool (const juce::KeyPress&)> isBound)
    {
        grabber = std::make_unique<Grabber> (std::move (h), std::move (isBound));
    }

    void remove()   { grabber = nullptr; }
   #else
    void install (std::function<bool (const juce::KeyPress&, bool)>, std::function<bool (const juce::KeyPress&)>) {}
    void remove() {}
   #endif
}
