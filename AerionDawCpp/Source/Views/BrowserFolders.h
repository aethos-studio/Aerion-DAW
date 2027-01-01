#pragma once

// Folders the user added to the Browser's Files tab: a second disk, a synced or
// streamed cloud drive, a folder in the network. Any of them can be slow or away,
// and asking a network folder that is away can take half a minute, so they are
// never read on the message thread.

#include <JuceHeader.h>
#include "../Score/GuitarPro.h"
#include <map>

#if JUCE_WINDOWS
extern "C" __declspec (dllimport) unsigned int __stdcall GetDriveTypeW (const wchar_t*);
#endif

namespace BrowserFolders
{
    struct Place
    {
        juce::String name;
        juce::File folder;
        juce::File all = {};   // everything here is in that cloud, also outside `folder`
        /** Row key: without the path, whose slashes mean folders inside. */
        juce::String key() const   { return "own:" + juce::String::toHexString (folder.getFullPathName().hashCode64()); }
    };

    inline const char* settingsKey = "browserFolders";

    inline std::vector<Place> load (juce::PropertiesFile* settings)
    {
        std::vector<Place> places;
        if (settings != nullptr)
            for (auto& line : juce::StringArray::fromLines (settings->getValue (settingsKey)))
                if (const auto path = line.fromFirstOccurrenceOf ("\t", false, false); juce::File::isAbsolutePath (path))
                    places.push_back ({ line.upToFirstOccurrenceOf ("\t", false, false), juce::File (path) });
        return places;
    }

    inline void save (juce::PropertiesFile* settings, const std::vector<Place>& places)
    {
        juce::StringArray lines;
        for (auto& p : places)
            lines.add (p.name + "\t" + p.folder.getFullPathName());
        if (settings != nullptr)
        {
            settings->setValue (settingsKey, lines.joinIntoString ("\n"));
            settings->saveIfNeeded();
        }
    }

    inline juce::String nameFor (const juce::File& folder)
    {
        const auto name = folder.getFileName();
        return name.isNotEmpty() ? name : folder.getFullPathName();   // a whole drive
    }

    /** A network path as people write it: \\server\share, //server/share or smb://server/share. */
    inline juce::String networkPath (juce::String text)
    {
        text = text.trim().unquoted();
        if (text.startsWithIgnoreCase ("smb:"))
            text = text.substring (4);
        text = text.replaceCharacter ('/', '\\').trimCharactersAtEnd ("\\");
        const auto rest = text.trimCharactersAtStart ("\\");
        const bool share = text.startsWith ("\\\\") && rest.upToFirstOccurrenceOf ("\\", false, false).isNotEmpty()
                            && rest.fromFirstOccurrenceOf ("\\", false, false).isNotEmpty();
        return share ? "\\\\" + rest : juce::String();
    }

   #if JUCE_LINUX
    /** Whether `path` lies in a network or cloud folder, by a list of mounts as in
        /proc/mounts. Folders opened in the file manager (gvfs), rclone and sshfs
        count; disks and sticks, also those that use FUSE (fuseblk), do not. */
    inline bool isNetworkMount (const juce::String& path, const juce::String& mounts)
    {
        juce::String at, type;
        for (auto& line : juce::StringArray::fromLines (mounts))
        {
            const auto f = juce::StringArray::fromTokens (line, " ", {});
            if (f.size() < 3)
                continue;
            const auto point = f[1].replace ("\\040", " ");
            if (point.length() >= at.length() && (path == point || path.startsWith (point.endsWithChar ('/') ? point : point + "/")))
            {
                at = point;
                type = f[2];
            }
        }
        return type.startsWith ("nfs") || type == "cifs" || type.startsWith ("smb") || type.startsWith ("fuse.");
    }
   #endif

    /** On a network drive or share. Does not touch the file. */
    inline bool isOnNetwork (const juce::File& f)
    {
       #if JUCE_WINDOWS
        const auto path = f.getFullPathName();
        return path.startsWith ("\\\\") || GetDriveTypeW (path.substring (0, 3).toWideCharPointer()) == 4;   // DRIVE_REMOTE
       #elif JUCE_LINUX
        return isNetworkMount (f.getFullPathName(), juce::File ("/proc/mounts").loadFileAsString());
       #else
        return ! f.isOnHardDisk();   // on macOS: nfs or smbfs
       #endif
    }

