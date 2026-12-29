#include "PluginWindowUse.h"
#include "../AudioEngine.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
#endif

namespace te = tracktion;

namespace Aerion::Assistant::PluginWindow
{
    namespace
    {
        constexpr int kMostActions = 16, kLargest = 1400;   // pixels of a picture's longer side

        struct KeyName { const char* name; int code; };
        constexpr KeyName kKeys[] = { { "enter", 0x0D }, { "escape", 0x1B }, { "tab", 0x09 }, { "backspace", 0x08 }, { "delete", 0x2E }, { "up", 0x26 }, { "down", 0x28 },
                                      { "left", 0x25 }, { "right", 0x27 }, { "home", 0x24 }, { "end", 0x23 }, { "page_up", 0x21 }, { "page_down", 0x22 }, { "select_all", -1 } };
        int keyCode (const juce::String& name)   { for (auto& k : kKeys) if (name == k.name) return k.code; return 0; }
    }

    juce::StringArray& allowed()   { static juce::StringArray names; return names; }

    std::vector<Action> readActions (const juce::var& list, juce::String& problem)
    {
        using K = Action::Kind;
        std::vector<Action> out;
        problem.clear();
        if (! list.isArray() || list.size() == 0)   { problem = "actions must be a list with at least one action."; return {}; }
        if (list.size() > kMostActions)              { problem = "At most " + juce::String (kMostActions) + " actions at once. Look at the picture in between."; return {}; }
        for (int i = 0; i < list.size(); ++i)
        {
            const auto& v = list[i];
            const auto what = v["do"].toString();
            const auto where = "Action " + juce::String (i + 1) + ": ";
            auto number = [&v] (const char* name, double& to)
            {
                const auto n = v[name];
                if (! (n.isInt() || n.isInt64() || n.isDouble()) || ! std::isfinite ((double) n) || std::abs ((double) n) > 100000) return false;
                to = n; return true;
            };
            Action a;
            double x = 0, y = 0;
            if (what == "click")               a.kind = K::click;
            else if (what == "double_click")   a.kind = K::doubleClick;
            else if (what == "right_click")    a.kind = K::rightClick;
            else if (what == "drag")           a.kind = K::drag;
            else if (what == "scroll")         a.kind = K::scroll;
            else if (what == "type")           a.kind = K::type;
            else if (what == "key")            a.kind = K::key;
            else if (what == "wait")           a.kind = K::wait;
            else { problem = where + "there is no \"" + what + "\"."; return {}; }

            if (a.kind != K::type && a.kind != K::key && a.kind != K::wait)
            {
                if (! number ("x", x) || ! number ("y", y)) { problem = where + "give x and y."; return {}; }
                a.at = { juce::roundToInt (x), juce::roundToInt (y) };
            }
            if (a.kind == K::drag)
            {
                if (! number ("to_x", x) || ! number ("to_y", y)) { problem = where + "give to_x and to_y."; return {}; }
                a.to = { juce::roundToInt (x), juce::roundToInt (y) };
            }
            if (a.kind == K::scroll && (! number ("amount", a.amount) || a.amount == 0 || std::abs (a.amount) > 30)) { problem = where + "amount must be from -30 to 30, and not 0."; return {}; }
            if (a.kind == K::wait && (! number ("amount", a.amount) || a.amount < 0 || a.amount > 10000)) { problem = where + "amount must be from 0 to 10000 milliseconds."; return {}; }
            if (a.kind == K::type || a.kind == K::key) a.text = v["text"].toString();
            if (a.kind == K::type)
            {
                bool plain = a.text.isNotEmpty() && a.text.length() <= 200;
                for (auto c = a.text.getCharPointer(); ! c.isEmpty(); ++c) plain = plain && *c >= 32 && *c != 127;
                if (! plain) { problem = where + "text must be one line of at most 200 characters."; return {}; }
            }
            if (a.kind == K::key && keyCode (a.text) == 0) { problem = where + "there is no key \"" + a.text + "\" here."; return {}; }
            out.push_back (a);
        }
        return out;
    }

