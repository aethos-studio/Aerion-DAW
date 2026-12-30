#pragma once

#include "MessagePump.h"

/** The Browser's lists: finding presets, the ready-made beats, folders. Returns
    how many checks failed; `snapshot` is optional. */
inline int runBrowserChecks (AudioEngineManager& engine, std::function<void (juce::Component&, const juce::String&)> snapshot)
{
    int failures = 0;
    auto check = [&] (const juce::String& name, bool ok, const juce::String& detail)
    {
        std::cout << "  " << name.paddedRight (' ', 48) << (ok ? "ok" : "FAILED") << " (" << detail << ")" << std::endl;
        failures += ok ? 0 : 1;
    };
    auto shot = [&] (juce::Component& c, const juce::String& name) { if (snapshot) snapshot (c, name); };
    using Rows = std::vector<BrowserUI::Row>;

    // Without the user's own favourites and recent plugins, which come back at the end.
    auto* lists = engine.getUserSettings();
    const auto keptFavourites = lists->getValue (PluginLists::favouritesKey), keptRecent = lists->getValue (PluginLists::recentKey);
    lists->setValue (PluginLists::favouritesKey, "");
    lists->setValue (PluginLists::recentKey, "");

    Browser browser (engine);
    browser.setBounds (0, 0, 270, 420);

    // A preset's name finds its plugin, and the row carries both.
    browser.setSearchText ("snare");
    bool found = false;
    for (auto& r : browser.getRows())
        if (r.plugin && r.preset.containsIgnoreCase ("snare"))
        {
            const auto back = engine.findDevice (AudioEngineManager::PluginChoice { *r.plugin, r.preset }.toDragText());
            found = back && back->preset == r.preset && back->device.fileOrIdentifier == r.plugin->fileOrIdentifier;
        }
    check ("Browser finds presets", found, juce::String (browser.getRows().size()) + " rows");
    shot (browser, "browser_presets");

    browser.setSearchText ({});
    const auto before = browser.getRows().size();
    juce::String key;
    for (auto& r : Rows (browser.getRows()))
        if (r.sign == "drums") browser.setOpen (key = r.key, true);
    const auto opened = browser.getRows().size();
    shot (browser, "browser_open");
    browser.setOpen (key, false);
    check ("Browser folds presets out and in", opened > before && browser.getRows().size() == before,
           juce::String (before) + ", " + juce::String (opened) + ", " + juce::String (browser.getRows().size()) + " rows");

    {
        auto kind = [] (const char* name, const char* category, bool instrument = false)
        {
            juce::PluginDescription d; d.name = name; d.category = category; d.isInstrument = instrument;
            return BrowserUI::groupOf (d);
        };
        using G = BrowserUI::Group;
        check ("Browser groups plugins by use",
               kind ("X", "Fx|EQ") == G::tone && kind ("X", "Fx|Dynamics") == G::dynamics && kind ("X", "Fx|Reverb") == G::space
                 && kind ("X", "Fx|Mastering") == G::tools && kind ("X", "Fx", true) == G::instruments
                 && kind ("Tape Delay", "Fx") == G::space && kind ("Sequencer", "Fx") == G::other, "7 plugins");
    }

    // Favourites and Recently Used stand above the groups, and a search shows a plugin once.
    {
        std::vector<juce::PluginDescription> some;
        for (auto& r : Rows (browser.getRows()))
            if (r.plugin && some.size() < 3) some.push_back (*r.plugin);
        if (some.size() == 3)
        {
            PluginLists::setFavourite (*lists, some[2], true);
            for (int i : { 0, 1, 0 }) PluginLists::addRecent (*lists, some[(size_t) i]);
            browser.setSearchText ("x"); browser.setSearchText ({});
            const Rows rows (browser.getRows());
            check ("Browser: favourites, then the last ones used",
                   rows.size() == before + 5 && rows[0].key == "group:favourites" && rows[1].name == some[2].name && rows[2].key == "group:recent"
                     && rows[3].name == some[0].name && rows[4].name == some[1].name, juce::String (rows.size()) + " rows");
            juce::StringArray keys;
            for (auto& r : rows) keys.add (r.key);
            keys.removeDuplicates (false);
            check ("Browser: every row has a key of its own", keys.size() == (int) rows.size(), juce::String (keys.size()) + " keys");
            shot (browser, "browser_favourites");
            browser.setSearchText (some[2].name);
            int shown = 0;
            for (auto& r : browser.getRows()) shown += r.plugin && r.preset.isEmpty() && r.plugin->createIdentifierString() == some[2].createIdentifierString() ? 1 : 0;
            check ("Browser: a search lists a favourite once", shown == 1, juce::String (shown));
            browser.setSearchText ({});
            PluginLists::setFavourite (*lists, some[2], false);
            for (int i = 0; i < 12; ++i) { auto d = some[0]; d.name << i; PluginLists::addRecent (*lists, d); }
            check ("Browser: the recent list stays short", PluginLists::load (*lists, PluginLists::recentKey).size() == PluginLists::maxRecent && ! PluginLists::isFavourite (*lists, some[2]), "");
        }
        else check ("Browser: three plugins to try", false, juce::String ((int) some.size()));
    }
    lists->setValue (PluginLists::favouritesKey, keptFavourites);
    lists->setValue (PluginLists::recentKey, keptRecent);

    browser.showTab (Browser::Tab::beats);
    int styles = 0;
    for (auto& r : Rows (browser.getRows()))
        if (r.key.startsWith ("style:") && ++styles == 2) browser.setOpen (r.key, true);
    check ("Browser lists the beats", styles > 5, juce::String (styles) + " styles");
    shot (browser, "browser_beats");

    const juce::TemporaryFile folder;
    const auto root = folder.getFile().getChildFile ("Samples");
    root.getChildFile ("Kicks").createDirectory();
    root.getChildFile ("Kicks/Deep 01.wav").create();
    root.getChildFile ("Riff 120 BPM.mid").create();
    root.getChildFile ("notes.txt").create();
    browser.setPlaces ({ root });
    browser.showTab (Browser::Tab::files);
    const auto closed = browser.getRows().size();
    browser.setOpen ("place:0/Kicks", true);
    check ("Browser folders fold out", closed == 3 && browser.getRows().size() == 4,
           juce::String (closed) + " then " + juce::String (browser.getRows().size()) + " rows");
    shot (browser, "browser_files");

    // Folders the user adds are read in the background, kept, and may be away.
    {
        auto* settings = engine.getUserSettings();
        const auto kept = settings->getValue (BrowserFolders::settingsKey);
        settings->setValue (BrowserFolders::settingsKey, "");
        const auto drive = folder.getFile().getChildFile ("My Drive"), away = folder.getFile().getChildFile ("Away");
        drive.getChildFile ("Loops").createDirectory();
        drive.getChildFile ("Loops/Rain.wav").create();
        drive.getChildFile ("Storm.wav").create();
        auto row = [&] (const juce::String& name) -> const BrowserUI::Row*
        {
            for (auto& r : browser.getRows()) if (r.name == name) return &r;
            return nullptr;
        };
        auto comes = [&] (const juce::String& name) { return pumpMessagesUntil ([&] { return row (name) != nullptr; }, 5000); };

        browser.addOwnFolder (drive, "Google Drive");
        browser.addOwnFolder (drive);   // not twice
        const bool waits = row ("Loading...") != nullptr;
        const bool read = comes ("Storm") && row ("Loops") != nullptr && row ("Loading...") == nullptr;
        if (auto* loops = row ("Loops")) browser.setOpen (juce::String (loops->key), true);
        const bool inside = comes ("Rain");
        shot (browser, "browser_folders");
        check ("Browser reads an added folder on the side", waits && read && inside && browser.getOwnFolders().size() == 1, waits ? "waited" : "did not wait");

        browser.addOwnFolder (away);
        const bool missing = comes ("Not available");
        away.createDirectory();
        away.getChildFile ("Back.wav").create();
        const auto key = browser.getOwnFolders().back().key();
        browser.setOpen (key, false); browser.setOpen (key, true);
        check ("A folder that is away says so, and comes back", missing && comes ("Back"), "");

        {
            Browser next (engine);
            const auto& mine = next.getOwnFolders();
            check ("Added folders are kept", mine.size() == 2 && mine[0].name == "Google Drive" && mine[0].folder == drive && mine[1].folder == away,
                   juce::String (mine.size()) + " folders");
        }
        browser.removeOwnFolder (key);
        check ("Removing one leaves the disk alone", browser.getOwnFolders().size() == 1 && row ("Back") == nullptr && away.getChildFile ("Back.wav").existsAsFile(), "");
        check ("Network paths as people write them",
               BrowserFolders::networkPath ("\\\\nas\\music\\") == "\\\\nas\\music" && BrowserFolders::networkPath ("smb://nas/music") == "\\\\nas\\music"
                 && BrowserFolders::networkPath ("//nas/a b/c") == "\\\\nas\\a b\\c" && BrowserFolders::networkPath ("\\\\nas").isEmpty()
                 && BrowserFolders::networkPath ("C:\\Music").isEmpty(), "5 paths");

        // What a project uses from there is copied into it.
        browser.setCloudDrives ({ { "Google Drive", drive } });
        check ("Files in the cloud are told apart", browser.isCloudOrNetwork (drive.getChildFile ("Loops/Rain.wav")) && ! browser.isCloudOrNetwork (away.getChildFile ("Back.wav")), "");
        {
            const auto song = folder.getFile().getChildFile ("Song Files"), storm = drive.getChildFile ("Storm.wav"), rain = drive.getChildFile ("Loops/Storm.wav");
            storm.replaceWithText ("storm"); rain.replaceWithText ("another storm");
            const auto a = BrowserFolders::copyInto (song, storm), again = BrowserFolders::copyInto (song, storm), b = BrowserFolders::copyInto (song, rain);
            const bool gone = BrowserFolders::copyInto (song, drive.getChildFile ("Gone.wav")) == juce::File();
            check ("Copies: once, never over another, none half done",
                   a.loadFileAsString() == "storm" && again == a && b != a && b.loadFileAsString() == "another storm" && gone
                     && song.getNumberOfChildFiles (juce::File::findFiles) == 2 && storm.existsAsFile(),
                   juce::String (song.getNumberOfChildFiles (juce::File::findFiles)) + " files");
        }
        settings->setValue (BrowserFolders::settingsKey, kept);
        settings->saveIfNeeded();
    }
    folder.getFile().deleteRecursively();
    return failures;
}
