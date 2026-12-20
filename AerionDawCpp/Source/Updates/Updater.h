#pragma once

// Runs the update checks for MainComponent: a quiet one shortly after startup
// (unless Help › Update Automatically is off) and one on demand from
// Help › Check for Updates, which always reports what it found.
//
// A copy that can update itself without an installer window (see
// Updates::installsQuietly) downloads a newer release in the background after
// the quiet check, then shows a notice in the toolbar. The update installs
// whenever Aerion closes; Restart Now in the update window closes Aerion and
// opens it again on the new version. The next start reports what happened:
// "Updated to ..." in the toolbar, or a message if the update did not install.
//
// Checks and downloads run on their own threads; a timer on the message thread
// picks up the answers.

#include "UpdateDialog.h"

class Updater : private juce::Timer
{
public:
    /** The user wants Aerion closed now so the update can install. */
    std::function<void()> onInstallRequested;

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
            Updates::getDownloadFolder().deleteRecursively();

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
                "Aerion is downloading version " + download->release.version.toString()
                    + " in the background. It shows \"Update ready\" in the toolbar when it can be installed.");
            return;
        }

        reportResult = true;
        startCheck();
    }

    //==============================================================================
    /** The toolbar notice: "UPDATE READY", "UPDATED TO 0.5.5", or empty. */
    juce::String getNotice() const         { return notice; }
    juce::String getNoticeTooltip() const  { return noticeTooltip; }

    /** The toolbar notice was clicked. */
    void noticeClicked()
    {
        if (readyRelease.has_value())
            return showReadyUpdate();

        if (updatedPageUrl.startsWithIgnoreCase ("https://"))
            juce::URL (updatedPageUrl).launchInDefaultBrowser();
        setNotice ({}, {});
    }

private:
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
              thread (Updates::assetFor (release, method), UpdateDownloadThread::targetFor (Updates::assetFor (release, method)))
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
            startCheck();

        if (failureReportDueMs != 0 && juce::Time::getMillisecondCounter() >= failureReportDueMs)
        {
            failureReportDueMs = 0;
            reportLastUpdate();
        }

        if (noticeHideAtMs != 0 && juce::Time::getMillisecondCounter() >= noticeHideAtMs)
        {
            noticeHideAtMs = 0;
            if (! readyRelease.has_value())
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

        if (checker == nullptr && download == nullptr && startupCheckDueMs == 0
             && noticeHideAtMs == 0 && failureReportDueMs == 0)
            stopTimer();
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
            startTimer (250);
            return;
        }

        openDialog (release, method, {});
    }

    void finishBackgroundDownload()
    {
        const auto finished = std::move (download);
        if (finished->thread.error.isNotEmpty())
        {
            // Quietly: the next start tries again.
            juce::Logger::writeToLog ("Updates: background download failed: " + finished->thread.error);
            return;
        }

        juce::Logger::writeToLog ("Updates: downloaded and checked " + finished->thread.target.getFullPathName());
        makePending (finished->release, finished->method, finished->thread.target, false);
    }

    void openDialog (const Updates::Release& release, Updates::InstallMethod method, const juce::File& downloaded)
    {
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
        pending.version  = release.version;
        pending.method   = method;
        pending.pageUrl  = release.pageUrl;
        pending.relaunch = relaunch;
        Updates::setPendingUpdate (pending);

        readyRelease = release;
        setNotice ("UPDATE READY",
                   "Aerion DAW " + release.version.toString() + " is downloaded and installs when Aerion closes. "
                   "Click to see what's new or restart now.");
    }

    void dropPending()
    {
        if (const auto pending = Updates::getPendingUpdate())
            pending->file.deleteFile();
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
    juce::String notice, noticeTooltip, updatedPageUrl;
    juce::uint32 startupCheckDueMs = 0, noticeHideAtMs = 0, failureReportDueMs = 0;
    bool reportResult = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Updater)
};
