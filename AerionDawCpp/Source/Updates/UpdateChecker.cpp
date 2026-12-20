#include "UpdateChecker.h"

#if JUCE_MAC
 #include <spawn.h>
 #include <unistd.h>
 extern char** environ;
#endif

// CMake sets both for the app and the tests: the release tag's version
// (AERION_PACKAGE_VERSION) and the release stage (e.g. "Alpha").
#ifndef AERION_BUILD_VERSION
 #define AERION_BUILD_VERSION ProjectInfo::versionString
#endif
#ifndef AERION_RELEASE_STAGE
 #define AERION_RELEASE_STAGE ""
#endif

namespace Updates
{
namespace
{
    bool isNumber (const juce::String& s)
    {
        return s.isNotEmpty() && s.containsOnly ("0123456789");
    }

    int sign (juce::int64 v)   { return v < 0 ? -1 : (v > 0 ? 1 : 0); }

    int compareIdentifiers (const juce::String& a, const juce::String& b)
    {
        const bool aNumber = isNumber (a), bNumber = isNumber (b);

        if (aNumber && bNumber)  return sign (a.getLargeIntValue() - b.getLargeIntValue());
        if (aNumber)             return -1;
        if (bNumber)             return 1;
        return sign (a.compare (b));
    }

    juce::String installerExtension (Platform platform)
    {
        switch (platform)
        {
            case Platform::windows:     return ".exe";
            case Platform::macOS:       return ".dmg";
            case Platform::unsupported: break;
        }
        return {};
    }

    /** The first asset whose name ends with `extension`, served over HTTPS. */
    Asset findAsset (const juce::var& assets, const juce::String& extension)
    {
        if (extension.isNotEmpty())
            if (auto* list = assets.getArray())
                for (const auto& a : *list)
                    if (a["name"].toString().endsWithIgnoreCase (extension)
                        && a["browser_download_url"].toString().startsWithIgnoreCase ("https://"))
                    {
                        Asset asset;
                        asset.name = a["name"].toString();
                        asset.url  = a["browser_download_url"].toString();
                        asset.size = (juce::int64) a["size"];

                        const auto digest = a["digest"].toString();
                        if (digest.startsWithIgnoreCase ("sha256:"))
                            asset.sha256 = digest.substring (7).trim().toLowerCase();
                        return asset;
                    }

        return {};
    }

    juce::String requestHeaders()
    {
        // GitHub refuses API requests without a User-Agent.
        return "Accept: application/vnd.github+json\r\n"
               "User-Agent: Aerion-DAW/" + currentVersion().toString();
    }

    std::optional<PendingUpdate>& pendingUpdate()
    {
        static std::optional<PendingUpdate> pending;
        return pending;
    }

    // NSIS names the uninstaller after CPACK_NSIS_UNINSTALL_NAME (default
    // "Uninstall"). Only a folder the installer made has it, so a local build
    // never installs an update over itself.
    constexpr const char* uninstallerName = "Uninstall.exe";
    constexpr const char* windowsShortcutName = "Aerion DAW.lnk";
}

//==============================================================================
std::optional<Version> Version::parse (juce::String text)
{
    text = text.trim();
    if (text.startsWithIgnoreCase ("v"))
        text = text.substring (1);
    text = text.upToFirstOccurrenceOf ("+", false, false);

    const auto core = text.upToFirstOccurrenceOf ("-", false, false);
    const auto pre  = text.fromFirstOccurrenceOf ("-", false, false);

    const auto numbers = juce::StringArray::fromTokens (core, ".", "");
    if (numbers.size() != 3 && numbers.size() != 4)
        return {};

    for (const auto& n : numbers)
        if (! isNumber (n))
            return {};

    if (text.containsChar ('-') && pre.isEmpty())
        return {};

    if (text.containsChar ('-'))
        for (const auto& id : juce::StringArray::fromTokens (pre, ".", ""))
            if (id.isEmpty() || ! id.containsOnly ("0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ-"))
                return {};

    Version v;
    v.major      = numbers[0].getIntValue();
    v.minor      = numbers[1].getIntValue();
    v.patch      = numbers[2].getIntValue();
    v.revision   = numbers.size() == 4 ? numbers[3].getIntValue() : 0;
    v.preRelease = pre.toLowerCase();
    return v;
}

int Version::compare (const Version& a, const Version& b)
{
    if (a.major != b.major)  return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor)  return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch)  return a.patch < b.patch ? -1 : 1;
    if (a.revision != b.revision)  return a.revision < b.revision ? -1 : 1;

    if (a.isPreRelease() != b.isPreRelease())
        return a.isPreRelease() ? -1 : 1;

    const auto aIds = juce::StringArray::fromTokens (a.preRelease, ".", "");
    const auto bIds = juce::StringArray::fromTokens (b.preRelease, ".", "");

    for (int i = 0; i < juce::jmin (aIds.size(), bIds.size()); ++i)
        if (const auto c = compareIdentifiers (aIds[i], bIds[i]); c != 0)
            return c;

    return sign (aIds.size() - bIds.size());
}

