#pragma once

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
    folder.getFile().deleteRecursively();
    return failures;
}
