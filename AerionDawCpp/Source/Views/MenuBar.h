#pragma once

// Custom-drawn application menu bar.

#include "ViewShared.h"
#include "AboutDialog.h"
#include "../UI/UiScale.h"
#include "../UserManual.h"
#include "../Actions/ActionRegistry.h"

//==============================================================================
class DAWMenuBar : public juce::Component,
                   private juce::Timer
{
public:
    // The actions the menus run; their ticks and enabled states come from there.
    const Aerion::ActionRegistry* actions = nullptr;

    // Menu items show the key bound to their action, as the keymap has it.
    const AerionKeymap* keymap = nullptr;

    // === State of the lists below  -  populated by onBeforeMenuOpen ===
    double snapInterval     = 1.0;
    int    autoCrossfadeMaxMs = 120;
    bool   assistantOffered = false;   // only with Refract installed
    bool   mixerDetached    = false;
    juce::StringArray builtInWorkspaceNames;
    juce::StringArray customWorkspaceNames;
    juce::String      activeWorkspaceName;
    int          graphicsEngineChoice = 0;   // GraphicsEngine::Choice
    juce::String graphicsEngineInUse;        // e.g. "Software Renderer"
    int          lightweightUiChoice  = 0;   // 0 = Auto, 1 = On, 2 = Off
    bool         lightweightUiActive  = false;
    int          uiSizeChoice         = 0;   // 0 = Auto, else percent
    int          uiSizePercent        = 100; // what is in use
    bool   hasSelectedTrack = false;
    bool   hasSelectedClip  = false;
    bool   hasSelectedChord = false;
    juce::String projectTitle = "My Song";

    // === Recent projects ===
    juce::RecentlyOpenedFilesList*    recentProjects     = nullptr;

    // === Callbacks for lists of choices; everything else is an action ===
    std::function<void(double)> onSnapIntervalChanged;
    std::function<void(int)> onAutoCrossfadeMaxChanged;
    std::function<void(juce::String)> onApplyWorkspace;
    std::function<void(juce::String)> onDeleteWorkspace;
    /** Fills View > Panels: where each panel is. */
    std::function<void(juce::PopupMenu&)> onFillPanelsMenu, onFillThemeMenu, onFillDensityMenu;
    std::function<void(int)>          onGraphicsEngineChanged;
    std::function<void(int)>          onLightweightUiChanged;
    std::function<void(int)>          onUiSizeChanged;   // 0 = Auto, else percent
    std::function<void(juce::File)>   onOpenRecent;
    std::function<void(juce::File)>   onNewFromTemplate;
    juce::Array<juce::File>           projectTemplates;
    std::function<void(juce::File)>   onInsertTrackTemplate;
    juce::Array<juce::File>           trackTemplates;
    std::function<void()> onBeforeMenuOpen;

    DAWMenuBar()
    {
        if (auto x = juce::XmlDocument::parse (juce::String::fromUTF8 (BinaryData::aerion_logo_ui_svg, BinaryData::aerion_logo_ui_svgSize)))
            logoDrawable = juce::Drawable::createFromSVG (*x);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::bgBase);

        auto b = getLocalBounds();
        if (logoDrawable)
        {
            auto logoArea = b.removeFromLeft (40).reduced (8);
            logoDrawable->drawWithin (g, logoArea.toFloat(),
                juce::RectanglePlacement (juce::RectanglePlacement::xLeft | juce::RectanglePlacement::yMid), 1.0f);
        }

        const auto& kItems = menuNames();
        g.setFont (menuFont());
        for (int i = 0; i < kItems.size(); ++i)
        {
            bool hov = (i == hoveredMenu);
            const auto item = menuItemBounds (i);
            if (hov)
            {
                g.setColour (Theme::surface.brighter (0.1f));
                g.fillRoundedRectangle (item.reduced (1, 4).toFloat(), 3.0f);
            }
            g.setColour (hov ? Theme::accent : Theme::textMuted);
            g.drawText (kItems[i], item, juce::Justification::centred, false);
        }

        g.setColour (Theme::textMuted.withAlpha (0.5f));
        g.setFont (Theme::uiSize (11.0f));
        g.drawText (Theme::windowTitle (projectTitle), 0, 0, getWidth(), getHeight(), juce::Justification::centred);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        int idx = menuIndexAt (e.x);
        if (idx != hoveredMenu) { hoveredMenu = idx; repaint(); }
    }

    void mouseExit (const juce::MouseEvent&) override
    {
        if (openMenuIndex < 0 && hoveredMenu != -1) { hoveredMenu = -1; repaint(); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        const int idx = menuIndexAt (e.x);

        // Clicking the open menu's title closes it, as in other menu bars.
        if (idx >= 0 && idx == openMenuIndex)
        {
            closeOpenMenu();
            return;
        }

        openMenu (idx);
    }

    //==========================================================================
    // The menus, shared by this bar and the macOS menu bar.

    static const juce::StringArray& menuNames()
    {
        static const juce::StringArray names { "File", "Edit", "Song", "Track", "Event", "Audio", "Transport", "View", "Help" };
        return names;
    }

    juce::PopupMenu buildMenu (int index)
    {
        switch (index)
        {
            case 0: return fileMenu();
            case 1: return editMenu();
            case 2: return songMenu();
            case 3: return trackMenu();
            case 4: return eventMenu();
            case 5: return audioMenu();
            case 6: return transportMenu();
            case 7: return viewMenu();
            case 8: return helpMenu();
            default: return {};
        }
    }

    /** Runs the item `result` (its id; 0 = nothing chosen) of menu `index`. */
    void handleMenuResult (int index, int result)
    {
        if (result == 0)
            return;

        if (actions != nullptr)
            if (const auto id = actions->actionForMenuId (result); id.isNotEmpty())
            {
                actions->perform (id);
                return;
            }

        switch (index)
        {
            case 0: fileMenuResult (result);  break;
            case 2: songMenuResult (result);  break;
            case 3: trackMenuResult (result); break;
            case 5: audioMenuResult (result); break;
            case 7: viewMenuResult (result);  break;
            default: break;
        }
    }

    /** The menus as a MenuBarModel, for the macOS menu bar at the top of the
        screen. macOS asks for a menu each time it opens, so ticks and enabled
        states are current. Compiled everywhere, used only on macOS. */
    class SystemMenuBar : public juce::MenuBarModel
    {
    public:
        explicit SystemMenuBar (DAWMenuBar& b) : bar (b) {}

        juce::StringArray getMenuBarNames() override   { return menuNames(); }

        juce::PopupMenu getMenuForIndex (int index, const juce::String&) override
        {
            if (bar.onBeforeMenuOpen) bar.onBeforeMenuOpen();
            auto menu = bar.buildMenu (index);
            attachShortcuts (menu, index);
            return menu;
        }

        void menuItemSelected (int itemId, int index) override   { bar.handleMenuResult (index, itemId); }

        /** The items macOS shows first in the application ("Aerion DAW") menu,
            above Services, Hide and Quit, which macOS adds itself. */
        juce::PopupMenu applicationMenuItems()
        {
            juce::PopupMenu m;
            m.addItem ("About Aerion DAW", [] { AboutDialog::launch(); });
            m.addItem ("Check for Updates...", [this] { bar.run ("help.checkUpdates"); });
            m.addSeparator();
            m.addItem ("Settings..." + bar.hint ("app.settings"), [this] { bar.run ("app.settings"); });
            attachShortcuts (m, -1);
            return m;
        }

        /** Holds the keys macOS draws next to menu items (for tests). */
        juce::ApplicationCommandManager& getShortcutCommands() noexcept   { return commands; }

    private:
        DAWMenuBar& bar;

        // macOS draws a menu item's shortcut only when the item is tied to an
        // ApplicationCommandManager that maps the item's ID to a key. Each
        // marked item gets an app-wide command ID with the action's current key,
        // and runs through an action so its menu-local ID still picks what it
        // does. Pressing the key doesn't run it twice: JUCE gives key presses
        // to the focused component first, and the menu only gets keys nothing
        // in Aerion used.
        juce::ApplicationCommandManager commands;
        std::map<juce::String, juce::CommandID> commandIds;
        static constexpr juce::CommandID kFirstCommandId = 0x7e000;

        void attachShortcuts (juce::PopupMenu& menu, int menuIndex)
        {
            for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
            {
                auto& item = it.getItem();
                const int marker = item.text.indexOfChar (kActionMarker);
                if (marker < 0)
                    continue;

                const auto actionId = item.text.substring (marker + 1);
                item.text = item.text.substring (0, marker);

                const auto key = bar.keymap != nullptr ? bar.keymap->get (actionId) : juce::KeyPress();
                if (! key.isValid())
                    continue;

                if (item.action == nullptr)
                    item.action = [this, menuIndex, id = item.itemID] { bar.handleMenuResult (menuIndex, id); };

                item.itemID = commandIdFor (actionId, key);
                item.commandManager = &commands;
            }
        }

        juce::CommandID commandIdFor (const juce::String& actionId, const juce::KeyPress& key)
        {
            auto [it, isNew] = commandIds.try_emplace (actionId, kFirstCommandId + (int) commandIds.size());
            const auto id = it->second;

            if (isNew)
            {
                juce::ApplicationCommandInfo info (id);
                info.setInfo (actionId, actionId, "Menu", 0);
                commands.registerCommand (info);
            }

            // The user may have rebound it since the menu last opened.
            auto* keys = commands.getKeyMappings();
            if (keys->getKeyPressesAssignedToCommand (id) != juce::Array<juce::KeyPress> { key })
            {
                keys->clearAllKeyPresses (id);
                keys->addKeyPress (id, key);
            }
            return id;
        }
    };

    /** True when the menus show in the macOS menu bar instead of this bar:
        they leave out what the application menu has, and shortcut text. */
    bool inMacMenuBar = false;

    /** In the macOS menu bar, marks a menu item's action ID for SystemMenuBar,
        which turns it into a native shortcut. */
    static constexpr juce::juce_wchar kActionMarker = 0x1f;

private:
    std::unique_ptr<juce::Drawable> logoDrawable;
    int hoveredMenu = -1;
    int lastPopupMenuIndex = -1;
    int openMenuIndex = -1;    // the menu showing now, or -1
    int menuGeneration = 0;    // tells a dismissed menu's callback from the open one's

    void openMenu (int idx)
    {
        if (idx < 0)
            return;

        if (onBeforeMenuOpen) onBeforeMenuOpen();

        ++menuGeneration;
        openMenuIndex = idx;
        hoveredMenu = idx;
        lastPopupMenuIndex = idx;
        repaint();

        // An open menu takes the mouse, so the bar polls the pointer to switch
        // menus when it moves onto another title.
        startTimerHz (30);

        showMenu (buildMenu (idx), [this, idx] (int r) { handleMenuResult (idx, r); });
    }

    void closeOpenMenu()
    {
        ++menuGeneration;
        openMenuIndex = -1;
        stopTimer();
        juce::PopupMenu::dismissAllActiveMenus();
        repaint();
    }

    void timerCallback() override
    {
        if (openMenuIndex < 0)
        {
            stopTimer();
            return;
        }

        const auto pos = getLocalPoint (nullptr, juce::Desktop::getMousePosition());
        if (! getLocalBounds().contains (pos))
            return;

        const int idx = menuIndexAt (pos.x);
        if (idx >= 0 && idx != openMenuIndex)
        {
            ++menuGeneration;   // the dismissed menu's callback must not reset the new one
            juce::PopupMenu::dismissAllActiveMenus();
            openMenu (idx);
        }
    }

    /** Shows a title's menu below it; onResult gets the chosen item id, or 0. */
    void showMenu (juce::PopupMenu m, std::function<void (int)> onResult)
    {
        const int generation = menuGeneration;
        m.showMenuAsync (anchoredMenuOptions(), [this, generation, onResult = std::move (onResult)] (int r)
        {
            if (generation == menuGeneration)
            {
                openMenuIndex = -1;
                stopTimer();
                const auto pos = getMouseXYRelative();
                hoveredMenu = getLocalBounds().contains (pos) ? menuIndexAt (pos.x) : -1;
                repaint();
            }

            onResult (r);
        });
    }

    static juce::Font menuFont()   { return Theme::uiSize (12.0f); }

    juce::Rectangle<int> menuItemBounds (int idx) const
    {
        // As wide as its name, so the gaps are the same whatever the font.
        const auto& names = menuNames();
        if (! juce::isPositiveAndBelow (idx, names.size())) return {};
        const auto font = menuFont();
        auto width = [&] (int i) { return juce::GlyphArrangement::getStringWidthInt (font, names[i]) + 20; };
        int x = 44;
        for (int i = 0; i < idx; ++i) x += width (i);
        return { x, 0, width (idx), getHeight() };
    }

    juce::PopupMenu::Options anchoredMenuOptions() const
    {
        auto b = menuItemBounds (lastPopupMenuIndex);
        if (b.isEmpty())
            b = { juce::jmax (0, getMouseXYRelative().x), 0, 1, getHeight() };

        return juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (b));
    }

    int menuIndexAt (int x) const
    {
        for (int i = 0; i < menuNames().size(); ++i)
            if (const auto b = menuItemBounds (i); x >= b.getX() && x < b.getRight())
                return i;
        return -1;
    }

    /** The shortcut after a menu item's name. In the macOS menu bar, text after
        a tab would show as part of the name, so the item carries its action ID
        instead (see SystemMenuBar::attachShortcuts). */
    juce::String hint (const char* actionId) const
    {
        if (keymap == nullptr)
            return {};
        return inMacMenuBar ? juce::String::charToString (kActionMarker) + actionId
                            : keymap->menuHint (actionId);
    }

    void run (const char* actionId) const
    {
        if (actions != nullptr)
            actions->perform (actionId);
    }

    /** Adds the item for an action, ticked and enabled as the action is.
        `available` greys it out for reasons of the menu's own. */
    void addAction (juce::PopupMenu& m, const char* actionId, const juce::String& text, bool available = true) const
    {
        jassert (actions == nullptr || actions->menuIdFor (actionId) != 0);
        m.addItem (actions != nullptr ? actions->menuIdFor (actionId) : -1, text + hint (actionId),
                   available && (actions == nullptr || actions->isEnabled (actionId)),
                   actions != nullptr && actions->isTicked (actionId));
    }

    juce::PopupMenu fileMenu()
    {
        juce::PopupMenu m;
        addAction (m, "file.new", "New Project");

        juce::PopupMenu templateSub;
        for (int i = 0; i < juce::jmin (projectTemplates.size(), 97); ++i)
            templateSub.addItem (300 + i, projectTemplates[i].getFileNameWithoutExtension());
        if (projectTemplates.isEmpty())
            templateSub.addItem (-1, "No templates yet: use Save as Template...", false);
        templateSub.addSeparator();
        addAction (templateSub, "file.showTemplates", "Show Templates Folder");
        m.addSubMenu ("New from Template", templateSub);

        addAction (m, "file.open", "Open Project...");

        // Open Recent submenu
        juce::PopupMenu recentSub;
        if (recentProjects != nullptr && recentProjects->getNumFiles() > 0)
        {
            for (int i = 0; i < recentProjects->getNumFiles(); ++i)
            {
                auto f = recentProjects->getFile (i);
                bool exists = f.existsAsFile();
                recentSub.addItem (200 + i, f.getFileName(), exists, false);
            }
            recentSub.addSeparator();
        }
        addAction (recentSub, "file.clearRecent", "Clear Recent");
        m.addSubMenu ("Open Recent", recentSub);

        addAction (m, "file.save",         "Save Project");
        addAction (m, "file.saveAs",       "Save Project As...");
        addAction (m, "file.collect",      "Collect & Save As...");
        addAction (m, "file.saveTemplate", "Save as Template...");
        m.addSeparator();
        addAction (m, "file.import", "Import Audio, MIDI or Score...");
        addAction (m, "file.export", "Export Mixdown...");
        if (! inMacMenuBar)   // on macOS: Aerion > Settings...
        {
            m.addSeparator();
            addAction (m, "app.settings", "Audio Settings...");
        }
        return m;
    }

    void fileMenuResult (int r)
    {
        if (r >= 200 && r < 299 && onOpenRecent && recentProjects != nullptr)
        {
            auto f = recentProjects->getFile (r - 200);
            if (f.existsAsFile()) onOpenRecent (f);
        }
        if (r >= 300 && r < 300 + projectTemplates.size() && onNewFromTemplate)
            onNewFromTemplate (projectTemplates[r - 300]);
    }

    juce::PopupMenu editMenu()
    {
        juce::PopupMenu m;
        addAction (m, "edit.undo", "Undo");
        addAction (m, "edit.redo", "Redo");
        m.addSeparator();
        addAction (m, "clip.cut",       "Cut");
        addAction (m, "clip.copy",      "Copy");
        addAction (m, "clip.paste",     "Paste");
        addAction (m, "clip.duplicate", "Duplicate");
        addAction (m, "clip.join",      "Join Clips");
        addAction (m, "clip.selectAll", "Select All Clips");
        m.addSeparator();
        juce::PopupMenu macros;
        for (auto& macro : AerionActionCatalog::macros())
            addAction (macros, macro.id.toRawUTF8(), macro.name);
        if (! AerionActionCatalog::macros().empty())
            macros.addSeparator();
        addAction (macros, "edit.macros", "Edit Macros...");
        m.addSubMenu ("Macros", macros);
        return m;
    }

    juce::PopupMenu countInMenu() const
    {
        juce::PopupMenu sub;
        addAction (sub, "transport.countInOff", "Off");
        addAction (sub, "transport.countIn1",   "1 Bar");
        addAction (sub, "transport.countIn2",   "2 Bars");
        return sub;
    }

    juce::PopupMenu songMenu()
    {
        const bool adaptive = actions != nullptr && actions->isTicked ("edit.adaptiveGrid");
        juce::PopupMenu snapSub;
        addAction (snapSub, "edit.adaptiveGrid", "Adaptive (follows the zoom)");
        snapSub.addSeparator();
        Aerion::Grid::addTo (snapSub, 100, adaptive ? -1.0 : snapInterval);

        juce::PopupMenu m;
        addAction (m, "transport.metronome",         "Metronome");
        addAction (m, "transport.metronomeSettings", "Metronome Settings...");
        m.addSeparator();
        addAction (m, "edit.snap", "Snap to Grid");
        m.addSubMenu ("Snap Interval", snapSub);
        m.addSeparator();
        m.addSubMenu ("Count-In", countInMenu());
        return m;
    }

    void songMenuResult (int r)
    {
        if (const double step = Aerion::Grid::stepForId (r, 100); step > 0.0 && onSnapIntervalChanged)
            onSnapIntervalChanged (step);
    }

    juce::PopupMenu trackMenu()
    {
        juce::PopupMenu m;
        addAction (m, "track.addAudio",  "Add Audio Track");
        addAction (m, "track.addMidi",   "Add MIDI Track");
        addAction (m, "track.addFolder", "Add Folder Track");

        juce::PopupMenu templateSub;
        for (int i = 0; i < juce::jmin (trackTemplates.size(), 97); ++i)
            templateSub.addItem (300 + i, trackTemplates[i].getFileNameWithoutExtension());
        if (trackTemplates.isEmpty())
            templateSub.addItem (-1, "No track templates yet: use Save Track as Template...", false);
        templateSub.addSeparator();
        addAction (templateSub, "track.showTemplates", "Show Track Templates Folder");
        m.addSubMenu ("Insert from Template", templateSub);
        addAction (m, "track.saveTemplate", "Save Track as Template...");

        m.addSeparator();
        addAction (m, "track.duplicate", "Duplicate Track");
        addAction (m, "track.delete", "Delete Track");
        m.addSeparator();
        addAction (m, "track.arm",  "Arm",  hasSelectedTrack);
        addAction (m, "track.mute", "Mute", hasSelectedTrack);
        addAction (m, "track.solo", "Solo", hasSelectedTrack);
        m.addSeparator();
        addAction (m, "track.clearSolos", "Clear All Solos");
        addAction (m, "track.clearMutes", "Clear All Mutes");
        return m;
    }

    void trackMenuResult (int r)
    {
        if (r >= 300 && r < 300 + trackTemplates.size() && onInsertTrackTemplate)
            onInsertTrackTemplate (trackTemplates[r - 300]);
    }

    juce::PopupMenu eventMenu()
    {
        juce::PopupMenu m;
        addAction (m, "clip.nudgeLeft",  "Nudge Left");
        addAction (m, "clip.nudgeRight", "Nudge Right");
        m.addSeparator();
        addAction (m, "clip.trimLeft",   "Trim Left");
        addAction (m, "clip.trimRight",  "Trim Right");
        m.addSeparator();
        addAction (m, "clip.delete", "Delete", hasSelectedClip || hasSelectedChord);   // not tracks, though its key deletes those too
        m.addSeparator();
        addAction (m, "chord.transposeUp",   "Transpose Chords Up");
        addAction (m, "chord.transposeDown", "Transpose Chords Down");
        addAction (m, "chord.addPlayed",     "Add the Played Chord");
        addAction (m, "chord.toMidi",        "Chords to MIDI");
        return m;
    }

    juce::PopupMenu audioMenu()
    {
        juce::PopupMenu m;
        addAction (m, "app.settings", "Audio Settings...");
        m.addSeparator();
        addAction (m, "audio.rescanPlugins", "Rescan Plugins");
        m.addSeparator();
        addAction (m, "audio.delayCompensation", "Plugin Delay Compensation");
        addAction (m, "audio.autoCrossfade",     "Auto Crossfade");

        juce::PopupMenu xfadeLen;
        for (auto ms : { 10, 25, 50, 80, 120, 200, 500 })
            xfadeLen.addItem (1000 + ms, juce::String (ms) + " ms", true, autoCrossfadeMaxMs == ms);
        m.addSubMenu ("Auto Crossfade Length", xfadeLen,
                      actions == nullptr || actions->isTicked ("audio.autoCrossfade"));
        addAction (m, "audio.automationFollowsClips", "Automation Follows Clips");
        m.addSeparator();
        addAction (m, "audio.midiLearn",       "MIDI Learn");
        juce::PopupMenu touch;
        addAction (touch, "audio.touchLight",  "Light: soft playing sounds louder");
        addAction (touch, "audio.touchNormal", "Normal: as the keyboard sends it");
        addAction (touch, "audio.touchHeavy",  "Heavy: soft playing sounds quieter");
        m.addSubMenu ("MIDI Keyboard Touch", touch);
        addAction (m, "audio.midiMappings",    "MIDI Mappings...");
        addAction (m, "audio.controlSurfaces", "Control Surfaces...");
        addAction (m, "audio.timecodeSync",    "Timecode and Sync...");
        m.addSeparator();
        addAction (m, "audio.refractModels",    "Refract Models...");
        addAction (m, "audio.suggestLoopTempo", "Suggest Tempo for Imported Loops");
        return m;
    }

    void audioMenuResult (int r)
    {
        if (r >= 1000 && onAutoCrossfadeMaxChanged) onAutoCrossfadeMaxChanged (r - 1000);
    }

    juce::PopupMenu transportMenu()
    {
        juce::PopupMenu m;
        addAction (m, "transport.playStop", "Play / Pause");
        addAction (m, "transport.stop",     "Stop");
        addAction (m, "transport.record",   "Record");
        addAction (m, "transport.captureMidi", "Capture MIDI");
        addAction (m, "transport.keyboardPlaying", "Play with Computer Keyboard");
        addAction (m, "transport.keyGuide", "Mark the Song's Key on Keyboards");
        m.addSeparator();
        addAction (m, "transport.goToStart", "Go to Start");
        addAction (m, "transport.goToEnd",   "Go to End");
        addAction (m, "transport.previousMarker", "Go to Previous Marker");
        addAction (m, "transport.nextMarker",     "Go to Next Marker");
        addAction (m, "transport.follow",    "Follow Playback");
        m.addSeparator();
        addAction (m, "transport.loop",  "Loop");
        addAction (m, "transport.punch", "Punch In/Out");
        addAction (m, "transport.tapTempo", "Tap Tempo");
        m.addSubMenu ("Count-In", countInMenu());
        addAction (m, "transport.normalSpeed", "Normal Playback Speed");
        return m;
    }

    juce::PopupMenu viewMenu()
    {
        juce::PopupMenu m;
        addAction (m, "view.inspector", "Inspector");
        addAction (m, "view.browser",   "Browser");
        m.addSeparator();
        addAction (m, "view.mixerWindow",    mixerDetached ? "Dock Mixer" : "Detach Mixer");
        addAction (m, "view.meters",         "Meters");
        addAction (m, "view.pluginOverview", "Plugin Overview");
        if (assistantOffered)
            addAction (m, "view.refract", "Refract");
        m.addSeparator();

        juce::PopupMenu zoomSub;
        addAction (zoomSub, "view.zoomIn",          "Zoom In (Time)");
        addAction (zoomSub, "view.zoomOut",         "Zoom Out (Time)");
        addAction (zoomSub, "view.zoomInVertical",  "Zoom In (Track Height)");
        addAction (zoomSub, "view.zoomOutVertical", "Zoom Out (Track Height)");
        zoomSub.addSeparator();
        addAction (zoomSub, "view.fitProject", "Zoom to Project");
        addAction (zoomSub, "view.fitTracks",  "Fit All Tracks");
        addAction (zoomSub, "view.zoomToLoop", "Zoom to Loop Range");
        m.addSubMenu ("Zoom", zoomSub);

        const bool timecode = actions != nullptr && actions->isTicked ("view.timecodeRuler");
        juce::PopupMenu rulerSub;
        rulerSub.addItem (900, "Minutes and Seconds", true, ! timecode);
        rulerSub.addItem (901, "Timecode",            true, timecode);
        m.addSubMenu ("Ruler Time", rulerSub);
        addAction (m, "view.chordLane", "Chord Lane");
        m.addSeparator();

        juce::PopupMenu wsSub;
        for (int i = 0; i < builtInWorkspaceNames.size(); ++i)
            wsSub.addItem (100 + i, builtInWorkspaceNames[i], true,
                           activeWorkspaceName == builtInWorkspaceNames[i]);

        if (customWorkspaceNames.size() > 0)
        {
            wsSub.addSeparator();
            for (int i = 0; i < customWorkspaceNames.size(); ++i)
                wsSub.addItem (200 + i, customWorkspaceNames[i], true,
                               activeWorkspaceName == customWorkspaceNames[i]);
        }

        wsSub.addSeparator();
        addAction (wsSub, "view.saveWorkspace", "Save Current Layout...");
        addAction (wsSub, "view.resetWorkspace", "Reset Workspace");
        wsSub.addSeparator();
        addAction (wsSub, "view.workspacePresets", "For Users of Other DAWs...");
        addAction (wsSub, "view.importWorkspace", "Import Workspace...");
        addAction (wsSub, "view.exportWorkspace", "Export Workspace...");

        if (customWorkspaceNames.size() > 0)
        {
            juce::PopupMenu delSub;
            for (int i = 0; i < customWorkspaceNames.size(); ++i)
                delSub.addItem (400 + i, customWorkspaceNames[i]);
            wsSub.addSubMenu ("Delete Layout", delSub);
        }

        m.addSubMenu ("Workspace", wsSub);
        addAction (m, "view.customise", "Customise Buttons and Panels...");
        addAction (m, "view.behaviour", "Mouse and Playback...");
        if (onFillPanelsMenu)
        {
            juce::PopupMenu panels;
            onFillPanelsMenu (panels);
            m.addSubMenu ("Panels", panels);
        }
        if (onFillThemeMenu)
        {
            juce::PopupMenu themes;
            onFillThemeMenu (themes);
            themes.addSeparator();
            addAction (themes, "view.editTheme", "Edit Theme...");
            m.addSubMenu ("Theme", themes);
        }
        if (onFillDensityMenu)
        {
            juce::PopupMenu density;
            onFillDensityMenu (density);
            m.addSubMenu ("Density", density);
        }

        // Renderer for all windows; Auto is resolved per machine (UI/GraphicsEngine.h).
        juce::PopupMenu gfxSub;
        gfxSub.addItem (500, "Auto" + (graphicsEngineChoice == 0 && graphicsEngineInUse.isNotEmpty()
                                          ? " (" + graphicsEngineInUse + ")" : juce::String()),
                        true, graphicsEngineChoice == 0);
        gfxSub.addItem (501, "Hardware Accelerated", true, graphicsEngineChoice == 1);
        gfxSub.addItem (502, "Software",             true, graphicsEngineChoice == 2);
        m.addSubMenu ("Graphics Engine", gfxSub);

        // Flat fills and lower animation rates for weak machines.
        juce::PopupMenu lightSub;
        lightSub.addItem (600, juce::String ("Auto (") + (lightweightUiActive ? "On" : "Off") + ")",
                          true, lightweightUiChoice == 0);
        lightSub.addItem (601, "On",  true, lightweightUiChoice == 1);
        lightSub.addItem (602, "Off", true, lightweightUiChoice == 2);
        m.addSubMenu ("Lightweight UI", lightSub);

        // Scales the whole interface (UI/UiScale.h); ids 700 + percent / 25.
        juce::PopupMenu sizeSub;
        sizeSub.addItem (700, "Auto (" + juce::String (uiSizePercent) + " %)", true, uiSizeChoice == 0);
        sizeSub.addSeparator();
        for (int percent : UiScale::kSizes)
            sizeSub.addItem (700 + percent / 25, juce::String (percent) + " %", true, uiSizeChoice == percent);
        m.addSubMenu ("UI Size", sizeSub);
        return m;
    }

    void viewMenuResult (int r)
    {
        if (r >= 700 && r <= 708 && onUiSizeChanged)
            onUiSizeChanged (r == 700 ? 0 : (r - 700) * 25);
        if (r >= 500 && r <= 502 && onGraphicsEngineChanged)
            onGraphicsEngineChanged (r - 500);
        if (r >= 600 && r <= 602 && onLightweightUiChanged)
            onLightweightUiChanged (r - 600);
        if ((r == 900 || r == 901) && actions != nullptr && actions->isTicked ("view.timecodeRuler") != (r == 901))
            run ("view.timecodeRuler");
        if (r >= 100 && r < 200 && onApplyWorkspace && (r - 100) < builtInWorkspaceNames.size())
            onApplyWorkspace (builtInWorkspaceNames[r - 100]);
        if (r >= 200 && r < 300 && onApplyWorkspace && (r - 200) < customWorkspaceNames.size())
            onApplyWorkspace (customWorkspaceNames[r - 200]);
        if (r >= 400 && r < 500 && onDeleteWorkspace && (r - 400) < customWorkspaceNames.size())
            onDeleteWorkspace (customWorkspaceNames[r - 400]);
    }

    juce::PopupMenu helpMenu()
    {
        juce::PopupMenu m;
        addAction (m, "app.commandPalette", "Command Palette...");
        m.addSeparator();
        addAction (m, "help.manual",    "User Manual");
        addAction (m, "help.shortcuts", "Keyboard Shortcuts...");
        m.addSeparator();
        if (! inMacMenuBar)   // on macOS: Aerion > Check for Updates..., About Aerion DAW
            addAction (m, "help.checkUpdates", "Check for Updates...");
        addAction (m, "help.autoUpdate", "Update Automatically");
        if (! inMacMenuBar)
        {
            m.addSeparator();
            addAction (m, "help.about", "About Aerion DAW");
        }
        return m;
    }
};