juce::String Version::toString() const
{
    return juce::String (major) + "." + juce::String (minor) + "." + juce::String (patch)
         + (revision != 0 ? "." + juce::String (revision) : juce::String())
         + (isPreRelease() ? "-" + preRelease : juce::String());
}

//==============================================================================
Platform currentPlatform()
{
   #if JUCE_WINDOWS
    return Platform::windows;
   #elif JUCE_MAC
    return Platform::macOS;
   #else
    return Platform::unsupported;
   #endif
}

std::optional<Release> findUpdate (const juce::var& releases, const Version& current,
                                   bool includePreReleases, Platform platform)
{
    std::optional<Release> best;

    if (auto* list = releases.getArray())
    {
        for (const auto& r : *list)
        {
            if ((bool) r["draft"])
                continue;

            const auto version = Version::parse (r["tag_name"].toString());
            if (! version.has_value())
            {
                juce::Logger::writeToLog ("Updates: ignoring release tag '" + r["tag_name"].toString() + "' (not a version)");
                continue;
            }

            if (! (current < *version))
                continue;

            const bool preRelease = (bool) r["prerelease"] || version->isPreRelease();
            if (preRelease && ! includePreReleases)
                continue;

            if (best.has_value() && ! (best->version < *version))
                continue;

            const auto installer = findAsset (r["assets"], installerExtension (platform));
            if (! installer.isValid())
                continue;

            Release release;
            release.version    = *version;
            release.tag        = r["tag_name"].toString();
            release.title      = r["name"].toString().isNotEmpty() ? r["name"].toString() : release.tag;
            release.notes      = r["body"].toString();
            release.pageUrl    = r["html_url"].toString();
            release.preRelease = preRelease;
            release.installer  = installer;

            if (platform == Platform::macOS)
                release.appArchive = findAsset (r["assets"], ".zip");

            best = release;
        }
    }

    return best;
}

Version currentVersion()
{
    // AERION_PRETEND_VERSION=0.4.0 makes the update check act as that version
    // would, to try the update window and download against real releases.
    static const auto version = []
    {
        const auto pretend = juce::SystemStats::getEnvironmentVariable ("AERION_PRETEND_VERSION", {});
        if (const auto v = Version::parse (pretend))
        {
            juce::Logger::writeToLog ("Updates: checking as version " + v->toString() + " (AERION_PRETEND_VERSION)");
            return *v;
        }
        return Version::parse (AERION_BUILD_VERSION).value_or (Version {});
    }();
    return version;
}

juce::String versionText (const Version& v)
{
    const juce::String stage (AERION_RELEASE_STAGE);
    return v.toString() + (! v.isPreRelease() && stage.isNotEmpty() ? " " + stage : juce::String());
}

juce::String buildVersionText()
{
    return versionText (Version::parse (AERION_BUILD_VERSION).value_or (Version {}));
}

bool buildTakesPreReleases()
{
    return currentVersion().isPreRelease() || juce::String (AERION_RELEASE_STAGE).isNotEmpty();
}

