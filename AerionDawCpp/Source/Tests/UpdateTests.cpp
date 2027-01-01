#include <JuceHeader.h>
#include "../Updates/UpdateChecker.h"

//==============================================================================
// Updates: which GitHub release a build is offered, and the check on the
// downloaded installer. No network: the releases are JSON in GitHub's shape.
//==============================================================================

namespace
{
    using Updates::Platform;
    using Updates::Version;

    Version v (const char* text)   { return Version::parse (text).value_or (Version { -1, -1, -1, {} }); }

    juce::var release (const juce::String& tag, bool preRelease, bool draft = false,
                       juce::StringArray assetNames = { "AerionDAW-x-Windows.exe", "AerionDAW-x-macOS.dmg" })
    {
        juce::Array<juce::var> assets;
        for (const auto& name : assetNames)
        {
            auto* asset = new juce::DynamicObject();
            asset->setProperty ("name", name);
            asset->setProperty ("browser_download_url", "https://github.com/aethos-studio/Aerion-DAW/releases/download/" + tag + "/" + name);
            asset->setProperty ("size", 1234);
            asset->setProperty ("digest", "sha256:ABCDEF0123");
            assets.add (juce::var (asset));
        }

        auto* r = new juce::DynamicObject();
        r->setProperty ("tag_name", tag);
        r->setProperty ("name", "Aerion DAW " + tag);
        r->setProperty ("body", "# Notes for " + tag);
        r->setProperty ("html_url", "https://github.com/aethos-studio/Aerion-DAW/releases/tag/" + tag);
        r->setProperty ("prerelease", preRelease);
        r->setProperty ("draft", draft);
        r->setProperty ("assets", assets);
        return juce::var (r);
    }

    juce::var list (std::initializer_list<juce::var> items)
    {
        return juce::var (juce::Array<juce::var> (items));
    }
}

class UpdateTests final : public juce::UnitTest
{
public:
    UpdateTests() : juce::UnitTest ("Updates", "Aerion") {}

