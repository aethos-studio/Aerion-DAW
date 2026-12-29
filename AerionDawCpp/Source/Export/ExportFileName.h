#pragma once
#include <juce_core/juce_core.h>

/** The file an export is written to. The name may come from a song or track title
    ("AC/DC?", "*Intro*"), so what a file name cannot hold is replaced. A file that is
    already there is kept: the new one gets a number. `extension` starts with a dot. */
inline juce::File exportFileFor (const juce::File& folder, juce::String name, const juce::String& extension)
{
    name = name.trim();
    if (name.endsWithIgnoreCase (extension))
        name = name.dropLastCharacters (extension.length());

    juce::String clean;
    for (auto p = name.getCharPointer(); ! p.isEmpty();)
    {
        const auto c = p.getAndAdvance();
        if (c < 32 || juce::String ("*?\"<>").containsChar (c)) continue;
        clean += juce::String ("/\\:|").containsChar (c) ? juce::juce_wchar ('-') : c;
    }
    clean = clean.substring (0, 180).trim().trimCharactersAtEnd (". ");
    if (clean.isEmpty())
        clean = "render";

    // Not withFileExtension: a name such as "Intro_0.000s-12.500s_2026-12-29" has dots of its own.
    return juce::File (folder.getFullPathName() + juce::File::getSeparatorString() + clean + extension).getNonexistentSibling();
}