   #if ! JUCE_WINDOWS
    bool isSupported()   { return false; }
    void use (AudioEngineManager&, te::Plugin&, std::vector<Action>, const Confirm&, Reply done)
    {
        done ({ "Refract cannot use plugin windows on this system yet. The user has to do this part.", true });
    }
   #else
    bool isSupported()   { return true; }

    namespace
    {
        using Rect = juce::Rectangle<int>;
        Rect toRect (const RECT& r)   { return Rect::leftTopRightBottom (r.left, r.top, r.right, r.bottom); }
        Rect screenRect (HWND h)      { RECT r {}; GetWindowRect (h, &r); return toRect (r); }

        /** What a picture showed, to find its pixels on the screen again. */
        struct View { HWND window = nullptr; Rect windowRect, shown; double scale = 1; };
        std::map<juce::String, View>& views()   { static std::map<juce::String, View> v; return v; }

        HWND windowOf (te::Plugin& p, Rect* content = nullptr)
        {
            auto* w = dynamic_cast<juce::ResizableWindow*> (p.windowState != nullptr ? p.windowState->pluginWindow.get() : nullptr);
            auto* peer = w != nullptr && w->isShowing() ? w->getPeer() : nullptr;
            auto* inside = w != nullptr ? w->getContentComponent() : nullptr;
            if (peer == nullptr || inside == nullptr || w->getWidth() <= 0) return nullptr;
            const auto h = (HWND) peer->getNativeHandle();
            if (content != nullptr)
            {
                // The plugin's own part, without the title bar and its close button.
                RECT c {}; GetClientRect (h, &c); POINT o {}; ClientToScreen (h, &o);
                const double sx = (double) c.right / w->getWidth(), sy = (double) c.bottom / w->getHeight();
                const auto b = w->getLocalArea (inside, inside->getLocalBounds());
                *content = Rect::leftTopRightBottom (o.x + juce::roundToInt (b.getX() * sx), o.y + juce::roundToInt (b.getY() * sy), o.x + juce::roundToInt (b.getRight() * sx), o.y + juce::roundToInt (b.getBottom() * sy))
                               .getIntersection (Rect (o.x, o.y, c.right, c.bottom));
            }
            return h;
        }

        /** Menus and panels the plugin has put over or beside its window, the front one
            first, and whether a dialog of the system is among them. */
        struct Others { std::vector<HWND> popups; juce::String dialog; bool hasDialog = false; };
        Others othersOf (HWND window)
        {
            struct Search { HWND window; std::set<HWND> aerions; Others found; } s { window, {}, {} };
            for (int i = 0; i < juce::ComponentPeer::getNumPeers(); ++i) s.aerions.insert ((HWND) juce::ComponentPeer::getPeer (i)->getNativeHandle());
            EnumWindows ([] (HWND h, LPARAM p) -> BOOL
            {
                auto& search = *reinterpret_cast<Search*> (p);
                DWORD process = 0; GetWindowThreadProcessId (h, &process);
                if (process != GetCurrentProcessId() || ! IsWindowVisible (h) || IsIconic (h) || search.aerions.count (h) != 0) return TRUE;
                const auto r = screenRect (h);
                if (r.getWidth() < 12 || r.getHeight() < 12) return TRUE;
                // One that belongs to another window of Aerion is none of ours.
                if (const auto owner = GetWindow (h, GW_OWNER); owner != nullptr && GetAncestor (owner, GA_ROOTOWNER) != GetAncestor (search.window, GA_ROOTOWNER)
                    && GetAncestor (owner, GA_ROOT) != search.window && search.aerions.count (GetAncestor (owner, GA_ROOT)) != 0) return TRUE;
                wchar_t name[64] {}; GetClassNameW (h, name, 63);
                if (juce::String (name) == "#32770")
                {
                    wchar_t title[200] {}; GetWindowTextW (h, title, 199);
                    search.found.hasDialog = true; search.found.dialog = title;
                }
                else search.found.popups.push_back (h);
                return TRUE;
            }, reinterpret_cast<LPARAM> (&s));
            return s.found;
        }

