#include "PluginStates.h"
#include "../Devices/UserPresets.h"

namespace Aerion::PluginStates
{
    namespace
    {
        constexpr const char* kExtension = ".aerionstate";
        constexpr const char* kTag = "AERIONPLUGINSTATE";

        juce::String legal (const juce::String& s, const char* otherwise)
        {
            const auto n = juce::File::createLegalFileName (s).trim().substring (0, 80);
            return n.isEmpty() || n.containsOnly (".") ? juce::String (otherwise) : n;
        }

        /** The first lines are enough for the name: a sampler's state can be many megabytes. */
        juce::String nameIn (const juce::File& f)
        {
            juce::FileInputStream in (f);
            if (! in.openedOk() || in.readNextLine() != kTag) return {};
            return in.readNextLine().trim();
        }

        juce::File find (const juce::PluginDescription& d, const juce::String& name)
        {
            for (auto& f : folderFor (d).findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension))
                if (nameIn (f).equalsIgnoreCase (name.trim())) return f;
            return {};
        }
    }

    juce::File folderFor (const juce::PluginDescription& d)
    {
        // The number tells apart plugins of the same name, and a VST3 from its VST.
        return Devices::UserPresets::folderFor ("Other Plugins").getChildFile (legal (d.name, "Plugin") + " " + juce::String::toHexString (d.uniqueId) + " " + legal (d.pluginFormatName, "Plugin"));
    }

    juce::StringArray names (const juce::PluginDescription& d)
    {
        juce::StringArray out;
        for (auto& f : folderFor (d).findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension))
            if (const auto n = nameIn (f); n.isNotEmpty()) out.add (n);
        out.sortNatural();
        return out;
    }

    juce::Result save (juce::AudioPluginInstance& plugin, const juce::String& wanted)
    {
        const auto name = wanted.trim().substring (0, 60).trim();
        if (name.isEmpty() || name.containsAnyOf ("\r\n")) return juce::Result::fail ("The preset needs a name.");
        juce::MemoryBlock state;
        plugin.getStateInformation (state);
        if (state.isEmpty()) return juce::Result::fail ("The plugin did not give its settings.");

        const auto d = plugin.getPluginDescription();
        const auto folder = folderFor (d);
        if (! folder.isDirectory() && folder.createDirectory().failed()) return juce::Result::fail ("The preset folder could not be made.");
        auto file = find (d, name);
        if (file == juce::File()) file = folder.getNonexistentChildFile (legal (name, "Preset"), kExtension, true);

        juce::TemporaryFile temp (file);   // a crash leaves the earlier one
        {
            juce::FileOutputStream out (temp.getFile());
            if (! out.openedOk()) return juce::Result::fail ("The preset could not be written to disk.");
            out << kTag << "\n" << name << "\n" << juce::String (state.getSize()) << "\n";
            { juce::GZIPCompressorOutputStream packed (out, 6); packed.write (state.getData(), state.getSize()); }
            out.flush();
            if (out.getStatus().failed()) return juce::Result::fail ("The preset could not be written to disk.");
        }
        return temp.overwriteTargetFileWithTemporary() ? juce::Result::ok() : juce::Result::fail ("The preset could not be written to disk.");
    }

    juce::Result load (juce::AudioPluginInstance& plugin, const juce::String& name)
    {
        const auto file = find (plugin.getPluginDescription(), name);
        juce::FileInputStream in (file);
        if (file == juce::File() || ! in.openedOk()) return juce::Result::fail ("There is no preset \"" + name + "\".");
        in.readNextLine(); in.readNextLine();
        const auto size = in.readNextLine().getLargeIntValue();
        juce::MemoryBlock state;
        juce::GZIPDecompressorInputStream packed (in);
        if (size <= 0 || size > 1024LL * 1024 * 1024 || (packed.readIntoMemoryBlock (state, (ssize_t) size), (juce::int64) state.getSize() != size))
            return juce::Result::fail ("The preset \"" + name + "\" is damaged.");
        plugin.setStateInformation (state.getData(), (int) state.getSize());
        return juce::Result::ok();
    }
}
