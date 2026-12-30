#pragma once

#include "MessagePump.h"
#include "../Updates/Updater.h"

/** The update window opens by itself after a download in the background: once,
    and not while it would get in the way. No network and nothing is installed. */
inline int runUpdaterChecks()
{
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << std::endl;
        failures += ok ? 0 : 1;
    };

    const juce::TemporaryFile installer (".exe");
    installer.getFile().replaceWithText ("not a real installer");
    Updates::Release release;
    release.version = *Updates::Version::parse ("v99.0.0");
    release.notes = "Something new.";
    const auto method = Updates::InstallMethod::silentInstaller;

    {
        bool busy = true;
        Updater updater (nullptr);
        updater.mayInterrupt = [&] { return ! busy; };

        updater.backgroundDownloadEnded (release, method, installer.getFile(), {});
        pumpMessages (800);
        check ("An update waits while the song plays", ! updater.isWindowOpen() && updater.getNotice() == "UPDATE READY");
        busy = false;
        check ("Then its window opens by itself", pumpMessagesUntil ([&] { return updater.isWindowOpen(); }, 3000));

        if (auto* modal = juce::Component::getCurrentlyModalComponent())
            modal->exitModalState (0);   // Escape
        const bool closed = pumpMessagesUntil ([&] { return ! updater.isWindowOpen(); }, 3000);
        updater.backgroundDownloadEnded (release, method, installer.getFile(), {});
        pumpMessages (800);
        check ("It opens once, and the notice stays", closed && ! updater.isWindowOpen() && updater.getNotice() == "UPDATE READY");
        Updates::setPendingUpdate (std::nullopt);
    }
    {
        Updater updater (nullptr);
        updater.backgroundDownloadEnded (release, method, {}, "The connection dropped.");
        check ("A failed download is offered again",
               pumpMessagesUntil ([&] { return updater.isWindowOpen(); }, 3000) && updater.getNotice().isEmpty()
                   && ! Updates::getPendingUpdate().has_value());
    }
    pumpMessages (100);
    return failures;
}
