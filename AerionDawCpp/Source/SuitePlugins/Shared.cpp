#include "Shared.h"
#include <map>

namespace Devices::Shared
{
    juce::File folder()
    {
        // <suite>/X.vst3/Contents/<system>/X
        auto f = juce::File::getSpecialLocation (juce::File::currentExecutableFile);
        for (int i = 0; i < 4; ++i) f = f.getParentDirectory();
        return f.getChildFile ("Shared");
    }

    juce::File sounds()
    {
        auto there = [] (const juce::File& f) { return f.getChildFile ("sounds.json").existsAsFile(); };
        const auto own = folder().getChildFile ("Sounds");
        if (there (own)) return own;
        const auto place = folder().getChildFile ("Sounds.txt").loadFileAsString().trim();
        if (juce::File::isAbsolutePath (place) && there (juce::File (place))) return juce::File (place);
       #if JUCE_MAC
        if (const juce::File app ("/Applications/Aerion DAW.app/Contents/Resources/Sounds"); there (app)) return app;
       #elif JUCE_LINUX
        if (const juce::File app ("/opt/aerion-daw/Sounds"); there (app)) return app;
       #endif
        return own;
    }
}

// In Aerion the pictures are inside the program (AerionSuitePictures). Here they are files.
namespace SuiteArt
{
    const char* getNamedResource (const char* name, int& size);
    const char* getNamedResource (const char* name, int& size)
    {
        static std::map<juce::String, juce::MemoryBlock> loaded;   // message thread only
        const juce::String wanted (name);
        auto found = loaded.find (wanted);
        if (found == loaded.end())
        {
            juce::MemoryBlock data;
            for (auto& f : Devices::Shared::folder().getChildFile ("Pictures").findChildFiles (juce::File::findFiles, false))
                if (f.getFileName().replaceCharacters (".", "_").removeCharacters ("-") == wanted) { f.loadFileAsData (data); break; }
            found = loaded.emplace (wanted, std::move (data)).first;
        }
        size = (int) found->second.getSize();
        return size > 0 ? static_cast<const char*> (found->second.getData()) : nullptr;
    }
}
