#pragma once
#include <JuceHeader.h>
#include <array>
#include "ThemeTokens.h"

//==============================================================================
// Themes: a name and a colour for every token in ThemeTokens.h. Applying one
// changes the tokens, moves the colours components were given to the new ones,
// and lets caches of drawn pixels know (Theme::generation). Aerion's own themes
// are fixed; the user's are small files in the user's settings folder.
//==============================================================================
namespace Theme
{
    struct Token { const char* id; const char* name; juce::Colour* colour; };

    inline const std::array<Token, 15> tokens { {
        { "bgBase",      "Background",          &bgBase },
        { "bgPanel",     "Panels",              &bgPanel },
        { "surface",     "Buttons and fields",  &surface },
        { "border",      "Lines",               &border },
        { "textMain",    "Text",                &textMain },
        { "textMuted",   "Secondary text",      &textMuted },
        { "accent",      "Accent",              &accent },
        { "active",      "Switched on",         &active },
        { "playhead",    "Playhead",            &playhead },
        { "menuFill",    "Menus",               &menuFill },
        { "display",     "Transport displays",  &display },
        { "meterGreen",  "Meter: normal",       &meterGreen },
        { "meterYellow", "Meter: loud",         &meterYellow },
        { "meterRed",    "Meter: too loud",     &meterRed },
        { "recordRed",   "Record",              &recordRed }
    } };

    struct Palette
    {
        juce::String name;
        bool builtIn = false;
        std::array<juce::Colour, 15> colours;
        std::array<juce::Colour, 12> tracks;

        bool sameColours (const Palette& o) const   { return colours == o.colours && tracks == o.tracks; }

        juce::Colour get (const juce::Colour& token) const
        {
            for (size_t i = 0; i < tokens.size(); ++i)
                if (tokens[i].colour == &token) return colours[i];
            return {};
        }

        std::unique_ptr<juce::XmlElement> toXml() const
        {
            auto xml = std::make_unique<juce::XmlElement> ("AERIONTHEME");
            xml->setAttribute ("name", name);
            for (size_t i = 0; i < tokens.size(); ++i)
                xml->setAttribute (tokens[i].id, colours[i].toDisplayString (false));
            for (size_t i = 0; i < tracks.size(); ++i)
                xml->setAttribute ("track" + juce::String ((int) i + 1), tracks[i].toDisplayString (false));
            return xml;
        }

        /** Colours that are missing or no colour are taken from Aerion Dark. */
        static std::optional<Palette> fromXml (const juce::XmlElement& xml);
    };

    static_assert (std::tuple_size_v<decltype (Palette::tracks)> == (size_t) numTrackColours);

    inline const std::vector<Palette>& builtInThemes()
    {
        static const std::vector<Palette> themes = []
        {
            auto make = [] (const char* name, std::array<juce::uint32, 15> c, std::array<juce::uint32, 12> t)
            {
                Palette p;
                p.name = name;
                p.builtIn = true;
                for (size_t i = 0; i < c.size(); ++i) p.colours[i] = juce::Colour (0xff000000u | c[i]);
                for (size_t i = 0; i < t.size(); ++i) p.tracks[i]  = juce::Colour (0xff000000u | t[i]);
                return p;
            };
            const std::array<juce::uint32, 12> tracks { 0x3b8ad9, 0xdb9c3a, 0x4caf6e, 0x8e6fd8, 0xdc665a, 0x3bb4c4,
                                                        0xd0639e, 0x97b545, 0x5a6fd6, 0xd67b3a, 0x2f9c86, 0x7c8ea3 };
            return std::vector<Palette> {
                make ("Aerion Dark",   { 0x080a0e, 0x11141a, 0x1c212b, 0x2d3748, 0xf0f4f8, 0x8a99a8, 0x63b3ed, 0x3182ce,
                                         0xebf8ff, 0x131820, 0x0a0e15, 0x48bb78, 0xecc94b, 0xf56565, 0xe53e3e }, tracks),
                make ("Aerion Light",  { 0xd9dfe6, 0xeaeef3, 0xf8fafc, 0xaab6c3, 0x15202c, 0x4b5a69, 0x1c6fb8, 0x3a8bd6,
                                         0x12304e, 0xf5f7fa, 0xe3e9ef, 0x2c9a5c, 0xc08a00, 0xd24141, 0xd62f2f }, tracks),
                make ("High Contrast", { 0x000000, 0x0b0b0b, 0x1e1e1e, 0x9a9a9a, 0xffffff, 0xd6d6d6, 0x6fd3ff, 0x1a9cff,
                                         0xffff00, 0x101010, 0x020202, 0x00e676, 0xffe600, 0xff6b6b, 0xff3b3b },
                      { 0x4da3ff, 0xffb52e, 0x3fe07c, 0xb18cff, 0xff7a6b, 0x35e0f2, 0xff7ac2, 0xc6ee4c, 0x8a9bff, 0xff9440, 0x2fd6b5, 0xb4c4d6 })
            };
        }();
        return themes;
    }

