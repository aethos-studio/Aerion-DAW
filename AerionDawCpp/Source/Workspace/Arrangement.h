#pragma once
#include "../Keymap.h"
#include <map>

// What the toolbar, the transport and the parts of a track show, and in which
// order. Each is a line of ids: "-" is a gap, "|" goes on to the next part of
// the bar. It belongs to the user, like the workspace.
namespace Aerion::Arrangement
{
    enum class Place { toolbar, transport, inspector, mixer, tracks };
    inline constexpr Place kPlaces[] = { Place::toolbar, Place::transport, Place::inspector, Place::mixer, Place::tracks };

    struct Item { juce::String id, name; };

    struct Info
    {
        juce::String id, name;         // the id is saved: never change it
        juce::String standard;         // Aerion's own arrangement
        std::vector<Item> items;       // everything it can show
        juce::StringArray parts;       // what "|" separates; empty: one part
        bool gaps = false;
        juce::StringArray needed;      // cannot be taken away
    };

    /** A name short enough for a button: "Loop On / Off" is "Loop". */
    inline juce::String shortName (juce::String name)
    {
        for (auto* s : { " On / Off", "Show / Hide ", " (Track Height)", " (Time)", "Toggle " }) name = name.replace (s, "");
        return name.trim();
    }

    inline const Info& infoOf (Place place)
    {
        static const std::vector<Info> all = []
        {
            Info toolbar { "toolbar", "Toolbar",
                "view.inspector - edit.undo edit.redo | "
                "tool.select tool.razor tool.comp tool.draw tool.erase tool.mute - quantizeStep clip.quantize grid edit.snap - "
                "transport.follow audio.autoCrossfade edit.ripple view.automation - transport.punch transport.metronome countIn | "
                "view.fitProject view.zoomToLoop - audio.delayCompensation - view.browser",
                { { "grid", "Grid (list)" }, { "quantizeStep", "Quantize Step (list)" }, { "countIn", "Count-In (list)" } },
                { "Left", "Centre", "Right" }, true, {} };
            for (auto& a : AerionActionCatalog::actions())
                if (a.rebindable && ! a.id.startsWith ("pianoRoll."))
                    toolbar.items.push_back ({ a.id, a.name });

            return std::vector<Info> {
                toolbar,
                { "transport", "Transport",
                  "sampleRate buffer cpu recordTime | secondaryTime | channel chord key tempo timeSig master",
                  { { "sampleRate", "Sample Rate" }, { "buffer", "Buffer" }, { "cpu", "CPU" }, { "recordTime", "Recording Time Left" },
                    { "secondaryTime", "Second Time Display" }, { "channel", "Channel" }, { "chord", "Chord You Play" }, { "key", "Key" }, { "tempo", "Tempo" },
                    { "timeSig", "Time Signature" }, { "master", "Master" } },
                  { "Left", "Beside the time", "Right" }, false, {} },
                { "inspector", "Inspector", "filters clip inserts sends",
                  { { "filters", "Quick Filters" }, { "clip", "Clip" }, { "inserts", "Inserts" }, { "sends", "Sends" } }, {}, false, {} },
                { "mixer", "Mixer Strips", "pan buttons fader inserts",
                  { { "pan", "Pan and Level" }, { "buttons", "Mute, Solo and Mono" }, { "fader", "Fader and Meter" }, { "inserts", "Inserts" } },
                  {}, false, { "fader" } },
                { "tracks", "Track Headers", "mute solo arm automation mode fx",
                  { { "mute", "Mute" }, { "solo", "Solo" }, { "arm", "Record Arm" }, { "automation", "Automation" },
                    { "mode", "Automation Mode" }, { "fx", "Plugins" } }, {}, false, {} } };
        }();
        return all[(size_t) place];
    }

    inline const Item* findItem (Place place, const juce::String& id)
    {
        for (auto& i : infoOf (place).items) if (i.id == id) return &i;
        return nullptr;
    }

    /** Only what the place knows, each thing once, with no gaps left over. */
    inline juce::StringArray clean (Place place, const juce::String& text)
    {
        auto& info = infoOf (place);
        juce::StringArray out, seen;
        int parts = 1;
        auto isBreak = [] (const juce::String& t) { return t == "-" || t == "|"; };
        for (auto& t : juce::StringArray::fromTokens (text.substring (0, 8000), " ", {}))
        {
            if (t == "-")
            {
                if (info.gaps && ! out.isEmpty() && ! isBreak (out[out.size() - 1])) out.add (t);
            }
            else if (t == "|")
            {
                if (parts < info.parts.size())
                {
                    if (! out.isEmpty() && out[out.size() - 1] == "-") out.remove (out.size() - 1);
                    out.add (t);
                    ++parts;
                }
            }
            else if (findItem (place, t) != nullptr && seen.addIfNotAlreadyThere (t))
                out.add (t);
        }
        if (! out.isEmpty() && out[out.size() - 1] == "-") out.remove (out.size() - 1);
        for (auto& t : info.needed) if (! seen.contains (t)) out.add (t);
        for (; parts < info.parts.size(); ++parts) out.add ("|");
        return out;
    }

    namespace Detail
    {
        inline juce::StringArray& now (Place place)
        {
            static std::map<Place, juce::StringArray> all;
            auto it = all.find (place);
            if (it == all.end()) it = all.emplace (place, clean (place, infoOf (place).standard)).first;
            return it->second;
        }
    }

    /** What the place shows now, gaps and part marks included. */
    inline const juce::StringArray& get (Place place)                  { return Detail::now (place); }
    inline juce::String toText (Place place)                           { return get (place).joinIntoString (" "); }
    inline bool shows (Place place, const juce::String& id)            { return get (place).contains (id); }
    inline bool isStandard (Place place)                               { return get (place) == clean (place, infoOf (place).standard); }
    inline void set (Place place, const juce::String& text)            { Detail::now (place) = clean (place, text); }
    inline void reset()                                                { for (auto p : kPlaces) set (p, infoOf (p).standard); }
}
