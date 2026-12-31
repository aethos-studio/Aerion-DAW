#pragma once

// Right-hand Browser panel: plugins by what they do, Beats & Riffs, files, and
// the assistant.

#include "BrowserList.h"
#include "BrowserFolders.h"
#include "../PluginLists.h"
#include "../Devices/Device.h"
#include "../Devices/Riffs.h"
#include "../Devices/UserPresets.h"

//==============================================================================
class Browser : public juce::Component,
                private juce::ChangeListener,
                private juce::Timer
{
    using Row = BrowserUI::Row;

public:
    enum class Tab { plugins, beats, files, assistant };

    Browser (AudioEngineManager& ae) : audioEngine (ae),
                                       thumb (512, formatManager, thumbCache)
    {
        formatManager.registerBasicFormats();
        thumb.addChangeListener (this);

        using F = juce::File;
        const auto music = F::getSpecialLocation (F::userMusicDirectory);
        places = { music.getChildFile ("Aerion Projects"), music, F::getSpecialLocation (F::userHomeDirectory).getChildFile ("Downloads"),
                   F::getSpecialLocation (F::userDesktopDirectory), F::getSpecialLocation (F::userDocumentsDirectory) };
        F::findFileSystemRoots (drives);
        own = BrowserFolders::load (audioEngine.getUserSettings());
        findClouds();

        for (int i = 0; i < 4; ++i)
        {
            auto* b = tabButtons.add (new BrowserUI::TabButton (juce::StringArray { "Plugins", "Beats", "Files", "Refract" }[i]));
            b->onClick = [this, i]
            {
                if ((Tab) i == Tab::assistant && assistant == nullptr) { if (onAssistantWindowWanted) onAssistantWindowWanted(); }
                else showTab ((Tab) i);
            };
            addChildComponent (b);
        }

        searchBox.setFont (Theme::uiSize (11.0f));
        searchBox.setIndents (28, 0);
        searchBox.setJustification (juce::Justification::centredLeft);
        searchBox.setColour (juce::TextEditor::backgroundColourId,     juce::Colours::transparentBlack);
        searchBox.setColour (juce::TextEditor::textColourId,           Theme::textMain);
        searchBox.setColour (juce::TextEditor::outlineColourId,        juce::Colours::transparentBlack);
        searchBox.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        searchBox.onTextChange = [this] { rebuild(); list.scrollToEnsureRowIsOnscreen (0); };
        // Esc clears the search first, then leaves the box.
        searchBox.onEscapeKey  = [this]
        {
            if (searchBox.isEmpty()) giveAwayKeyboardFocus();
            else                     searchBox.setText ({}, true);
        };
        addAndMakeVisible (searchBox);

        rescan.onClick = [this] { if (onRescanRequested) onRescanRequested(); refresh(); };
        addAndMakeVisible (rescan);
        addFolderButton.onClick = [this] { showAddMenu(); };
        addChildComponent (addFolderButton);
        suite.onClick = [this] { rebuild(); list.scrollToEnsureRowIsOnscreen (0); };
        addAndMakeVisible (suite);

        list.setTitle ("Browser");
        list.onToggle   = [this] (const Row& r) { setOpen (r.key, ! r.open); };
        list.onActivate = [this] (const Row& r) { activate (r); };
        list.onSelect   = [this] (const Row& r) { select (r); };
        list.onMenu     = [this] (const Row& r, const juce::MouseEvent&) { showMenu (r); };
        list.onDrag     = [this] (const Row& r, const juce::MouseEvent&) { drag (r); };
        addAndMakeVisible (list);

        for (auto* closed : { "place:3", "place:4", "drives" })
            toggled.insert (closed);

        audioEngine.getEngine().getPluginManager().knownPluginList.addChangeListener (this);
        showTab (Tab::plugins);
        startTimer (1000);
    }

    ~Browser() override
    {
        audioEngine.getEngine().getPluginManager().knownPluginList.removeChangeListener (this);
        thumb.removeChangeListener (this);
    }

    //==========================================================================
    std::function<void (const AudioEngineManager::PluginChoice&)> onPluginPicked;   // double-click or Return
    std::function<void (const juce::File&)>                       onFileDoubleClicked;
    std::function<void()>                                         onRescanRequested;
    /** The Refract tab was clicked while the panel is in its own window. */
    std::function<void()>                                         onAssistantWindowWanted;

    void showTab (Tab t)
    {
        if (t == Tab::beats && beats.empty())
            beats = Devices::Riffs::all();

        const bool changed = tab != t;
        tab = t;
        const bool lists = tab != Tab::assistant;
        searchBox.setVisible (lists);
        list.setVisible (lists);
        rescan.setVisible (tab == Tab::plugins);
        addFolderButton.setVisible (tab == Tab::files);
        if (tab == Tab::files && changed)
            findClouds();   // one may have been installed or signed in since
        suite.setVisible (tab == Tab::plugins);
        if (assistant != nullptr)
            assistant->setVisible (! lists);
        for (int i = 0; i < tabButtons.size(); ++i)
        {
            tabButtons[i]->setToggleState (i == (int) tab, juce::dontSendNotification);
            tabButtons[i]->setVisible (i != (int) Tab::assistant || assistantOffered);
        }

        const juce::String hint (tab == Tab::beats ? "Search beats and riffs" : tab == Tab::files ? "Search open folders" : "Search plugins and presets");
        searchBox.setTitle (hint);
        searchBox.setTextToShowWhenEmpty (hint, Theme::textMuted.withAlpha (0.8f));
        if (changed)
            searchBox.setText ({}, false);
        if (lists)
            rebuild();
        if (changed && ! list.getRows().empty())
            list.scrollToEnsureRowIsOnscreen (0);
        resized();
        repaint();
    }

    /** Filters the list as if `text` were typed (for tests). */
    void setSearchText (const juce::String& text)   { searchBox.setText (text, false); rebuild(); }
    const std::vector<Row>& getRows() const         { return list.getRows(); }

    /** Folds a row out or in. */
    void setOpen (const juce::String& key, bool open)
    {
        // Kept as the rows that are not as they start out.
        if (open == startsOpen (key)) toggled.erase (key);
        else                          toggled.insert (key);
        if (! open)
            forgetFolder (key);   // looked at again when it opens
        rebuild();
    }

    //==========================================================================
    /** Adds a folder to the top of the Files tab, or opens it if it is there. */
    void addOwnFolder (const juce::File& folder, juce::String name = {})
    {
        BrowserFolders::Place place { name.isNotEmpty() ? name : BrowserFolders::nameFor (folder), folder };
        if (std::none_of (own.begin(), own.end(), [&] (auto& p) { return p.folder == folder; }))
        {
            own.push_back (place);
            BrowserFolders::save (audioEngine.getUserSettings(), own);
        }
        searchBox.setText ({}, false);
        toggled.erase (place.key());
        folders.erase (place.key());
        rebuild();
        for (int i = 0; i < (int) getRows().size(); ++i)
            if (getRows()[(size_t) i].key == place.key())
                list.scrollToEnsureRowIsOnscreen (i);
    }

    /** In a cloud drive or on the network: slow, or away when it is needed. */
    bool isCloudOrNetwork (const juce::File& f) const
    {
        return BrowserFolders::isOnNetwork (f)
            || std::any_of (clouds.begin(), clouds.end(), [&] (auto& c) { return f.isAChildOf (c.all != juce::File() ? c.all : c.folder); });
    }
    void setCloudDrives (std::vector<BrowserFolders::Place> c)   { clouds = std::move (c); }   // for tests

    /** Takes it off the list. Nothing on the disk changes. */
    void removeOwnFolder (const juce::String& key)
    {
        own.erase (std::remove_if (own.begin(), own.end(), [&] (auto& p) { return p.key() == key; }), own.end());
        BrowserFolders::save (audioEngine.getUserSettings(), own);
        forgetFolder (key);
        rebuild();
    }
    const std::vector<BrowserFolders::Place>& getOwnFolders() const   { return own; }

    void setPlaces (juce::Array<juce::File> p)   { places = std::move (p); drives.clear(); folders.clear(); rebuild(); }   // for tests

    /** Makes the list again. */
    void rebuild()
    {
        std::vector<Row> rows;
        const auto search = searchBox.getText().trim();
        if      (tab == Tab::plugins) addPluginRows (rows, search);
        else if (tab == Tab::beats)   addBeatRows (rows, search);
        else if (tab == Tab::files)   addFileRows (rows, search);
        list.setRows (std::move (rows));
        repaint();
    }

    /** Plugins may have come or gone, or a preset was saved. */
    void refresh()
    {
        rescan.setScanning (audioEngine.isScanningPlugins());
        if (tab == Tab::plugins && isShowing() && signature() != shownSignature)
            rebuild();
        if (tab == Tab::files && isShowing())
            for (auto& p : own)   // a drive or network that was away may be back
                if (auto it = folders.find (p.key()); it != folders.end() && ! it->second.available && ! it->second.loading
                                                       && juce::Time::getMillisecondCounter() - it->second.readAt > 15000)
                    readLater (p.folder, p.key());
    }

    //==========================================================================
    /** Offers the Refract tab. The panel belongs to the caller; null while it
        is in a window of its own. */
    void setAssistant (juce::Component* panel)
    {
        if (assistant != nullptr)
            removeChildComponent (assistant);
        assistant = panel;
        assistantOffered = true;
        if (assistant != nullptr)
            addChildComponent (assistant);
        showTab (assistant == nullptr && tab == Tab::assistant ? Tab::plugins : tab);
    }
    void showAssistant()   { showTab (Tab::assistant); }

    /** Takes the tab away again. */
    void removeAssistant()
    {
        setAssistant (nullptr);
        assistantOffered = false;
        showTab (tab);
    }

    //==========================================================================
    /** Every word of `search` is in `text`. */
    static bool matches (const juce::String& text, const juce::String& search)
    {
        for (auto& w : juce::StringArray::fromTokens (search.trim(), " ", {}))
            if (w.isNotEmpty() && ! text.containsIgnoreCase (w))
                return false;
        return true;
    }

    /** The plugins whose name, maker, category or format contain every word of
        `search`, sorted by maker and name. */
    static juce::Array<juce::PluginDescription> filterPlugins (juce::Array<juce::PluginDescription> types, const juce::String& search)
    {
        types.removeIf ([&] (const auto& d)
        {
            return ! matches (d.name + " " + d.descriptiveName + " " + d.manufacturerName + " " + d.category + " " + d.pluginFormatName, search);
        });
        std::sort (types.begin(), types.end(), [] (const auto& a, const auto& b)
        {
            if (const int maker = a.manufacturerName.compareIgnoreCase (b.manufacturerName); maker != 0)
                return maker < 0;
            return a.name.compareIgnoreCase (b.name) < 0;
        });
        return types;
    }

    //==========================================================================
    void resized() override
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (kTabsH).reduced (6, 5);
        const int shown = assistantOffered ? 4 : 3;
        for (int i = 0; i < shown; ++i)
            tabButtons[i]->setBounds (top.removeFromLeft (top.getWidth() / (shown - i)));

        if (assistant != nullptr)
            assistant->setBounds (getLocalBounds().withTrimmedTop (kTabsH + 1).reduced (1, 0).withTrimmedBottom (1));

        auto bar = r.removeFromTop (42).reduced (8, 7);
        if (addFolderButton.isVisible())
        {
            addFolderButton.setBounds (bar.removeFromRight (28));
            bar.removeFromRight (6);
        }
        if (rescan.isVisible())
        {
            rescan.setBounds (bar.removeFromRight (28));
            bar.removeFromRight (6);
        }
        searchBox.setBounds (bar);
        if (suite.isVisible())
            suite.setBounds (r.removeFromTop (38).reduced (8, 0).withTrimmedBottom (4));

        previewArea = tab == Tab::files && selectedFile != juce::File() ? r.removeFromBottom (84) : juce::Rectangle<int>();
        list.setBounds (r.reduced (1, 0).withTrimmedBottom (4));
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgPanel);
        g.setColour (Theme::border.withAlpha (0.7f));
        g.drawRect (getLocalBounds(), 1);
        g.fillRect (0, kTabsH, getWidth(), 1);

        if (searchBox.isVisible())
        {
            const auto box = searchBox.getBounds().toFloat().reduced (0.5f);
            const bool focused = searchBox.hasKeyboardFocus (true);
            g.setColour (Theme::bgBase);
            g.fillRoundedRectangle (box, 6.0f);
            g.setColour (focused ? Theme::accent : Theme::border.withAlpha (0.8f));
            g.drawRoundedRectangle (box, 6.0f, 1.0f);

            const juce::Point<float> c (box.getX() + 14.0f, box.getCentreY() - 1.0f);
            g.setColour (focused ? Theme::accent : Theme::textMuted);
            g.drawEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (c), 1.4f);
            g.drawLine ({ c.translated (3.0f, 3.0f), c.translated (6.5f, 6.5f) }, 1.6f);
        }

        if (list.isVisible() && list.getRows().empty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (11.0f));
            g.drawFittedText ("Nothing here matches \"" + searchBox.getText().trim() + "\".",
                              list.getBounds().withHeight (60).reduced (16, 8), juce::Justification::centred, 2);
        }

        if (! previewArea.isEmpty())
            paintPreview (g);
    }

    void focusOfChildComponentChanged (FocusChangeType) override   { repaint(); }
    void lookAndFeelChanged() override                             { rebuild(); }   // rows keep their colours
    void visibilityChanged() override                              { refresh(); }

