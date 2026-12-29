#pragma once
#include "../AudioEngine.h"
#include "../ProcessExit.h"
#include "MessagePump.h"
#include "../Assistant/AssistantTools.h"
#include "../Assistant/PluginWindowUse.h"

/** AerionBench --plugin-window=<plugin file>,<folder>[,<file with a list of actions>]: a plugin of
    another maker the way Refract meets it: added, seen, used, its settings kept and brought back.
    With actions it moves the real mouse. */
namespace PluginWindowCheck
{
    inline int run (const juce::File& pluginFile, const juce::File& dir, const juce::File& actions)
    {
        using namespace Aerion::Assistant;

        AudioEngineManager engine;
        auto& pm = engine.getEngine().getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : pm.pluginFormatManager.getFormats()) if (f->fileMightContainThisPluginType (pluginFile.getFullPathName())) f->findAllTypesForFile (found, pluginFile.getFullPathName());
        if (found.isEmpty()) { std::cout << "no plugin in " << pluginFile.getFullPathName() << std::endl; return 1; }
        pm.knownPluginList.addType (*found[0]);
        dir.createDirectory();

        ToolResult got; int asked = 0, pictures = 0;
        const Confirm yes = [&] (const juce::String& t, const juce::String&, const juce::String&, std::function<void (bool)> done) { ++asked; std::cout << "asks: " << t << std::endl; done (true); };
        auto tool = [&] (const juce::String& name, const juce::var& args)
        {
            juce::WaitableEvent answered;
            const auto start = juce::Time::getMillisecondCounter();
            juce::MessageManager::callAsync ([&] { runTool (engine, name, args, yes, [&] (ToolResult r) { got = std::move (r); answered.signal(); }); });
            if (! answered.wait (40000)) { std::cout << name << " never answered" << std::endl; ProcessExit::endNow (1); }
            std::cout << name << (got.isError ? " ERROR " : " ") << juce::String (juce::Time::getMillisecondCounter() - start) << " ms " << got.text.substring (0, 300) << std::endl;
            if (! got.picture.isEmpty()) dir.getChildFile (pluginFile.getFileNameWithoutExtension() + "-" + juce::String (++pictures) + ".jpg").replaceWithData (got.picture.getData(), got.picture.getSize());
            return juce::JSON::parse (got.text);
        };
        auto args = [] (std::initializer_list<std::pair<const char*, juce::var>> list) { auto* o = new juce::DynamicObject(); for (auto& [k, v] : list) o->setProperty (k, v); return juce::var (o); };
        // From a thread of its own, as in Aerion: a menu of a plugin keeps the message thread to itself.
        std::atomic<bool> finished { false };
        juce::Thread::launch ([&]
        {
        const auto track = tool ("add_track", args ({ { "type", "audio" }, { "name", "Test" } }))["id"];
        const auto added = tool ("add_plugin", args ({ { "track_id", track }, { "plugin_id", found[0]->createIdentifierString() } }));
        const auto id = (added["plugins"].isArray() ? added["plugins"] : added["track"]["plugins"])[0]["id"];
        tool ("get_plugin_presets", args ({ { "plugin_id", id } }));
        tool ("save_plugin_preset", args ({ { "plugin_id", id }, { "name", "Before" } }));
        tool ("look_at_plugin", args ({ { "plugin_id", id } }));
        const auto todo = juce::JSON::parse (actions);
        if (todo.isArray())
            for (auto& step : *todo.getArray())   // a list of lists: a picture after each
                tool ("use_plugin_window", args ({ { "plugin_id", id }, { "actions", step } }));
        const auto back = tool ("load_plugin_preset", args ({ { "plugin_id", id }, { "preset", "before" } }));
        tool ("look_at_plugin", args ({ { "plugin_id", id } }));
        finished = true;
        });
        while (! finished) pumpMessages (20);
        std::cout << "asked " << asked << " times" << std::endl;
        std::cout.flush();
        ProcessExit::endNow (got.isError ? 1 : 0);   // some plugins never let go
        return 0;
    }
}
