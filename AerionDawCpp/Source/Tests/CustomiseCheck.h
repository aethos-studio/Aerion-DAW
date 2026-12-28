#pragma once

#include "../Views/CustomisePanels.h"
#include "../Views/WorkspaceChooser.h"

/** What panels show, how Aerion behaves, and workspaces for users of other DAWs. */
inline int runCustomiseChecks()
{
    using namespace Aerion;
    using Arrangement::Place;
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };

    bool own = true;
    for (auto p : Arrangement::kPlaces)
        own = own && Arrangement::clean (p, Arrangement::infoOf (p).standard).joinIntoString (" ") == Arrangement::infoOf (p).standard;
    check ("Aerion's own arrangements are tidy", own, "5 places");
    check ("Damaged arrangements are repaired",
           Arrangement::clean (Place::toolbar, "- - tool.select tool.select nonsense - | - edit.undo - | | |").joinIntoString (" ")
               == "tool.select | edit.undo |"
             && Arrangement::clean (Place::mixer, "pan").joinIntoString (" ") == "pan fader"
             && Arrangement::clean (Place::inspector, {}).isEmpty(), Arrangement::clean (Place::mixer, "pan").joinIntoString (" "));

    {
        ArrangementEditor editor (Place::toolbar, {});
        editor.setSize (680, 480);
        editor.add ("file.export", 1);
        const bool added = Arrangement::toText (Place::toolbar).startsWith ("file.export view.inspector");
        editor.moveRow (1, 3);
        const bool moved = Arrangement::toText (Place::toolbar).startsWith ("view.inspector file.export");
        editor.remove (2);
        check ("Buttons are added, moved and removed", added && moved && Arrangement::isStandard (Place::toolbar), "Export Mixdown");

        ArrangementEditor strips (Place::mixer, {});
        strips.remove (2);
        check ("A strip keeps its fader", Arrangement::isStandard (Place::mixer), "Fader");
    }

    {
        Behaviour::Values v;
        const bool known = Behaviour::put (v, "wheel.plain", "zoomTime"), unknown = Behaviour::put (v, "wheel.plain", "format c:") || Behaviour::put (v, "x", "y");
        const auto back = Behaviour::fromXml (*Behaviour::toXml (v));
        const bool reset = Behaviour::put (v, "wheel.plain", "tracks") && v.empty();
        check ("Behaviour is saved and checked", known && ! unknown && back.size() == 1 && back.at ("wheel.plain") == "zoomTime" && reset, "wheel.plain");
    }

    {
        const auto& all = Workspace::profilesForUsers();
        bool whole = all.size() == 7;
        juce::StringArray problems;
        for (auto& p : all)
        {
            for (auto part : { Workspace::Part::panels, Workspace::Part::buttons, Workspace::Part::keys, Workspace::Part::behaviour })
                whole = whole && p.has (part);
            // Nothing misspelt: tidying must not change it.
            for (auto& [place, text] : p.buttons)
                if (Arrangement::clean (place, text).joinIntoString (" ") != text) problems.add (p.name + ": " + Arrangement::infoOf (place).name);
            for (auto& [id, choice] : *p.behaviour)
            {
                Behaviour::Values v;
                if (! Behaviour::put (v, id, choice) || v.empty()) problems.add (p.name + ": " + id);
            }
            if (! p.layout->isShown (Workspace::Panel::timeline) || ! p.layout->isShown (Workspace::Panel::toolbar)) problems.add (p.name + ": panels");
        }
        check ("Workspaces for users of other DAWs are whole", whole && problems.isEmpty(), problems.isEmpty() ? "7" : problems.joinIntoString (", "));

        const juce::TemporaryFile file (Workspace::kProfileFileType);
        auto sent = all[4];
        sent.theme = Theme::builtInThemes()[1];
        const bool written = Workspace::saveProfile (sent, file.getFile());
        const auto got = Workspace::loadProfile (file.getFile());
        AerionKeymap a, b;
        a.restore (*sent.keys);
        if (got && got->keys) b.restore (*got->keys);
        check ("A workspace survives export and import",
               written && got && got->name == sent.name && got->buttons == sent.buttons && got->behaviour == sent.behaviour
                 && got->layout && got->layout->toTree().isEquivalentTo (sent.layout->toTree())
                 && got->theme && got->theme->sameColours (*sent.theme) && a.toXml()->isEquivalentTo (b.toXml().get(), true), sent.name);
        file.getFile().replaceWithText ("<AerionWorkspace><Buttons of='toolbar' show='rm -rf'/><Script>x</Script></AerionWorkspace>");
        const auto odd = Workspace::loadProfile (file.getFile());
        file.getFile().replaceWithText ("<html/>");
        check ("Files that are no workspace change nothing", odd && odd->buttons.at (Place::toolbar) == "| |" && ! odd->layout
                   && ! Workspace::loadProfile (file.getFile()), "2 files");

        Workspace::Profile used;
        WorkspaceChooser chooser (all, "x", [&] (const Workspace::Profile& p) { used = p; });
        chooser.choose (1);
        chooser.setTicked (Workspace::Part::keys, false);
        used = chooser.chosenParts();
        check ("Parts of a workspace can be left out", used.has (Workspace::Part::panels) && ! used.has (Workspace::Part::keys), used.name);
    }
    Arrangement::reset();
    return failures;
}
