#pragma once

// Runs the update checks for MainComponent: a quiet one shortly after startup
// (unless Help › Update Automatically is off) and one on demand from
// Help › Check for Updates, which always reports what it found.
//
// A copy that can update itself without an installer window (see
// Updates::installsQuietly) downloads a newer release in the background after
// the quiet check, with a notice in the toolbar, and then opens the update
// window by itself, once, as soon as that does not get in the way (see
// mayInterrupt). The update installs whenever Aerion closes; Restart Now in the
// window closes Aerion and opens it again on the new version. The next start
// reports what happened: "Updated to ..." in the toolbar, or a message if the
// update did not install. While Aerion stays open it checks again every few hours.
//
// Checks and downloads run on their own threads; a timer on the message thread
// picks up the answers.

#include "UpdateDialog.h"

class Updater : private juce::Timer
{
public:
    /** The user wants Aerion closed now so the update can install. */
    std::function<void()> onInstallRequested;

    /** Whether a window may open by itself now: not while playing or recording,
        or while the user is in another program. */
    std::function<bool()> mayInterrupt;

    /** The toolbar notice changed (see getNotice). */
    std::function<void()> onNoticeChanged;

    explicit Updater (juce::PropertiesFile* userSettings) : settings (userSettings) {}

    ~Updater() override
    {
        stopTimer();
        if (checker != nullptr)
            checker->stopThread (12000);
        download.reset();
        if (dialog != nullptr)
            if (auto* window = dialog->findParentComponentOfClass<juce::DialogWindow>())
                delete window;
    }

    bool isAutoCheckEnabled() const
    {
        return settings == nullptr || settings->getBoolValue (Updates::autoCheckKey, true);
    }

    void setAutoCheckEnabled (bool shouldCheck)
    {
        if (settings != nullptr)
            settings->setValue (Updates::autoCheckKey, shouldCheck);
    }

    /** Reports the last session's update, clears out old downloads, then checks
        quietly after `delayMs`, if automatic updates are on. */
    void checkAfterStartup (int delayMs = 8000)
    {
        if (settings != nullptr)
            lastUpdate = Updates::takeLastUpdate (*settings, Updates::currentVersion());

        // The notice can show at once; a message waits until the main window is up.
        if (lastUpdate.result == Updates::LastUpdate::Result::installed)
            reportLastUpdate();
        else if (lastUpdate.result == Updates::LastUpdate::Result::failed)
            failureReportDueMs = juce::Time::getMillisecondCounter() + 4000;

        if (! Updates::getPendingUpdate().has_value())
        {
            // What the script that installed the update wrote goes with the folder.
            if (const auto log = Updates::getDownloadFolder().getChildFile ("update.log"); log.existsAsFile())
                juce::Logger::writeToLog ("Updates: the last update said:\n" + log.loadFileAsString().getLastCharacters (4000).trim());
            Updates::getDownloadFolder().deleteRecursively();
        }

        if (isAutoCheckEnabled())
            startupCheckDueMs = juce::Time::getMillisecondCounter() + (juce::uint32) delayMs;

        startTimer (250);
    }

    /** Help › Check for Updates. */
    void checkNow()
    {
        if (dialog != nullptr)
        {
            dialog->getTopLevelComponent()->toFront (true);
            return;
        }

        if (readyRelease.has_value())
            return showReadyUpdate();

        if (download != nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Check for Updates",
                "Aerion is downloading version " + download->release.version.toString() + " in the background ("
                    + juce::String (juce::roundToInt (100.0 * juce::jlimit (0.0, 1.0, download->thread.progress.load())))
                    + "% so far). A window opens when it is ready to install.");
            return;
        }

        reportResult = true;
        startCheck();
    }

    //==============================================================================
    /** The toolbar notice: "DOWNLOADING UPDATE", "UPDATE READY", "UPDATED TO 0.5.5", or empty. */
    juce::String getNotice() const         { return notice; }
    juce::String getNoticeTooltip() const  { return noticeTooltip; }

    /** The toolbar notice was clicked. */
    void noticeClicked()
    {
        if (readyRelease.has_value())
            return showReadyUpdate();

        if (download != nullptr)
            return checkNow();   // says how far it is

        if (updatedPageUrl.startsWithIgnoreCase ("https://"))
            juce::URL (updatedPageUrl).launchInDefaultBrowser();
        setNotice ({}, {});
    }

    /** A download in the background ended, with an error or a checked file. */
    void backgroundDownloadEnded (const Updates::Release& release, Updates::InstallMethod method,
                                  const juce::File& file, const juce::String& error)
    {
        if (error.isNotEmpty())
        {
            // The window offers it instead, so the user knows and can try again.
            juce::Logger::writeToLog ("Updates: background download failed: " + error);
            setNotice ({}, {});
            openWhenIdle (release, method, {});
            return;
        }

        juce::Logger::writeToLog ("Updates: downloaded and checked " + file.getFullPathName());
        makePending (release, method, file, false);
        openWhenIdle (release, method, file);
    }

    bool isWindowOpen() const   { return dialog != nullptr; }

