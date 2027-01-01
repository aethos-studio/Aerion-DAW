#pragma once

// The window that offers a newer release: what changed, then download, check
// and install. It opens either at the offer (Help › Check for Updates found a
// release) or with the update already downloaded (the toolbar's update notice
// after a download in the background). A download started here runs on its own
// thread; a timer on the message thread follows it, so closing the window
// mid-download simply cancels it.

#include "../Views/ViewShared.h"
#include "../UI/Dialogs.h"
#include "UpdateChecker.h"

//==============================================================================
/** Downloads what a release needs on its own thread. */
class UpdateDownloadThread : public juce::Thread
{
public:
    explicit UpdateDownloadThread (std::vector<Updates::Asset> a)
        : juce::Thread ("Aerion update download"), assets (std::move (a)),
          target (Updates::downloadTargetFor (assets.front())) {}

    ~UpdateDownloadThread() override   { stopThread (10000); }

    void run() override
    {
        error = Updates::download (assets, target.getParentDirectory(), [this] (double p)
        {
            progress = p;
            return ! threadShouldExit();
        });
        done = true;
    }

    const std::vector<Updates::Asset> assets;
    const juce::File target;   // the first one: the update itself
    std::atomic<double> progress { 0.0 };
    std::atomic<bool> done { false };
    juce::String error;   // read only once done is true
};

