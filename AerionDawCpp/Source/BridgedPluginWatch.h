#pragma once
#include <JuceHeader.h>
#include <map>
#if JUCE_LINUX
 #include <cerrno>
 #include <poll.h>
 #include <sys/syscall.h>
 #include <unistd.h>
#endif

/** Linux: watches the processes in which yabridge runs Windows plugins.

    When such a process ends, because the plugin crashed or was killed, every
    call into the plugin throws, for some calls in a thread of yabridge's own,
    where nothing can catch it and the app goes down. So Aerion has to know
    first, and then never calls the plugin again: see
    AudioPluginInstance::disconnectFromPlugin (Patches/tracktion/0008).

    All instances of a plugin share one process. A process that has ended stays
    so for its plugin until Aerion is restarted, as yabridge does not start a
    new one. Does nothing on other systems, or for plugins that are not bridged.

    Message thread only. */
class BridgedPluginWatch
{
public:
    BridgedPluginWatch() = default;

    ~BridgedPluginWatch()
    {
       #if JUCE_LINUX
        for (auto& [file, process] : processes)
            if (process.handle >= 0)
                ::close (process.handle);
       #endif
    }

    /** A loaded plugin gives its path as the library inside its folder. This is the folder. */
    static juce::String folderOf (const juce::String& vst3)    { return vst3.upToFirstOccurrenceOf ("/Contents/", false, false); }

    /** The Windows plugin behind a VST3 made by yabridge, or an empty string. */
    static juce::String windowsPluginOf ([[maybe_unused]] const juce::String& vst3)
    {
       #if JUCE_LINUX
        if (juce::File::isAbsolutePath (vst3))
            for (auto* folder : { "Contents/x86_64-win", "Contents/x86-win" })
                for (auto& f : juce::File (folderOf (vst3)).getChildFile (folder).findChildFiles (juce::File::findFiles, false, "*.vst3"))
                    return realPath (f.getFullPathName());
       #endif
        return {};
    }

    /** True for bridged plugins whose own window must not be opened: iZotope's come loose
        from Aerion's window and freeze, and Aerion with them (seen with yabridge 5.1.1-72
        and Wine 11.0 and 11.21). They get Aerion's plain controls instead. */
    static bool windowFreezes (const juce::String& vst3, const juce::String& manufacturer)
    {
        return (manufacturer.containsIgnoreCase ("iZotope") || vst3.containsIgnoreCase ("/iZotope/"))
            && windowsPluginOf (vst3).isNotEmpty();
    }

    /** Call after an instance of the plugin was created. */
    void instanceCreated ([[maybe_unused]] const juce::String& vst3)
    {
       #if JUCE_LINUX
        const auto plugin = windowsPluginOf (vst3);
        if (plugin.isEmpty() || processes.count (folderOf (vst3)) != 0)
            return;

        if (const int pid = findProcess (plugin); pid > 0)
            watch (vst3, pid);
       #endif
    }

    /** Watches a process of our own choice (instanceCreated finds it itself). */
    void watch ([[maybe_unused]] const juce::String& vst3, [[maybe_unused]] int pid)
    {
       #if JUCE_LINUX
       #ifndef SYS_pidfd_open
        constexpr long SYS_pidfd_open = 434;
       #endif
        if (const int handle = (int) ::syscall (SYS_pidfd_open, pid, 0); handle >= 0)
            processes[folderOf (vst3)] = { handle, false };
       #endif
    }

    bool isWatching (const juce::String& vst3) const    { return processes.count (folderOf (vst3)) != 0; }

    /** True once the process has ended, waiting up to this long for it. */
    bool hasEnded (const juce::String& vst3, [[maybe_unused]] int waitMs = 0)
    {
        const auto found = processes.find (folderOf (vst3));
        if (found == processes.end())
            return false;

        auto& process = found->second;
       #if JUCE_LINUX
        if (! process.ended)
        {
            // The signal that a child has ended interrupts the wait for that very end.
            pollfd p { process.handle, POLLIN, 0 };
            const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) waitMs;
            int result = 0;
            do
                result = ::poll (&p, 1, juce::jmax (0, (int) (until - juce::Time::getMillisecondCounter())));
            while (result < 0 && errno == EINTR);
            process.ended = result > 0 && (p.revents & POLLIN) != 0;
        }
       #endif
        return process.ended;
    }

    /** The folders of the plugins whose process has ended since the last call. */
    juce::StringArray takeEnded()
    {
        juce::StringArray result;
        for (auto& [file, process] : processes)
            if (! process.told && hasEnded (file))
            {
                process.told = true;
                result.add (file);
            }
        return result;
    }

   #if JUCE_LINUX
    /** The process of ours that runs this Windows plugin, or 0. */
    static int processOf (const juce::String& vst3)    { return findProcess (windowsPluginOf (vst3)); }
   #endif

private:
    struct Process { int handle = -1; bool ended = false, told = false; };
    std::map<juce::String, Process> processes;   // by the VST3 folder

   #if JUCE_LINUX
    static juce::String realPath (const juce::String& path)
    {
        juce::String result;
        if (auto* p = ::realpath (path.toRawUTF8(), nullptr))
        {
            result = juce::String::fromUTF8 (p);
            ::free (p);
        }
        return result;
    }

    // The child of ours called yabridge-host that has the plugin's path as an argument.
    static int findProcess (const juce::String& plugin)
    {
        for (auto& dir : juce::File ("/proc").findChildFiles (juce::File::findDirectories, false, "*"))
        {
            const int pid = dir.getFileName().getIntValue();
            if (pid <= 0)
                continue;

            // "pid (name) state parent ...": the name may hold anything
            const auto stat = juce::StringArray::fromTokens (readAll (dir.getChildFile ("stat")).fromLastOccurrenceOf (")", false, false).trim(), " ", {});
            if (stat[1].getIntValue() != (int) ::getpid())
                continue;

            juce::StringArray args;
            {
                juce::MemoryBlock line;
                juce::FileInputStream in (dir.getChildFile ("cmdline"));
                if (in.openedOk())
                    in.readIntoMemoryBlock (line);
                auto* text = static_cast<const char*> (line.getData());
                for (size_t start = 0, i = 0; i < line.getSize(); ++i)
                    if (text[i] == 0)
                    {
                        args.add (juce::String::fromUTF8 (text + start, (int) (i - start)));
                        start = i + 1;
                    }
            }

            if (args.joinIntoString (" ").contains ("yabridge-host"))
                for (auto& a : args)
                    if (a.startsWithChar ('/') && realPath (a) == plugin)
                        return pid;
        }

        return 0;
    }

    static juce::String readAll (const juce::File& f)
    {
        juce::FileInputStream in (f);   // files in /proc say they are empty
        return in.openedOk() ? in.readEntireStreamAsString() : juce::String();
    }
   #endif

    JUCE_DECLARE_NON_COPYABLE (BridgedPluginWatch)
};
