#pragma once
#include <JuceHeader.h>

/** The user's presets for plugins of other makers: the whole state of the plugin, as it
    gives it to a project, in one file each, next to the presets of Aerion's own. */
namespace Aerion::PluginStates
{
    juce::File folderFor (const juce::PluginDescription&);
    juce::StringArray names (const juce::PluginDescription&);
    juce::Result save (juce::AudioPluginInstance&, const juce::String& name);   // replaces one of that name
    juce::Result load (juce::AudioPluginInstance&, const juce::String& name);
}
