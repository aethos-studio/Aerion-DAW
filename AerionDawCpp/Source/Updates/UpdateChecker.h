#pragma once

// In-app updates (Help › Check for Updates, and a check at startup).
//
// Aerion asks GitHub for its releases, picks the newest one this build should
// install, downloads it, checks it against the size and SHA-256 GitHub
// publishes for it, and installs it once Aerion has closed. An installed copy
// updates without any installer window: on Windows the installer runs silently
// (/S) into the folder Aerion runs from; on macOS a zipped app replaces the
// installed bundle; on Linux the system's package tool installs the new package,
// after the system's own password window. Each can open Aerion again afterwards
// ("Restart Now").
// Other copies (a local build, a Mac app Aerion cannot replace) fall back to
// running the installer or opening the disk image, as before.
//
// Everything here except checkForUpdate(), download() and
// applyPendingUpdate() works without a network, so the tests cover how a
// release and an install method are chosen.

#include <JuceHeader.h>
#include <functional>
#include <optional>
#include <vector>

namespace Updates
{
    inline constexpr const char* releasesUrl = "https://api.github.com/repos/aethos-studio/Aerion-DAW/releases?per_page=30";

    // User settings keys.
    inline constexpr const char* autoCheckKey      = "updates.autoCheck";        // bool, default true: check, download and install on quit
    inline constexpr const char* skippedVersionKey = "updates.skippedVersion";   // e.g. "0.6.0"
    inline constexpr const char* installingKey     = "updates.installing";       // version handed to the installer at the last quit
    inline constexpr const char* installingPageKey = "updates.installingPage";   // its release page

    /** A semantic version such as 0.6.0 or 0.6.0-alpha.2, optionally with a
        fourth number for a hotfix release (0.5.1.1). */
    struct Version
    {
        int major = 0, minor = 0, patch = 0, revision = 0;
        juce::String preRelease;   // "alpha.2"; empty for a final release

        /** Accepts a leading "v" and ignores build metadata ("+..."). */
        static std::optional<Version> parse (juce::String text);

        /** Below zero, zero or above zero. A pre-release sorts before its final
            release; its identifiers compare as in semver: numbers numerically
            and before words, words alphabetically, and more of them is later. */
        static int compare (const Version& a, const Version& b);

        bool isPreRelease() const                  { return preRelease.isNotEmpty(); }
        juce::String toString() const;

        bool operator<  (const Version& o) const   { return compare (*this, o) < 0; }
        bool operator== (const Version& o) const   { return compare (*this, o) == 0; }
    };

    enum class Platform { windows, macOS, linuxDeb, linuxRpm, unsupported };
    Platform currentPlatform();

    /** One downloadable file of a release. */
    struct Asset
    {
        juce::String name, url;
        juce::String sha256;     // lower-case hex; empty if GitHub gave none
        juce::int64  size = 0;

        bool isValid() const     { return url.isNotEmpty(); }
    };

    struct Release
    {
        Version      version;
        juce::String tag, title, notes, pageUrl;
        bool         preRelease = false;

        Asset installer;     // .exe (Windows), .dmg (macOS), .deb or .rpm (Linux)
        Asset appArchive;    // macOS: the app bundle zipped, for updating in place; may be missing
        Asset suite;         // Linux: the package with the suite's VST3 plugins; may be missing
    };

    /** The newest release in GitHub's /releases JSON that is newer than
        `current` and has an installer for `platform`. Drafts are skipped, and
        pre-releases unless includePreReleases. */
    std::optional<Release> findUpdate (const juce::var& releases, const Version& current,
                                       bool includePreReleases, Platform platform);

    /** This build's version: the release tag it was packaged from, or the
        project version for a local build. */
    Version currentVersion();

    /** A version as people read it: "0.5.1 Alpha", or "0.5.1-alpha.2" when the
        release tag already carries a pre-release label. */
    juce::String versionText (const Version& v);

    /** This build's own version as text, ignoring AERION_PRETEND_VERSION. The
        About dialog, crash reports and the log show this. */
    juce::String buildVersionText();

    /** Alpha and beta builds, and builds of a pre-release tag, also take pre-releases. */
    bool buildTakesPreReleases();

    struct CheckResult
    {
        juce::String           error;    // empty if GitHub answered
        std::optional<Release> update;   // empty if Aerion is up to date
    };

    /** Asks GitHub. Blocks, so call it off the message thread. */
    CheckResult checkForUpdate (const Version& current = currentVersion(),
                                bool includePreReleases = buildTakesPreReleases());

    //==============================================================================
    // How an update is installed.

    enum class InstallMethod
    {
        silentInstaller,        // Windows: the installer with /S into Aerion's own folder
        replaceApp,             // macOS: the zipped app replaces the installed bundle
        systemPackage,          // Linux: apt or dnf installs the package, as root through pkexec
        interactiveInstaller    // run the installer (Windows), or open the disk image (macOS) or the package (Linux)
    };

