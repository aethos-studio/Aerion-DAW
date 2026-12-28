#pragma once
#include <JuceHeader.h>

/** Up to v0.5.6 the plugin scan took the plugin list's own file for its note of
    the plugin being tried. Each start added every line of that file to the list
    of plugins that failed, which grew to tens of megabytes. */
namespace PluginListCleanup
{
    /** A failed plugin is a path or an identifier, never a line of XML. */
    inline bool isLineOfAFile (const juce::String& entry)
    {
        return entry.trim() != entry || entry.isEmpty() || entry.containsAnyOf ("<>\"");
    }

    /** Takes such lines out of the list and returns how many there were. */
    inline int run (juce::KnownPluginList& list)
    {
        juce::StringArray good;
        const int before = list.getBlacklistedFiles().size();
        for (auto& entry : list.getBlacklistedFiles())
            if (! isLineOfAFile (entry))
                good.add (entry);
        if (good.size() == before)
            return 0;
        list.clearBlacklistedFiles();
        for (auto& entry : good)
            list.addToBlacklist (entry);
        return before - good.size();
    }
}
