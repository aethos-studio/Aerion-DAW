// AerionBench --plugin-keys[=<plugin file>]: whether Aerion's keys work while a
// plugin's window has the focus on Linux, and whether typing still reaches the
// plugin. Moves the real mouse and presses real keys, so run it on a display of
// its own: xvfb-run with a window manager.

#ifdef __linux__   // before JUCE, which has classes of the same names
 #include <X11/Xlib.h>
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
#include <JuceHeader.h>
#include <iostream>
#include "../AudioEngine.h"
#include "../Keymap.h"
#include "../UI/GlobalKeys.h"
#include "MessagePump.h"

#if JUCE_LINUX
 #include <dlfcn.h>

namespace
{
    template <typename F> F* x11 (const char* name, const char* library = "libX11.so.6")
    {
        static std::map<juce::String, void*> libraries;
        auto& l = libraries[library];
        if (l == nullptr) l = ::dlopen (library, RTLD_NOW);
        return l != nullptr ? reinterpret_cast<F*> (::dlsym (l, name)) : nullptr;
    }
    #define X(name) x11<decltype (::name)> (#name)

    struct Input
    {
        ::Display* d;
        int (*key) (::Display*, unsigned int, int, unsigned long)    = x11<int (::Display*, unsigned int, int, unsigned long)> ("XTestFakeKeyEvent", "libXtst.so.6");
        int (*button) (::Display*, unsigned int, int, unsigned long) = x11<int (::Display*, unsigned int, int, unsigned long)> ("XTestFakeButtonEvent", "libXtst.so.6");
        int (*motion) (::Display*, int, int, int, unsigned long)     = x11<int (::Display*, int, int, int, unsigned long)> ("XTestFakeMotionEvent", "libXtst.so.6");
        void one (KeySym s, bool down)   { key (d, X (XKeysymToKeycode) (d, s), down ? 1 : 0, 0); X (XFlush) (d); }
        void press (KeySym s, KeySym mod = 0, int holdMs = 30)
        {
            if (mod != 0) one (mod, true);
            one (s, true); pumpMessages (holdMs); one (s, false);
            if (mod != 0) one (mod, false);
            pumpMessages (150);
        }
        void click (juce::Point<int> p)
        {
            motion (d, -1, p.x, p.y, 0); X (XFlush) (d); pumpMessages (100);
            button (d, 1, 1, 0); X (XFlush) (d); pumpMessages (50); button (d, 1, 0, 0); X (XFlush) (d);
            pumpMessages (400);
        }
    };

    struct TestWindow final : juce::DocumentWindow
    {
        TestWindow() : DocumentWindow ("Keys", juce::Colours::black, closeButton) { setUsingNativeTitleBar (true); }
        void closeButtonPressed() override {}
    };
}