//==============================================================================
CheckResult checkForUpdate (const Version& current, bool includePreReleases)
{
    int status = 0;
    const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                             .withExtraHeaders (requestHeaders())
                             .withConnectionTimeoutMs (10000)
                             .withStatusCode (&status);

    auto stream = juce::URL (releasesUrl).createInputStream (options);

    if (stream == nullptr)
        return { "Could not reach GitHub. Check the internet connection and try again.", {} };

    const auto body = stream->readEntireStreamAsString();

    if (status == 403 || status == 429)
        return { "GitHub is limiting requests from this network. Try again in an hour.", {} };

    if (status != 200)
        return { "GitHub answered with HTTP " + juce::String (status) + ".", {} };

    const auto releases = juce::JSON::parse (body);
    if (! releases.isArray())
        return { "GitHub's answer could not be read.", {} };

    return { {}, findUpdate (releases, current, includePreReleases, currentPlatform()) };
}

juce::File getDownloadFolder()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("AerionDAW")
               .getChildFile ("Updates");
}

juce::String download (const Asset& asset, const juce::File& target,
                       const std::function<bool (double)>& onProgress)
{
    if (! target.getParentDirectory().createDirectory() || (target.exists() && ! target.deleteFile()))
        return "Could not write to " + target.getParentDirectory().getFullPathName() + ".";

    int status = 0;
    const auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                             .withExtraHeaders (requestHeaders())
                             .withConnectionTimeoutMs (15000)
                             .withStatusCode (&status);

    auto stream = juce::URL (asset.url).createInputStream (options);

    if (stream == nullptr)
        return "Could not reach GitHub. Check the internet connection and try again.";

    if (status != 200)
        return "GitHub answered with HTTP " + juce::String (status) + ".";

    bool cancelled = false;
    {
        juce::FileOutputStream out (target);
        if (out.failedToOpen())
            return "Could not write " + target.getFullPathName() + ".";

        const auto total = asset.size > 0 ? asset.size : stream->getTotalLength();
        constexpr int chunk = 64 * 1024;
        juce::HeapBlock<char> buffer (chunk);
        juce::int64 done = 0;

        for (;;)
        {
            const auto n = stream->read (buffer.get(), chunk);
            if (n <= 0)
                break;   // finished or dropped; verifyDownload checks the size

            if (! out.write (buffer.get(), (size_t) n))
                return "Could not write " + target.getFullPathName() + ".";

            done += n;
            if (onProgress != nullptr && ! onProgress (total > 0 ? (double) done / (double) total : -1.0))
            {
                cancelled = true;
                break;
            }
        }

        out.flush();
        if (out.getStatus().failed())
            return "Could not write " + target.getFullPathName() + ": " + out.getStatus().getErrorMessage();
    }

    if (cancelled)
    {
        target.deleteFile();
        return "The download was cancelled.";
    }

    const auto problem = verifyDownload (target, asset);
    if (problem.isNotEmpty())
        target.deleteFile();
    return problem;
}

juce::String verifyDownload (const juce::File& file, const Asset& asset)
{
    if (! file.existsAsFile())
        return "The update was not saved.";

    if (asset.size > 0 && file.getSize() != asset.size)
        return "The download is incomplete (" + juce::File::descriptionOfSizeInBytes (file.getSize())
             + " of " + juce::File::descriptionOfSizeInBytes (asset.size) + "). Try again.";

    if (asset.sha256.isNotEmpty() && juce::SHA256 (file).toHexString() != asset.sha256)
        return "The update does not match the release's checksum, so it may be damaged. Try again.";

    return {};
}

//==============================================================================
bool canReplaceAppBundle (const juce::File& bundle)
{
    const auto path = bundle.getFullPathName();

    return bundle.isDirectory()
        && path.endsWithIgnoreCase (".app")
        && ! path.startsWith ("/Volumes/")                // running from the disk image
        && ! path.contains ("/AppTranslocation/")         // Gatekeeper's read-only copy
        && ! path.contains ("_artefacts")                 // a local build
        && bundle.hasWriteAccess()
        && bundle.getParentDirectory().hasWriteAccess();
}

