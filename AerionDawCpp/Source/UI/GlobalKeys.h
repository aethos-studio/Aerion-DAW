#pragma once
#include <JuceHeader.h>

// Keys that reach Aerion even while a plugin's own window inside Aerion (in
// the Inserts bar, or popped out) has keyboard focus. A plugin's window is a
// native child window, so Windows sends it the keys and JUCE never sees
// them: Home would not go to the start until the user clicked out of it.
// On Windows a hook on the message thread looks at each key on its way to
// such a window and offers the global ones to Aerion first. On Linux (X11, and
// XWayland) Aerion grabs the bound ones for as long as such a window has the
// focus. On macOS this does nothing yet.
namespace Aerion::GlobalKeys
{
    /** Keys that work from a plugin window: Space, Home, End, Page Up/Down,
        F1-F24, and anything with Ctrl or Alt except Ctrl+C, V, X and A, which
        plugins use for copy and paste. Letters, digits, arrows, Delete and
        Return stay with the plugin, for typing and nudging its controls. */
    bool isGlobalKey (const juce::KeyPress&);

    /** `handler` gets each global key pressed in a plugin window inside
        Aerion; `repeat` is true while the key is held. When it returns true
        the plugin never sees the key. One handler at a time. On Linux the keys
        `isBound` accepts are taken before they are pressed, and never reach the
        plugin. */
    void install (std::function<bool (const juce::KeyPress&, bool repeat)> handler,
                  std::function<bool (const juce::KeyPress&)> isBound);
    void remove();
}