    /** Copies `source` into `folder` and returns the copy, or no file when that
        failed. A copy made earlier is used again. Blocks. */
    inline juce::File copyInto (const juce::File& folder, const juce::File& source)
    {
        const auto same = folder.getChildFile (source.getFileName());
        if (same.existsAsFile() && same.getSize() == source.getSize()
             && std::abs ((same.getLastModificationTime() - source.getLastModificationTime()).inSeconds()) < 3.0)
            return same;
        if (! folder.createDirectory().wasOk())
            return {};

        // Under another name until it is whole, so a broken connection leaves no half file.
        const auto part = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), ".part", false);
        const auto size = source.getSize();
        if (source.copyFileTo (part) && part.getSize() == size)
        {
            part.setLastModificationTime (source.getLastModificationTime());
            const auto target = folder.getNonexistentChildFile (source.getFileNameWithoutExtension(), source.getFileExtension(), false);
            if (part.moveFileTo (target))
                return target;
        }
        part.deleteFile();
        return {};
    }

    //==========================================================================
    struct Entry { juce::File file; bool isFolder = false; };
    struct Listing
    {
        std::vector<Entry> entries;
        bool loading = false, available = true;
        int ticket = 0;                  // which reading it waits for
        juce::uint32 readAt = 0;
    };

    /** Folders first, then audio and MIDI files, by name. Blocks. */
    inline Listing read (const juce::File& folder)
    {
        Listing l;
        l.available = folder.isDirectory();
        if (! l.available)
            return l;
        for (const auto& e : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles))
            if (e.isDirectory() || e.getFile().hasFileExtension ("wav;mp3;aif;aiff;flac;ogg") || e.getFile().hasFileExtension (Aerion::GuitarPro::kNoteFiles))
                l.entries.push_back ({ e.getFile(), e.isDirectory() });
        std::sort (l.entries.begin(), l.entries.end(), [] (auto& a, auto& b)
        {
            return a.isFolder != b.isFolder ? a.isFolder : a.file.getFileName().compareNatural (b.file.getFileName()) < 0;
        });
        return l;
    }

    /** The cloud drives on this computer, found by where their programs put them. Blocks. */
    inline std::vector<Place> findCloudDrives()
    {
        using F = juce::File;
        std::vector<Place> found;
        auto add = [&] (const juce::String& name, const F& folder)
        {
            if (folder.isDirectory() && std::none_of (found.begin(), found.end(), [&] (auto& p) { return p.folder == folder; }))
                found.push_back ({ name, folder });
        };
        const auto home = F::getSpecialLocation (F::userHomeDirectory);

       #if JUCE_WINDOWS
        juce::Array<F> roots;
        F::findFileSystemRoots (roots);
        for (auto& r : roots)
            if (r.getVolumeLabel().containsIgnoreCase ("Google Drive"))
            {
                add ("Google Drive", r.getChildFile ("My Drive").isDirectory() ? r.getChildFile ("My Drive") : r);   // the name is translated
                if (! found.empty()) found.back().all = r;   // also Shared drives
            }
        for (auto* variable : { "OneDrive", "OneDriveCommercial" })
            if (const auto path = juce::SystemStats::getEnvironmentVariable (variable, {}); F::isAbsolutePath (path))
                add (F (path).getFileName(), F (path));
       #elif JUCE_MAC
        for (auto& f : home.getChildFile ("Library/CloudStorage").findChildFiles (F::findDirectories, false))
        {
            const auto name = f.getFileName();
            if (name.startsWith ("GoogleDrive"))   add ("Google Drive", f.getChildFile ("My Drive").isDirectory() ? f.getChildFile ("My Drive") : f);
            else                                   add (name.upToFirstOccurrenceOf ("-", false, false), f);
        }
        add ("iCloud Drive", home.getChildFile ("Library/Mobile Documents/com~apple~CloudDocs"));
       #elif JUCE_LINUX
        // Network folders opened in the file manager: smb-share:server=nas,share=samples
        for (auto& f : F ("/run/user").findChildFiles (F::findDirectories, false))
            for (auto& share : f.getChildFile ("gvfs").findChildFiles (F::findDirectories, false, "smb-share*"))
                add (share.getFileName().fromFirstOccurrenceOf ("share=", false, true).upToFirstOccurrenceOf (",", false, false), share);
        add ("Google Drive", home.getChildFile ("Google Drive"));   // where Insync and rclone users put it
        add ("Google Drive", home.getChildFile ("GoogleDrive"));
        add ("OneDrive", home.getChildFile ("OneDrive"));
       #endif
        add ("Google Drive", home.getChildFile ("My Drive"));   // mirrored instead of streamed
        add ("Dropbox", home.getChildFile ("Dropbox"));
        return found;
    }

    /** Runs `work` on a thread of its own and hands what it returns to `done` on
        the message thread. Nobody waits for the thread, not even when Aerion quits. */
    template <typename Work, typename Done>
    void inBackground (Work work, Done done)
    {
        juce::Thread::launch (juce::Thread::Priority::low, [work = std::move (work), done = std::move (done)]() mutable
        {
            auto result = std::make_shared<decltype (work())> (work());
            juce::MessageManager::callAsync ([result, done = std::move (done)]() mutable { done (*result); });
        });
    }
}
