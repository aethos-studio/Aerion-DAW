#include "Profile.h"

namespace Aerion::Workspace
{
    const std::vector<Profile>& profilesForUsers()
    {
        static const std::vector<Profile> all = []
        {
            using Arrangement::Place;
            using Side = Layout::Side;
            std::vector<Profile> list;

            auto add = [&list] (const char* keymapId, Layout layout, const juce::String& toolbar, Behaviour::Values behaviour)
            {
                auto* preset = AerionKeymapPreset::find (keymapId);
                jassert (preset != nullptr);
                Profile p (preset == nullptr ? juce::String (keymapId) : list.empty() ? juce::String ("Aerion") : "For " + juce::String (preset->name) + " users",
                           std::move (layout));
                for (auto place : Arrangement::kPlaces) p.buttons[place] = Arrangement::infoOf (place).standard;
                if (toolbar.isNotEmpty()) p.buttons[Place::toolbar] = toolbar;
                AerionKeymap keys;
                keys.applyPreset (keymapId);
                p.keys = keys.toXml();
                p.behaviour = std::move (behaviour);
                list.push_back (std::move (p));
            };

            add ("aerion", {}, {}, {});

            // A small Mixer below, both sides open.
            {
                Layout l;
                l.setSize (Panel::mixer, 240);
                add ("cubase", l,
                     "view.inspector - edit.undo edit.redo | tool.select tool.razor tool.erase tool.draw tool.mute tool.comp - "
                     "edit.snap grid quantizeStep clip.quantize - transport.follow audio.autoCrossfade view.automation edit.ripple - "
                     "transport.punch transport.metronome countIn | view.fitProject view.zoomToLoop - audio.delayCompensation - view.browser",
                     {});
            }
            // The transport above, no side panels, the Mixer below.
            {
                Layout l;
                l.moveToEdge (Panel::transport, Side::above);
                l.setFolded (Panel::browser, true);
                l.setFolded (Panel::inspector, true);
                add ("protools", l,
                     "view.inspector - edit.undo edit.redo | edit.ripple edit.snap grid - tool.select tool.razor tool.draw tool.erase tool.mute tool.comp - "
                     "view.fitProject view.zoomToLoop - transport.follow view.automation audio.autoCrossfade - transport.punch transport.metronome countIn | "
                     "quantizeStep clip.quantize - audio.delayCompensation - view.browser",
                     { { "wheel.alt", "zoomTime" }, { "click.empty", "playhead" }, { "stop", "return" } });
            }
            // The transport above, the Inspector beside the tracks, editors folded away.
            {
                Layout l;
                l.moveToEdge (Panel::transport, Side::above);
                l.setFolded (Panel::mixer, true);
                add ("logic", l,
                     "view.inspector view.refract - edit.undo edit.redo | tool.select tool.draw tool.erase tool.razor tool.mute tool.comp - "
                     "edit.snap grid quantizeStep clip.quantize - transport.follow audio.autoCrossfade view.automation edit.ripple - "
                     "transport.punch transport.metronome countIn | view.fitProject view.zoomToLoop - audio.delayCompensation - view.browser",
                     { { "wheel.alt", "zoomTime" } });
            }
            // Browser on the left, the plugins of the track below, no Inspector.
            {
                Layout l;
                l.moveToEdge (Panel::transport, Side::above);
                l.setFolded (Panel::inspector, true);
                l.moveToEdge (Panel::browser, Side::left);
                l.move (Panel::inserts, Panel::mixer, Side::tab);
                l.setHidden (Panel::inserts, false);
                l.setActive (Panel::inserts);
                l.setSize (Panel::mixer, 260);
                add ("ableton", l,
                     "view.browser - edit.undo edit.redo | tool.select tool.draw tool.razor tool.erase tool.mute - grid edit.snap quantizeStep clip.quantize - "
                     "transport.follow view.automation - transport.punch transport.metronome countIn | view.fitProject view.zoomToLoop - view.inspector",
                     { { "wheel.alt", "zoomTracks" }, { "click.empty", "playhead" }, { "stop", "return" }, { "grid.new", "adaptive" } });
            }
            {
                Layout l;
                l.setSize (Panel::mixer, 280);
                add ("studioone", l,
                     "view.inspector - edit.undo edit.redo | tool.select tool.razor tool.erase tool.draw tool.mute tool.comp - "
                     "quantizeStep clip.quantize grid edit.snap - transport.follow audio.autoCrossfade edit.ripple view.automation - "
                     "transport.punch transport.metronome countIn | view.fitProject view.zoomToLoop - audio.delayCompensation - view.browser",
                     { { "grid.new", "adaptive" } });
            }
            // Tracks and Mixer over the whole width.
            {
                Layout l;
                l.setFolded (Panel::inspector, true);
                l.setFolded (Panel::browser, true);
                l.setSize (Panel::mixer, 300);
                add ("reaper", l,
                     "edit.undo edit.redo - transport.metronome audio.autoCrossfade view.automation edit.ripple edit.snap grid | "
                     "tool.select tool.razor tool.draw tool.erase tool.mute tool.comp - quantizeStep clip.quantize - transport.follow transport.punch countIn | "
                     "view.fitProject view.zoomToLoop - view.inspector view.browser",
                     { { "wheel.plain", "zoomTime" }, { "wheel.command", "zoomTracks" }, { "wheel.alt", "time" }, { "wheel.shift", "tracks" },
                       { "click.empty", "playhead" }, { "stop", "return" } });
            }
            return list;
        }();
        return all;
    }
}
