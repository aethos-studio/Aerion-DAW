#pragma once
#include "AssistantTools.h"

namespace tracktion { inline namespace engine { class Plugin; } }

// Refract at the window of a plugin made by others: a picture of it, and the
// user's mouse and keyboard inside it. Message thread.
namespace Aerion::Assistant::PluginWindow
{
    /** Windows only so far: the tools are not offered elsewhere. */
    bool isSupported();

    /** One thing to do, in pixels of the last picture. */
    struct Action
    {
        enum class Kind { click, doubleClick, rightClick, drag, scroll, type, key, wait };
        Kind kind = Kind::click;
        juce::Point<int> at, to;
        double amount = 0;     // scroll: notches, up is positive; wait: milliseconds
        juce::String text;     // type: the words; key: its name
    };
    /** Reads the list a model sent. A problem is told in words, and nothing is returned. */
    std::vector<Action> readActions (const juce::var& list, juce::String& problem);

    /** Opens the plugin's window if need be, does the actions one after another, and
        answers with a new picture. The user is asked once for every plugin. It ends early,
        and says why, when the user takes the mouse, another program comes to the front, or
        something else lies over the window. */
    void use (AudioEngineManager&, tracktion::engine::Plugin&, std::vector<Action>, const Confirm&, Reply);

    /** Which plugins the user has allowed, until Aerion is closed. */
    juce::StringArray& allowed();
}