//==============================================================================
class UpdateDialog : public juce::Component,
                     private juce::Timer
{
public:
    /** The user chose Skip This Version. */
    std::function<void (const Updates::Release&)> onSkip;

    /** The update is downloaded and checked. installNow: the user wants Aerion
        to close (and, for a quiet install, open again) now, rather than install
        whenever it next closes. */
    std::function<void (const juce::File& downloaded, bool installNow)> onInstallerReady;

    /** `downloaded`: the update is already downloaded and checked; the window
        opens ready to install it. */
    UpdateDialog (Updates::Release r, Updates::InstallMethod m, juce::File downloaded = {})
        : release (std::move (r)), method (m)
    {
        heading.setText ("Aerion DAW " + release.version.toString()
                             + (downloaded.existsAsFile() ? " is ready to install" : " is available"),
                         juce::dontSendNotification);
        heading.setFont (Theme::uiSize (17.0f).boldened());
        heading.setColour (juce::Label::textColourId, Theme::textMain);
        addAndMakeVisible (heading);

        subheading.setText ("You have " + Updates::versionText (Updates::currentVersion())
                                + (release.preRelease ? ". This is a pre-release." : "."),
                            juce::dontSendNotification);
        subheading.setFont (Theme::uiSize (12.5f));
        subheading.setColour (juce::Label::textColourId, Theme::textMuted);
        addAndMakeVisible (subheading);

        notes.setMultiLine (true, true);
        notes.setReadOnly (true);
        notes.setScrollbarsShown (true);
        notes.setCaretVisible (false);
        notes.setFont (Theme::uiSize (12.5f));
        notes.setColour (juce::TextEditor::backgroundColourId, Theme::bgBase);
        notes.setColour (juce::TextEditor::textColourId,       Theme::textMain);
        notes.setColour (juce::TextEditor::outlineColourId,    Theme::border);
        notes.setText (plainNotes (release.notes).isNotEmpty() ? plainNotes (release.notes)
                                                               : juce::String ("No release notes."));
        addAndMakeVisible (notes);

        releasePage.setButtonText ("Open the release page");
        releasePage.setURL (juce::URL (release.pageUrl));
        releasePage.setFont (Theme::uiSize (12.0f), false, juce::Justification::centredLeft);
        releasePage.setColour (juce::HyperlinkButton::textColourId, Theme::accent);
        releasePage.setVisible (release.pageUrl.startsWithIgnoreCase ("https://"));
        addChildComponent (releasePage);

        status.setFont (Theme::uiSize (12.5f));
        status.setColour (juce::Label::textColourId, Theme::textMuted);
        addAndMakeVisible (status);
        addChildComponent (progressBar);

        // The silent installer has no pages of its own, so it is asked here.
        refract.setToggleState (Updates::updateIncludesRefract(), juce::dontSendNotification);
        refract.setColour (juce::ToggleButton::textColourId, Theme::textMain);
        refract.setTooltip ("Convert to MIDI, Separate Stems, Break Down Song and the Refract chat. About 200 MB on disk. "
                            "Untick to leave it out, or to remove it if it is installed.");
        refract.onClick = [this] { Updates::setUpdateIncludesRefract (refract.getToggleState()); };
        addChildComponent (refract);
        refract.setVisible (method == Updates::InstallMethod::silentInstaller);

        for (auto* b : { &primary, &secondary, &tertiary })
            addAndMakeVisible (b);

        setSize (560, 480);

        if (downloaded.existsAsFile())
            showReady (downloaded);
        else
            showOffer();
    }

    ~UpdateDialog() override
    {
        stopTimer();
        worker.reset();
    }

    void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgPanel); }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16);
        heading.setBounds (r.removeFromTop (26));
        subheading.setBounds (r.removeFromTop (20));
        r.removeFromTop (10);

        auto footer = r.removeFromBottom (30);
        r.removeFromBottom (10);
        auto statusRow = r.removeFromBottom (22);
        r.removeFromBottom (6);
        if (refract.isVisible())
        {
            refract.setBounds (r.removeFromBottom (24));
            r.removeFromBottom (4);
        }
        releasePage.setBounds (r.removeFromBottom (20).withWidth (220));
        r.removeFromBottom (6);
        notes.setBounds (r);

        progressBar.setBounds (statusRow.removeFromRight (180).reduced (0, 2));
        status.setBounds (statusRow);

        constexpr int gap = 8;
        for (auto* b : { &primary, &secondary, &tertiary })
        {
            if (! b->isVisible())
                continue;
            const int w = juce::jmax (110, b->getBestWidthForHeight (footer.getHeight()) + 16);
            b->setBounds (footer.removeFromRight (w));
            footer.removeFromRight (gap);
        }
    }

    /** Opens the dialog in its own window. Returns it so the caller can tell
        whether one is already open. */
    static juce::Component::SafePointer<UpdateDialog> launch (Updates::Release release,
                                                              Updates::InstallMethod method,
                                                              juce::File downloaded,
                                                              std::function<void (const Updates::Release&)> onSkip,
                                                              std::function<void (const juce::File&, bool)> onInstallerReady)
    {
        auto* dialog = new UpdateDialog (std::move (release), method, std::move (downloaded));
        dialog->onSkip = std::move (onSkip);
        dialog->onInstallerReady = std::move (onInstallerReady);

        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (dialog);
        o.dialogTitle                  = "Update Available";
        o.dialogBackgroundColour       = Theme::bgPanel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar            = Theme::nativeTitleBars;
        o.resizable                    = false;
        o.launchAsync();
        return dialog;
    }

    /** Release notes are Markdown; show them as plain text. */
    static juce::String plainNotes (const juce::String& markdown)
    {
        juce::StringArray lines;
        for (auto line : juce::StringArray::fromLines (markdown))
        {
            line = line.trimEnd();
            if (line.startsWith ("#"))
                line = line.trimCharactersAtStart ("#").trimStart();
            if (line == "---")
                line = {};
            lines.add (line.replace ("**", "").replace ("`", ""));
        }
        return lines.joinIntoString ("\n").trim();
    }

