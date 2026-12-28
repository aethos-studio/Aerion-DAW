#pragma once
#include "Arrangement.h"
#include "LayoutModel.h"
#include "../Behaviour.h"
#include "../UI/Themes.h"

// A workspace: where the panels are and, if it says so, what they show, the
// keys, how Aerion behaves and its colours. Saved ones hold only the panels;
// those for users of other DAWs and shared files hold more. Settings only.
namespace Aerion::Workspace
{
    enum class Part { panels, buttons, keys, behaviour, theme };

    inline const char* getPartName (Part p)
    {
        switch (p)
        {
            case Part::panels:    return "Where the panels are";
            case Part::buttons:   return "Toolbar, transport and track buttons";
            case Part::keys:      return "Keyboard shortcuts";
            case Part::behaviour: return "Mouse and playback";
            case Part::theme:     return "Theme";
        }
        return "";
    }

    struct Profile
    {
        juce::String name;
        std::optional<Layout> layout;
        std::map<Arrangement::Place, juce::String> buttons;
        std::shared_ptr<juce::XmlElement> keys;               // as AerionKeymap saves them
        std::optional<Behaviour::Values> behaviour;
        std::optional<Theme::Palette> theme;

        Profile() = default;
        Profile (juce::String n, std::optional<Layout> l) : name (std::move (n)), layout (std::move (l)) {}

        bool has (Part p) const
        {
            switch (p)
            {
                case Part::panels:    return layout.has_value();
                case Part::buttons:   return ! buttons.empty();
                case Part::keys:      return keys != nullptr;
                case Part::behaviour: return behaviour.has_value();
                case Part::theme:     return theme.has_value();
            }
            return false;
        }

        /** Its parts, below an element that names it. */
        void addTo (juce::XmlElement& xml) const
        {
            xml.setAttribute ("name", name);
            if (layout) xml.addChildElement (layout->toTree().createXml().release());
            for (auto& [place, text] : buttons)
            {
                auto* e = xml.createNewChildElement ("Buttons");
                e->setAttribute ("of", Arrangement::infoOf (place).id);
                e->setAttribute ("show", text);
            }
            if (keys != nullptr) xml.addChildElement (new juce::XmlElement (*keys));
            if (behaviour)       xml.addChildElement (Behaviour::toXml (*behaviour).release());
            if (theme)           xml.addChildElement (theme->toXml().release());
        }

        /** Reads the parts it knows; whatever is damaged or unknown is left out. */
        static Profile fromParent (const juce::XmlElement& xml)
        {
            Profile p;
            p.name = xml.getStringAttribute ("name").trim().substring (0, 60);
            for (auto* e : xml.getChildIterator())
            {
                if (e->hasTagName ("Buttons"))
                {
                    for (auto place : Arrangement::kPlaces)
                        if (Arrangement::infoOf (place).id == e->getStringAttribute ("of"))
                            p.buttons[place] = Arrangement::clean (place, e->getStringAttribute ("show")).joinIntoString (" ");
                }
                else if (e->hasTagName ("keymap"))      p.keys = std::make_shared<juce::XmlElement> (*e);
                else if (e->hasTagName ("Behaviour"))   p.behaviour = Behaviour::fromXml (*e);
                else if (auto t = Theme::Palette::fromXml (*e)) p.theme = std::move (t);
                else if (! p.layout)                    p.layout = Layout::fromTree (juce::ValueTree::fromXml (*e));
            }
            return p;
        }
    };

    inline constexpr const char* kProfileFileType = ".aerionworkspace";

    inline bool saveProfile (const Profile& p, const juce::File& file)
    {
        juce::XmlElement xml ("AerionWorkspace");
        xml.setAttribute ("version", 1);
        p.addTo (xml);
        // Ctrl here is Cmd on a Mac: "command" means either.
       #if ! JUCE_MAC
        if (auto* keys = xml.getChildByName ("keymap"))
            for (auto* e : keys->getChildIterator())
                e->setAttribute ("key", e->getStringAttribute ("key").replace ("ctrl", "command"));
       #endif
        return xml.writeTo (file);
    }

    /** Nothing if the file is not a workspace or holds none of its parts. */
    inline std::optional<Profile> loadProfile (const juce::File& file)
    {
        if (file.getSize() > 1024 * 1024) return {};
        const auto xml = juce::XmlDocument::parse (file);
        if (xml == nullptr || ! xml->hasTagName ("AerionWorkspace")) return {};
        auto p = Profile::fromParent (*xml);
        if (p.name.isEmpty()) p.name = file.getFileNameWithoutExtension();
        for (auto part : { Part::panels, Part::buttons, Part::keys, Part::behaviour, Part::theme })
            if (p.has (part)) return p;
        return {};
    }

    /** Aerion's own workspace and those for users of other DAWs: Aerion's panels,
        arranged the way these users expect. The keys are the keymap presets. */
    const std::vector<Profile>& profilesForUsers();
}