Installation currentInstallation()
{
    Installation here;
    const auto exe = juce::File::getSpecialLocation (juce::File::currentExecutableFile);

   #if JUCE_WINDOWS
    here.app = exe.getParentDirectory();
    here.canUpdateInPlace = here.app.getChildFile (uninstallerName).existsAsFile();

    // The installer puts the shortcut on the all-users desktop (it runs as an
    // administrator); look on the user's own as well.
    const auto publicFolder = juce::SystemStats::getEnvironmentVariable ("PUBLIC", {});
    here.hasDesktopShortcut = juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
                                  .getChildFile (windowsShortcutName).existsAsFile()
                           || (publicFolder.isNotEmpty()
                               && juce::File (publicFolder).getChildFile ("Desktop").getChildFile (windowsShortcutName).existsAsFile());
   #elif JUCE_MAC
    // .../Aerion DAW.app/Contents/MacOS/Aerion DAW
    here.app = exe.getParentDirectory().getParentDirectory().getParentDirectory();
    here.canUpdateInPlace = canReplaceAppBundle (here.app);
   #else
    here.app = exe.getParentDirectory();
   #endif

    return here;
}

InstallMethod chooseInstallMethod (Platform platform, const Release& release, const Installation& installation)
{
    if (! installation.canUpdateInPlace)
        return InstallMethod::interactiveInstaller;

    switch (platform)
    {
        case Platform::windows:     return InstallMethod::silentInstaller;
        case Platform::macOS:       return release.appArchive.isValid() ? InstallMethod::replaceApp
                                                                         : InstallMethod::interactiveInstaller;
        case Platform::unsupported: break;
    }
    return InstallMethod::interactiveInstaller;
}

const Asset& assetFor (const Release& release, InstallMethod method)
{
    return method == InstallMethod::replaceApp ? release.appArchive : release.installer;
}

juce::String silentInstallerArguments (const juce::File& installFolder, bool relaunch, bool desktopShortcut)
{
    juce::String args ("/S");
    if (relaunch)
        args << " /RELAUNCH";
    if (desktopShortcut)
        args << " /DESKTOP";
    return args << " /D=" << installFolder.getFullPathName();
}

juce::String replaceAppScript()
{
    // Unpacks next to the installed app (same volume, so the moves are
    // renames), keeps the old bundle until the new one is in place and puts it
    // back if that fails. Writes what it did to update.log beside the zip.
    // The source file may have Windows line ends, which sh would read as part
    // of each command.
    return juce::String (R"SH(#!/bin/sh
# Installs a downloaded Aerion DAW update once Aerion has quit.
# Arguments: <pid of Aerion> <zip holding the .app> <installed .app> <1 to open it afterwards>
pid="$1"; archive="$2"; app="$3"; relaunch="$4"
exec >>"$(dirname "$archive")/update.log" 2>&1
echo "$(date): installing $archive over $app"

while kill -0 "$pid" 2>/dev/null; do sleep 0.2; done

work="$(dirname "$app")/.aerion-update-$$"
rm -rf "$work"
if ! mkdir "$work"; then echo "cannot write next to $app"; exit 1; fi
if ! /usr/bin/ditto -x -k "$archive" "$work"; then echo "cannot unpack $archive"; rm -rf "$work"; exit 1; fi

new="$(find "$work" -maxdepth 1 -name '*.app' -type d | head -n 1)"
if [ -z "$new" ]; then echo "no app in $archive"; rm -rf "$work"; exit 1; fi

old="$work/previous-version"
if ! mv "$app" "$old"; then echo "cannot move the installed app"; rm -rf "$work"; exit 1; fi
if ! mv "$new" "$app"; then echo "cannot move the new app in; putting the old one back"; mv "$old" "$app"; rm -rf "$work"; exit 1; fi

rm -rf "$work"
/usr/bin/xattr -dr com.apple.quarantine "$app" 2>/dev/null
echo "installed"
if [ "$relaunch" = "1" ]; then /usr/bin/open "$app"; fi
exit 0
)SH").removeCharacters ("\r");
}

