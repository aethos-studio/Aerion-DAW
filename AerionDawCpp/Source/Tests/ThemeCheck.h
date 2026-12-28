#pragma once

#include "../Views/ThemeEditor.h"

/** Themes: files, colours that components keep, readable text, the editor. */
inline int runThemeChecks()
{
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };
    const auto before = Theme::current();
    const juce::TemporaryFile folder;
    const juce::ScopedValueSetter<juce::File> other (Theme::otherThemeFolder, folder.getFile());
    auto& themes = Theme::builtInThemes();

    juce::StringArray problems;
    for (auto& t : themes)
        for (auto& p : Theme::problemsIn (t)) problems.add (t.name + ": " + p);
    check ("Aerion's themes are easy to read", problems.isEmpty(), problems.isEmpty() ? "3 themes" : problems.joinIntoString (" "));

    {
        Theme::setColours (themes[0]);
        juce::Component parent;
        juce::TextEditor box;
        parent.addAndMakeVisible (box);
        box.setColour (juce::TextEditor::textColourId, Theme::textMain);
        box.setColour (juce::TextEditor::backgroundColourId, Theme::accent.withAlpha (0.5f));
        box.setColour (juce::TextEditor::outlineColourId, juce::Colour (0xff123456));
        juce::Component hardware;
        hardware.getProperties().set (Theme::kFixedColours, true);
        hardware.setColour (1, Theme::accent);
        parent.addAndMakeVisible (hardware);

        Theme::setColours (themes[1]);
        Theme::recolour (parent, themes[0], themes[1]);
        check ("Components follow a new theme",
               box.findColour (juce::TextEditor::textColourId) == Theme::textMain
                 && box.findColour (juce::TextEditor::backgroundColourId).withAlpha (1.0f) == Theme::accent
                 && box.findColour (juce::TextEditor::outlineColourId) == juce::Colour (0xff123456)
                 && hardware.findColour (1) == juce::Colour (0xff63b3ed), "text box and plugin window");
    }

    {
        juce::String used;
        ThemeEditorPanel editor (themes[0], [&] (const Theme::Palette& p) { used = p.name; Theme::setColours (p); });
        editor.setColourOf (6, juce::Colours::orange);
        const auto saved = Theme::findTheme (used);
        check ("Changing a colour makes a theme of your own",
               used == "My Dark" && saved && ! saved->builtIn && saved->colours[6] == juce::Colours::orange
                 && Theme::accent == juce::Colours::orange && themes[0].colours[6] != juce::Colours::orange, used);
        check ("Aerion's names stay Aerion's", ! Theme::saveTheme (themes[1]) && Theme::freeThemeName ("My Dark") == "My Dark 2", "Aerion Light");
    }

    juce::XmlElement wrong ("AERIONTHEME");
    wrong.setAttribute ("name", "../x");
    wrong.setAttribute ("accent", "javascript");
    const auto read = Theme::Palette::fromXml (wrong);
    check ("A damaged theme file is repaired", read && read->colours[6] == themes[0].colours[6] && ! read->name.containsAnyOf ("/\\")
                                                 && ! Theme::Palette::fromXml (juce::XmlElement ("OTHER")), read ? read->name : juce::String());
    Theme::setColours (before);
    folder.getFile().deleteRecursively();
    return failures;
}