    inline std::optional<Palette> Palette::fromXml (const juce::XmlElement& xml)
    {
        if (! xml.hasTagName ("AERIONTHEME"))
            return {};
        auto p = builtInThemes().front();
        p.builtIn = false;
        p.name = juce::File::createLegalFileName (xml.getStringAttribute ("name")).trim().substring (0, 40);
        if (p.name.isEmpty())
            return {};

        auto read = [&xml] (const juce::String& id, juce::Colour& c)
        {
            const auto text = xml.getStringAttribute (id).trim();
            if (text.length() == 6 && text.containsOnly ("0123456789abcdefABCDEF"))
                c = juce::Colour (0xff000000u | (juce::uint32) text.getHexValue32());
        };
        for (size_t i = 0; i < tokens.size(); ++i)   read (tokens[i].id, p.colours[i]);
        for (size_t i = 0; i < p.tracks.size(); ++i) read ("track" + juce::String ((int) i + 1), p.tracks[i]);
        return p;
    }

    /** The colours in use now. */
    inline Palette current()
    {
        Palette p;
        for (size_t i = 0; i < tokens.size(); ++i)   p.colours[i] = *tokens[i].colour;
        for (size_t i = 0; i < p.tracks.size(); ++i) p.tracks[i]  = trackPalette[i].colour;
        return p;
    }

    inline void setColours (const Palette& p)
    {
        for (size_t i = 0; i < tokens.size(); ++i)   *tokens[i].colour = p.colours[i];
        for (size_t i = 0; i < p.tracks.size(); ++i) trackPalette[i].colour = p.tracks[i];
        ++generation();
    }

    /** A component with this property keeps its colours in every theme. */
    inline const juce::Identifier kFixedColours { "aerionFixedColours" };

    //==========================================================================
    /** Text boxes, lists and buttons keep the colours they were given when they
        were made: moves those that are `from`'s to the same token of `to`, in
        `c` and everything in it. */
    inline void recolour (juce::Component& c, const Palette& from, const Palette& to)
    {
        if (c.getProperties().contains (kFixedColours))
            return;

        const juce::String prefix ("jcclr_");   // where juce::Component::setColour keeps them
        auto& properties = c.getProperties();
        std::vector<std::pair<int, juce::Colour>> changes;
        for (int i = 0; i < properties.size(); ++i)
        {
            const auto id = properties.getName (i).toString();
            if (! id.startsWith (prefix))
                continue;
            const juce::Colour now ((juce::uint32) (int) properties.getValueAt (i));
            for (size_t k = 0; k < tokens.size(); ++k)
                if (now.getAlpha() != 0 && now.withAlpha (1.0f) == from.colours[k])
                {
                    changes.push_back ({ id.substring (prefix.length()).getHexValue32(), to.colours[k].withAlpha (now.getAlpha()) });
                    break;
                }
        }
        for (auto& [id, colour] : changes)
            c.setColour (id, colour);

        if (auto* editor = dynamic_cast<juce::TextEditor*> (&c))
            editor->applyColourToAllText (editor->findColour (juce::TextEditor::textColourId));

        for (auto* child : c.getChildren())
            recolour (*child, from, to);
        c.repaint();
    }