    /** Where this copy of Aerion lives and whether it can update itself. */
    struct Installation
    {
        juce::File app;                    // Windows: the folder of the exe; macOS: the .app bundle
        bool canUpdateInPlace = false;     // installed by the installer (Windows) or as a package (Linux), or a bundle Aerion may replace (macOS)
        bool hasDesktopShortcut = false;   // Windows: an "Aerion DAW" shortcut on a desktop
        bool hasRefract = false;           // Windows: the optional Refract component is installed
        bool hasSuite = false;             // Linux: the suite's VST3 plugins are installed, from their own package
    };

    /** This running copy. */
    Installation currentInstallation();

    /** Whether a macOS bundle at `bundle` can be replaced by the user running
        Aerion: an .app that is not running from a disk image, App
        Translocation or a build folder, in a folder the user may write to. */
    bool canReplaceAppBundle (const juce::File& bundle);

    InstallMethod chooseInstallMethod (Platform, const Release&, const Installation&);

    /** The file to download for that method. */
    const Asset& assetFor (const Release&, InstallMethod);

    /** What to download for that method: assetFor(), and the suite's package if
        this copy has the suite. */
    std::vector<Asset> assetsFor (const Release&, InstallMethod, const Installation&);

    /** True if the update installs and opens Aerion again without any window
        of its own (the system may ask for permission), so it can be downloaded in the background and installed
        whenever Aerion closes. */
    inline bool installsQuietly (InstallMethod m)   { return m != InstallMethod::interactiveInstaller; }

    /** Command-line arguments for a silent Windows install into `installFolder`.
        /D= must come last and stay unquoted (NSIS reads the rest of the line).
        Refract is always named, with or without, so the installer never
        falls back on what it remembers from an earlier install. */
    juce::String silentInstallerArguments (const juce::File& installFolder, bool relaunch, bool desktopShortcut, bool refract);

    /** Windows: whether the next update installs Refract. What is installed now,
        until the user chooses otherwise in the update window (message thread;
        kept until Aerion closes, which is when an update installs). */
    bool updateIncludesRefract();
    void setUpdateIncludesRefract (bool);

    /** The shell script that replaces the macOS bundle once Aerion has quit:
        sh <script> <pid> <zip> <installed .app> <1 to open it afterwards>. */
    juce::String replaceAppScript();

    /** The shell script that installs a Linux package once Aerion has quit:
        sh <script> <pid> <program> <1 to open it afterwards> <command that installs>.
        It opens Aerion again even if nothing was installed (the password window
        was closed, say), so that Aerion is back and can tell. */
    juce::String systemPackageScript();

    /** Writes one of these scripts as sh needs it: with Unix line ends, which
        File::replaceWithText() does not keep unless told to. */
    bool writeScript (const juce::File&, const juce::String& script);

    /** That command: pkexec, Aerion's install-update, then each downloaded
        package behind its SHA-256. Empty if a package is missing or changed. */
    juce::StringArray systemPackageCommand (const std::vector<Asset>&, const juce::File& folder);

    //==============================================================================
    /** Where installers are downloaded to. */
    juce::File getDownloadFolder();

    /** Where download() puts an asset. */
    juce::File downloadTargetFor (const Asset&, const juce::File& folder = getDownloadFolder());

    /** Downloads `asset` to `target`, calling onProgress with 0..1 (or -1 when
        the size is unknown); onProgress returning false cancels. Then checks the
        file with verifyDownload(). Blocks. Returns an empty string on success,
        otherwise what went wrong. */
    juce::String download (const Asset&, const juce::File& target,
                           const std::function<bool (double)>& onProgress);

    /** The same for several assets, one after the other, into `folder`. */
    juce::String download (const std::vector<Asset>&, const juce::File& folder,
                           const std::function<bool (double)>& onProgress);

    /** Empty if the file has the size and SHA-256 the asset names, otherwise
        what does not match. */
    juce::String verifyDownload (const juce::File&, const Asset&);

    //==============================================================================
    /** A downloaded and checked update, installed when Aerion closes. */
    struct PendingUpdate
    {
        juce::File    file;
        std::vector<Asset> assets;        // systemPackage: all packages, downloaded next to `file`
        Version       version;
        InstallMethod method = InstallMethod::interactiveInstaller;
        juce::String  pageUrl;
        bool          relaunch = false;   // open Aerion again afterwards (Restart Now)
    };

    void setPendingUpdate (std::optional<PendingUpdate>);
    std::optional<PendingUpdate> getPendingUpdate();

    /** Restart Now sets this; a cancelled quit clears it again. */
    void setRelaunchAfterUpdate (bool);

    /** Installs the pending update, if there is one: notes the version in the
        user settings (for the next start to report), then starts the installer
        or the script. Main.cpp calls it at shutdown, after the settings were
        saved. */
    bool applyPendingUpdate (const juce::PropertiesFile::Options& userSettings);

    /** What happened to the update the last session handed over. */
    struct LastUpdate
    {
        enum class Result { none, installed, failed };
        Result       result = Result::none;
        Version      version;
        juce::String pageUrl;
    };

    /** Reads and clears what applyPendingUpdate() noted. Installed if this
        build (`running`) is that version or newer. */
    LastUpdate takeLastUpdate (juce::PropertiesFile&, const Version& running);
}