private:
    static constexpr juce::uint32 recheckMs = 4 * 60 * 60 * 1000;

    class CheckThread : public juce::Thread
    {
    public:
        CheckThread() : juce::Thread ("Aerion update check") {}

        void run() override
        {
            result = Updates::checkForUpdate();
            done = true;
        }

        Updates::CheckResult result;   // read only once done is true
        std::atomic<bool> done { false };
    };

    struct BackgroundDownload
    {
        BackgroundDownload (Updates::Release r, Updates::InstallMethod m)
            : release (std::move (r)), method (m),
              thread (Updates::assetsFor (release, method, Updates::currentInstallation()))
        {
            thread.startThread (juce::Thread::Priority::low);
        }

        const Updates::Release release;
        const Updates::InstallMethod method;
        UpdateDownloadThread thread;
    };

    void startCheck()
    {
        startupCheckDueMs = 0;
        if (checker == nullptr)
        {
            checker = std::make_unique<CheckThread>();
            checker->startThread();
        }
        startTimer (250);
    }

    void timerCallback() override
    {
        if (startupCheckDueMs != 0 && juce::Time::getMillisecondCounter() >= startupCheckDueMs)
        {
            startupCheckDueMs = 0;
            if (isAutoCheckEnabled() && ! readyRelease.has_value() && dialog == nullptr && download == nullptr)
                startCheck();
        }

        if (waitingWindow != nullptr && canOpenNow())
            std::exchange (waitingWindow, nullptr)();

        if (failureReportDueMs != 0 && juce::Time::getMillisecondCounter() >= failureReportDueMs)
        {
            failureReportDueMs = 0;
            reportLastUpdate();
        }

        if (noticeHideAtMs != 0 && juce::Time::getMillisecondCounter() >= noticeHideAtMs)
        {
            noticeHideAtMs = 0;
            if (! readyRelease.has_value() && download == nullptr)
                setNotice ({}, {});
        }

        if (download != nullptr && download->thread.done)
            finishBackgroundDownload();

        if (checker != nullptr && checker->done)
        {
            checker->stopThread (1000);
            const auto result = checker->result;
            checker.reset();
            handleResult (result, std::exchange (reportResult, false));
        }

        // Nothing going on: look now and then whether the next check is due.
        if (checker == nullptr && download == nullptr && waitingWindow == nullptr
             && noticeHideAtMs == 0 && failureReportDueMs == 0)
        {
            if (startupCheckDueMs == 0)
                startupCheckDueMs = juce::Time::getMillisecondCounter() + recheckMs;
            const auto left = (juce::int64) startupCheckDueMs - (juce::int64) juce::Time::getMillisecondCounter();
            startTimer ((int) juce::jlimit ((juce::int64) 250, (juce::int64) 60000, left));
        }
    }

    bool canOpenNow() const
    {
        return dialog == nullptr
            && juce::Component::getCurrentlyModalComponent() == nullptr   // also an open menu
            && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown()
            && (mayInterrupt == nullptr || mayInterrupt());
    }

    /** Opens the update window by itself, once per version and session. */
    void openWhenIdle (const Updates::Release& release, Updates::InstallMethod method, const juce::File& file)
    {
        const auto version = release.version.toString();
        if (std::exchange (openedByItself, version) == version)
            return;

        waitingWindow = [this, release, method, file]
        {
            // Skipped or installed by hand while it waited.
            if (file == juce::File() || readyRelease.has_value())
                openDialog (release, method, file);
        };
        startTimer (250);
    }

    void handleResult (const Updates::CheckResult& result, bool report)
    {
        const auto current = Updates::versionText (Updates::currentVersion());

        if (result.error.isNotEmpty())
        {
            juce::Logger::writeToLog ("Updates: check failed: " + result.error);
            if (report)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Check for Updates",
                                                        "Aerion could not check for updates.\n\n" + result.error);
            return;
        }

        if (! result.update.has_value())
        {
            juce::Logger::writeToLog ("Updates: " + current + " is up to date");
            if (report)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Check for Updates",
                                                        "Aerion DAW " + current + " is up to date.");
            return;
        }

        const auto& release = *result.update;
        const auto version = release.version.toString();
        const auto method = Updates::chooseInstallMethod (Updates::currentPlatform(), release, Updates::currentInstallation());
        juce::Logger::writeToLog ("Updates: " + version + " is available (" + Updates::assetFor (release, method).name + ")");

        if (! report && settings != nullptr && settings->getValue (Updates::skippedVersionKey) == version)
            return;

        if (dialog != nullptr || download != nullptr)
            return;

        // The quiet check downloads in the background when the update can
        // install without a window of its own; otherwise it offers it.
        if (! report && Updates::installsQuietly (method))
        {
            juce::Logger::writeToLog ("Updates: downloading " + version + " in the background");
            download = std::make_unique<BackgroundDownload> (release, method);
            setNotice ("DOWNLOADING UPDATE",
                       "Aerion DAW " + version + " is being downloaded. A window opens when it is ready to install.");
            startTimer (250);
            return;
        }

        if (report)
            openDialog (release, method, {});
        else
            openWhenIdle (release, method, {});
    }

    void finishBackgroundDownload()
    {
        const auto finished = std::move (download);
        backgroundDownloadEnded (finished->release, finished->method, finished->thread.target, finished->thread.error);
    }

    void openDialog (const Updates::Release& release, Updates::InstallMethod method, const juce::File& downloaded)
    {
        waitingWindow = nullptr;   // the user got here first
        dialog = UpdateDialog::launch (release, method, downloaded,
            [this] (const Updates::Release& skipped)
            {
                juce::Logger::writeToLog ("Updates: skipping " + skipped.version.toString());
                if (settings != nullptr)
                    settings->setValue (Updates::skippedVersionKey, skipped.version.toString());
                dropPending();
            },
            [this, release, method] (const juce::File& file, bool installNow)
            {
                makePending (release, method, file, installNow);
                if (installNow && onInstallRequested != nullptr)
                    onInstallRequested();
            });
    }

    void showReadyUpdate()
    {
        if (const auto pending = Updates::getPendingUpdate(); pending.has_value() && readyRelease.has_value())
            openDialog (*readyRelease, pending->method, pending->file);
    }

    void makePending (const Updates::Release& release, Updates::InstallMethod method, const juce::File& file, bool relaunch)
    {
        Updates::PendingUpdate pending;
        pending.file     = file;
        pending.assets   = Updates::assetsFor (release, method, Updates::currentInstallation());
        pending.version  = release.version;
        pending.method   = method;
        pending.pageUrl  = release.pageUrl;
        pending.relaunch = relaunch;
        Updates::setPendingUpdate (pending);

        readyRelease = release;
        setNotice ("UPDATE READY",
                   "Aerion DAW " + release.version.toString() + " is downloaded and installs when Aerion closes"
                   + (method == Updates::InstallMethod::systemPackage ? ", after your system asks for your password. " : ". ")
                   + "Click to see what's new or restart now.");
    }

    void dropPending()
    {
        if (const auto pending = Updates::getPendingUpdate())
        {
            for (const auto& a : pending->assets)
                Updates::downloadTargetFor (a, pending->file.getParentDirectory()).deleteFile();
            pending->file.deleteFile();
        }
        Updates::setPendingUpdate (std::nullopt);
        readyRelease.reset();
        setNotice ({}, {});
    }

    void reportLastUpdate()
    {
        const auto last = lastUpdate;
        const auto version = last.version.toString();

        if (last.result == Updates::LastUpdate::Result::installed)
        {
            juce::Logger::writeToLog ("Updates: updated to " + version);
            updatedPageUrl = last.pageUrl;
            setNotice ("UPDATED TO " + version, "Aerion DAW was updated to " + version + ". Click to see what's new.");
            noticeHideAtMs = juce::Time::getMillisecondCounter() + 15000;
            startTimer (250);
        }
        else if (last.result == Updates::LastUpdate::Result::failed)
        {
            juce::Logger::writeToLog ("Updates: the update to " + version + " did not install");
            const auto page = last.pageUrl;
            Dialogs::confirm ("Update Not Installed",
                              "Aerion DAW could not install version " + version + ". It tries again after the next "
                              "check; you can also download the installer from the release page and run it yourself.",
                              "Open Release Page", "OK",
                              [page] (bool open)
                              {
                                  if (open && page.startsWithIgnoreCase ("https://"))
                                      juce::URL (page).launchInDefaultBrowser();
                              });
        }
    }

    void setNotice (const juce::String& text, const juce::String& tooltip)
    {
        notice = text;
        noticeTooltip = tooltip;
        if (onNoticeChanged != nullptr)
            onNoticeChanged();
    }

    juce::PropertiesFile* settings = nullptr;
    std::unique_ptr<CheckThread> checker;
    std::unique_ptr<BackgroundDownload> download;
    juce::Component::SafePointer<UpdateDialog> dialog;
    std::optional<Updates::Release> readyRelease;
    Updates::LastUpdate lastUpdate;
    std::function<void()> waitingWindow;   // opens the update window once nothing is in its way
    juce::String openedByItself;           // the version it opened for
    juce::String notice, noticeTooltip, updatedPageUrl;
    juce::uint32 startupCheckDueMs = 0, noticeHideAtMs = 0, failureReportDueMs = 0;
    bool reportResult = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Updater)
};
