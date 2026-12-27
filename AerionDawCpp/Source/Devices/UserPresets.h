#pragma once
#include "Device.h"

/** The user's own presets for Aerion's plugins: one small file each, in a folder per
    plugin, so every project can use them. A device lists them after its built-in ones. */
namespace Devices::UserPresets
{
    int count (const juce::String& deviceId);
    juce::String nameOf (const juce::String& deviceId, int index);
    /** Capitals do not matter. -1 if there is none. */
    int indexOf (const juce::String& deviceId, const juce::String& name);
    /** The saved settings, as Device::getSettings made them. Null if there is none. */
    std::shared_ptr<const juce::XmlElement> settingsOf (const juce::String& deviceId, int index);

    /** Saves the device's settings, replacing a preset of its own with that name, and
        makes it the device's current preset. */
    juce::Result save (Device&, const juce::String& name);
    bool remove (const juce::String& deviceId, const juce::String& name);
    /** Looks at the folder again: files may have been copied in. */
    void refresh (const juce::String& deviceId);

    juce::File folderFor (const juce::String& deviceId);
    inline juce::File otherFolder;   // for tests
}
