// AerionBench --file-drag: whether files dragged in from a file manager arrive on
// Linux. Drags them as GNOME does on Wayland: version 5 of the protocol whatever
// the window asks for, files offered as text too, and requests with a wrong time
// refused. Run it on a display of its own.
//
// AerionBench --file-drag=<x>,<y>,<file>[,<file>...] drops files on whatever
// window of another program is there, such as Aerion itself.

#ifdef __linux__   // before JUCE, which has classes of the same names
 #include <X11/Xlib.h>
 #include <X11/Xatom.h>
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
#include <JuceHeader.h>
#include <iostream>
#include "MessagePump.h"

#if JUCE_LINUX
 #include <dlfcn.h>

namespace
{
    template <typename F> F* x11 (const char* name)
    {
        static auto* l = ::dlopen ("libX11.so.6", RTLD_NOW);
        return l != nullptr ? reinterpret_cast<F*> (::dlsym (l, name)) : nullptr;
    }
    #define X(name) x11<decltype (::name)> (#name)

    struct FileManager
    {
        ::Display* d;
        ::Window window = 0;
        juce::String uris;
        bool accepted = false, finished = false, worked = false, move = false;
        int refused = 0;
        ::Time now = 0;

        explicit FileManager (::Display* display) : d (display)
        {
            window = X (XCreateSimpleWindow) (d, root(), 0, 0, 10, 10, 0, 0, 0);
            X (XSelectInput) (d, window, PropertyChangeMask);
            now = serverTime();
        }

        ::Window root() const   { return X (XDefaultRootWindow) (d); }
        Atom atom (const char* name) const   { return X (XInternAtom) (d, name, 0); }

        ::Time serverTime()
        {
            X (XChangeProperty) (d, window, atom ("AERION_TIME"), XA_ATOM, 32, PropModeReplace, nullptr, 0);
            for (;;)
            {
                XEvent e;
                X (XNextEvent) (d, &e);
                if (e.type == PropertyNotify && e.xproperty.atom == atom ("AERION_TIME")) return e.xproperty.time;
            }
        }

        ::Window targetAt (juce::Point<int> p) const
        {
            auto w = root();
            for (;;)
            {
                Atom type; int format; unsigned long items = 0, left; unsigned char* data = nullptr;
                X (XGetWindowProperty) (d, w, atom ("XdndAware"), 0, 1, 0, AnyPropertyType, &type, &format, &items, &left, &data);
                if (data != nullptr) X (XFree) (data);
                if (items > 0) return w;
                int x, y; ::Window child = 0;
                X (XTranslateCoordinates) (d, root(), w, p.x, p.y, &x, &y, &child);
                if (child == 0) return 0;
                w = child;
            }
        }

        void send (::Window to, const char* what, long a, long b, long c, long e4)
        {
            XEvent e {};
            e.xclient.type = ClientMessage;
            e.xclient.message_type = atom (what);
            e.xclient.window = to;
            e.xclient.format = 32;
            const long values[] = { (long) window, a, b, c, e4 };
            std::copy (std::begin (values), std::end (values), e.xclient.data.l);
            X (XSendEvent) (d, to, 0, 0, &e);
            X (XFlush) (d);
        }

        void answer (int ms)
        {
            const auto end = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
            while (juce::Time::getMillisecondCounter() < end)
            {
                pumpMessages (5);
                while (X (XPending) (d) > 0)
                {
                    XEvent e;
                    X (XNextEvent) (d, &e);
                    if (e.type == ClientMessage && e.xclient.message_type == atom ("XdndStatus"))
                    {
                        accepted = (e.xclient.data.l[1] & 1) != 0;
                        move |= (Atom) e.xclient.data.l[4] == atom ("XdndActionMove");
                    }
                    if (e.type == ClientMessage && e.xclient.message_type == atom ("XdndFinished"))
                    {
                        finished = true;
                        worked = (e.xclient.data.l[1] & 1) != 0;
                    }
                    if (e.type == SelectionRequest)
                    {
                        const auto& r = e.xselectionrequest;
                        const bool rightTime = r.time == CurrentTime || (r.time >= now && r.time < now + 60000);
                        if (! rightTime) ++refused;
                        const auto text = r.target == atom ("text/uri-list") ? uris : juce::String ("only text");
                        if (rightTime)
                            X (XChangeProperty) (d, r.requestor, r.property, r.target, 8, PropModeReplace, (const unsigned char*) text.toRawUTF8(), (int) text.getNumBytesAsUTF8());
                        XEvent reply {};
                        reply.xselection.type = SelectionNotify;
                        reply.xselection.requestor = r.requestor;
                        reply.xselection.selection = r.selection;
                        reply.xselection.target = r.target;
                        reply.xselection.time = r.time;
                        reply.xselection.property = rightTime ? r.property : 0;
                        X (XSendEvent) (d, r.requestor, 0, 0, &reply);
                        X (XFlush) (d);
                    }
                }
            }
        }