private:
    static constexpr int kTabsH = 38;

    //==========================================================================
    void timerCallback() override   { refresh(); }

    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        if (source == &thumb) repaint (previewArea);
        else                  refresh();
    }

    bool startsOpen (const juce::String& key) const
    {
        return (key.startsWith ("own:") && ! key.containsChar ('/')) || (key.startsWith ("group:") && ! key.contains ("|plugin:")) || key.startsWith ("beats:") || (key.startsWith ("place:") && ! key.containsChar ('/')) || key == "drives";
    }
    bool isOpen (const juce::String& key) const   { return startsOpen (key) != (toggled.count (key) > 0); }

    //==========================================================================
    static juce::String deviceIdOf (const juce::PluginDescription& d)
    {
        return Devices::isDevice (d) ? d.fileOrIdentifier.fromFirstOccurrenceOf ("aerion:", false, false) : juce::String();
    }

    /** Built-in presets do not change while Aerion runs, so each plugin is asked once. */
    juce::StringArray presetsOf (const juce::String& deviceId)
    {
        auto it = builtIn.find (deviceId);
        if (it == builtIn.end())
        {
            juce::StringArray names;
            if (auto device = Devices::create (deviceId))
                for (auto& p : device->getPresets())
                    names.add (p.name);
            it = builtIn.emplace (deviceId, names).first;
        }
        return it->second;
    }
    static juce::StringArray ownPresetsOf (const juce::String& deviceId)
    {
        juce::StringArray names;
        for (int i = 0, n = Devices::UserPresets::count (deviceId); i < n; ++i)
            names.add (Devices::UserPresets::nameOf (deviceId, i));
        return names;
    }

    juce::int64 signature() const
    {
        juce::String s;
        for (auto& d : audioEngine.getEngine().getPluginManager().knownPluginList.getTypes())
            s << d.createIdentifierString() << "\n";
        for (auto& i : Devices::all())
            s << i.id << ownPresetsOf (i.id).joinIntoString ("\n");
        if (auto* settings = audioEngine.getUserSettings())
            s << settings->getValue (PluginLists::favouritesKey) << "|" << settings->getValue (PluginLists::recentKey);
        return s.hashCode64();
    }

    /** `itself`: found by its own name, not by that of one of its presets. */
    struct Entry { juce::PluginDescription plugin; bool itself; };
    static bool fitsPreset (const juce::PluginDescription& d, const juce::String& preset, const juce::String& search)
    {
        return matches (d.name + " " + d.descriptiveName + " " + preset, search);
    }

    void addPluginRows (std::vector<Row>& rows, const juce::String& search)
    {
        using namespace BrowserUI;
        shownSignature = signature();
        auto known = audioEngine.getEngine().getPluginManager().knownPluginList.getTypes();
        if (suite.getToggleState())
            known.removeIf ([] (const auto& d) { return ! Devices::isDevice (d); });
        const auto found = filterPlugins (known, search);

        std::map<Group, std::vector<Entry>> groups;
        for (auto& d : found)
            groups[groupOf (d)].push_back ({ d, true });

        // A preset's name finds the plugin it belongs to.
        if (search.isNotEmpty())
            for (auto& d : known)
                if (const auto id = deviceIdOf (d); id.isNotEmpty())
                    if (std::none_of (found.begin(), found.end(), [&] (auto& f) { return f.fileOrIdentifier == d.fileOrIdentifier; }))
                    {
                        auto names = presetsOf (id);
                        names.addArray (ownPresetsOf (id));
                        if (std::any_of (names.begin(), names.end(), [&] (auto& n) { return fitsPreset (d, n, search); }))
                            groups[groupOf (d)].push_back ({ d, false });
                    }

        // The user's favourites and the last ones added, above the groups. A search shows each plugin once.
        if (auto* settings = audioEngine.getUserSettings(); settings != nullptr && search.isEmpty())
            for (const bool favourites : { true, false })
            {
                std::vector<Entry> entries;
                for (auto& id : PluginLists::load (*settings, favourites ? PluginLists::favouritesKey : PluginLists::recentKey))
                    for (auto& d : known)
                        if (PluginLists::idOf (d) == id)
                        {
                            entries.push_back ({ d, true });
                            break;
                        }
                if (entries.empty())
                    continue;
                if (favourites)
                    std::stable_sort (entries.begin(), entries.end(), [] (auto& a, auto& b) { return a.plugin.name.compareNatural (b.plugin.name) < 0; });

                Row section;
                section.kind = Row::Kind::section;
                section.key = favourites ? "group:favourites" : "group:recent";
                section.name = favourites ? "Favourites" : "Recently Used";
                section.detail = juce::String ((int) entries.size());
                section.colour = Theme::active;
                section.opens = true;
                section.open = isOpen (section.key);
                rows.push_back (section);
                if (section.open)
                    for (auto& e : entries)
                        addPluginRow (rows, e, groupOf (e.plugin), colourOf (groupOf (e.plugin)), entries, search, section.key + "|");
            }

        for (auto& [group, entries] : groups)
        {
            // Aerion's own first, then the others by name.
            std::stable_sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b)
            {
                const bool ownA = Devices::isDevice (a.plugin), ownB = Devices::isDevice (b.plugin);
                return ownA != ownB ? ownA : a.plugin.name.compareNatural (b.plugin.name) < 0;
            });

            const auto colour = colourOf (group);
            Row section;
            section.kind = Row::Kind::section;
            section.key = "group:" + juce::String ((int) group);
            section.name = nameOf (group);
            section.detail = juce::String (entries.size());
            section.colour = colour;
            section.opens = true;
            section.open = search.isNotEmpty() || isOpen (section.key);
            rows.push_back (section);
            if (! section.open)
                continue;

            for (auto& e : entries)
                addPluginRow (rows, e, group, colour, entries, search, {});
        }
    }

    /** A plugin and, when it is open, its presets. `place` keeps the keys of the
        same plugin in two sections apart. */
    void addPluginRow (std::vector<Row>& rows, const Entry& entry, BrowserUI::Group group, juce::Colour colour,
                       const std::vector<Entry>& entries, const juce::String& search, const juce::String& place)
    {
        using namespace BrowserUI;
        static const char* groupSigns[] = { "instruments", "tone", "dynamics", "space", "tools", "other" };
        const auto& [d, itself] = entry;
        const auto id = deviceIdOf (d);
        Row r;
        r.key = place + PluginLists::idOf (d);
        r.name = d.name;
        r.colour = colour;
        r.plugin = d;
        if (id.isNotEmpty())
        {
            r.sign = id;
            r.detail = shortTextFor (id);
            for (auto& i : Devices::all())
                if (id == i.id)
                {
                    r.tooltip = i.fullName() + ": " + i.summary;
                    if (i.hasOwnName()) r.detail = i.kind;
                }
            r.opens = true;
            r.open = ! itself || isOpen (r.key);
        }
        else
        {
            r.sign = groupSigns[(int) group];
            r.detail = d.manufacturerName;
            for (auto& other : entries)   // the same plugin in two formats
                if (other.plugin.name == d.name && other.plugin.pluginFormatName != d.pluginFormatName)
                    r.detail = d.pluginFormatName;
            r.tooltip = d.name + (d.manufacturerName.isNotEmpty() ? " by " + d.manufacturerName : juce::String()) + " (" + d.pluginFormatName + ")";
        }
        rows.push_back (r);

        if (! r.open || id.isEmpty())
            return;
        auto addPresets = [&] (const juce::StringArray& names, const char* mark)
        {
            for (auto& name : names)
                if (itself || fitsPreset (d, name, search))
                {
                    Row p;
                    p.kind = Row::Kind::child;
                    p.depth = 1;
                    p.key = r.key + mark + name;
                    p.name = name;
                    p.detail = juce::String (mark) == "|own|" ? "Mine" : "";
                    p.colour = colour;
                    p.plugin = d;
                    p.preset = name;
                    rows.push_back (p);
                }
        };
        addPresets (ownPresetsOf (id), "|own|");
        addPresets (presetsOf (id), "|");
    }

    //==========================================================================
    void addBeatRows (std::vector<Row>& rows, const juce::String& search)
    {
        using BrowserUI::Group;
        for (auto [instrument, group] : { std::pair { "drums", Group::dynamics }, { "bass", Group::tone }, { "guitar", Group::tone }, { "synth", Group::instruments }, { "celtic", Group::space }, { "soundscape", Group::space } })
        {
            std::vector<std::pair<juce::String, std::vector<int>>> styles;   // in the order they are written
            int total = 0;
            for (int i = 0; i < (int) beats.size(); ++i)
            {
                auto& b = beats[(size_t) i];
                if (b.instrument != instrument || ! matches (Devices::Riffs::folderName (b.instrument) + " " + b.title(), search))
                    continue;
                auto it = std::find_if (styles.begin(), styles.end(), [&] (auto& s) { return s.first == b.style; });
                if (it == styles.end())
                    it = styles.insert (styles.end(), { b.style, {} });
                it->second.push_back (i);
                ++total;
            }
            if (styles.empty())
                continue;

            Row section;
            section.kind = Row::Kind::section;
            section.key = juce::String ("beats:") + instrument;
            section.name = Devices::Riffs::folderName (instrument);
            section.detail = juce::String (total);
            section.colour = BrowserUI::colourOf (group);
            section.opens = true;
            section.open = search.isNotEmpty() || isOpen (section.key);
            rows.push_back (section);
            if (! section.open)
                continue;

            for (auto& [style, list_] : styles)
            {
                Row s;
                s.key = juce::String ("style:") + instrument + "/" + style;
                s.name = style;
                s.detail = juce::String (list_.size());
                s.sign = instrument;
                s.colour = section.colour;
                s.opens = true;
                s.open = search.isNotEmpty() || isOpen (s.key);
                rows.push_back (s);
                if (! s.open)
                    continue;
                for (int i : list_)
                {
                    auto& b = beats[(size_t) i];
                    Row r;
                    r.kind = Row::Kind::child;
                    r.depth = 1;
                    r.key = s.key + "/" + b.name;
                    r.name = b.name;
                    r.detail = juce::String (b.bpm) + " BPM";
                    r.tooltip = juce::String (b.bars) + " bars. Drag it to the timeline, or double-click to add it at the playhead.";
                    r.colour = section.colour;
                    r.riff = i;
                    rows.push_back (r);
                }
            }
        }
    }

    //==========================================================================
    static bool isOwn (const juce::String& key)   { return key.startsWith ("own:"); }

    /** Also what was read of the folders inside it. */
    void forgetFolder (const juce::String& key)
    {
        for (auto it = folders.begin(); it != folders.end();)
            it = it->first == key || it->first.startsWith (key + "/") ? folders.erase (it) : std::next (it);
    }

    /** Reads a folder in the background; the list is made again when it is done. */
    void readLater (const juce::File& folder, const juce::String& key)
    {
        auto& l = folders[key];
        l.loading = true;
        l.ticket = ++lastTicket;
        BrowserFolders::inBackground ([folder] { return BrowserFolders::read (folder); },
            [safe = juce::Component::SafePointer<Browser> (this), key, ticket = l.ticket] (BrowserFolders::Listing& result)
            {
                if (safe == nullptr) return;
                auto it = safe->folders.find (key);
                if (it == safe->folders.end() || it->second.ticket != ticket) return;   // closed or read again since
                const bool same = ! result.available && ! it->second.available;
                it->second = std::move (result);
                it->second.readAt = juce::Time::getMillisecondCounter();
                if (! same && safe->tab == Tab::files) safe->rebuild();
            });
    }

    const BrowserFolders::Listing& contentsOf (const juce::File& folder, const juce::String& key)
    {
        auto it = folders.find (key);
        if (it == folders.end())
        {
            if (isOwn (key))
            {
                readLater (folder, key);
                return folders[key];
            }
            it = folders.emplace (key, BrowserFolders::read (folder)).first;
        }
        return it->second;
    }

    /** Adds what is in `folder`; true if any of it fits the search. */
    bool addFolder (std::vector<Row>& rows, const juce::File& folder, const juce::String& key, int depth, const juce::String& search)
    {
        bool any = false;
        const auto contents = contentsOf (folder, key);   // a copy: opening what is inside adds to the map
        if (isOwn (key) && search.isEmpty() && contents.entries.empty())
        {
            Row note;
            note.key = key + "/";
            note.depth = depth;
            note.colour = Theme::textMuted;
            note.name = ! contents.available ? "Not available" : contents.loading ? "Loading..." : "No audio or MIDI files";
            note.tooltip = contents.available ? folder.getFullPathName()
                                              : folder.getFullPathName() + "\nCheck that the drive or network is connected. Aerion looks again by itself.";
            rows.push_back (note);
        }
        for (auto& [f, isFolder] : contents.entries)
        {
            Row r;
            r.depth = depth;
            r.key = key + "/" + f.getFileName();
            r.name = isFolder ? f.getFileName() : f.getFileNameWithoutExtension();
            r.detail = isFolder ? juce::String() : f.getFileExtension().substring (1).toUpperCase();
            r.tooltip = f.getFullPathName();
            r.sign = isFolder ? "folder" : f.hasFileExtension ("mid;midi;gp3;gp4;gp5;musicxml;mxl;tab") ? "midi" : "audio";
            r.colour = isFolder ? Theme::textMuted : f.hasFileExtension ("mid;midi;gp3;gp4;gp5;musicxml;mxl;tab") ? BrowserUI::colourOf (BrowserUI::Group::instruments) : Theme::accent;
            r.file = f;
            r.opens = isFolder;
            r.open = isFolder && isOpen (r.key);

            const auto place = rows.size();
            rows.push_back (r);
            const bool inside = r.open && addFolder (rows, f, r.key, depth + 1, search);
            if (inside || matches (f.getFileName(), search)) any = true;
            else rows.resize (place);
        }
        return any;
    }

    void addFileRows (std::vector<Row>& rows, const juce::String& search)
    {
        auto addSection = [&] (const juce::String& key, const juce::String& name, const juce::String& tip, juce::Colour colour, auto addInside)
        {
            Row s;
            s.kind = Row::Kind::section;
            s.key = key;
            s.name = name;
            s.tooltip = tip;
            s.colour = colour;
            s.opens = true;
            s.open = isOpen (key);
            const auto place = rows.size();
            rows.push_back (s);
            const bool any = s.open && addInside();
            if (search.isNotEmpty() && ! any)
                rows.resize (place);
        };

        for (auto& p : own)
            addSection (p.key(), p.name, p.folder.getFullPathName(), Theme::accent, [&] { return addFolder (rows, p.folder, p.key(), 0, search); });

        for (int i = 0; i < places.size(); ++i)
            if (const auto place = places[i]; place.isDirectory())
            {
                const auto key = "place:" + juce::String (i);
                addSection (key, place.getFileName(), place.getFullPathName(), Theme::inkOf (Theme::trackPalette[(i * 5) % Theme::numTrackColours].colour),
                            [&] { return addFolder (rows, place, key, 0, search); });
            }

        if (! drives.isEmpty())
            addSection ("drives", "This Computer", {}, Theme::textMuted, [&]
            {
                bool any = false;
                for (auto& d : drives)
                {
                    Row r;
                    r.key = "drive:" + d.getFullPathName();
                    r.name = d.getFullPathName();
                    r.sign = "folder";
                    r.colour = Theme::textMuted;
                    r.file = d;
                    r.opens = true;
                    r.open = isOpen (r.key);
                    const auto place = rows.size();
                    rows.push_back (r);
                    const bool inside = r.open && addFolder (rows, d, r.key, 1, search);
                    if (inside || search.isEmpty()) any = true;
                    else rows.resize (place);
                }
                return any;
            });
    }

    //==========================================================================
    juce::File fileOf (const Row& r) const
    {
        if (r.riff >= 0) return Devices::Riffs::fileFor (beats[(size_t) r.riff]);
        if (isOwn (r.key)) return r.opens ? juce::File() : r.file;   // without asking a slow disk
        return r.file.existsAsFile() ? r.file : juce::File();
    }

    void activate (const Row& r)
    {
        if (r.plugin)
        {
            if (onPluginPicked) onPluginPicked ({ *r.plugin, r.preset });
        }
        else if (const auto f = fileOf (r); f != juce::File())
        {
            if (onFileDoubleClicked) onFileDoubleClicked (f);
        }
    }

    void select (const Row& r)
    {
        const auto f = r.riff >= 0 ? juce::File() : fileOf (r);
        if (f == selectedFile) return;
        const bool was = ! previewArea.isEmpty();
        selectedFile = f;
        if (selectedFile == juce::File() || f.hasFileExtension ("mid;midi;gp3;gp4;gp5;musicxml;mxl;tab")) thumb.clear();
        else if (! isOwn (r.key))                                            thumb.setSource (new juce::FileInputSource (f));
        else
        {
            // Opening a file in the cloud downloads it first.
            thumb.clear();
            BrowserFolders::inBackground ([f]
            {
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                return std::unique_ptr<juce::AudioFormatReader> (formats.createReaderFor (f));
            },
            [safe = juce::Component::SafePointer<Browser> (this), f] (std::unique_ptr<juce::AudioFormatReader>& reader)
            {
                if (safe != nullptr && safe->selectedFile == f && reader != nullptr)
                    safe->thumb.setReader (reader.release(), f.hashCode64());
            });
        }
        resized();
        if (! was && ! previewArea.isEmpty())   // the strip may have covered the row
            list.scrollToEnsureRowIsOnscreen (list.getSelectedRow());
        repaint();
    }

    void showMenu (const Row& r)
    {
        juce::PopupMenu m;
        juce::Component::SafePointer<Browser> safe (this);
        if (r.plugin)
        {
            m.addItem ("Add to Selected Track", [safe, r] { if (safe != nullptr) safe->activate (r); });
            if (auto* settings = audioEngine.getUserSettings())
            {
                const bool is = PluginLists::isFavourite (*settings, *r.plugin);
                m.addItem (is ? "Remove from Favourites" : "Add to Favourites", [safe, d = *r.plugin, is]
                {
                    if (safe == nullptr) return;
                    PluginLists::setFavourite (*safe->audioEngine.getUserSettings(), d, ! is);
                    safe->rebuild();
                });
            }
            if (! Devices::isDevice (*r.plugin))
            {
                m.addSeparator();
                m.addItem ("Delete from Plugin Browser", ! audioEngine.isScanningPlugins(), false,
                           [safe, d = *r.plugin] { if (safe != nullptr) safe->askToDelete (d); });
            }
        }
        else if (r.riff >= 0 || fileOf (r) != juce::File())
        {
            m.addItem ("Add at the Playhead", [safe, r] { if (safe != nullptr) safe->activate (r); });
        }
        if (r.file != juce::File())
        {
           #if JUCE_MAC
            const char* text = "Show in Finder";
           #else
            const char* text = "Show in Folder";
           #endif
            m.addItem (text, [f = r.file] { f.revealToUser(); });
            if (r.opens)
                m.addItem ("Add This Folder to Files", [safe, f = r.file] { if (safe != nullptr) safe->addOwnFolder (f); });
        }
        if (r.key == "group:recent")
            m.addItem ("Clear This List", [safe]
            {
                if (safe == nullptr) return;
                PluginLists::clearRecent (*safe->audioEngine.getUserSettings());
                safe->rebuild();
            });
        if (isOwn (r.key) && r.kind == Row::Kind::section)
        {
            m.addItem ("Look Again", [safe, r] { if (safe != nullptr) { safe->forgetFolder (r.key); safe->rebuild(); } });
            m.addItem ("Remove from Files", [safe, r] { if (safe != nullptr) safe->removeOwnFolder (r.key); });
        }
        if (m.getNumItems() > 0)
            m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    void findClouds()
    {
        BrowserFolders::inBackground ([] { return BrowserFolders::findCloudDrives(); },
                                      [safe = juce::Component::SafePointer<Browser> (this)] (std::vector<BrowserFolders::Place>& found)
                                      {
                                          if (safe != nullptr) safe->clouds = found;
                                      });
    }

    void showAddMenu()
    {
        juce::PopupMenu m;
        juce::Component::SafePointer<Browser> safe (this);
        m.addItem ("Add Folder...", [safe] { if (safe != nullptr) safe->chooseFolder(); });
       #if JUCE_WINDOWS
        m.addItem ("Add Network Folder...", [safe] { if (safe != nullptr) safe->askForNetworkFolder(); });
       #endif
        if (! clouds.empty())
        {
            m.addSectionHeader ("Cloud drives on this computer");
            for (auto& c : clouds)
                m.addItem (c.name, [safe, c] { if (safe != nullptr) safe->addOwnFolder (c.folder, c.name); });
        }
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addFolderButton));
    }

    void chooseFolder()
    {
        chooser = std::make_unique<juce::FileChooser> ("Add a folder to Files", juce::File::getSpecialLocation (juce::File::userMusicDirectory));
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                              [safe = juce::Component::SafePointer<Browser> (this)] (const juce::FileChooser& c)
                              {
                                  if (safe != nullptr && c.getResult() != juce::File()) safe->addOwnFolder (c.getResult());
                              });
    }

    void askForNetworkFolder()
    {
        networkWindow = std::make_unique<juce::AlertWindow> ("Add Network Folder",
            "Type the path of the shared folder, such as \\\\server\\samples.\nIf it asks for a password, open it in Explorer once first.",
            juce::MessageBoxIconType::NoIcon, this);
        networkWindow->addTextEditor ("path", {}, "Path");
        networkWindow->addButton ("Add", 1, juce::KeyPress (juce::KeyPress::returnKey));
        networkWindow->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        networkWindow->enterModalState (true, juce::ModalCallbackFunction::create ([safe = juce::Component::SafePointer<Browser> (this)] (int result)
        {
            if (safe == nullptr || safe->networkWindow == nullptr) return;
            const auto path = BrowserFolders::networkPath (safe->networkWindow->getTextEditorContents ("path"));
            safe->networkWindow.reset();
            if (result == 0) return;
            if (path.isNotEmpty()) safe->addOwnFolder (juce::File (path));
            else juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Add Network Folder",
                                                         "A network path starts with two backslashes and names a server and a folder, such as \\\\server\\samples.");
        }));
    }

    void askToDelete (const juce::PluginDescription& desc)
    {
        juce::Component::SafePointer<Browser> safe (this);
        juce::AlertWindow::showOkCancelBox (juce::AlertWindow::WarningIcon, "Delete plugin",
                                            "This removes the plugin from the browser list only.\n"
                                            "It will appear again after a rescan if it still exists on disk.\n\n" + desc.name,
                                            "Delete", "Cancel", this,
                                            juce::ModalCallbackFunction::create ([safe, desc] (int result)
                                            {
                                                if (safe == nullptr || result == 0) return;
                                                safe->audioEngine.deletePluginFromBrowserList (desc);
                                                safe->refresh();
                                            }));
    }

    //==========================================================================
    void drag (const Row& r)
    {
        auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this);
        if (r.plugin)
        {
            // Inside Aerion, so that the timeline, mixer and insert bar see where it goes.
            const AudioEngineManager::PluginChoice choice { *r.plugin, r.preset };
            if (container != nullptr)
                container->startDragging (choice.toDragText(), this, makeDragChip (r.preset.isNotEmpty() ? r.preset : r.name), true);
        }
        else if (const auto f = fileOf (r); f != juce::File())
        {
            // Inside Aerion for the preview on the timeline, and as a file for other programs.
            if (container != nullptr)
                container->startDragging ("AUDIOFILE:" + f.getFullPathName(), this, makeDragChip (f.getFileName()),
                                          dynamic_cast<juce::DocumentWindow*> (container) != nullptr);   // out of a window of its own
            juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
        }
    }

    // Compact "chip" shown under the cursor while dragging a plugin or file,
    // instead of a snapshot of the whole browser panel.
    juce::ScaledImage makeDragChip (const juce::String& label)
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint (getScreenBounds().getCentre());
        const float scale = display != nullptr ? juce::jmax (1.0f, (float) display->scale) : 1.0f;
        const auto font = Theme::uiSize (11.0f).withStyle (juce::Font::bold);
        const int textW = (int) font.getStringWidth (label);
        const int w = juce::jlimit (110, 280, textW + 44), h = 30;

        // The same chip as a plugin dragged in the insert bar: shadow, face, grip, name.
        juce::Image img (juce::Image::ARGB, juce::roundToInt (w * scale), juce::roundToInt (h * scale), true);
        {
            juce::Graphics g (img);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto r = juce::Rectangle<float> (2.0f, 1.0f, (float) w - 4.0f, (float) h - 5.0f);
            g.setColour (juce::Colours::black.withAlpha (0.35f));
            g.fillRoundedRectangle (r.translated (0.0f, 2.5f), 8.0f);
            g.setGradientFill (juce::ColourGradient (Theme::surface.brighter (0.12f), 0.0f, r.getY(),
                                                     Theme::surface.darker (0.1f), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.2f);

            const auto c = juce::Point<float> (r.getX() + 13.0f, r.getCentreY());
            g.setColour (Theme::accent.withAlpha (0.9f));
            for (int row = -1; row <= 1; ++row)
                for (int col = 0; col < 2; ++col)
                    g.fillEllipse (juce::Rectangle<float> (2.2f, 2.2f).withCentre (c.translated ((float) col * 4.0f, (float) row * 4.0f)));
            g.setColour (Theme::textMain);
            g.setFont (font);
            g.drawText (label, r.withTrimmedLeft (26.0f).withTrimmedRight (10.0f), juce::Justification::centredLeft, true);
        }
        return juce::ScaledImage (img, (double) scale);
    }

    void paintPreview (juce::Graphics& g)
    {
        auto area = previewArea.reduced (8, 6);
        g.setColour (Theme::bgBase);
        g.fillRoundedRectangle (area.toFloat(), 6.0f);
        area.reduce (10, 6);

        auto text = area.removeFromBottom (16);
        const bool midi = selectedFile.hasFileExtension ("mid;midi;gp3;gp4;gp5;musicxml;mxl;tab"), ready = thumb.isFullyLoaded() && thumb.getTotalLength() > 0.0;
        g.setFont (Theme::uiSize (9.0f));
        g.setColour (Theme::textMuted);
        if (ready)
        {
            const auto seconds = thumb.getTotalLength();
            g.drawText (seconds < 60.0 ? juce::String (seconds, 1) + " s" : juce::String ((int) seconds / 60) + ":" + juce::String ((int) seconds % 60).paddedLeft ('0', 2),
                        text.removeFromRight (44), juce::Justification::centredRight);
        }
        g.drawText (selectedFile.getFileName(), text, juce::Justification::centredLeft, true);

        if (ready)
        {
            g.setColour (Theme::accent);
            thumb.drawChannels (g, area, 0.0, thumb.getTotalLength(), 1.0f);
        }
        else
        {
            g.setFont (Theme::uiSize (10.0f));
            g.drawText (midi ? (selectedFile.hasFileExtension ("mid;midi") ? "MIDI file: drag it to the timeline" : "Score: drag it to the timeline") : "Loading preview...", area, juce::Justification::centred);
        }
    }

    //==========================================================================
    AudioEngineManager& audioEngine;
    Tab tab { Tab::plugins };

    juce::OwnedArray<BrowserUI::TabButton> tabButtons;
    juce::TextEditor        searchBox;
    BrowserUI::RescanButton rescan;
    BrowserUI::SuiteButton suite;
    BrowserUI::AddButton    addFolderButton;
    BrowserUI::List         list;

    std::set<juce::String> toggled;
    std::map<juce::String, juce::StringArray> builtIn;
    juce::int64 shownSignature = 0;
    std::vector<Devices::Riffs::Riff> beats;

    juce::Array<juce::File> places, drives;
    std::vector<BrowserFolders::Place> own, clouds;   // added by the user; cloud drives found on this computer
    std::map<juce::String, BrowserFolders::Listing> folders;
    int lastTicket = 0;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::AlertWindow> networkWindow;
    juce::File selectedFile;
    juce::Rectangle<int> previewArea;
    juce::AudioFormatManager  formatManager;
    juce::AudioThumbnailCache thumbCache { 10 };
    juce::AudioThumbnail      thumb;

    juce::Component* assistant = nullptr;
    bool assistantOffered = false;
};
