#pragma once
#include <juce_core/juce_core.h>
#include <map>
#include <memory>
#include <vector>

// How Aerion answers the mouse and what it does by itself: choices of the user,
// kept in the settings and in shared workspaces.
namespace Aerion::Behaviour
{
    struct Choice { const char* id; const char* name; };
    struct Option
    {
        const char* id;              // saved: never change these
        const char* section;
        const char* name;
        const char* standard;
        std::vector<Choice> choices;
    };

    inline const std::vector<Option>& options()
    {
        static const std::vector<Choice> wheel { { "tracks", "Scrolls up and down" }, { "time", "Scrolls through time" },
                                                 { "zoomTime", "Zooms time" }, { "zoomTracks", "Zooms track height" } };
        static const std::vector<Option> all {
           #if JUCE_MAC
            { "wheel.plain",   "Mouse wheel in the Timeline", "Wheel",          "tracks",   wheel },
            { "wheel.command", "Mouse wheel in the Timeline", "Cmd + wheel",    "zoomTime", wheel },
            { "wheel.shift",   "Mouse wheel in the Timeline", "Shift + wheel",  "time",     wheel },
            { "wheel.alt",     "Mouse wheel in the Timeline", "Option + wheel", "tracks",   wheel },
           #else
            { "wheel.plain",   "Mouse wheel in the Timeline", "Wheel",          "tracks",   wheel },
            { "wheel.command", "Mouse wheel in the Timeline", "Ctrl + wheel",   "zoomTime", wheel },
            { "wheel.shift",   "Mouse wheel in the Timeline", "Shift + wheel",  "time",     wheel },
            { "wheel.alt",     "Mouse wheel in the Timeline", "Alt + wheel",    "tracks",   wheel },
           #endif
            { "click.empty",   "Clicks", "A click between clips", "select",
              { { "select", "Clears the selection" }, { "playhead", "Also moves the playhead there" } } },
            { "double.midi",   "Clicks", "A double-click on a MIDI clip", "panel",
              { { "panel", "Opens the Piano Roll panel" }, { "window", "Opens a Piano Roll window" } } },
            { "double.audio",  "Clicks", "A double-click on an audio clip", "none",
              { { "none", "Only selects it" }, { "gain", "Shows its gain envelope" }, { "split", "Splits it there" }, { "pitch", "Opens the Pitch Editor" } } },
            { "stop",          "Playback", "Stop", "stay",
              { { "stay", "Leaves the playhead where it is" }, { "return", "Goes back to where playback began" } } },
            { "follow",        "Playback", "Follow Playback", "page",
              { { "page", "Turns the page at the edge" }, { "centre", "Keeps the playhead in the centre" } } },
            { "fade.import",   "New material", "Fades on imported audio", "0",
              { { "0", "None" }, { "2", "2 ms" }, { "5", "5 ms" }, { "10", "10 ms" }, { "20", "20 ms" } } },
            { "snap.new",      "New material", "New projects snap to the grid", "on",
              { { "on", "Yes" }, { "off", "No" } } },
            { "grid.new",      "New material", "Grid of new projects", "1",
              { { "adaptive", "Adaptive (follows the zoom)" }, { "4", "1 bar" }, { "1", "1/4" }, { "0.5", "1/8" }, { "0.25", "1/16" } } },
        };
        return all;
    }

    inline const Option* find (const juce::String& id)
    {
        for (auto& o : options()) if (id == o.id) return &o;
        return nullptr;
    }

    using Values = std::map<juce::String, juce::String>;   // only what differs from Aerion's own

    inline Values& values()   { static Values v; return v; }

    inline juce::String get (const juce::String& id)
    {
        const auto it = values().find (id);
        if (it != values().end()) return it->second;
        auto* o = find (id);
        return o != nullptr ? o->standard : "";
    }
    inline bool is (const char* id, const char* choice)   { return get (id) == choice; }

    /** False for anything Aerion does not know. */
    inline bool put (Values& to, const juce::String& id, const juce::String& choice)
    {
        auto* o = find (id);
        if (o == nullptr) return false;
        for (auto& c : o->choices)
            if (choice == c.id)
            {
                if (choice == o->standard) to.erase (id);
                else                       to[id] = choice;
                return true;
            }
        return false;
    }
    inline bool set (const juce::String& id, const juce::String& choice)   { return put (values(), id, choice); }

    inline std::unique_ptr<juce::XmlElement> toXml (const Values& v)
    {
        auto xml = std::make_unique<juce::XmlElement> ("Behaviour");
        for (auto& [id, choice] : v)
        {
            auto* e = xml->createNewChildElement ("Set");
            e->setAttribute ("id", id);
            e->setAttribute ("to", choice);
        }
        return xml;
    }
    inline Values fromXml (const juce::XmlElement& xml)
    {
        Values v;
        for (auto* e : xml.getChildWithTagNameIterator ("Set"))
            put (v, e->getStringAttribute ("id"), e->getStringAttribute ("to"));
        return v;
    }
}