        /** What a window shows, also where others cover it. */
        juce::Image pictureOf (HWND h, Rect& where)
        {
            where = screenRect (h);
            const int w = where.getWidth(), height = where.getHeight();
            if (w <= 0 || height <= 0 || w > 8000 || height > 8000) return {};
            const auto screen = GetDC (nullptr);
            const auto dc = CreateCompatibleDC (screen);
            BITMAPINFO info {}; info.bmiHeader = { sizeof (BITMAPINFOHEADER), w, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0 };
            void* bits = nullptr;
            const auto bitmap = CreateDIBSection (screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            juce::Image image;
            if (bitmap != nullptr)
            {
                const auto old = SelectObject (dc, bitmap);
                if (PrintWindow (h, dc, 2 /* PW_RENDERFULLCONTENT */))
                {
                    GdiFlush();
                    image = juce::Image (juce::Image::RGB, w, height, false, juce::SoftwareImageType());
                    juce::Image::BitmapData out (image, juce::Image::BitmapData::writeOnly);
                    for (int y = 0; y < height; ++y)
                    {
                        auto* from = static_cast<const juce::uint8*> (bits) + (size_t) y * (size_t) w * 4;
                        for (int x = 0; x < w; ++x) reinterpret_cast<juce::PixelRGB*> (out.getPixelPointer (x, y))->setARGB (255, from[4 * x + 2], from[4 * x + 1], from[4 * x]);
                    }
                }
                SelectObject (dc, old);
                DeleteObject (bitmap);
            }
            DeleteDC (dc); ReleaseDC (nullptr, screen);
            return image;
        }

        bool oneColour (const juce::Image& i)
        {
            if (! i.isValid()) return true;
            const auto first = i.getPixelAt (0, 0);
            for (int y = 0; y < i.getHeight(); y += 7) for (int x = 0; x < i.getWidth(); x += 7) if (i.getPixelAt (x, y) != first) return false;
            return true;
        }

        void mouse (DWORD flags, int data = 0)
        {
            INPUT i {}; i.type = INPUT_MOUSE; i.mi.dwFlags = flags; i.mi.mouseData = (DWORD) data; SendInput (1, &i, sizeof (i));
        }
        void press (WORD key, wchar_t letter, bool up)
        {
            INPUT i {}; i.type = INPUT_KEYBOARD; i.ki.wVk = letter != 0 ? 0 : key; i.ki.wScan = letter;
            const bool extended = key >= 0x21 && key <= 0x2E;
            i.ki.dwFlags = (letter != 0 ? KEYEVENTF_UNICODE : 0) | (extended ? KEYEVENTF_EXTENDEDKEY : 0) | (up ? KEYEVENTF_KEYUP : 0); SendInput (1, &i, sizeof (i));
        }

        /** Small steps between which the plugin gets to run: its menus and drags need that. */
        struct Work final : private juce::Timer
        {
            Work (AudioEngineManager& e, te::Plugin& p, std::vector<Action> a, Reply r) : engine (e), plugin (&p), actions (std::move (a)), reply (std::move (r))
            {
                GetCursorPos (&before); last = before;
                const bool open = windowOf (p) != nullptr;
                if (! open) p.showWindowExplicitly();
                patience = 100;
                next (open ? 30 : 1200);
            }
            ~Work() override
            {
                stopTimer();
                letGo();
                if (moved) SetCursorPos (before.x, before.y);
            }

            using Step = std::function<int()>;   // the time until the next one, or -1 when it has ended the work
            AudioEngineManager& engine;
            te::Plugin::Ptr plugin;
            std::vector<Action> actions;
            Reply reply;
            std::deque<Step> steps;
            POINT before {}, last {};
            bool moved = false, checkMouse = false;
            DWORD holding = 0;
            size_t at = 0;
            int patience = 0, dialogWait = 0;

            void next (int ms)   { startTimer (juce::jmax (1, ms)); }
            void letGo()         { if (holding != 0) mouse (std::exchange (holding, 0)); }

            void end (ToolResult r)
            {
                stopTimer();
                letGo();
                engine.getEdit().pluginChanged (*plugin);
                if (at > 0 && r.isError) r.text = juce::String ((int) at - 1) + " of " + juce::String ((int) actions.size()) + " actions were done. " + r.text;
                auto keep = engine.activeWindowUse;   // this object, until the end of this function
                engine.activeWindowUse = nullptr;
                reply (std::move (r));
            }
            int fail (const juce::String& why)   { end ({ why, true }); return -1; }

            void timerCallback() override
            {
                stopTimer();
                const auto window = windowOf (*plugin);
                if (window == nullptr)
                {
                    if (at == 0 && --patience > 0) return next (50);
                    fail ("The plugin's window did not open, or was closed.");
                    return;
                }
                if (const auto o = othersOf (window); o.hasDialog)
                {
                    // Kontakt shows its loading in one, and closes it by itself.
                    if (++dialogWait < 100 && holding == 0) return next (200);
                    fail ("The plugin has opened a dialog of the system" + (o.dialog.isNotEmpty() ? " (\"" + o.dialog + "\")" : juce::String()) + ". Only the user can answer it. Ask them to, then look again.");
                    return;
                }
                dialogWait = 0;
                if (steps.empty() && at < actions.size()) plan (actions[at++]);
                if (steps.empty()) return look (window);
                const auto step = std::move (steps.front()); steps.pop_front();
                if (const int wait = step(); wait >= 0) next (wait);
            }

            /** Nobody else is using the computer, and the spot belongs to the plugin. */
            juce::String notNow (HWND window, const POINT* spot)
            {
                DWORD process = 0; GetWindowThreadProcessId (GetForegroundWindow(), &process);
                if (process != GetCurrentProcessId()) return "Another program is in front, so nothing more was done. Ask the user to bring Aerion to the front and leave the mouse alone.";
                if (juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0) return "Aerion is showing the user a question or menu. It has to be closed first.";
                POINT now {}; GetCursorPos (&now);
                if (checkMouse && (std::abs (now.x - last.x) > 4 || std::abs (now.y - last.y) > 4)) return "The user moved the mouse, so nothing more was done. Ask before going on.";
                for (int b : { VK_LBUTTON, VK_RBUTTON }) if (holding == 0 && (GetAsyncKeyState (b) & 0x8000) != 0) return "The user is using the mouse, so nothing more was done.";
                if (spot == nullptr) return {};
                const auto root = GetAncestor (WindowFromPoint (*spot), GA_ROOT);
                if (root == window) return {};
                for (auto h : othersOf (window).popups) if (h == root) return {};
                return "Something else covers that spot of the plugin's window, or it is off the screen.";
            }

            void plan (const Action& a)
            {
                using K = Action::Kind;
                if (a.kind == K::wait) { steps.push_back ([ms = (int) a.amount] { return ms; }); return; }

                steps.push_back ([this]
                {
                    // To the front, unless one of its menus is open: that would close it.
                    const auto window = windowOf (*plugin);
                    if (GetAncestor (GetForegroundWindow(), GA_ROOT) == window || ! othersOf (window).popups.empty()) return 1;
                    DWORD process = 0; GetWindowThreadProcessId (GetForegroundWindow(), &process);
                    if (process == GetCurrentProcessId()) { SetForegroundWindow (window); return 120; }
                    return 1;
                });
                if (a.kind == K::type || a.kind == K::key)
                {
                    steps.push_back ([this, a]
                    {
                        const auto window = windowOf (*plugin);
                        if (const auto why = notNow (window, nullptr); why.isNotEmpty()) return fail (why);
                        // Aerion's own shortcuts must not get these keys.
                        const auto focus = GetFocus(); const auto root = GetAncestor (focus, GA_ROOT);
                        bool ours = root == window && focus != window;
                        for (auto h : othersOf (window).popups) ours = ours || h == root || GetForegroundWindow() == h;
                        if (! ours && a.kind == K::key && GetForegroundWindow() == window && ! othersOf (window).popups.empty()) ours = true;   // a menu takes them
                        if (! ours) return fail ("The plugin does not have the keyboard. Click its text field first.");
                        if (a.kind == K::type)
                        {
                            for (auto c : std::wstring (a.text.toWideCharPointer())) { press (0, c, false); press (0, c, true); }
                            return 150;
                        }
                        if (const int code = keyCode (a.text); code > 0) { press ((WORD) code, 0, false); press ((WORD) code, 0, true); }
                        else { press (VK_CONTROL, 0, false); press ('A', 0, false); press ('A', 0, true); press (VK_CONTROL, 0, true); }
                        return 150;
                    });
                    return;
                }

                const auto from = onScreen (a.at), to = onScreen (a.to);
                if (! from.has_value() || (a.kind == K::drag && ! to.has_value()))
                {
                    steps.push_back ([this] { return fail ("This spot is not in the last picture, or the window has changed its size since. Use look_at_plugin first."); });
                    return;
                }
                steps.push_back ([this, p = *from]
                {
                    if (const auto why = notNow (windowOf (*plugin), &p); why.isNotEmpty()) return fail (why);
                    moveTo (p); return 60;
                });
                auto button = [this] (DWORD down, DWORD up, int times)
                {
                    for (int i = 0; i < times; ++i)
                    {
                        steps.push_back ([this, down, up]
                        {
                            if (const auto why = notNow (windowOf (*plugin), &last); why.isNotEmpty()) return fail (why);
                            mouse (down); holding = up; return 45;
                        });
                        steps.push_back ([this] { letGo(); return 50; });
                    }
                    steps.push_back ([] { return 200; });
                };
                if (a.kind == K::click)              button (MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, 1);
                else if (a.kind == K::doubleClick)   button (MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, 2);
                else if (a.kind == K::rightClick)    button (MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, 1);
                else if (a.kind == K::scroll)
                {
                    for (int i = 0; i < juce::jmax (1, juce::roundToInt (std::abs (a.amount))); ++i)
                        steps.push_back ([this, up = a.amount > 0]
                        {
                            if (const auto why = notNow (windowOf (*plugin), &last); why.isNotEmpty()) return fail (why);
                            mouse (MOUSEEVENTF_WHEEL, up ? WHEEL_DELTA : -WHEEL_DELTA); return 30;
                        });
                    steps.push_back ([] { return 200; });
                }
                else
                {
                    steps.push_back ([this]
                    {
                        if (const auto why = notNow (windowOf (*plugin), &last); why.isNotEmpty()) return fail (why);
                        mouse (MOUSEEVENTF_LEFTDOWN); holding = MOUSEEVENTF_LEFTUP; return 60;
                    });
                    // Some plugins hold the pointer in place during a drag, so it is moved by distance.
                    constexpr int kParts = 16;
                    for (int i = 1; i <= kParts; ++i)
                        steps.push_back ([p = *from, q = *to, i]
                        {
                            const auto part = [i] (LONG u, LONG v) { return (int) (u + (v - u) * i / kParts); };
                            const auto was = [i] (LONG u, LONG v) { return (int) (u + (v - u) * (i - 1) / kParts); };
                            POINT now {}; GetCursorPos (&now);
                            SetCursorPos (now.x + part (p.x, q.x) - was (p.x, q.x), now.y + part (p.y, q.y) - was (p.y, q.y));
                            return 15;
                        });
                    steps.push_back ([this] { letGo(); return 30; });
                    steps.push_back ([this] { GetCursorPos (&last); return 150; });
                }
            }

            std::optional<POINT> onScreen (juce::Point<int> p) const
            {
                const auto window = windowOf (*plugin);
                const auto found = views().find (plugin->itemID.toString());
                if (found == views().end() || found->second.window != window) return {};
                const auto& v = found->second; const auto now = screenRect (window);
                if (now.getWidth() != v.windowRect.getWidth() || now.getHeight() != v.windowRect.getHeight()) return {};
                const auto q = juce::Point<int> (v.shown.getX() + (int) ((p.x + 0.5) / v.scale), v.shown.getY() + (int) ((p.y + 0.5) / v.scale));
                if (! v.shown.contains (q)) return {};
                return POINT { q.x + now.getX() - v.windowRect.getX(), q.y + now.getY() - v.windowRect.getY() };
            }

            void moveTo (POINT p)   { SetCursorPos (p.x, p.y); GetCursorPos (&last); moved = checkMouse = true; }

            void look (HWND window)
            {
                Rect content, whole;
                windowOf (*plugin, &content);
                auto picture = pictureOf (window, whole);
                if (picture.isValid()) picture = picture.getClippedImage (content - whole.getPosition());
                const bool empty = oneColour (picture);
                if (empty && --patience > 60) return next (100);   // still being drawn

                const auto popups = othersOf (window).popups;
                auto shown = content;
                for (auto h : popups) shown = shown.getUnion (screenRect (h));
                const double scale = juce::jmin (1.0, (double) kLargest / juce::jmax (1, shown.getWidth(), shown.getHeight()));
                juce::Image all (juce::Image::RGB, juce::jmax (1, juce::roundToInt (shown.getWidth() * scale)), juce::jmax (1, juce::roundToInt (shown.getHeight() * scale)), true, juce::SoftwareImageType());
                {
                    juce::Graphics g (all);
                    g.setImageResamplingQuality (juce::Graphics::highResamplingQuality);
                    g.fillAll (juce::Colours::black);
                    auto draw = [&] (const juce::Image& i, juce::Point<int> where)
                    {
                        if (i.isValid()) g.drawImageTransformed (i, juce::AffineTransform::translation ((float) (where.x - shown.getX()), (float) (where.y - shown.getY())).scaled ((float) scale));
                    };
                    draw (picture, content.getPosition());
                    for (auto h = popups.rbegin(); h != popups.rend(); ++h) { Rect r; const auto i = pictureOf (*h, r); draw (i, r.getPosition()); }
                }
                views()[plugin->itemID.toString()] = { window, whole, shown, scale };

                ToolResult r;
                juce::MemoryOutputStream jpeg (r.picture, false);
                juce::JPEGImageFormat format; format.setQuality (0.88f); format.writeImageToStream (all, jpeg); jpeg.flush();
                auto* o = new juce::DynamicObject(); const juce::var text (o);
                o->setProperty ("plugin", plugin->getName());
                o->setProperty ("picture_width", all.getWidth()); o->setProperty ("picture_height", all.getHeight());
                if (! popups.empty()) o->setProperty ("menus_or_panels_open", (int) popups.size());
                if (empty) o->setProperty ("note", "The plugin's part of the picture is empty: it may still be loading, or not let itself be photographed.");
                r.text = juce::JSON::toString (text, true);
                end (std::move (r));
            }
        };
    }

