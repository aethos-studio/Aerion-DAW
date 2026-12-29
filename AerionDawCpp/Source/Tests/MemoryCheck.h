#pragma once

// AerionBench --memory=<project>[,<rounds>]: what Aerion holds on to. Opens the
// project and closes it, measures its mix as Refract does, and lets it stand and
// play, printing the memory after each round. The project is only read.

#include "../AudioEngine.h"
#include "../ProjectData.h"
#include "../Assistant/MixMeasurement.h"
#include "MessagePump.h"
#if JUCE_WINDOWS
 #include <windows.h>
 #include <psapi.h>
#endif

namespace MemoryCheck
{
    /** Committed memory of this process that is its own, in MB. */
    inline double megabytes()
    {
       #if JUCE_WINDOWS
        PROCESS_MEMORY_COUNTERS_EX pmc {};
        if (K32GetProcessMemoryInfo (GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*> (&pmc), sizeof (pmc)))
            return (double) pmc.PrivateUsage / (1024.0 * 1024.0);
       #endif
        return 0.0;
    }

    /** Loads the plugins the project names that are not Aerion's own. */
    inline void findPlugins (AudioEngineManager& engine, const juce::File& project)
    {
        auto xml = juce::parseXML (project);
        if (xml == nullptr) return;
        auto& plugins = engine.getEngine().getPluginManager();
        plugins.knownPluginList.setCustomScanner (nullptr);   // here, not in a process of its own
        plugins.knownPluginList.clearBlacklistedFiles();
        juce::StringArray done;
        std::function<void (const juce::XmlElement&)> visit = [&] (const juce::XmlElement& e)
        {
            const auto file = e.getStringAttribute ("filename");
            if (file.endsWithIgnoreCase (".vst3") && done.addIfNotAlreadyThere (file))
                for (auto* format : plugins.pluginFormatManager.getFormats())
                    if (format->getName() == "VST3")
                    {
                        juce::OwnedArray<juce::PluginDescription> found;
                        plugins.knownPluginList.scanAndAddFile (file, true, found, *format);
                        std::cout << "  plugin: " << file << (found.isEmpty() ? " (not found)" : "") << std::endl;
                    }
            for (auto* child : e.getChildIterator()) visit (*child);
        };
        visit (*xml);
    }

    inline int run (const juce::String& arg)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (arg.upToFirstOccurrenceOf (",", false, false));
        const int rounds = juce::jlimit (1, 200, arg.contains (",") ? arg.fromFirstOccurrenceOf (",", false, false).getIntValue() : 6);
        auto say = [] (const juce::String& what)
        {
            pumpMessages (600);
            std::cout << "  " << what.paddedRight (' ', 34) << juce::String (juce::roundToInt (megabytes())).paddedLeft (' ', 7) << " MB" << std::endl;
        };

        AudioEngineManager engine;
        ProjectData data;
        pumpMessages (1500);
        findPlugins (engine, file);
        say ("empty project");

        for (int i = 1; i <= rounds; ++i)
        {
            engine.loadProject (file, &data);
            say ("opened, " + juce::String (i));
            engine.createNewProject();
            say ("closed, " + juce::String (i));
        }

        engine.loadProject (file, &data);
        say ("open");
        for (int i = 1; i <= rounds; ++i)
        {
            bool finished = false;
            double most = 0;
            Aerion::Assistant::measureMix (engine, { -1 }, 0.0, 10.0, [&] (auto&) { finished = true; });
            pumpMessagesUntil ([&] { most = juce::jmax (most, megabytes()); return finished; }, 60000);
            say ("measured, " + juce::String (i) + " (most " + juce::String (juce::roundToInt (most)) + ")");
        }

        for (int i = 1; i <= rounds; ++i)
        {
            pumpMessages (2500);
            say ("standing still, " + juce::String (i));
        }
        engine.play();
        for (int i = 1; i <= rounds; ++i)
        {
            pumpMessages (2500);
            say ("playing, " + juce::String (i));
        }
        engine.stop();
        say ("stopped");
        return 0;
    }

    /** --previews=<project>[,<times>]: opens the project and starts the preview of the export
        window, which renders the live plugins, over and over. Says how long each step holds
        up the window. */
    inline int runPreviews (const juce::String& arg)
    {
        const auto file = juce::File::getCurrentWorkingDirectory().getChildFile (arg.upToFirstOccurrenceOf (",", false, false));
        const int rounds = juce::jlimit (1, 200, arg.contains (",") ? arg.fromFirstOccurrenceOf (",", false, false).getIntValue() : 6);
        AudioEngineManager engine;
        ProjectData data;
        pumpMessages (1500);
        findPlugins (engine, file);
        for (int i = 1; i <= rounds; ++i)
        {
            auto since = [t = juce::Time::getMillisecondCounterHiRes()]() mutable
            {
                const auto now = juce::Time::getMillisecondCounterHiRes();
                return juce::String (juce::roundToInt (now - std::exchange (t, now))) + " ms";
            };
            engine.loadProject (file, &data);
            std::cout << i << ": opened " << since() << std::flush;
            pumpMessages (i % 3 * 700);
            const juce::TemporaryFile out (".wav");
            auto& edit = engine.getEdit();
            const tracktion::TimeRange all (tracktion::TimePosition(), tracktion::TimePosition() + edit.getLength());
            since();
            for (int k = 0; k < 2; ++k)
            {
                MixdownExportJob job (engine.getEngine(), edit, out.getFile(), all, 44100.0, 2, 1000, -1, false);
                job.start();
                std::cout << ", started " << since() << std::flush;
                pumpMessages (k == 0 ? 30 : 1500);
                since();
                job.cancel();
                job.waitForCancel();
                std::cout << ", stopped " << since() << std::flush;
            }
            std::cout << std::endl;
        }
        return 0;
    }
}
