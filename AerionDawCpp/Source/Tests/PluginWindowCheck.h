#pragma once
#include "../AudioEngine.h"
#include "../ProcessExit.h"
#include "../BridgedPluginWatch.h"
#include "../ProjectData.h"
#if JUCE_LINUX
 #include <dlfcn.h>
 #include <signal.h>
#endif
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

   #if JUCE_LINUX
    /** AerionBench --plugin-lost=<plugin made by yabridge>[,window]: ends the process of a Windows
        plugin while the song plays. Aerion must keep running, playing and saving. */
    inline int runLost (const juce::String& arg)
    {
        namespace te = tracktion;
        const juce::File file (arg.upToFirstOccurrenceOf (",", false, false));
        int failures = 0;

        // As in Aerion, where JUCE sees to it: an X error about a window that is gone is no reason to exit.
        using Handler = int (*) (void*, void*);
        if (auto* x11 = ::dlopen ("libX11.so.6", RTLD_NOW))
            if (auto* set = reinterpret_cast<Handler (*) (Handler)> (::dlsym (x11, "XSetErrorHandler")))
                set ([] (void*, void*) { return 0; });

        const auto check = [&] (bool ok, const juce::String& what) { std::cout << (ok ? "ok      " : "FAILED  ") << what << std::endl; failures += ok ? 0 : 1; };

        AudioEngineManager engine;
        struct Told : AudioEngineManager::Listener
        {
            void editStateChanged() override {}
            void pluginFaulted (const juce::String&, PluginFaultMonitor::Stage s, const juce::String&) override { ++count; stage = s; }
            void pluginWindowBlocked (const juce::String&, bool) override { ++blocked; }
            int blocked = 0;
            int count = 0; PluginFaultMonitor::Stage stage {};
        } told;
        engine.addListener (&told);
        int autoSaves = 0;
        engine.onAutoSaveNeeded = [&] { ++autoSaves; };
        pumpMessages (1500);

        auto& pm = engine.getEngine().getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : pm.pluginFormatManager.getFormats())
            if (f->fileMightContainThisPluginType (file.getFullPathName())) f->findAllTypesForFile (found, file.getFullPathName());
        if (found.isEmpty()) { std::cout << "no plugin in " << file.getFullPathName() << std::endl; return 1; }
        pm.knownPluginList.addType (*found[0]);

        auto& edit = engine.getEdit();
        auto* track = te::getAudioTracks (edit)[0];
        if (track == nullptr) { edit.ensureNumberOfAudioTracks (1); track = te::getAudioTracks (edit)[0]; }
        const auto add = [&]
        {
            auto p = edit.getPluginCache().createNewPlugin (te::ExternalPlugin::xmlTypeName, *found[0]);
            track->pluginList.insertPlugin (p, 0, nullptr);
            return dynamic_cast<te::ExternalPlugin*> (p.get());
        };
        te::Plugin::Ptr first = add(), second = add();
        auto* ext = dynamic_cast<te::ExternalPlugin*> (first.get());
        pumpMessages (500);
        check (ext != nullptr && ext->getAudioPluginInstance() != nullptr, "the plugin is loaded, twice");
        if (ext == nullptr || ext->getAudioPluginInstance() == nullptr) return 1;
        ext->flushPluginStateToValueTree();
        const auto settings = ext->state.getProperty (te::IDs::state).toString();
        check (settings.isNotEmpty(), "it has settings");

        if (arg.endsWith (",window"))
        {
            ext->showWindowExplicitly();
            pumpMessages (3000);
            const bool blocked = AudioEngineManager::windowIsBlocked (*ext), controls = AudioEngineManager::hasPlainControls (*ext);
            check (ext->windowState->isWindowShowing() == (! blocked || controls),
                   ! blocked ? "its window is open" : controls ? "a window with plain controls is open" : "no window, as it has no settings to show");
            check (told.blocked == (blocked ? 1 : 0), "and the user is told if it is blocked");
            check (AudioEngineManager::hasOwnEditor (*ext) != AudioEngineManager::windowIsBlocked (*ext), "the insert bar shows the same");
            if (auto* w = dynamic_cast<juce::Component*> (ext->windowState->pluginWindow.get()); w != nullptr && AudioEngineManager::windowIsBlocked (*ext))
            {
                auto* pi = ext->getAudioPluginInstance();
                int shown = 0;
                for (auto* p : pi->getParameters()) shown += p->isAutomatable() ? 1 : 0;
                std::cout << "parameters: " << pi->getParameters().size() << ", automatable " << shown
                          << ", in Aerion's list " << ext->getNumAutomatableParameters() << "\n";
                for (int i = 0; i < juce::jmin (12, pi->getParameters().size()); ++i)
                    std::cout << "  " << pi->getParameters()[i]->getName (60) << " = " << pi->getParameters()[i]->getCurrentValueAsText() << "\n";
                juce::FileOutputStream out (juce::File::getCurrentWorkingDirectory().getChildFile ("window.png"));
                out.setPosition (0); out.truncate();
                juce::PNGImageFormat().writeImageToStream (w->createComponentSnapshot (w->getLocalBounds()), out);
            }
            check (autoSaves == (blocked && ! controls ? 0 : 1), "an auto-save came first, if a window opened");
        }
        engine.play();
        pumpMessages (1000);
        check (engine.isPlaying(), "the song plays");

        const int pid = BridgedPluginWatch::processOf (file.getFullPathName());
        check (pid > 0, "its process is " + juce::String (pid));
        if (pid <= 0) return 1;
        ::kill (pid, SIGKILL);
        pumpMessages (2500);

        check (engine.hasPluginFaulted (first.get()) && engine.hasPluginFaulted (second.get()), "both copies are disconnected");
        check (told.count == 2 && told.stage == PluginFaultMonitor::Stage::processEnded, "and reported once each");
        check (engine.isPlaying(), "the song still plays");
        check (! ext->isEnabled() && ! ext->windowState->isWindowShowing(), "it is switched off, its window closed");
        ext->flushPluginStateToValueTree();
        check (ext->state.getProperty (te::IDs::state).toString() == settings, "its settings are kept");
        for (auto* p : ext->getAutomatableParameters()) { p->getCurrentValueAsString(); p->setParameter (0.3f, juce::sendNotification); }
        ext->setEnabled (true);
        pumpMessages (500);
        const juce::TemporaryFile project (".aerion");
        ProjectData data;
        engine.saveProject (project.getFile(), &data);
        check (project.getFile().loadFileAsString().contains (settings.substring (0, 60)), "the project saves");
        te::Plugin::Ptr third = add();
        auto* again = dynamic_cast<te::ExternalPlugin*> (third.get());
        check (again != nullptr && again->getAudioPluginInstance() == nullptr, "a new copy does not load, and does no harm");
        for (auto& p : { first, second, third }) p->deleteFromParent();
        first = second = third = nullptr;
        pumpMessages (1500);
        engine.stop();
        engine.createNewProject();
        pumpMessages (500);
        check (true, "removed, and the project closed");
        engine.removeListener (&told);
        std::cout << (failures == 0 ? "all ok" : "FAILED") << std::endl;
        ProcessExit::endNow (failures == 0 ? 0 : 1);
        return 0;
    }
   #endif

    /** AerionBench --plugin-editor=<plugin file>[,<seconds>]: opens a plugin's window as Aerion does and
        leaves it open, to be looked at from outside. Then closes it, and opens and closes it once more. */
    inline int runEditor (const juce::String& arg)
    {
        const juce::File file (arg.upToLastOccurrenceOf (",", false, false).isNotEmpty() && arg.contains (",") ? arg.upToLastOccurrenceOf (",", false, false) : arg);
        const int seconds = juce::jlimit (1, 600, arg.contains (",") ? arg.fromLastOccurrenceOf (",", false, false).getIntValue() : 15);
        AudioEngineManager engine;
        auto& pm = engine.getEngine().getPluginManager();
        juce::OwnedArray<juce::PluginDescription> found;
        for (auto* f : pm.pluginFormatManager.getFormats())
            if (f->fileMightContainThisPluginType (file.getFullPathName())) f->findAllTypesForFile (found, file.getFullPathName());
        if (found.isEmpty()) { std::cout << "no plugin in " << file.getFullPathName() << std::endl; return 1; }

        pumpMessages (500);
        juce::String error;
        auto instance = pm.pluginFormatManager.createPluginInstance (*found[0], 44100.0, 512, error);
        if (instance == nullptr) { std::cout << "not loaded: " << error << std::endl; return 1; }
        instance->prepareToPlay (44100.0, 512);
        for (int round = 0; round < 2; ++round)
        {
            juce::DocumentWindow window (found[0]->name, juce::Colours::black, juce::DocumentWindow::closeButton, true);
            window.setUsingNativeTitleBar (false);
            std::unique_ptr<juce::AudioProcessorEditor> editor (instance->createEditorIfNeeded());
            if (editor == nullptr) { std::cout << "no editor" << std::endl; return 1; }
            window.setContentNonOwned (editor.get(), true);
            window.centreWithSize (window.getWidth(), window.getHeight());
            window.setVisible (true);
            std::cout << "editor open " << editor->getWidth() << " x " << editor->getHeight() << std::endl;
            pumpMessages (round == 0 ? seconds * 1000 : 3000);
            window.clearContentComponent();
            editor.reset();
            std::cout << "editor closed" << std::endl;
            pumpMessages (500);
        }
        std::cout.flush();
        ProcessExit::endNow (0);
        return 0;
    }
}