    void use (AudioEngineManager& engine, te::Plugin& plugin, std::vector<Action> actions, const Confirm& confirm, Reply done)
    {
        if (! AudioEngineManager::hasOwnEditor (plugin))
            return done ({ plugin.getName() + " has no window of its own, or is not loaded.", true });
        if (engine.activeWindowUse != nullptr)
            return done ({ "Refract is still busy with a plugin's window.", true });

        const auto name = plugin.getName();
        auto begin = [&engine, p = te::Plugin::Ptr (&plugin), actions = std::move (actions), done]
        {
            auto work = std::make_shared<Work> (engine, *p, actions, done);
            engine.activeWindowUse = work;
        };
        if (allowed().contains (name))
            return begin();
        if (confirm == nullptr)
            return done ({ "The user was not asked, so nothing was done.", true });
        confirm ("Let Refract use " + name + "?",
                 "Refract would send pictures of this plugin's window to the AI service you chose, and use your mouse and keyboard in it while it works. "
                 "Move the mouse to stop it.\n\nThis counts for " + name + " until you close Aerion.", "Allow",
                 [begin, name, done] (bool yes)
        {
            if (! yes) return done ({ "The user does not want Refract to use this window. Tell them what to do there instead.", true });
            allowed().addIfNotAlreadyThere (name);
            begin();
        });
    }
   #endif
}
