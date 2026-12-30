#pragma once
#include <JuceHeader.h>

/** The plugins the user marked as favourites, and those added last. Kept in the
    user settings, one per line as "plugin:<identifier>", so that favourites can
    also hold other things later (milestone 9: samples and loops). */
namespace PluginLists
{
    inline constexpr const char* favouritesKey = "browserFavourites";
    inline constexpr const char* recentKey     = "browserRecent";
    inline constexpr int maxRecent = 8;

    inline juce::String idOf (const juce::PluginDescription& d)   { return "plugin:" + d.createIdentifierString(); }

    inline juce::StringArray load (const juce::PropertiesFile& settings, const char* key)
    {
        auto lines = juce::StringArray::fromLines (settings.getValue (key));
        lines.removeEmptyStrings();
        return lines;
    }

    inline bool isFavourite (const juce::PropertiesFile& settings, const juce::PluginDescription& d)
    {
        return load (settings, favouritesKey).contains (idOf (d));
    }

    inline void setFavourite (juce::PropertiesFile& settings, const juce::PluginDescription& d, bool on)
    {
        auto lines = load (settings, favouritesKey);
        lines.removeString (idOf (d));
        if (on) lines.add (idOf (d));
        settings.setValue (favouritesKey, lines.joinIntoString ("\n"));
    }

    /** The last one first. */
    inline void addRecent (juce::PropertiesFile& settings, const juce::PluginDescription& d)
    {
        auto lines = load (settings, recentKey);
        lines.removeString (idOf (d));
        lines.insert (0, idOf (d));
        lines.removeRange (maxRecent, lines.size());
        settings.setValue (recentKey, lines.joinIntoString ("\n"));
    }

    inline void clearRecent (juce::PropertiesFile& settings)   { settings.setValue (recentKey, ""); }
}