int runKeyGrabCheck (const juce::String& pluginFile)
{
    int failures = 0;
    auto check = [&] (bool ok, const juce::String& what, const juce::String& detail) { std::cout << (ok ? "ok      " : "FAILED  ") << what << " (" << detail << ")" << std::endl; failures += ok ? 0 : 1; };

    auto* d = X (XOpenDisplay) != nullptr ? X (XOpenDisplay) (nullptr) : nullptr;
    Input in { d };
    if (d == nullptr || in.key == nullptr) { std::cout << "needs a display and libXtst" << std::endl; return 1; }

    AerionKeymap km;
    km.resetToDefaults();
    juce::StringArray got; int repeats = 0;
    Aerion::GlobalKeys::install ([&] (const juce::KeyPress& k, bool repeat) { if (repeat) ++repeats; else got.add (k.getTextDescription()); return true; },
                                 [&] (const juce::KeyPress& k) { return km.isBound (k); });
    auto taken = [&] { const auto t = got.joinIntoString (", "); got.clear(); return t; };

    if (pluginFile.isEmpty())
    {
        TestWindow window;
        juce::Component content;
        juce::TextEditor text;
        juce::XEmbedComponent embed (true, false);
        content.setSize (400, 300);
        content.addAndMakeVisible (text);  text.setBounds (10, 10, 200, 24);
        content.addAndMakeVisible (embed); embed.setBounds (0, 50, 400, 250);
        window.setContentNonOwned (&content, true);
        window.setTopLeftPosition (200, 200);
        window.setVisible (true);
        pumpMessages (800);

        // The plugin: a connection of its own, a window, and one in that which takes the keys.
        const auto outer = X (XCreateSimpleWindow) (d, (::Window) embed.getHostWindowID(), 0, 0, 400, 250, 0, 0, 0x304050);
        const auto inner = X (XCreateSimpleWindow) (d, outer, 20, 20, 200, 100, 0, 0, 0x506070);
        X (XSelectInput) (d, inner, KeyPressMask | ButtonPressMask);
        X (XMapWindow) (d, inner); X (XMapWindow) (d, outer); X (XSync) (d, 0);
        pumpMessages (500);
        auto reached = [&]
        {
            juce::StringArray keys;
            X (XSync) (d, 0);
            while (X (XPending) (d) > 0)
            {
                XEvent e; X (XNextEvent) (d, &e);
                if (e.type == 2) keys.add (X (XKeysymToString) (X (XLookupKeysym) (&e.xkey, 0)));
            }
            keys.removeEmptyStrings();
            return keys.joinIntoString (", ");
        };
        auto focusPlugin = [&] { X (XSetInputFocus) (d, inner, RevertToParent, CurrentTime); X (XSync) (d, 0); pumpMessages (300); reached(); taken(); };

        text.grabKeyboardFocus(); pumpMessages (300);
        in.press (XK_a); in.press (XK_space); in.press (XK_b);
        check (text.getText() == "a b" && taken().isEmpty(), "Aerion's own text fields get every key", text.getText());

        focusPlugin();
        in.press (XK_space); in.press (XK_Home); in.press (XK_s, XK_Control_L);
        auto t = taken(), r = reached();
        check (t == "spacebar, home, ctrl + S", "the plugin has the focus: Aerion gets its keys", t);
        check (r == "Control_L", "and the plugin does not", r);
        in.press (XK_a); in.press (XK_5); in.press (XK_Left); in.press (XK_Return); in.press (XK_Delete); in.press (XK_c, XK_Control_L); in.press (XK_v, XK_Control_L);
        t = taken(); r = reached();
        check (t.isEmpty() && r == "a, 5, Left, Return, Delete, Control_L, c, Control_L, v", "typing and the clipboard stay with the plugin", r + (t.isEmpty() ? "" : " / " + t));
        in.press (XK_F12); r = reached();
        check (! km.isBound (juce::KeyPress (juce::KeyPress::F12Key)) ? r == "F12" : true, "a key Aerion has no use for too", r);
        taken();
        in.press (XK_Num_Lock); reached(); in.press (XK_space);
        t = taken(); in.press (XK_Num_Lock); reached();
        check (t == "spacebar", "Num Lock makes no difference", t);
        repeats = 0; in.press (XK_Home, 0, 1200);
        t = taken();
        check (t == "home", "a held key counts once", t + ", " + juce::String (repeats) + " repeats");

        km.set ("transport.playStop", juce::KeyPress (juce::KeyPress::F11Key));
        text.grabKeyboardFocus();
        X (XSetInputFocus) (d, (::Window) window.getPeer()->getNativeHandle(), RevertToParent, CurrentTime); X (XSync) (d, 0); pumpMessages (300);
        text.setText ({}); in.press (XK_space); in.press (XK_c);
        check (text.getText() == " c" && taken().isEmpty(), "back in Aerion, its text field gets every key again", text.getText());
        focusPlugin();
        in.press (XK_F11); in.press (XK_space);
        t = taken(); r = reached();
        check (t == "F11" && r == "space", "changed shortcuts count", t + " / " + r);
    }
    else
    {
        AudioEngineManager engine;
        pumpMessages (1500);
        namespace te = tracktion;
        auto& pm = engine.getEngine().getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : pm.pluginFormatManager.getFormats())
            if (f->fileMightContainThisPluginType (pluginFile)) f->findAllTypesForFile (found, pluginFile);
        if (found.isEmpty()) { std::cout << "no plugin in " << pluginFile << std::endl; return 1; }
        pm.knownPluginList.addType (*found[0]);
        auto& edit = engine.getEdit();
        edit.ensureNumberOfAudioTracks (1);
        auto p = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, *found[0]);
        te::getAudioTracks (edit)[0]->pluginList.insertPlugin (p, 0, nullptr);
        p->showWindowExplicitly();
        pumpMessages (8000);
        auto* w = dynamic_cast<juce::Component*> (p->windowState->pluginWindow.get());
        if (w == nullptr) { check (false, "its window opens", pluginFile); return 1; }
        w->setTopLeftPosition (50, 50); pumpMessages (1000);
        in.click (w->getScreenBounds().getCentre());
        in.press (XK_space); in.press (XK_Home); in.press (XK_s, XK_Control_L);
        auto t = taken();
        check (t == "spacebar, home, ctrl + S", found[0]->name + ": Aerion gets its keys", t);
        in.press (XK_a); in.press (XK_Left);
        t = taken();
        check (t.isEmpty(), "and not the others", t);
        p->windowState->closeWindowExplicitly(); pumpMessages (500);
    }

    Aerion::GlobalKeys::remove();
    X (XCloseDisplay) (d);
    return failures;
}
#else
int runKeyGrabCheck (const juce::String&)   { std::cout << "only on Linux" << std::endl; return 1; }
#endif