        bool drag (const juce::StringArray& files, juce::Point<int> to, int steps)
        {
            accepted = finished = worked = move = false;
            uris.clear();
            for (auto& f : files) uris << "file://" << juce::URL::addEscapeChars (f, false).replace ("%2F", "/") << "\r\n";
            const auto target = targetAt (to);
            if (target == 0) return false;
            X (XSetSelectionOwner) (d, atom ("XdndSelection"), window, now);
            const Atom types[] = { atom ("text/plain;charset=utf-8"), atom ("application/vnd.portal.filetransfer"), atom ("text/uri-list"), atom ("text/plain") };
            X (XChangeProperty) (d, window, atom ("XdndTypeList"), XA_ATOM, 32, PropModeReplace, (const unsigned char*) types, 4);
            send (target, "XdndEnter", (5L << 24) | 1, 0, 0, 0);
            for (int i = steps; --i >= 0;)
            {
                now = serverTime();
                const auto p = to.translated (-i * 5, -i * 3);
                send (target, "XdndPosition", 0, ((long) p.x << 16) | p.y, (long) now, (long) atom ("XdndActionMove"));
                answer (60);
            }
            if (steps > 0 && ! accepted) { send (target, "XdndLeave", 0, 0, 0, 0); answer (100); return false; }
            now = serverTime();
            send (target, "XdndDrop", 0, (long) now, 0, 0);
            for (int i = 0; i < 40 && ! finished; ++i) answer (50);
            return finished && worked;
        }
    };

    struct DropWindow final : juce::Component, juce::FileDragAndDropTarget
    {
        bool isInterestedInFileDrag (const juce::StringArray&) override   { return true; }
        void fileDragEnter (const juce::StringArray& f, int, int) override   { entered = f; }
        void fileDragMove (const juce::StringArray&, int x, int y) override  { at = { x, y }; }
        void filesDropped (const juce::StringArray& f, int x, int y) override   { dropped = f; at = { x, y }; }
        juce::StringArray entered, dropped;
        juce::Point<int> at;
    };
}

int runFileDragCheck (const juce::StringArray& wanted)
{
    auto* d = X (XOpenDisplay) != nullptr ? X (XOpenDisplay) (nullptr) : nullptr;
    if (d == nullptr) { std::cout << "needs a display" << std::endl; return 1; }
    FileManager files (d);
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what, const juce::String& detail) { std::cout << (ok ? "ok      " : "FAILED  ") << what << " (" << detail << ")" << std::endl; failures += ok ? 0 : 1; };

    if (wanted.size() > 2)
    {
        auto names = wanted;
        names.removeRange (0, 2);
        const bool ok = files.drag (names, { wanted[0].getIntValue(), wanted[1].getIntValue() }, 8);
        check (ok, "dropped", names.joinIntoString (", ") + (files.accepted ? "" : ": refused"));
    }
    else
    {
        DropWindow w;
        w.setBounds (100, 100, 400, 300);
        w.addToDesktop (0);
        w.setVisible (true);
        pumpMessages (800);

        const juce::StringArray two { "/tmp/Gitarre + Bass (1).wav", juce::String::fromUTF8 ("/tmp/Gr\xc3\xbc\xc3\x9f" "e 100%.mid") };
        bool ok = files.drag (two, { 250, 220 }, 6);
        check (ok && w.dropped == two, "files dragged in arrive", w.dropped.joinIntoString (", "));
        check (w.entered == two, "and are known on the way", w.entered.joinIntoString (", "));
        check (w.at == juce::Point<int> (150, 120), "where they were dropped", w.at.toString());
        check (! files.move, "as copies, so the originals stay", files.move ? "move" : "copy");
        check (files.refused == 0, "asked for with the right time", juce::String (files.refused) + " refused");

        w.dropped.clear();
        ok = files.drag ({ two[0] }, { 200, 200 }, 1);
        check (ok && w.dropped.size() == 1, "a quick drag, and a second one", w.dropped.joinIntoString (", "));
    }
    X (XCloseDisplay) (d);
    return failures;
}
#else
int runFileDragCheck (const juce::StringArray&)   { std::cout << "only on Linux" << std::endl; return 1; }
#endif