    //==========================================================================
    /** How far apart in lightness two colours are, 1 to 21 (WCAG 2). Text needs
        4.5 to be easy to read. */
    inline double contrast (juce::Colour a, juce::Colour b)
    {
        auto luminance = [] (juce::Colour c)
        {
            auto linear = [] (double v) { return v <= 0.04045 ? v / 12.92 : std::pow ((v + 0.055) / 1.055, 2.4); };
            return 0.2126 * linear (c.getFloatRed()) + 0.7152 * linear (c.getFloatGreen()) + 0.0722 * linear (c.getFloatBlue());
        };
        const double x = luminance (a) + 0.05, y = luminance (b) + 0.05;
        return x > y ? x / y : y / x;
    }

    /** What would be hard to read in a theme, in words. */
    inline juce::StringArray problemsIn (const Palette& p)
    {
        juce::StringArray problems;
        for (auto [text, name, least] : { std::tuple { &textMain, "Text", 4.5 }, { &textMuted, "Secondary text", 4.5 }, { &accent, "Accent", 3.0 } })
            for (auto [back, where] : { std::pair { &bgPanel, "panels" }, { &surface, "buttons" }, { &bgBase, "the background" }, { &menuFill, "menus" } })
                if (contrast (p.get (*text), p.get (*back)) < least)
                    problems.add (juce::String (name) + " is hard to read on " + where + ".");
        return problems;
    }

    //==========================================================================
    inline juce::File otherThemeFolder;   // for tests
    inline juce::File themeFolder()
    {
        if (otherThemeFolder != juce::File()) return otherThemeFolder;
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
            #if JUCE_MAC
                .getChildFile ("Application Support")
            #endif
                .getChildFile ("AerionDAW").getChildFile ("Themes");
    }
    inline juce::File fileForTheme (const juce::String& name)
    {
        return themeFolder().getChildFile (juce::File::createLegalFileName (name) + ".aeriontheme");
    }

    inline std::vector<Palette> userThemes()
    {
        std::vector<Palette> themes;
        for (auto& f : themeFolder().findChildFiles (juce::File::findFiles, false, "*.aeriontheme"))
            if (f.getSize() < 64 * 1024)
                if (auto xml = juce::parseXML (f))
                    if (auto p = Palette::fromXml (*xml))
                    {
                        p->name = f.getFileNameWithoutExtension();
                        themes.push_back (*p);
                    }
        std::sort (themes.begin(), themes.end(), [] (auto& a, auto& b) { return a.name.compareNatural (b.name) < 0; });
        return themes;
    }

    inline std::optional<Palette> findTheme (const juce::String& name)
    {
        for (auto& p : builtInThemes()) if (p.name == name) return p;
        for (auto& p : userThemes())    if (p.name == name) return p;
        return {};
    }

    /** False if the file cannot be written, or the name is one of Aerion's. */
    inline bool saveTheme (const Palette& p)
    {
        for (auto& b : builtInThemes())
            if (b.name.equalsIgnoreCase (p.name)) return false;
        const auto file = fileForTheme (p.name);
        return file.getParentDirectory().createDirectory().wasOk() && p.toXml()->writeTo (file);
    }

    /** `name`, or with a number after it if that is taken. */
    inline juce::String freeThemeName (const juce::String& name)
    {
        auto candidate = name;
        for (int i = 2; findTheme (candidate).has_value(); ++i)
            candidate = name + " " + juce::String (i);
        return candidate;
    }
}