private:
    const Updates::Asset& asset() const   { return Updates::assetFor (release, method); }

    juce::int64 downloadSize() const
    {
        juce::int64 size = 0;
        for (const auto& a : Updates::assetsFor (release, method, Updates::currentInstallation()))
            size += a.size;
        return size;
    }

    void setButtons (const juce::String& p, const juce::String& s, const juce::String& t)
    {
        primary.setButtonText (p);
        secondary.setButtonText (s);
        tertiary.setButtonText (t);
        primary.setVisible (p.isNotEmpty());
        secondary.setVisible (s.isNotEmpty());
        tertiary.setVisible (t.isNotEmpty());
        resized();
    }

    void skip()
    {
        if (onSkip != nullptr)
            onSkip (release);
        close();
    }

    void showOffer (const juce::String& message = {})
    {
        status.setText (message.isNotEmpty() ? message
                                              : "Download size " + juce::File::descriptionOfSizeInBytes (downloadSize()) + ".",
                        juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, message.isNotEmpty() ? Theme::meterRed : Theme::textMuted);
        progressBar.setVisible (false);

        setButtons (message.isNotEmpty() ? "Try Again" : "Download and Install", "Skip This Version", "Later");
        primary.onClick   = [this] { startDownload(); };
        secondary.onClick = [this] { skip(); };
        tertiary.onClick  = [this] { close(); };
    }

    void startDownload()
    {
        worker = std::make_unique<UpdateDownloadThread> (Updates::assetsFor (release, method, Updates::currentInstallation()));
        worker->startThread();

        shownProgress = 0.0;
        progressBar.setVisible (true);
        status.setText ("Downloading " + asset().name + "...", juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, Theme::textMuted);

        setButtons ("Cancel", {}, {});
        primary.onClick = [this]
        {
            stopTimer();
            worker.reset();
            showOffer();
        };
        startTimerHz (10);
    }

    void timerCallback() override
    {
        if (worker == nullptr)
            return stopTimer();

        shownProgress = worker->progress.load();

        if (! worker->done)
            return;

        stopTimer();
        const auto error  = worker->error;
        const auto target = worker->target;
        worker.reset();

        if (error.isNotEmpty())
        {
            juce::Logger::writeToLog ("Updates: download of " + asset().name + " failed: " + error);
            showOffer (error);
            return;
        }

        juce::Logger::writeToLog ("Updates: downloaded and checked " + target.getFullPathName());
        showReady (target);
    }

    void showReady (const juce::File& downloaded)
    {
        progressBar.setVisible (false);
        status.setColour (juce::Label::textColourId, Theme::textMuted);

        if (Updates::installsQuietly (method))
        {
            status.setText (method == Updates::InstallMethod::systemPackage
                                ? "Aerion closes, your system asks for your password, and Aerion opens again with the update."
                                : "Aerion closes, asking to save your project, and opens again with the update.",
                            juce::dontSendNotification);
            setButtons ("Restart Now", "Later", "Skip This Version");
            secondary.onClick = [this, downloaded] { finish (downloaded, false); };
        }
        else
        {
            status.setText ("Ready to install. Aerion closes first, asking to save your project.", juce::dontSendNotification);
            setButtons ("Close Aerion and Install", "Install When Aerion Closes", "Skip This Version");
            secondary.onClick = [this, downloaded] { finish (downloaded, false); };
        }

        primary.onClick  = [this, downloaded] { finish (downloaded, true); };
        tertiary.onClick = [this] { skip(); };
    }

    void finish (const juce::File& downloaded, bool installNow)
    {
        // Close first: closing deletes this component, so copy the callback.
        auto callback = onInstallerReady;
        close();
        if (callback != nullptr)
            callback (downloaded, installNow);
    }

    void close()
    {
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
            dw->exitModalState (0);
    }

    Updates::Release release;
    Updates::InstallMethod method;

    juce::Label heading, subheading, status;
    juce::TextEditor notes;
    juce::HyperlinkButton releasePage;
    juce::ToggleButton refract { "Include Refract, the optional AI tools" };
    double shownProgress = 0.0;
    juce::ProgressBar progressBar { shownProgress };
    juce::TextButton primary, secondary, tertiary;

    std::unique_ptr<UpdateDownloadThread> worker;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UpdateDialog)
};