//==============================================================================
void setPendingUpdate (std::optional<PendingUpdate> update)   { pendingUpdate() = std::move (update); }
std::optional<PendingUpdate> getPendingUpdate()                { return pendingUpdate(); }

void setRelaunchAfterUpdate (bool relaunch)
{
    if (auto& pending = pendingUpdate())
        pending->relaunch = relaunch;
}

namespace
{
   #if JUCE_MAC
    /** Starts `sh script args...` in its own session, so it outlives Aerion. */
    bool startDetachedShellScript (const juce::File& script, const juce::StringArray& args)
    {
        juce::StringArray all { "/bin/sh", script.getFullPathName() };
        all.addArray (args);

        std::vector<std::string> storage;
        for (const auto& a : all)
            storage.push_back (a.toStdString());
        std::vector<char*> argv;
        for (auto& s : storage)
            argv.push_back (s.data());
        argv.push_back (nullptr);

        posix_spawnattr_t attr;
        posix_spawnattr_init (&attr);
        posix_spawnattr_setflags (&attr, POSIX_SPAWN_SETSID);
        pid_t pid = 0;
        const auto result = posix_spawn (&pid, "/bin/sh", nullptr, &attr, argv.data(), environ);
        posix_spawnattr_destroy (&attr);
        return result == 0;
    }
   #endif

    bool startUpdate (const PendingUpdate& update)
    {
        switch (update.method)
        {
            case InstallMethod::silentInstaller:
            {
                const auto here = currentInstallation();
                const auto args = silentInstallerArguments (here.app, update.relaunch, here.hasDesktopShortcut);
                juce::Logger::writeToLog ("Updates: installing " + update.file.getFullPathName() + " " + args);
                return update.file.startAsProcess (args);
            }

            case InstallMethod::replaceApp:
            {
               #if JUCE_MAC
                const auto script = update.file.getSiblingFile ("apply-update.sh");
                if (! script.replaceWithText (replaceAppScript()))
                    return false;

                const auto here = currentInstallation();
                juce::Logger::writeToLog ("Updates: replacing " + here.app.getFullPathName() + " with " + update.file.getFullPathName());
                return startDetachedShellScript (script, { juce::String ((int) getpid()),
                                                           update.file.getFullPathName(),
                                                           here.app.getFullPathName(),
                                                           update.relaunch ? "1" : "0" });
               #else
                return false;
               #endif
            }

            case InstallMethod::interactiveInstaller:
                // Windows runs the installer (it asks for elevation itself);
                // macOS opens the disk image in Finder.
                juce::Logger::writeToLog ("Updates: starting " + update.file.getFullPathName());
                return update.file.startAsProcess();
        }
        return false;
    }
}

bool applyPendingUpdate (const juce::PropertiesFile::Options& userSettings)
{
    const auto update = std::exchange (pendingUpdate(), std::nullopt);
    if (! update.has_value() || ! update->file.existsAsFile())
        return false;

    // Noted before starting, so the next start can tell whether it worked.
    {
        juce::PropertiesFile settings (userSettings);
        settings.setValue (installingKey, update->version.toString());
        settings.setValue (installingPageKey, update->pageUrl);
        settings.saveIfNeeded();
    }

    const bool started = startUpdate (*update);
    if (! started)
        juce::Logger::writeToLog ("Updates: could not start the update");
    return started;
}

LastUpdate takeLastUpdate (juce::PropertiesFile& settings, const Version& running)
{
    LastUpdate last;
    const auto noted = Version::parse (settings.getValue (installingKey));
    if (! noted.has_value())
        return last;

    last.version = *noted;
    last.pageUrl = settings.getValue (installingPageKey);
    last.result  = running < *noted ? LastUpdate::Result::failed : LastUpdate::Result::installed;

    settings.removeValue (installingKey);
    settings.removeValue (installingPageKey);
    settings.saveIfNeeded();
    return last;
}
}