    void runTest() override
    {
        beginTest ("versions are parsed from tags");
        {
            const auto a = Version::parse ("v0.6.0-alpha.2");
            expect (a.has_value());
            expectEquals (a->minor, 6);
            expectEquals (a->preRelease, juce::String ("alpha.2"));
            expectEquals (Version::parse ("0.5.0+build.7")->toString(), juce::String ("0.5.0"));
            expectEquals (Version::parse ("V1.2.3-Beta")->toString(), juce::String ("1.2.3-beta"));
            expectEquals (Version::parse ("v0.5.1.1")->toString(), juce::String ("0.5.1.1"));
            expectEquals (Version::parse ("0.5.1.0")->toString(), juce::String ("0.5.1"));

            for (auto* bad : { "", "v", "0.5", "1.2.3.4.5", "1.2.3.x", "1.x.3", "1.2.3-", "1.2.3-al..pha", "1.2.3-al_pha" })
                expect (! Version::parse (bad).has_value(), juce::String ("parsed: ") + bad);
        }

        beginTest ("versions are ordered as in semver");
        {
            const char* ascending[] = { "0.5.0-alpha", "0.5.0-alpha.1", "0.5.0-alpha.2", "0.5.0-alpha.10",
                                        "0.5.0-alpha.beta", "0.5.0-beta", "0.5.0-rc.1", "0.5.0", "0.5.1",
                                        "0.5.1.1", "0.5.1.2", "0.5.2", "0.6.0-alpha", "0.6.0", "0.10.0", "1.0.0" };
            for (size_t i = 0; i + 1 < std::size (ascending); ++i)
            {
                expect (v (ascending[i]) < v (ascending[i + 1]), juce::String (ascending[i]) + " < " + ascending[i + 1]);
                expect (! (v (ascending[i + 1]) < v (ascending[i])));
            }
            expect (v ("v0.5.0") == v ("0.5.0"));
        }

        beginTest ("the newest newer release with an installer is offered");
        {
            const auto releases = list ({ release ("v0.5.0", true), release ("v0.7.0", false),
                                          release ("v0.6.0", false), release ("v0.4.0", false) });
            const auto update = Updates::findUpdate (releases, v ("0.5.0"), false, Platform::windows);
            expect (update.has_value());
            expectEquals (update->version.toString(), juce::String ("0.7.0"));
            expectEquals (update->tag, juce::String ("v0.7.0"));
            expectEquals (update->installer.name, juce::String ("AerionDAW-x-Windows.exe"));
            expect (update->installer.url.endsWith ("/v0.7.0/AerionDAW-x-Windows.exe"));
            expectEquals (update->installer.sha256, juce::String ("abcdef0123"));
            expectEquals (update->installer.size, (juce::int64) 1234);
            expectEquals (update->notes, juce::String ("# Notes for v0.7.0"));
            expect (! update->appArchive.isValid(), "Windows takes no app archive");
        }

        beginTest ("nothing is offered when the build is up to date");
        {
            const auto releases = list ({ release ("v0.5.0", true), release ("v0.4.0", false) });
            expect (! Updates::findUpdate (releases, v ("0.5.0"), true, Platform::windows).has_value());
            expect (! Updates::findUpdate (juce::var(), v ("0.5.0"), true, Platform::windows).has_value());
        }

        beginTest ("pre-releases only for builds that take them, drafts never");
        {
            const auto releases = list ({ release ("v0.6.0-alpha.1", false), release ("v0.5.1", true),
                                          release ("v0.9.0", false, true) });
            expect (! Updates::findUpdate (releases, v ("0.5.0"), false, Platform::windows).has_value());

            const auto update = Updates::findUpdate (releases, v ("0.5.0"), true, Platform::windows);
            expect (update.has_value());
            expectEquals (update->version.toString(), juce::String ("0.6.0-alpha.1"));
            expect (update->preRelease, "a tag with a pre-release suffix counts as a pre-release");

            // An alpha build of a version is older than that version's final release.
            const auto final = list ({ release ("v0.6.0", false) });
            expect (Updates::findUpdate (final, v ("0.6.0-alpha.3"), true, Platform::windows).has_value());
        }

        beginTest ("each platform gets its own installer");
        {
            const auto releases = list ({ release ("v0.6.0", false, false, { "AerionDAW-0.6.0-Darwin.dmg", "AerionDAW-0.6.0-Windows.exe" }),
                                          release ("v0.7.0", false, false, { "AerionDAW-0.7.0-Windows.exe" }) });

            expectEquals (Updates::findUpdate (releases, v ("0.5.0"), false, Platform::macOS)->installer.name,
                          juce::String ("AerionDAW-0.6.0-Darwin.dmg"));
            expectEquals (Updates::findUpdate (releases, v ("0.5.0"), false, Platform::windows)->installer.name,
                          juce::String ("AerionDAW-0.7.0-Windows.exe"));
            expect (! Updates::findUpdate (releases, v ("0.5.0"), false, Platform::unsupported).has_value());
            expect (! Updates::findUpdate (releases, v ("0.5.0"), false, Platform::linuxDeb).has_value(), "no Linux package yet");
            const auto packages = juce::JSON::parse (R"([{"tag_name":"v0.8.0","assets":[
                {"name":"AetherisSuite-0.8.0-Linux-x86_64.deb","browser_download_url":"https://x/suite.deb"},
                {"name":"AerionDAW-0.8.0-Linux-x86_64.deb","browser_download_url":"https://x/aerion.deb"},
                {"name":"AerionDAW-0.8.0-Linux-x86_64.rpm","browser_download_url":"https://x/aerion.rpm"}]}])");
            for (auto [platform, url] : { std::pair { Platform::linuxDeb, "https://x/aerion.deb" }, { Platform::linuxRpm, "https://x/aerion.rpm" } })
            {
                const auto found = Updates::findUpdate (packages, v ("0.7.2"), false, platform);
                expect (found.has_value() && found->installer.url == url, url);
                expect (found.has_value() && found->suite.isValid() == (platform == Platform::linuxDeb), "the suite's package, if there is one");
            }
        }

        beginTest ("macOS also gets the zipped app, when the release has one");
        {
            const auto releases = list ({ release ("v0.6.0", false, false, { "AerionDAW-0.6.0-macOS.dmg", "AerionDAW-0.6.0-macOS.zip",
                                                                            "AerionDAW-0.6.0-Windows.exe" }) });
            const auto mac = Updates::findUpdate (releases, v ("0.5.0"), false, Platform::macOS);
            expect (mac.has_value());
            expectEquals (mac->installer.name, juce::String ("AerionDAW-0.6.0-macOS.dmg"));
            expectEquals (mac->appArchive.name, juce::String ("AerionDAW-0.6.0-macOS.zip"));
            expectEquals (mac->appArchive.sha256, juce::String ("abcdef0123"));

            // A zip alone is no installer: older releases and copies that cannot
            // replace themselves need the disk image.
            const auto zipOnly = list ({ release ("v0.6.0", false, false, { "AerionDAW-0.6.0-macOS.zip" }) });
            expect (! Updates::findUpdate (zipOnly, v ("0.5.0"), false, Platform::macOS).has_value());
        }

        beginTest ("an installed copy updates quietly, anything else runs the installer");
        {
            using Updates::InstallMethod;
            Updates::Release withZip, withoutZip;
            withZip.installer.url    = withoutZip.installer.url = "https://example/AerionDAW-macOS.dmg";
            withZip.appArchive.url   = "https://example/AerionDAW-macOS.zip";

            Updates::Installation installed, other;
            installed.canUpdateInPlace = true;

            expect (Updates::chooseInstallMethod (Platform::windows, withoutZip, installed) == InstallMethod::silentInstaller);
            expect (Updates::chooseInstallMethod (Platform::windows, withoutZip, other)     == InstallMethod::interactiveInstaller);
            expect (Updates::chooseInstallMethod (Platform::macOS,   withZip,    installed) == InstallMethod::replaceApp);
            expect (Updates::chooseInstallMethod (Platform::macOS,   withoutZip, installed) == InstallMethod::interactiveInstaller);
            expect (Updates::chooseInstallMethod (Platform::macOS,   withZip,    other)     == InstallMethod::interactiveInstaller);

            expect (Updates::chooseInstallMethod (Platform::linuxDeb, withoutZip, installed) == InstallMethod::systemPackage);
            expect (Updates::chooseInstallMethod (Platform::linuxRpm, withoutZip, installed) == InstallMethod::systemPackage);
            expect (Updates::chooseInstallMethod (Platform::linuxDeb, withoutZip, other)     == InstallMethod::interactiveInstaller);
            expect (Updates::installsQuietly (InstallMethod::systemPackage));

            auto withSuite = withoutZip;
            withSuite.suite.url = "https://x/suite.deb";
            auto hasSuite = installed;
            hasSuite.hasSuite = true;
            expect (Updates::assetsFor (withSuite, InstallMethod::systemPackage, installed).size() == 1, "the suite is not installed");
            expect (Updates::assetsFor (withSuite, InstallMethod::systemPackage, hasSuite).size() == 2, "both are updated");
            expect (Updates::assetsFor (withoutZip, InstallMethod::systemPackage, hasSuite).size() == 1, "the release has no suite package");

            expect (&Updates::assetFor (withZip, InstallMethod::replaceApp) == &withZip.appArchive);
            expect (&Updates::assetFor (withZip, InstallMethod::interactiveInstaller) == &withZip.installer);
            expect (&Updates::assetFor (withZip, InstallMethod::silentInstaller) == &withZip.installer);

            expect (Updates::installsQuietly (InstallMethod::silentInstaller));
            expect (Updates::installsQuietly (InstallMethod::replaceApp));
            expect (! Updates::installsQuietly (InstallMethod::interactiveInstaller));
        }

        beginTest ("the silent installer gets its folder last and unquoted");
        {
            const juce::File folder (juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("Aerion DAW"));
            const auto path = folder.getFullPathName();

            expectEquals (Updates::silentInstallerArguments (folder, false, false, false), "/S /NOREFRACT /D=" + path);
            expectEquals (Updates::silentInstallerArguments (folder, true, true, true), "/S /RELAUNCH /DESKTOP /REFRACT /D=" + path);
            expectEquals (Updates::silentInstallerArguments (folder, false, true, false), "/S /DESKTOP /NOREFRACT /D=" + path);

            Updates::setUpdateIncludesRefract (true);
            expect (Updates::updateIncludesRefract(), "the choice in the update window holds");
            Updates::setUpdateIncludesRefract (false);
            expect (! Updates::updateIncludesRefract());
        }

        beginTest ("the macOS update script is plain sh with Unix line ends");
        {
            const auto script = Updates::replaceAppScript();
            expect (script.startsWith ("#!/bin/sh\n"));
            expect (! script.containsChar ('\r'), "a carriage return would end up in each command");
            expect (script.contains ("ditto -x -k"));
            expect (script.contains ("kill -0 \"$pid\""), "waits for Aerion to quit");

            const juce::TemporaryFile file (".sh");
            expect (Updates::writeScript (file.getFile(), script));
            expect (! file.getFile().loadFileAsString().containsChar ('\r'), "the file on disk as well");
           #if ! JUCE_WINDOWS
            juce::ChildProcess check;
            expect (check.start (juce::StringArray { "/bin/sh", "-n", file.getFile().getFullPathName() }));
            expect (check.waitForProcessToFinish (5000) && check.getExitCode() == 0, "sh can read it");
           #endif
        }

        beginTest ("the Linux update passes on only packages that are still the downloaded ones");
        {
            const juce::TemporaryFile temp;
            const auto folder = temp.getFile();
            expect (folder.createDirectory().wasOk());
            std::vector<Updates::Asset> assets (2);
            assets[0].name = "AerionDAW-0.8.0-Linux-x86_64.deb";
            assets[1].name = "AetherisSuite-0.8.0-Linux-x86_64.deb";
            for (auto& a : assets)
            {
                const auto file = Updates::downloadTargetFor (a, folder);
                file.replaceWithText (a.name);
                a.size = file.getSize();
                a.sha256 = juce::SHA256 (file).toHexString();
            }
            const auto command = Updates::systemPackageCommand (assets, folder);
            expectEquals (command.size(), 6);
            expect (command[0].endsWith ("pkexec") && command[1].endsWith ("install-update"));
            expectEquals (command[2], assets[0].sha256);
            expectEquals (command[5], Updates::downloadTargetFor (assets[1], folder).getFullPathName());

            Updates::downloadTargetFor (assets[1], folder).replaceWithText ("something else");
            expect (Updates::systemPackageCommand (assets, folder).isEmpty());
            expect (Updates::systemPackageCommand ({}, folder).isEmpty());
            folder.deleteRecursively();
        }

       #if JUCE_LINUX
        beginTest ("the Linux update waits for Aerion, installs and opens it again");
        {
            const juce::TemporaryFile temp;
            const auto folder = temp.getFile();
            expect (folder.createDirectory().wasOk());
            const auto script = folder.getChildFile ("apply-update.sh");
            expect (Updates::writeScript (script, Updates::systemPackageScript()));
            expect (! Updates::systemPackageScript().containsChar ('\r'));

            // Stands in for Aerion, and for the command that installs.
            const auto app = folder.getChildFile ("Aerion DAW"), installer = folder.getChildFile ("installer");
            const auto trace = folder.getChildFile ("trace");
            app.replaceWithText ("#!/bin/sh\necho opened >> '" + trace.getFullPathName() + "'\n", false, false, "\n");
            installer.replaceWithText ("#!/bin/sh\necho \"install $2\" >> '" + trace.getFullPathName() + "'\nexit $1\n", false, false, "\n");
            app.setExecutePermission (true);
            installer.setExecutePermission (true);

            const auto run = [&] (const char* relaunch, const char* code)
            {
                trace.deleteFile();
                juce::ChildProcess p;
                // 2147483647 is above the highest process number Linux gives out.
                expect (p.start (juce::StringArray { "/bin/sh", script.getFullPathName(), "2147483647", app.getFullPathName(),
                                                     relaunch, installer.getFullPathName(), code, "a package" }));
                expect (p.waitForProcessToFinish (10000));
                return trace.loadFileAsString();
            };
            expectEquals (run ("1", "0"),   juce::String ("install a package\nopened\n"));
            expectEquals (run ("0", "0"),   juce::String ("install a package\n"));
            expectEquals (run ("1", "126"), juce::String ("install a package\nopened\n"), "the password window was closed");
            expect (folder.getChildFile ("update.log").loadFileAsString().contains ("no permission given"));

            juce::ChildProcess aerion, update;
            trace.deleteFile();
            expect (aerion.start (juce::StringArray { "/bin/sleep", "30" }));
            int pid = 0;
            for (const auto& f : juce::File ("/proc/self/task").findChildFiles (juce::File::findDirectories, false))
                for (const auto& child : juce::StringArray::fromTokens (f.getChildFile ("children").loadFileAsString(), " ", ""))
                    if (child.isNotEmpty())
                        pid = child.getIntValue();
            expect (pid > 0);
            expect (update.start (juce::StringArray { "/bin/sh", script.getFullPathName(), juce::String (pid), app.getFullPathName(),
                                                      "1", installer.getFullPathName(), "0", "later" }));
            expect (! update.waitForProcessToFinish (700) && ! trace.existsAsFile(), "waits while Aerion is open");
            aerion.kill();
            aerion.waitForProcessToFinish (2000);
            expect (update.waitForProcessToFinish (5000) && trace.loadFileAsString().contains ("opened"));
            folder.deleteRecursively();
        }
       #endif

        beginTest ("only a bundle the user can replace updates in place");
        {
            const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                  .getChildFile ("AerionUpdateTests-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
            const auto app = root.getChildFile ("Aerion DAW.app");
            const auto buildApp = root.getChildFile ("AerionDaw_artefacts").getChildFile ("Aerion DAW.app");
            const auto notAnApp = root.getChildFile ("Aerion DAW");
            for (const auto& dir : { app, buildApp, notAnApp })
                expect (dir.createDirectory().wasOk());

            expect (Updates::canReplaceAppBundle (app));
            expect (! Updates::canReplaceAppBundle (buildApp), "a local build");
            expect (! Updates::canReplaceAppBundle (notAnApp), "not a bundle");
            expect (! Updates::canReplaceAppBundle (root.getChildFile ("Missing.app")));
           #if JUCE_MAC
            expect (! Updates::canReplaceAppBundle (juce::File ("/Volumes/Aerion DAW 0.5.5/Aerion DAW.app")), "the disk image");
           #endif

            root.deleteRecursively();
        }

        beginTest ("the next start reports whether the update went in");
        {
            juce::TemporaryFile temp (".settings");
            juce::PropertiesFile::Options options;
            options.applicationName = "AerionUpdateTests";
            options.filenameSuffix  = "settings";
            juce::PropertiesFile settings (temp.getFile(), options);

            expect (Updates::takeLastUpdate (settings, v ("0.5.4")).result == Updates::LastUpdate::Result::none);

            const auto note = [&settings] (const char* version)
            {
                settings.setValue (Updates::installingKey, version);
                settings.setValue (Updates::installingPageKey, "https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.5");
            };

            note ("0.5.5");
            auto last = Updates::takeLastUpdate (settings, v ("0.5.5"));
            expect (last.result == Updates::LastUpdate::Result::installed);
            expectEquals (last.version.toString(), juce::String ("0.5.5"));
            expect (last.pageUrl.endsWith ("/v0.5.5"));
            expect (! settings.containsKey (Updates::installingKey), "reported once");
            expect (Updates::takeLastUpdate (settings, v ("0.5.5")).result == Updates::LastUpdate::Result::none);

            note ("0.5.5");
            expect (Updates::takeLastUpdate (settings, v ("0.5.4")).result == Updates::LastUpdate::Result::failed);

            note ("0.5.5");
            expect (Updates::takeLastUpdate (settings, v ("0.6.0")).result == Updates::LastUpdate::Result::installed,
                    "a newer version counts too");
        }

        beginTest ("nothing is installed without a downloaded update");
        {
            juce::TemporaryFile temp (".settings");
            juce::PropertiesFile::Options options;
            options.applicationName = "AerionUpdateTests";
            options.filenameSuffix  = "settings";
            options.folderName      = temp.getFile().getParentDirectory().getFullPathName();

            Updates::setPendingUpdate (std::nullopt);
            expect (! Updates::applyPendingUpdate (options));

            Updates::PendingUpdate missing;
            missing.file = temp.getFile().getSiblingFile ("no-such-installer.exe");
            missing.version = v ("0.5.5");
            Updates::setPendingUpdate (missing);
            expect (! Updates::applyPendingUpdate (options));
            expect (! Updates::getPendingUpdate().has_value(), "taken, so a second quit path does not try again");
        }

        beginTest ("a download is checked against the asset's size and SHA-256");
        {
            const juce::TemporaryFile temp (".exe");
            const auto file = temp.getFile();
            file.replaceWithText ("installer bytes");

            Updates::Asset a;
            a.size   = file.getSize();
            a.sha256 = juce::SHA256 (file).toHexString();
            expect (Updates::verifyDownload (file, a).isEmpty());

            a.sha256 = juce::String::repeatedString ("0", 64);
            expect (Updates::verifyDownload (file, a).contains ("checksum"));

            a.sha256 = {};
            a.size   = file.getSize() + 10;
            expect (Updates::verifyDownload (file, a).contains ("incomplete"));

            expect (Updates::verifyDownload (file.getSiblingFile ("missing.exe"), a).isNotEmpty());
        }

        beginTest ("this build knows its own version");
        expect (Updates::currentVersion().major >= 0 && ! (Updates::currentVersion() == Version { 0, 0, 0, {} }));

        beginTest ("the version reads the same everywhere");
        {
            // A pre-release tag already says what it is; a final one gets the release stage.
            expectEquals (Updates::versionText (v ("0.5.1-alpha.2")), juce::String ("0.5.1-alpha.2"));
            expect (Updates::versionText (v ("0.5.1")).startsWith ("0.5.1"));

            // What About, the log and crash reports show is this build's own version.
            const auto own = Version::parse (AERION_BUILD_VERSION);
            expect (own.has_value());
            if (own.has_value())
                expectEquals (Updates::buildVersionText(), Updates::versionText (*own));
        }
    }
};

static UpdateTests updateTests;
