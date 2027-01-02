#include "MainComponent.h"
#include "UI/GlobalKeys.h"
#include "UI/Dialogs.h"
#include "Views/CustomisePanels.h"
#include "Views/WorkspaceChooser.h"
#include "Views/SongBreakdownWindow.h"
#include "CrashReporter.h"
#include "Score/GuitarPro.h"

namespace te = tracktion;

MainComponent::MainComponent()
{
    const auto ctorStartMs = juce::Time::getMillisecondCounterHiRes();
    Aerion::StartupMark markRest { "the other members" };

    juce::LookAndFeel::setDefaultLookAndFeel (&metalLookAndFeel);
    tooltipWindow = std::make_unique<AerionTooltipWindow> (this, 500);

    // Ensure default project directory exists
    juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects").createDirectory();

    addAndMakeVisible (menuBar);
    addAndMakeVisible (toolbar);
    addAndMakeVisible (inspector);
    addAndMakeVisible (browser);
    addAndMakeVisible (timeline);
    addAndMakeVisible (playheadOverlay);   // directly above the Timeline
    addAndMakeVisible (mixer);
    addAndMakeVisible (transport);
    addChildComponent (commandPalette);

    workspace.getComponent = [this] (Panel p) -> juce::Component*
    {
        switch (p)
        {
            case Panel::toolbar:   return &toolbar;
            case Panel::transport: return &transport;
            case Panel::timeline:  return &timeline;
            case Panel::inspector: return &inspector;
            case Panel::browser:   return &browser;
            case Panel::mixer:     return &mixer;
            case Panel::inserts:   return &insertBar;
            case Panel::pianoRoll:
                if (embeddedPitch != nullptr) return embeddedPitch.get();
                if (embeddedPianoRoll != nullptr) return embeddedPianoRoll.get();
                return &pianoRollEmpty;
        }
        return nullptr;
    };
    workspace.insertsButton = &tabInserts;
    workspace.onChange  = [this] { resized(); };
    workspace.onResized = [this] { saveInsertBarHeight(); rememberWorkspace(); };
    workspace.onTabClicked = [this] (Panel p)
    {
        if (p == Panel::mixer && mixerWindow != nullptr)   // in its own window: bring that forward
            bringMixerWindowForward();
        else if (p == Panel::inspector && inspectorWindow != nullptr)
            togglePanel (p);
        else if (p == Panel::browser && browserWindow != nullptr)
            togglePanel (p);
        else if (p == Panel::inserts && pluginOverviewWindow != nullptr)
            pluginOverviewWindow->bringForward();
        else if (p == Panel::pianoRoll)
            showPianoRollTab (true);
        else
        {
            // The shown tab clicked again folds the panel away.
            workspace.layout.clickTab (p);
            resized();
        }
    };

    workspace.onDropped        = [this] (Panel p, const Aerion::Workspace::Layout& l) { usePanelPlaces (p, l); };
    workspace.onDroppedOutside = [this] (Panel p, juce::Point<int> at) { setPanelInWindow (p, true, at); };
    workspace.canFloat         = [this] (Panel p) { return canPanelFloat (p); };
    workspace.onMenu           = [this] (Panel p, juce::Component& c)
    {
        panelMenu (p).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (c).withDeletionCheck (*this));
    };

    projectData.getProjectTree().addListener (this);

    audioEngine.addListener (this);
    attachToCurrentEditState();
    addKeyListener (this);
    setWantsKeyboardFocus (true);

    // Transport and Ctrl shortcuts keep working while a plugin's own window
    // inside Aerion has keyboard focus (UI/GlobalKeys.h). A held key does
    // nothing again, but stays away from the plugin.
    Aerion::GlobalKeys::install ([this] (const juce::KeyPress& key, bool repeat)
    {
        if (! audioEngine.getKeymap().isBound (key))
            return false;
        return repeat || keyPressed (key, nullptr);
    },
    [this] (const juce::KeyPress& key) { return audioEngine.getKeymap().isBound (key); });

    // Later, as the key may close the window it came from.
    audioEngine.onPluginWindowKey = [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::KeyPress& key)
    {
        if (safe == nullptr || ! safe->audioEngine.getKeymap().isBound (key) || safe->audioEngine.getKeymap().matches ("clip.delete", key))
            return false;
        juce::MessageManager::callAsync ([safe, key] { if (safe != nullptr) safe->keyPressedInPanelWindow (key); });
        return true;
    };

    keyboardPlaying.noteOn  = [this] (int note, float velocity) { audioEngine.playKey (getActionTrack(), note, velocity); };
    keyboardPlaying.noteOff = [this] (int note) { audioEngine.releaseKey (note); };
    keyboardPlaying.show = [this]
    {
        static const juce::String start = "KEYBOARD PLAYS ";
        const auto now = toolbar.getHint();
        if (keyboardPlaying.isOn() && (now.isEmpty() || now.startsWith (start)) && now != start + keyboardPlaying.describe())   // other notices go first
            toolbar.setHint (start + keyboardPlaying.describe(),
                             "The letters A to L play white keys, and W E T Y U O P the black ones. X and C change the octave, V and B the strength. Click to stop.",
                             [this] { keyboardPlaying.setOn (false); syncMenuBarState(); });
        else if (! keyboardPlaying.isOn() && now.startsWith (start))
            toolbar.setHint ({}, {}, nullptr);
    };

    // Defer plugin scan so the main window can appear before the cache load
    // and disk scan starts. The scan runs on a background thread and fires
    // onScanFinished / broadcastChange when done.
    if (audioEngine.shouldRunStartupScan())
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe != nullptr) safe->audioEngine.scanPlugins(); });

    browser.onRescanRequested = [this] { audioEngine.scanPlugins(); };

    // The insert bar: its own panel at the bottom, sized as the user left it.
    // It starts hidden each time Aerion opens. The INSERTS tab toggles it.
    addChildComponent (insertBar);
    insertBar.onOpenOverviewWindow = [this] { showPluginOverview(); };

    mixer.onRackShownChanged = [this] (bool shown)
    {
        if (isInsertBarDetached() && pluginOverviewWindow != nullptr)
        {
            if (shown) pluginOverviewWindow->bringForward();
            else       dockInsertBar (false);
            return;
        }
        setInsertBarShown (shown);
    };

    // Double-click an empty part of a track header, or the transport's channel
    // button: the Plugin Overview window for that track.
    timeline.onTrackHeaderDoubleClicked = [this] (tracktion::Track* track)
    {
        if (track != nullptr && track != inspector.selectedTrack)
            syncInspectorToTrack (track);
        showPluginOverview();
    };
    transport.onAddChord = [this] { addPlayedChord(); };
    transport.onShowPluginOverview = [this] { showPluginOverview(); };
    transport.onShowTimecodeSettings = [this] { showSyncWindow(); };
    transport.getChannelName = [this]
    {
        auto* t = inspector.selectedTrack;
        return t == nullptr ? juce::String()
             : t == audioEngine.getMasterTrack() ? juce::String ("Master") : t->getName();
    };

    mixer.onDetachRequested = [this] {
        if (mixer.detached) reattachMixer();
        else                detachMixer();
    };

    browser.onFileDoubleClicked = [this] (const juce::File& chosen) {
        const double pos = audioEngine.getTransportPosition();   // the song may go on while the file is copied
        bringIntoProject ({ chosen }, [this, pos] (const juce::Array<juce::File>& ready) {
        const auto f = ready[0];
        auto sel = timeline.getSelectedTracks();
        tracktion::AudioTrack* targetTrack = nullptr;
        if (! sel.isEmpty())
            targetTrack = dynamic_cast<tracktion::AudioTrack*> (sel[0]);

        if (importMidiAndKeepAudio ({ f }, targetTrack, pos).isEmpty())
            return;
        if (targetTrack != nullptr) {
            if (audioEngine.isTrackFrozen(targetTrack) || audioEngine.isTrackFreezing(targetTrack)) {
                juce::AlertWindow::showMessageBoxAsync(juce::AlertWindow::WarningIcon,
                    "Track Unavailable", "Cannot add clips to frozen tracks or tracks that are currently freezing.");
                return;
            }
            audioEngine.insertAudioClipOnTrack (targetTrack, f, pos);
        } else {
            audioEngine.importAudioFileAtPosition (f, pos);
        }

        timeline.repaint();
        mixer.repaint();
        });
    };

    driveClient.onFileDownloaded = [this] (const juce::File& f) {
        audioEngine.importAudioFile (f);
        timeline.repaint();
        mixer.repaint();
    };

    toolbar.onSnapIntervalChanged = [this] (double interval) { setGrid (interval, false); };
    toolbar.onQuantizeIntervalChanged = [this] (double interval)
    {
        projectData.getProjectTree().setProperty (IDs::quantizeInterval, interval, nullptr);
    };
    toolbar.onQuantizeSettingChanged = [this] (const juce::Identifier& id, int value)
    {
        projectData.getProjectTree().setProperty (id, value, nullptr);
    };
    toolbar.onShowMetronomeSettings = [this] {
        auto popup = std::make_unique<MetronomeSettingsPopup> (audioEngine);
        popup->onOpenAudioSettings = [this] { showAudioSettings(); };
        auto bounds = toolbar.localAreaToGlobal (toolbar.getClickBtnBounds());
        juce::CallOutBox::launchAsynchronously (std::move (popup), bounds, this);
    };

    toolbar.onToolChanged = [this] (EditTool t) { setActiveTool (t); };
    toolbar.onCountInChanged = [this] (int bars)  { audioEngine.setCountInMode (bars); };

    registerActions();
    auto button = [this] (const char* id) { return [this, id] { actions.perform (id); }; };
    toolbar.onToggleInspector      = button ("view.inspector");
    toolbar.onToggleBrowser        = button ("view.browser");
    toolbar.onToggleSnap           = button ("edit.snap");
    toolbar.onAdaptiveGridChosen   = button ("edit.adaptiveGrid");
    toolbar.onQuantize             = button ("clip.quantize");
    toolbar.onHumanize             = button ("clip.humanize");
    toolbar.onUndo                 = button ("edit.undo");
    toolbar.onRedo                 = button ("edit.redo");
    toolbar.onToggleRipple         = button ("edit.ripple");
    toolbar.onToggleAutomation     = button ("view.automation");
    toolbar.onZoomToProject        = button ("view.fitProject");
    toolbar.onZoomToLoop           = button ("view.zoomToLoop");
    toolbar.onToggleAutoCrossfade  = button ("audio.autoCrossfade");
    toolbar.onToggleMetronome      = button ("transport.metronome");
    toolbar.onToggleFollowPlayback = button ("transport.follow");
    // These two say which way they were switched.
    toolbar.onPunchChanged = [this] (bool on) { if (on != audioEngine.isPunchEnabled()) actions.perform ("transport.punch"); };
    toolbar.onPdcChanged   = [this] (bool on) { if (on != audioEngine.isLatencyCompensationEnabled()) actions.perform ("audio.delayCompensation"); };
    timeline.onToggleLoop          = button ("transport.loop");

    menuBar.actions          = &actions;
    menuBar.keymap           = &audioEngine.getKeymap();
    menuBar.recentProjects   = &audioEngine.getRecentProjects();
    if (auto* s = audioEngine.getUserSettings())
    {
        timeline.setRulerShowsTimecode (s->getBoolValue ("rulerTimecode", false));
        timeline.setChordLaneMode (s->getValue ("chordLane", "auto"));
    }
    toolbar.onStopMidiLearn    = [this] { audioEngine.setMidiLearnActive (false); };
    audioEngine.onMidiLearnChanged = [this]
    {
        toolbar.midiLearnOn = audioEngine.isMidiLearnActive();
        toolbar.resized();   // its pill and the notices share the room
        toolbar.repaint();
        syncMenuBarState();
        mixer.repaint();
        inspector.repaint();
        if (midiMappingsWindow != nullptr)
            midiMappingsWindow->refresh();
    };

    menuBar.onInsertTrackTemplate = [this] (juce::File file) { insertTrackTemplate (file); };
    menuBar.onNewFromTemplate = [this] (juce::File templateFile)
    {
        if (! projectHasUnsavedChanges()) { openTemplate (templateFile); return; }

        Dialogs::askToSaveChanges ("New from Template", "Save changes to the current project?",
            [this, templateFile] (Dialogs::SaveChoice choice)
            {
                if (choice == Dialogs::SaveChoice::cancel) return;
                if (choice == Dialogs::SaveChoice::save)
                {
                    if (! currentProjectFile.existsAsFile()) { saveProjectAs(); return; }
                    audioEngine.saveProject (currentProjectFile, &projectData);
                    markProjectClean();
                }
                openTemplate (templateFile);
            });
    };
    menuBar.onOpenRecent = [this] (juce::File f)
    {
        auto doOpen = [this, f]()
        {
            closeAllPianoRolls();
            timeline.clearSelectedClip();
            detachFromObservedEditState();
            audioEngine.loadProject (f, &projectData);
            attachToCurrentEditState();
            localAI.projectChanged();
            currentProjectFile = f;
            assistant.projectOpened (f);
            markProjectClean();
            audioEngine.getRecentProjects().addFile (f);
            updateTitleBar();
            syncToolbarFromEngine();
            projectData.syncWithEngine(audioEngine.getEdit());
            syncMenuBarState();
            mixer.repaint();
            timeline.repaint();
        };

        if (! projectHasUnsavedChanges()) { doOpen(); return; }

        Dialogs::askToSaveChanges ("Open Recent", "Save changes to the current project?",
            [this, doOpen] (Dialogs::SaveChoice choice)
            {
                if (choice == Dialogs::SaveChoice::cancel)
                    return;

                if (choice == Dialogs::SaveChoice::save)
                {
                    // An unsaved project has no file yet: save it under a name
                    // first instead of opening the other project over it.
                    if (! currentProjectFile.existsAsFile())
                    {
                        saveProjectAs();
                        return;
                    }

                    audioEngine.saveProject (currentProjectFile, &projectData);
                    markProjectClean();
                    updateTitleBar();
                }

                doOpen();
            });
    };
   #if JUCE_MAC
    // Mac users expect the menus at the top of the screen, with About, Check
    // for Updates and Settings in the application menu.
    menuBar.inMacMenuBar = true;
    menuBar.setVisible (false);
    systemMenuBar = std::make_unique<DAWMenuBar::SystemMenuBar> (menuBar);
    const auto applicationMenu = systemMenuBar->applicationMenuItems();
    juce::MenuBarModel::setMacMainMenu (systemMenuBar.get(), &applicationMenu);
   #endif

    menuBar.onSnapIntervalChanged = [this] (double v) { setGrid (v, false); };

    menuBar.onAutoCrossfadeMaxChanged = [this] (int ms)
    {
        auto& tree = projectData.getProjectTree();
        tree.setProperty (IDs::autoCrossfadeMaxMs, ms, nullptr);
    };

    menuBar.onApplyWorkspace  = [this] (juce::String n) { applyWorkspaceLayoutByName (n); };
    menuBar.onFillPanelsMenu  = [this] (juce::PopupMenu& m)
    {
        for (auto p : Aerion::Workspace::getAllPanels())
            if (p != Panel::timeline) m.addSubMenu (Aerion::Workspace::getPanelName (p), panelMenu (p));
    };
    menuBar.onFillThemeMenu = [this] (juce::PopupMenu& m)
    {
        auto add = [this, &m] (const Theme::Palette& p)
        {
            m.addItem (p.name, true, p.name == themeName, [this, p] { applyTheme (p); });
        };
        for (auto& p : Theme::builtInThemes()) add (p);
        const auto own = Theme::userThemes();
        if (! own.empty()) m.addSeparator();
        for (auto& p : own) add (p);
    };
    menuBar.onFillDensityMenu = [this] (juce::PopupMenu& m)
    {
        for (int i = 0; i < 3; ++i)
            m.addItem (juce::StringArray { "Compact", "Normal", "Roomy" }[i], true, i == densityChoice, [this, i]
            {
                if (auto* s = audioEngine.getUserSettings()) s->setValue (kDensityKey, i);
                applyDensity (i);
            });
    };
    menuBar.onDeleteWorkspace = [this] (juce::String n) { deleteWorkspaceLayout (n); };
    menuBar.onLightweightUiChanged = [this] (int choice)
    {
        if (auto* s = audioEngine.getUserSettings())
            s->setValue (kLightweightUiKey, choice);
        applyLightweightUi (choice);
    };
    menuBar.onUiSizeChanged = [this] (int choice)
    {
        if (auto* s = audioEngine.getUserSettings())
            s->setValue (UiScale::settingsKey, choice);
        applyUiSize (choice);
    };
    menuBar.onGraphicsEngineChanged = [this] (int choice)
    {
        graphicsEngine.setChoice (GraphicsEngine::choiceFromInt (choice));
        if (auto* s = audioEngine.getUserSettings())
            s->setValue (GraphicsEngine::settingsKey, choice);
        syncMenuBarState();
    };
    updater.onInstallRequested       = [this] { requestQuit(); };
    updater.mayInterrupt             = [this]
    {
        return juce::Process::isForegroundProcess() && ! audioEngine.isPlaying() && ! audioEngine.isRecording();
    };
    updater.onNoticeChanged          = [this]
    {
        toolbar.setUpdateNotice (updater.getNotice(), updater.getNoticeTooltip());
    };
    toolbar.onUpdateNoticeClicked    = [this] { updater.noticeClicked(); };

    menuBar.onBeforeMenuOpen = [this]
    {
        syncMenuBarState();
        menuBar.projectTemplates = audioEngine.getProjectTemplates();
        menuBar.trackTemplates   = audioEngine.getTrackTemplates();
    };

    timeline.onAddTrack = [this]
    {
        audioEngine.addAudioTrack();
        timeline.repaint();
        mixer.repaint();
    };

    timeline.onAddMidiTrack = [this]
    {
        auto* track = audioEngine.addMidiTrack();
        if (track != nullptr)
        {
            double pos = audioEngine.getTransportPosition();
            tracktion::TimeRange range (tracktion::TimePosition::fromSeconds (pos),
                                        tracktion::TimeDuration::fromSeconds (2.0));
            track->insertMIDIClip (range, nullptr);
        }
        timeline.repaint();
        mixer.repaint();
    };

    timeline.onAddFolder = [this]
    {
        auto sel = timeline.getSelectedTracks();
        if (! sel.isEmpty()) audioEngine.groupTracks (sel);
        else                  audioEngine.addFolderTrack();
        audioEngine.syncFolderRouting();
        timeline.repaint();
        mixer.repaint();
    };

    timeline.onImportFile = [this] (const juce::File& f)
    {
        if (importMidiAndKeepAudio ({ f }, nullptr, 0.0).isEmpty())
            return;
        audioEngine.importAudioFileAtPosition (f, 0.0); // legacy menu-import path
        timeline.repaint();
        mixer.repaint();
    };

    // Multi-file drag-and-drop with insertion mode dialog
    timeline.onImportFiles = [this] (const juce::Array<juce::File>& all,
                                      tracktion::AudioTrack* droppedOn,
                                      double insertTime)
    {
        const auto droppedOnId = droppedOn != nullptr ? droppedOn->itemID.toString() : juce::String();
        bringIntoProject (all, [this, droppedOnId, insertTime] (const juce::Array<juce::File>& dropped)
        {
        // Looked up again: the track may have gone while the files were copied.
        auto* targetTrack = dynamic_cast<tracktion::AudioTrack*> (droppedOnId.isNotEmpty() ? audioEngine.findTrackById (droppedOnId) : nullptr);
        namespace te = tracktion;

        // MIDI files become MIDI clips; files Aerion cannot read are refused
        // by name. The rest is audio, handled below.
        const auto files = importMidiAndKeepAudio (dropped, targetTrack, insertTime);
        if (files.isEmpty())
            return;

        if (targetTrack != nullptr
            && (audioEngine.isTrackFrozen (targetTrack) || audioEngine.isTrackFreezing (targetTrack)))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                "Track Unavailable",
                "Cannot add clips to frozen tracks or tracks that are currently freezing.");
            return;
        }

        // If only one file, just insert it sequentially on the target track
        if (files.size() == 1)
        {
            te::WaveAudioClip* inserted = nullptr;
            if (targetTrack != nullptr)
                inserted = audioEngine.insertAudioClipOnTrack (targetTrack, files[0], insertTime);
            else if (auto* track = audioEngine.importAudioFileAtPosition (files[0], insertTime))
                inserted = dynamic_cast<te::WaveAudioClip*> (track->getClips().getLast());
            timeline.repaint();
            mixer.repaint();
            suggestLoopTempo (inserted);
            return;
        }

        // Multiple files: show insertion mode dialog
        InsertMultipleMediaDialog::launch ([this, files, targetTrack, insertTime] (InsertMultipleMediaDialog::InsertMode mode) mutable
        {
            namespace te = tracktion;

            switch (mode)
            {
                case InsertMultipleMediaDialog::InsertMode::separateTracks:
                {
                    // One file per track, all at the same time position
                    te::AudioTrack* currentTrack = targetTrack;
                    for (auto& f : files)
                    {
                        if (currentTrack == nullptr)
                            currentTrack = audioEngine.addAudioTrack();
                        audioEngine.insertAudioClipOnTrack (currentTrack, f, insertTime);
                        currentTrack = nullptr;  // Force creation of new track for next file
                    }
                    break;
                }

                case InsertMultipleMediaDialog::InsertMode::sequentialSingleTrack:
                {
                    // All files on one track, sequential time positions
                    if (targetTrack == nullptr)
                        targetTrack = audioEngine.addAudioTrack();

                    double cursor = insertTime;
                    for (auto& f : files)
                    {
                        audioEngine.insertAudioClipOnTrack (targetTrack, f, cursor);
                        te::AudioFile af (audioEngine.getEngine(), f);
                        double len = af.getLength();
                        if (len > 0.0) cursor += len;
                    }
                    break;
                }

                case InsertMultipleMediaDialog::InsertMode::fixedLanes:
                {
                    // All files on one track, same time position (overlapping)
                    if (targetTrack == nullptr)
                        targetTrack = audioEngine.addAudioTrack();

                    for (auto& f : files)
                        audioEngine.insertAudioClipOnTrack (targetTrack, f, insertTime);
                    break;
                }
            }

            timeline.repaint();
            mixer.repaint();
        });
        });
    };

    // A plugin dropped on a track (its header or its clips) or on a mixer strip,
    // from the Browser's Plugins tab. With the insert bar showing, that track
    // is selected and the plugin opens in the bar; otherwise in its own window.
    auto addDroppedPlugin = [this] (tracktion::Track* track, const AudioEngineManager::PluginChoice& desc)
    {
        auto p = audioEngine.addPluginToTrack (track, desc);
        if (p == nullptr)
            return;

        if (isInsertBarShown() && AudioEngineManager::getInsertDevices (track).contains (p.get()))
        {
            timeline.followSelectedTrack (*track);
            syncInspectorToTrack (track);
            insertBar.selectPlugin (p.get());
        }
        else
        {
            p->showWindowExplicitly();
        }
    };

    audioEngine.onNoAudioDevice = [safe = juce::Component::SafePointer<MainComponent> (this)]
    {
        Dialogs::confirm ("No Audio Device",
                          "Aerion cannot play or record, because no audio device is open. Connect your audio interface or headphones: "
                          "Aerion uses them as soon as Windows or macOS finds them. You can also choose a device in the Audio Settings.",
                          "Audio Settings", "Close",
                          [safe] (bool open) { if (open && safe != nullptr) safe->actions.perform ("app.settings"); });
    };

    timeline.onPluginDroppedOnTrack = [this, addDroppedPlugin] (tracktion::Track* track,
                                                                 const AudioEngineManager::PluginChoice& desc)
    {
        addDroppedPlugin (track, desc);
        timeline.repaint();
    };

    auto newTrackFor = [this] (const AudioEngineManager::PluginChoice& choice) -> tracktion::Track*
    {
        auto* added = audioEngine.addMidiTrack();
        if (added != nullptr)
            added->setName (choice.preset.isNotEmpty() ? choice.preset : choice.device.name);
        return added;
    };

    timeline.onInstrumentDroppedBelowTracks = [this, addDroppedPlugin, newTrackFor] (const AudioEngineManager::PluginChoice& choice)
    {
        auto* track = newTrackFor (choice);
        if (track == nullptr)
            return;
        timeline.selectClickedTrack (*track, {});
        addDroppedPlugin (track, choice);
        timeline.repaint();
        mixer.repaint();
    };

    // Double-clicked in the Browser: onto the selected track. An instrument needs
    // a MIDI track without one, and gets a new track if that is not selected.
    browser.onPluginPicked = [this, addDroppedPlugin, newTrackFor] (const AudioEngineManager::PluginChoice& choice)
    {
        auto* track = inspector.selectedTrack;
        if (choice.device.isInstrument)
        {
            bool free = track != nullptr && (bool) track->state.getProperty (IDs::isMidiTrack, false);
            if (free)
                for (auto* p : AudioEngineManager::getInsertDevices (track))
                    free = free && ! p->isSynth();
            if (! free)
                track = newTrackFor (choice);
        }
        else if (track == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "No Track Selected",
                                                    "Select the track that " + choice.device.name + " should go on, or drag it onto a track.");
            return;
        }

        if (auto* at = dynamic_cast<tracktion::AudioTrack*> (track); at != nullptr && (audioEngine.isTrackFrozen (at) || audioEngine.isTrackFreezing (at)))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Track Unavailable",
                                                    "Unfreeze the track first to add a plugin to it.");
            return;
        }
        if (track != nullptr && track != audioEngine.getMasterTrack())
            timeline.selectClickedTrack (*track, {});
        addDroppedPlugin (track, choice);
        timeline.repaint();
        mixer.repaint();
    };

    mixer.onPluginDroppedOnStrip = [this, addDroppedPlugin] (tracktion::Track* track,
                                                              const AudioEngineManager::PluginChoice& desc)
    {
        addDroppedPlugin (track, desc);
        mixer.repaint();
    };

    timeline.onTrackSelected = [this] (tracktion::Track* track)
    {
        syncInspectorToTrack (track);
        mixer.centreTrack (track);   // not for a click in the Mixer: the strip would leave the mouse
    };

    timeline.onJoinClips = [this] (const juce::Array<tracktion::Clip*>& clips) { joinClips (clips); };
    timeline.onClipSelected = [this] (tracktion::Clip* clip)
    {
        inspector.setSelectedClip (clip);
    };
    inspector.getCommandClips  = [this] (tracktion::EditItemID id) { return timeline.getCommandClips (id); };
    inspector.getCommandTracks = [this] (tracktion::Track* t) { return timeline.getCommandTracks (t); };

    timeline.onSaveTrackAsTemplate = [this] (tracktion::Track* t) { saveTrackAsTemplate (t); };
    mixer.onSaveTrackAsTemplate    = [this] (tracktion::Track* t) { saveTrackAsTemplate (t); };

    mixer.onStripSelected = [this] (tracktion::Track* track)
    {
        if (track != nullptr)
            timeline.followSelectedTrack (*track);
        if (track != inspector.selectedTrack)
            syncInspectorToTrack (track);
    };

    timeline.onSelectionChanged = [this] (juce::Array<tracktion::Track*> tracks)
    {
        audioEngine.setSelectedTracks (tracks);
    };

    // Initialize auto-save interval from settings
    autoSaveIntervalMs = audioEngine.getAutoSaveIntervalMins() * 60 * 1000;
    audioEngine.onAutoSaveNeeded = [this] { audioEngine.autoSave (&projectData); };

    // After a crash: point to the crash report, then offer the auto-saved session.
    auto offerCrashRecovery = [this]
    {
        if (! audioEngine.hasCrashRecovery())
            return;

        Dialogs::confirm ("Crash Recovery",
            "Aerion DAW didn't shut down cleanly. Restore the auto-saved session?",
            "Restore", "Discard",
            [this] (bool restore)
            {
                if (restore)
                {
                    closeAllPianoRolls();
                    timeline.clearSelectedClip();
                    detachFromObservedEditState();
                    audioEngine.loadProject(audioEngine.getRecoveryFile(), &projectData);
                    attachToCurrentEditState();
                    localAI.projectChanged();
                    currentProjectFile = juce::File();
                    assistant.projectOpened ({});
                    hasUnsavedChanges = true;
                    updateTitleBar();
                    syncToolbarFromEngine();
                    projectData.syncWithEngine(audioEngine.getEdit());
                    syncInspectorToTrack (nullptr);
                    syncMenuBarState();
                    mixer.repaint();
                    timeline.repaint();
                }
            });
    };

    const auto crashReport = CrashReporter::findUnseenReport (CrashReporter::getDefaultReportsFolder());

    if (crashReport != juce::File() || audioEngine.hasCrashRecovery())
    {
        juce::MessageManager::callAsync ([crashReport, offerCrashRecovery]
        {
            if (crashReport == juce::File())
            {
                offerCrashRecovery();
                return;
            }

            CrashReporter::markSeen (crashReport);

            auto reason = CrashReporter::readReason (crashReport);
            Dialogs::confirm ("Aerion DAW Crashed",
                "Aerion DAW crashed last time" + (reason.isNotEmpty() ? " (" + reason + ")" : juce::String())
                    + ".\n\nA crash report with the log of that session was saved in:\n"
                    + crashReport.getFullPathName(),
                "Show Report", "Close",
                [crashReport, offerCrashRecovery] (bool show)
                {
                    if (show)
                        crashReport.getChildFile ("report.txt").revealToUser();

                    offerCrashRecovery();
                });
        });
    }

    addAndMakeVisible (tabInserts);
    addChildComponent (pianoRollEmpty);
    pianoRollEmpty.newClipBtn.onClick = [this] { createMidiClipOnSelectedTrack(); };

    Aerion::Workspace::Host::styleTab (tabInserts);
    tabInserts.setTooltip ("Show or hide the insert bar: the selected track's plugins, working, at the bar's size");
    tabInserts.onClick = [this]
    {
        if (isInsertBarDetached() && pluginOverviewWindow != nullptr)
            pluginOverviewWindow->bringForward();   // detached: bring its window forward
        else
            setInsertBarShown (! isInsertBarShown());
    };

    timeline.onAnalyseClip  = [this] (tracktion::Clip& clip, const juce::String& action) { analyseClip (clip, action); };
    assistant.confirm = [] (const juce::String& title, const juce::String& message, const juce::String& yes, std::function<void (bool)> done)
    {
        Dialogs::confirm (title, message, yes, "Cancel", std::move (done));
    };
    assistant.onProjectChanged = [this] { refreshFromEngine(); };
    if (auto* s = audioEngine.getUserSettings())
        assistant.keepChatsIn (s->getFile().getSiblingFile ("Chats"));
    assistantPanel.onDetachToggled = [this]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe == nullptr)                        return;
            if (safe->assistantWindow != nullptr)       safe->dockAssistant();
            else                                        safe->detachAssistant();
        });
    };
    browser.onAssistantWindowWanted = [this] { showAssistant(); };
    if (auto* settings = audioEngine.getUserSettings())
        ModelManagerWindow::turnedOn = settings->getBoolValue (ModelManagerWindow::turnedOnKey, false);
    offerRefract();
    Aerion::Assistant::setSongListener ([safe = juce::Component::SafePointer<MainComponent> (this)] (const tracktion::EditItemID& clip, auto done)
    {
        if (safe == nullptr)
            return done ({}, "Aerion is closing.");
        safe->breakDownClip (clip, [done] (const Aerion::AI::SongBreakdown& b) { done (b.error.isEmpty() ? b.forAssistant() : juce::var(), b.error); });
    });
    inspector.onAnalyseClip = [this] (tracktion::Clip& clip, const juce::String& action) { analyseClip (clip, action); };
    audioEngine.knownClipTempo = [this] (tracktion::WaveAudioClip& clip)
    {
        auto t = clipAnalysis.cachedTempo (clip);
        return t && t->sure ? t->bpm : 0.0;   // an unsure tempo would stretch the clip wrongly
    };
    inspector.clipAnalysisSummary = [this] (tracktion::WaveAudioClip& clip)
    {
        std::pair<juce::String, juce::String> known;
        if (auto t = clipAnalysis.cachedTempo (clip); t && t->bpm > 0.0)
        {
            const double bpm = t->bpm * (clip.getAutoTempo() ? 1.0 : clip.getSpeedRatio());
            known.first = (std::abs (bpm - std::round (bpm)) < 0.05 ? juce::String (juce::roundToInt (bpm))
                                                                    : juce::String (bpm, 1)) + " BPM";
        }
        if (auto k = clipAnalysis.cachedKey (clip); k && k->isValid())
            known.second = AudioEngineManager::getKeyName ({ k->root, k->minor });
        return known;
    };

    setUpPitchEditing();
    timeline.onOpenMidiClipInWindow = [this] (tracktion::MidiClip& clip) { openPianoRollWindow (clip); };
    // MIDI clip double-click callback for embedded editor
    timeline.onMidiClipDoubleClicked = [this] (tracktion::MidiClip& clip)
    {
        // Already open in its own window: bring that forward.
        if (auto* window = findPianoRollWindow (clip))
        {
            window->bringForward();
            return;
        }

        // Same clip already embedded — just switch to it
        if (embeddedPianoRoll != nullptr && embeddedClip == &clip)
        {
            workspace.layout.reveal (Panel::pianoRoll);
            resized();
            embeddedPianoRoll->grabKeyboardFocus();
            return;
        }

        // New clip — destroy old editor
        closeEmbeddedPianoRoll();

        embeddedClip = &clip;
        embeddedClipWatch = std::make_unique<PianoRollClipWatch> (clip, [this]
        {
            closeEmbeddedPianoRoll();
            workspace.layout.setActive (Panel::mixer);
            resized();
        });
        embeddedPianoRoll = std::make_unique<PianoRollEditor> (clip, audioEngine.getEdit(), projectData, audioEngine);
        embeddedPianoRoll->setFollowPlayback (timeline.isFollowingPlayback());
        embeddedPianoRoll->onOpenClip = [this] (tracktion::MidiClip& other) { if (timeline.onMidiClipDoubleClicked) timeline.onMidiClipDoubleClicked (other); };
        addAndMakeVisible (*embeddedPianoRoll);

        // Set up detach callback.
        // Defer destruction via callAsync: the callback fires from inside the
        // editor's own button-click handler, so we must not destroy the editor
        // synchronously while it is still on the call stack.
        embeddedPianoRoll->setDetachHandler ([this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                // The clip may have been deleted, and the editor with it, since the click.
                if (safe == nullptr || safe->embeddedPianoRoll == nullptr || safe->embeddedClip == nullptr)
                    return;
                auto& clipToShow = *safe->embeddedClip;
                safe->openPianoRollWindow (clipToShow);
                safe->closeEmbeddedPianoRoll();
                safe->workspace.layout.setActive (Panel::mixer);
                safe->resized();
            });
        });

        workspace.layout.reveal (Panel::pianoRoll);
        resized();
        embeddedPianoRoll->grabKeyboardFocus();
    };

    setSize (1400, 860);
    updateTitleBar();

    if (auto* s = audioEngine.getUserSettings())
    {
        graphicsEngine.setChoice (GraphicsEngine::choiceFromInt (s->getIntValue (GraphicsEngine::settingsKey, 0)));
        applyLightweightUi (s->getIntValue (kLightweightUiKey, 0));
        applyDensity (s->getIntValue (kDensityKey, 1));
        if (const auto theme = Theme::findTheme (s->getValue (kThemeKey)))
            applyTheme (*theme, false);
        uiSizeChoice = s->getIntValue (UiScale::settingsKey, 0);
        setFollowPlayback (s->getBoolValue (kFollowPlaybackKey, true));
    }

    // What the user shows, and how Aerion behaves.
    loadCustomisation();
    toolbar.actions = &actions;
    toolbar.onArrangementChanged = [this] { buttonsChanged(); };
    toolbar.onCustomise = [this] { showCustomise (0); };
    toolbar.resized();
    transport.resized();
    applyNewProjectChoices();
    markProjectClean();

    // The panels as they were left; else the workspace last chosen.
    loadWorkspaceLayouts();
    std::optional<Aerion::Workspace::Layout> last;
    if (auto* s = audioEngine.getUserSettings())
        last = Aerion::Workspace::Layout::fromTree (juce::ValueTree::fromXml (s->getValue ("workspaceCurrent")));
    if (last)
        applyWorkspaceLayout ({ activeLayoutName, *last });
    else if (activeLayoutName.isNotEmpty())
        applyWorkspaceLayoutByName (activeLayoutName);
    // As a bar of its own it starts hidden; docked elsewhere it is where it was left.
    setInsertBarShown (! workspace.layout.isStacked (Panel::inserts) && isInsertBarShown());

    // Playhead, meters and readouts run on the display clock (onDisplayFrame);
    // this timer only handles slow chores such as the auto-save countdown.
    startTimerHz (5);

    updater.checkAfterStartup();
    BrowserFolders::inBackground ([folder = audioEngine.getUnsavedMediaFolder()] { AudioEngineManager::tidyUnsavedMedia (folder); return true; }, [] (bool&) {});

    juce::Logger::writeToLog ("Startup: MainComponent ctor completed in "
                              + juce::String (juce::Time::getMillisecondCounterHiRes() - ctorStartMs, 1)
                              + " ms");
}

MainComponent::~MainComponent()
{
   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif
    rememberWorkspace();
    stopTimer();
    audioEngine.onMidiLearnChanged = nullptr;
    audioEngine.onAutoSaveNeeded = nullptr;
    midiMappingsWindow = nullptr;
    controlSurfacesWindow = nullptr;
    syncWindow = nullptr;
    modelManagerWindow = nullptr;
    convertToMidiDialog = nullptr;
    songBreakdownWindow = nullptr;
    Aerion::Assistant::setSongListener (nullptr);
    loudnessWindow = nullptr;
    pluginOverviewWindow = nullptr;
    closeAllPianoRolls();
    mixerWindow = nullptr;
    inspectorWindow = nullptr;
    browserWindow = nullptr;
    assistantWindow = nullptr;
    detachFromObservedEditState();
    projectData.getProjectTree().removeListener (this);
    audioEngine.removeListener (this);
    keyboardPlaying.show = nullptr;
    keyboardPlaying.setOn (false);
    removeKeyListener (this);
    Aerion::GlobalKeys::remove();
    audioEngine.onPluginWindowKey = nullptr;
}

bool MainComponent::keyPressed (const juce::KeyPress& key, juce::Component* origin)
{
    if (embeddedPianoRoll != nullptr && embeddedPianoRoll->isVisible())
    {
        const bool keyCameFromPianoRoll =
            origin == embeddedPianoRoll.get()
            || (origin != nullptr && embeddedPianoRoll->isParentOf (origin))
            || embeddedPianoRoll->hasKeyboardFocus (true);

        if (keyCameFromPianoRoll && embeddedPianoRoll->keyPressed (key))
            return true;
    }

    if (embeddedPitch != nullptr && embeddedPitch->isVisible() && embeddedPitch->hasKeyboardFocus (true) && embeddedPitch->keyPressed (key))
        return true;

    return actions.performKey (audioEngine.getKeymap(), key, Aerion::ActionRegistry::Scope::main);
}

void MainComponent::doCreateNewProject()
{
    closeAllPianoRolls();
    timeline.clearSelectedClip();
    detachFromObservedEditState();
    audioEngine.createNewProject();
    attachToCurrentEditState();
    localAI.projectChanged();
    currentProjectFile = juce::File();
    assistant.projectOpened ({});
    applyNewProjectChoices();
    markProjectClean();
    syncInspectorToTrack (nullptr);
    updateTitleBar();
    syncToolbarFromEngine();
    mixer.repaint();
    timeline.repaint();
    syncMenuBarState();
}

void MainComponent::createNewProject()
{
    if (! projectHasUnsavedChanges())
    {
        doCreateNewProject();
        return;
    }

    Dialogs::askToSaveChanges ("New Project", "Save changes to the current project?",
        [this] (Dialogs::SaveChoice choice) {
            if (choice == Dialogs::SaveChoice::cancel) return;
            if (choice == Dialogs::SaveChoice::discard) { doCreateNewProject(); return; }

            if (currentProjectFile.existsAsFile())
            {
                audioEngine.saveProject (currentProjectFile, &projectData);
                markProjectClean();
                updateTitleBar();
                doCreateNewProject();
            }
            else
            {
                pendingNewProjectAfterSave = true;
                saveProjectAs();
            }
        });
}

void MainComponent::openTemplate (const juce::File& templateFile)
{
    if (! templateFile.existsAsFile())
        return;

    closeAllPianoRolls();
    timeline.clearSelectedClip();
    detachFromObservedEditState();
    audioEngine.loadProject (templateFile, &projectData);
    attachToCurrentEditState();
    localAI.projectChanged();
    currentProjectFile = juce::File();   // untitled, so Save asks where to put it
    audioEngine.setProjectId (juce::Uuid().toString());   // a project of its own, not the template
    assistant.projectOpened ({});
    markProjectClean();
    updateTitleBar();
    syncToolbarFromEngine();
    projectData.syncWithEngine (audioEngine.getEdit());
    syncInspectorToTrack (nullptr);
    syncMenuBarState();
    mixer.repaint();
    timeline.repaint();
}

void MainComponent::showMidiMappings()
{
    if (midiMappingsWindow == nullptr)
        midiMappingsWindow = std::make_unique<MidiMappingsWindow> (audioEngine, [this]
        {
            // Deferred: the window is still inside its own close-button callback.
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->midiMappingsWindow = nullptr;
            });
        });

    midiMappingsWindow->toFront (true);
}

void MainComponent::showControlSurfaces()
{
    if (controlSurfacesWindow == nullptr)
        controlSurfacesWindow = std::make_unique<ControlSurfacesWindow> (audioEngine, [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->controlSurfacesWindow = nullptr;
            });
        });

    controlSurfacesWindow->refresh();
    controlSurfacesWindow->toFront (true);
}

void MainComponent::showSyncWindow()
{
    if (syncWindow == nullptr)
        syncWindow = std::make_unique<SyncWindow> (audioEngine, [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->syncWindow = nullptr;
            });
        });

    syncWindow->refresh();
    syncWindow->toFront (true);
}

void MainComponent::convertClipToMidi (tracktion::EditItemID clipID)
{
    auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), clipID));
    if (wave == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Convert to MIDI",
                                                "Convert to MIDI works on audio clips.");
        return;
    }

    const auto problem = ModelManagerWindow::runtimeProblem();
    if (problem.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Convert to MIDI", problem);
        return;
    }

    // The model may need downloading first; the clip may be gone by then.
    localModels.require ("basic-pitch", [safe = juce::Component::SafePointer<MainComponent> (this), clipID] (bool ready)
    {
        if (safe == nullptr || ! ready)
            return;
        auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), clipID));
        const auto* model = safe->localModels.find ("basic-pitch");
        if (w == nullptr || model == nullptr)
            return;

        safe->analysisCache.setProjectFolder (safe->currentProjectFile.existsAsFile()
                                                  ? safe->currentProjectFile.getParentDirectory() : juce::File());
        const auto why = safe->clipToMidi.start (*w, safe->localModels.fileFor ("basic-pitch"), model->version,
            [safe] (const Aerion::AI::MidiConversion& conversion)
            {
                if (safe != nullptr)
                    safe->showConvertToMidi (conversion);
            });
        if (why.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Convert to MIDI", why);
        safe->updateJobChip();
    });
}

void MainComponent::separateClipStems (tracktion::EditItemID clipID)
{
    auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), clipID));
    if (wave == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separate Stems",
                                                "Separate Stems works on audio clips.");
        return;
    }

    const auto problem = ModelManagerWindow::runtimeProblem();
    if (problem.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separate Stems", problem);
        return;
    }

    auto run = [safe = juce::Component::SafePointer<MainComponent> (this), clipID]
    {
        if (safe == nullptr)
            return;
        // The model may need downloading first; the clip may be gone by then.
        safe->localModels.require ("htdemucs", [safe, clipID] (bool ready)
        {
            if (safe == nullptr || ! ready)
                return;
            auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), clipID));
            const auto* model = safe->localModels.find ("htdemucs");
            if (w == nullptr || model == nullptr)
                return;

            safe->analysisCache.setProjectFolder (safe->currentProjectFile.existsAsFile()
                                                      ? safe->currentProjectFile.getParentDirectory() : juce::File());
            const auto why = safe->clipStems.start (*w, safe->localModels.fileFor ("htdemucs"), model->version,
                [safe] (const Aerion::AI::StemResult& result)
                {
                    if (safe != nullptr)
                        safe->insertSeparatedStems (result);
                });
            if (why.isNotEmpty())
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separate Stems", why);
            safe->updateJobChip();
        });
    };

    confirmStemMemory ("Separate Stems", run);
}

void MainComponent::confirmStemMemory (const juce::String& title, std::function<void()> then, std::function<void()> refused)
{
    // HTDemucs peaks at about 2.7 GB; warn on machines that may start swapping.
    const int memoryMB = juce::SystemStats::getMemorySizeInMegabytes();
    if (memoryMB > 0 && memoryMB < Aerion::AI::ClipStems::minMemoryMB)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, title,
            "Stem Separation needs about 3 GB of free memory, and this computer has "
                + juce::String (juce::roundToInt (memoryMB / 1024.0)) + " GB in all. "
                "It may slow the computer down while it runs. Separate anyway?",
            "Separate", "Cancel", nullptr,
            juce::ModalCallbackFunction::create ([then, refused] (int choice)
            {
                if (choice == 1)             then();
                else if (refused != nullptr) refused();
            }));
        return;
    }
    then();
}

void MainComponent::breakDownClip (tracktion::EditItemID clipID, std::function<void (const Aerion::AI::SongBreakdown&)> done)
{
    auto fail = [done] (const juce::String& why)
    {
        Aerion::AI::SongBreakdown b;
        b.error = why;
        done (b);
    };
    if (dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), clipID)) == nullptr)
        return fail ("Break Down Song works on audio clips.");
    if (const auto problem = ModelManagerWindow::runtimeProblem(); problem.isNotEmpty())
        return fail (problem);

    const auto run = [safe = juce::Component::SafePointer<MainComponent> (this), clipID, done, fail]
    {
        if (safe == nullptr)
            return;
        // Both models come with Aerion; if one is missing, require() says so.
        safe->localModels.require ("htdemucs", [safe, clipID, done, fail] (bool haveStems)
        {
            if (safe == nullptr || ! haveStems)
                return fail ("cancelled");
            safe->localModels.require ("efficientat", [safe, clipID, done, fail] (bool haveInstruments)
            {
                if (safe == nullptr || ! haveInstruments)
                    return fail ("cancelled");
                auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), clipID));
                if (wave == nullptr)
                    return fail ("The clip is gone.");
                safe->analysisCache.setProjectFolder (safe->currentProjectFile.existsAsFile()
                                                          ? safe->currentProjectFile.getParentDirectory() : juce::File());
                const auto why = safe->songListener.start (*wave, { safe->localModels.fileFor ("htdemucs"), safe->localModels.find ("htdemucs")->version,
                                                                    safe->localModels.fileFor ("efficientat") }, done);
                if (why.isNotEmpty())
                    return fail (why);
                safe->updateJobChip();
            });
        });
    };
    confirmStemMemory ("Break Down Song", run, [fail] { fail ("cancelled"); });
}

void MainComponent::showSongBreakdown (const Aerion::AI::SongBreakdown& result)
{
    if (result.error == "cancelled")
        return;
    if (result.error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Break Down Song", result.error);
        return;
    }
    const auto safe = juce::Component::SafePointer<MainComponent> (this);
    std::function<void()> ask;
    if (menuBar.assistantOffered)
        ask = [safe] { if (safe != nullptr) safe->showAssistant(); };
    songBreakdownWindow = std::make_unique<SongBreakdownWindow> (result, std::move (ask), [safe]
    {
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->songBreakdownWindow = nullptr; });
    });
}

void MainComponent::insertSeparatedStems (const Aerion::AI::StemResult& result)
{
    if (result.error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separate Stems", result.error);
        return;
    }

    auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), result.clipID));
    if (wave == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Separate Stems",
            "The stems of " + result.clipName + " are ready, but the clip is gone, so they were not added. "
            "Separating it again uses them at once.");
        return;
    }

    if (audioEngine.insertStemsForClip (*wave, result.names, result.files) == nullptr)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Separate Stems",
                                                "Aerion could not add the stem tracks.");
}

void MainComponent::showConvertToMidi (const Aerion::AI::MidiConversion& conversion)
{
    if (conversion.error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                "Convert to MIDI: " + conversion.clipName, conversion.error);
        return;
    }

    const auto trackID = conversion.trackID;
    const auto range = tracktion::TimeRange (tracktion::TimePosition::fromSeconds (conversion.timing.clipStart),
                                             tracktion::TimeDuration::fromSeconds (conversion.timing.clipLength));
    const auto name = conversion.clipName + " (MIDI)";

    auto onCreate = [this, trackID, range, name] (const ConvertToMidiDialog::Notes& notes,
                                                  const Aerion::AI::BasicPitch::Settings& settings)
    {
        midiConversionSettings = settings;
        auto* source = tracktion::findTrackForID (audioEngine.getEdit(), trackID);
        if (source == nullptr)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Convert to MIDI",
                                                    "The clip's track was deleted, so there is nowhere to put the MIDI track.");
            return;
        }
        audioEngine.createMidiTrackFromNotes (*source, range, name, notes);
    };

    auto onClosed = [this]
    {
        // The dialog asks to close from its own handlers or its close button; delete it afterwards.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr)
                safe->convertToMidiDialog = nullptr;
        });
    };

    convertToMidiDialog = std::make_unique<ConvertToMidiDialog> (conversion, midiConversionSettings,
                                                                 std::move (onCreate), std::move (onClosed));
}

void MainComponent::updateJobChip()
{
    auto job = localAI.getRunningJob();
    if (job == nullptr || job->getProgress().shouldCancel())   // a cancelled job may take a moment to stop
    {
        if (jobChipText.isNotEmpty() && toolbar.getHint() == jobChipText)
            toolbar.setHint ({}, {}, nullptr);   // leave anything else shown there alone
        jobChipText.clear();
        return;
    }

    const double f = job->getProgress().getFraction();
    const auto text = job->getName().toUpperCase()
                    + (f >= 0.0 ? " " + juce::String (juce::roundToInt (f * 100.0)) + " %" : juce::String ("..."));
    if (text == jobChipText && toolbar.getHint() == text)
        return;

    jobChipText = text;
    toolbar.setHint (text, job->getName() + " is running on this computer. Click to cancel it.",
                     [job] { job->cancel(); });
}

void MainComponent::analyseSelectedClip (const juce::String& action)
{
    const auto clips = timeline.getSelectedClips();
    if (! clips.isEmpty() && clips.getFirst() != nullptr)
        analyseClip (*clips.getFirst(), action);
}

void MainComponent::analyseClip (tracktion::Clip& clip, const juce::String& action)
{
    using namespace Aerion::AI;
    if (action == "clip.convertToMidi")
    {
        convertClipToMidi (clip.itemID);
        return;
    }
    if (action == "clip.separateStems")
    {
        separateClipStems (clip.itemID);
        return;
    }
    if (action == "clip.breakDown")
    {
        breakDownClip (clip.itemID, [safe = juce::Component::SafePointer<MainComponent> (this)] (const SongBreakdown& result)
        {
            if (safe != nullptr)
                safe->showSongBreakdown (result);
        });
        return;
    }

    const auto kind  = action == "clip.detectTempo"  ? ClipAnalysisKind::tempo
                     : action == "clip.detectChords" ? ClipAnalysisKind::chords : ClipAnalysisKind::key;
    const auto title = juce::String (kind == ClipAnalysisKind::tempo  ? "Detect Tempo"
                                   : kind == ClipAnalysisKind::chords ? "Detect Chords" : "Detect Key");

    if (kind == ClipAnalysisKind::chords)
        if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (&clip); wave != nullptr && wave->isLooping())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title,
                "Detect Chords does not work on looped clips yet. Turn the clip's loop off first.");
            return;
        }

    analysisCache.setProjectFolder (currentProjectFile.existsAsFile() ? currentProjectFile.getParentDirectory()
                                                                      : juce::File());
    const bool started = clipAnalysis.start (clip, kind,
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const ClipAnalysisResult& result)
        {
            if (safe != nullptr)
                safe->showAnalysisResult (result);
        });

    if (! started)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title,
            dynamic_cast<tracktion::MidiClip*> (&clip) != nullptr
                ? juce::String ("A MIDI clip has no tempo to detect. Detect Key works on its notes.")
                : juce::String ("This clip's audio file is missing, so there is nothing to analyse."));
}

void MainComponent::showAnalysisResult (const Aerion::AI::ClipAnalysisResult& result)
{
    using namespace Aerion::AI;
    if (result.kind == ClipAnalysisKind::chords)
    {
        if (result.error.isNotEmpty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon,
                                                    "Detect Chords: " + result.clipName, result.error);
            return;
        }
        auto* clip = tracktion::findClipForID (audioEngine.getEdit(), result.clipID);
        if (clip == nullptr)
            return;   // deleted while the job ran
        std::vector<AudioEngineManager::ChordMarker> markers;
        for (const auto& c : result.placedChords)
            markers.push_back ({ c.start, c.end, c.name });
        const int written = audioEngine.writeChordMarkers (clip->getEditTimeRange(), markers);
        if (written > 0 && ! timeline.isChordLaneShown())
            timeline.setChordLaneMode ("auto");   // hidden by hand: show what was found
        timeline.syncChordLane();
        timeline.repaint();

        // Zoomed out, the names may not fit their blocks: say what happened.
        const auto text = juce::String (written) + (written == 1 ? " CHORD ADDED" : " CHORDS ADDED");
        toolbar.setHint (text, "The chords are in the CHORDS lane under the ruler. Zoom in to read every name. "
                               "Double-click a chord to rename it. Click to hide this.",
                         [] {});
        juce::Timer::callAfterDelay (8000, [safe = juce::Component::SafePointer<MainComponent> (this), text]
        {
            if (safe != nullptr && safe->toolbar.getHint() == text)
                safe->toolbar.setHint ({}, {}, nullptr);
        });
        return;
    }
    const bool isTempo = result.kind == ClipAnalysisKind::tempo;
    const auto title = juce::String (isTempo ? "Detect Tempo" : "Detect Key") + ": " + result.clipName;

    inspector.repaint();   // its CLIP section shows what is now known
    if (result.error.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, title, result.error);
        return;
    }

    // Each button applies one choice; 0 (Close, Escape) changes nothing.
    std::vector<std::function<void()>> actions;
    juce::String message;
    auto* window = new juce::AlertWindow (title, {}, juce::MessageBoxIconType::NoIcon);
    auto addChoice = [&] (const juce::String& label, std::function<void()> apply)
    {
        actions.push_back (std::move (apply));
        window->addButton (label, (int) actions.size());
    };

    if (isTempo)
    {
        const double bpm = result.playedBpm();
        auto text = [] (double v) { return std::abs (v - std::round (v)) < 0.05 ? juce::String (juce::roundToInt (v))
                                                                                  : juce::String (v, 1); };
        message << "Tempo: " << text (bpm) << " BPM";
        if (std::abs (result.playedSpeed - 1.0) > 1.0e-6)
            message << " (the file is " << text (result.tempo.bpm) << " BPM, played at "
                    << juce::String (result.playedSpeed, 2) << "x)";
        message << "\n\nThe project is at " << text (audioEngine.getTempoBpm (0)) << " BPM.";
        if (! result.tempo.sure)
            message << "\nThis tempo is outside the range detection is reliable for. Check it by ear.";
        else
            message << "\nDetection can land on half or double the real tempo.";

        for (double choice : { bpm, bpm / 2.0, bpm * 2.0 })
            if (choice >= 20.0 && choice <= 999.0)
                addChoice ("Set " + text (choice) + " BPM", [this, choice] { audioEngine.applyDetectedTempo (choice); });

        // Or the other way round: the clip follows the project tempo, now and when it changes.
        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), result.clipID));
        if (wave != nullptr && result.tempo.sure && ! wave->getAutoTempo())
            addChoice ("Follow Project Tempo", [this, id = result.clipID, fileBpm = result.tempo.bpm]
            {
                if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id)))
                {
                    audioEngine.matchClipToProjectTempo (*w, fileBpm);
                    timeline.repaint();
                    inspector.repaint();
                }
            });
    }
    else
    {
        const auto& k = result.key;
        message << "Key: " << Analysis::keyName (k.root, k.minor);
        if (k.isRelativeAmbiguous())
            message << "\nIt could also be " << Analysis::keyName (k.altRoot, k.altMinor)
                    << ": the two keys share their notes, so listen for the home note.";
        message << "\n\nThe project key is "
                << Analysis::keyName (audioEngine.getProjectKey().root, audioEngine.getProjectKey().minor) << ".";

        auto setKey = [this] (int root, bool minor) { audioEngine.setProjectKey ({ root, minor }); transport.repaint(); };
        addChoice ("Set " + Analysis::keyName (k.root, k.minor), [setKey, k] { setKey (k.root, k.minor); });
        if (k.isRelativeAmbiguous())
            addChoice ("Set " + Analysis::keyName (k.altRoot, k.altMinor), [setKey, k] { setKey (k.altRoot, k.altMinor); });
        addChoice ("Only for This Clip", [this, k, id = result.clipID]
        {
            if (auto* c = tracktion::findClipForID (audioEngine.getEdit(), id))
                audioEngine.setKeyForRange (c->getPosition().getStart().inSeconds(), c->getPosition().getEnd().inSeconds(), { k.root, k.minor });
            timeline.repaint();
            transport.repaint();
        });
    }

    if (result.fromCache)
        message << "\n(From this file's earlier analysis.)";
    window->setMessage (message);
    window->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    window->enterModalState (true, juce::ModalCallbackFunction::create ([actions] (int chosen)
    {
        if (chosen > 0 && chosen <= (int) actions.size())
            actions[(size_t) chosen - 1]();
    }), true);
}

bool MainComponent::isLoopTempoSuggestionOn()
{
    auto* s = audioEngine.getUserSettings();
    return s == nullptr || s->getBoolValue ("suggestLoopTempo", true);
}

void MainComponent::suggestLoopTempo (tracktion::WaveAudioClip* clip)
{
    using namespace Aerion::AI;
    constexpr double maxLoopSeconds = 30.0;
    if (clip == nullptr || clip->getAutoTempo() || ! isLoopTempoSuggestionOn()
        || clip->getSourceLength().inSeconds() > maxLoopSeconds)
        return;

    analysisCache.setProjectFolder (currentProjectFile.existsAsFile() ? currentProjectFile.getParentDirectory()
                                                                      : juce::File());
    clipAnalysis.start (*clip, ClipAnalysisKind::tempo,
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const ClipAnalysisResult& r)
        {
            if (safe == nullptr || r.error.isNotEmpty() || ! r.tempo.sure)
                return;

            auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), r.clipID));
            if (wave == nullptr || wave->getAutoTempo())
                return;

            // In time already: the same tempo, or half or double of it.
            const double loopBpm = r.tempo.bpm, projectBpm = safe->audioEngine.getTempoBpm (0);
            for (double ratio : { 1.0, 0.5, 2.0 })
                if (projectBpm > 0.0 && std::abs (loopBpm * ratio / projectBpm - 1.0) <= 0.01)
                    return;

            auto bpmText = [] (double v) { return std::abs (v - std::round (v)) < 0.05 ? juce::String (juce::roundToInt (v))
                                                                                       : juce::String (v, 1); };
            const int token = ++safe->loopHintToken;
            safe->toolbar.setHint ("LOOP " + bpmText (loopBpm) + " BPM: FOLLOW TEMPO",
                "\"" + r.clipName + "\" is " + bpmText (loopBpm) + " BPM and the project is " + bpmText (projectBpm)
                    + " BPM. Click to make the clip follow the project tempo (undoable).",
                [safe, id = r.clipID, loopBpm]
                {
                    if (safe == nullptr)
                        return;
                    if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), id)))
                    {
                        safe->audioEngine.matchClipToProjectTempo (*w, loopBpm);
                        safe->timeline.repaint();
                        safe->inspector.repaint();
                    }
                });

            // A suggestion, not a task: it goes away by itself.
            juce::Timer::callAfterDelay (20000, [safe, token]
            {
                if (safe != nullptr && safe->loopHintToken == token)
                    safe->toolbar.setHint ({}, {}, nullptr);
            });
        });
}

void MainComponent::offerRefract()
{
    const bool on = ModelManagerWindow::runtimeProblem().isEmpty();
    timeline.localAIInstalled = on;
    if (menuBar.assistantOffered == on)
        return;

    menuBar.assistantOffered = on;
    if (on)
    {
        browser.setAssistant (&assistantPanel);
    }
    else
    {
        assistant.stop();
        dockAssistant();
        browser.removeAssistant();
    }
}

void MainComponent::showModelManager()
{
    if (modelManagerWindow == nullptr)
        modelManagerWindow = std::make_unique<ModelManagerWindow> (localModels, [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->modelManagerWindow = nullptr;
            });
        },
        [this] (bool on)
        {
            if (auto* settings = audioEngine.getUserSettings())
            {
                settings->setValue (ModelManagerWindow::turnedOnKey, on);
                settings->saveIfNeeded();
            }
            offerRefract();
        });

    modelManagerWindow->toFront (true);
}

void MainComponent::setInsertBarShown (bool shown)
{
    if (shown) workspace.layout.reveal (Panel::inserts);
    else       workspace.layout.setHidden (Panel::inserts, true);

    mixer.setRackShown (shown);   // kept in step; calls back here, a no-op
    resized();
}

namespace
{
    const juce::Identifier insertBarHeightID ("aerionInsertBarHeight");   // on the Edit's state
}

void MainComponent::saveInsertBarHeight()
{
    if (! workspace.layout.isStacked (Panel::inserts)) return;   // its size is the size of what it shares
    // Each project keeps its own height. A layout change, not an edit of the
    // song: it must not mark the project unsaved.
    auto& edit = audioEngine.getEdit();
    const bool hadChanges = edit.hasChangedSinceSaved();
    edit.state.setProperty (insertBarHeightID, juce::jmax ((int) InsertRack::kCompactH, workspace.layout.getSize (Panel::inserts)), nullptr);
    if (! hadChanges)
        edit.resetChangedStatus();
}

void MainComponent::loadInsertBarHeight()
{
    if (workspace.layout.isStacked (Panel::inserts))
        workspace.layout.setSize (Panel::inserts, juce::jmax ((int) InsertRack::kCompactH,
                              (int) audioEngine.getEdit().state.getProperty (insertBarHeightID, InsertRack::kCompactH)));
    resized();
}

void MainComponent::showPluginOverview()
{
    if (pluginOverviewWindow == nullptr)
    {
        insertBarShownBeforeDetach = isInsertBarShown();
        workspace.layout.setFloating (Panel::inserts, true);

        // The docked bar hides first, so each plugin's window moves to the new one.
        resized();

        pluginOverviewWindow = std::make_unique<PluginOverviewWindow> (audioEngine);
        // Closed: back to how the bar was before it was detached.
        pluginOverviewWindow->onClose = [this] { dockInsertBar (insertBarShownBeforeDetach); };
        pluginOverviewWindow->onUnhandledKey = [this] (const juce::KeyPress& key) { return keyPressedInPanelWindow (key); };
        pluginOverviewWindow->getRack().onDock = [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->dockInsertBar (true);
            });
        };
    }

    pluginOverviewWindow->getRack().setTrack (inspector.selectedTrack);
    pluginOverviewWindow->bringForward();
}

void MainComponent::dockInsertBar (bool show)
{
    pluginOverviewWindow = nullptr;
    workspace.layout.setFloating (Panel::inserts, false);
    setInsertBarShown (show);
}

//==============================================================================
// The Piano Roll tab

MainComponent::PianoRollEmptyState::PianoRollEmptyState()
{
    addAndMakeVisible (newClipBtn);
    newClipBtn.setColour (juce::TextButton::buttonColourId, Theme::active.withAlpha (0.25f));
    newClipBtn.setColour (juce::TextButton::textColourOffId, Theme::active);
    newClipBtn.setTooltip ("Make a one-bar MIDI clip at the playhead on the selected track and open it");
}

void MainComponent::PianoRollEmptyState::update (tracktion::Track* selected)
{
    auto* audio = dynamic_cast<tracktion::AudioTrack*> (selected);
    midiTrackSelected = audio != nullptr && (bool) audio->state.getProperty (IDs::isMidiTrack, false);
    newClipBtn.setVisible (midiTrackSelected);
    repaint();
}

void MainComponent::PianoRollEmptyState::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bgBase);
    auto text = getLocalBounds().withSizeKeepingCentre (getWidth(), 20).translated (0, midiTrackSelected ? -22 : 0);
    g.setColour (Theme::textMuted);
    g.setFont (Theme::uiSize (12.0f));
    g.drawText (midiTrackSelected ? "This MIDI track has no clip yet."
                                  : "Select a MIDI track, or double-click a MIDI clip, to edit it here.",
                text, juce::Justification::centred, false);
}

void MainComponent::PianoRollEmptyState::resized()
{
    newClipBtn.setBounds (getLocalBounds().withSizeKeepingCentre (130, 26).translated (0, 12));
}

tracktion::MidiClip* MainComponent::findMidiClipFor (tracktion::Track* track)
{
    auto* audio = dynamic_cast<tracktion::AudioTrack*> (track);
    if (audio == nullptr)
        return nullptr;

    const auto playhead = audioEngine.getEditIfAny() != nullptr
                            ? audioEngine.getEditIfAny()->getTransport().getPosition()
                            : tracktion::TimePosition();
    tracktion::MidiClip* first = nullptr;
    for (auto* clip : audio->getClips())
        if (auto* midi = dynamic_cast<tracktion::MidiClip*> (clip))
        {
            if (midi->getEditTimeRange().containsInclusive (playhead))
                return midi;
            if (first == nullptr || midi->getPosition().getStart() < first->getPosition().getStart())
                first = midi;
        }
    return first;
}

void MainComponent::showPianoRollTab (bool toggleIfShown)
{
    if (embeddedPianoRoll != nullptr || embeddedPitch != nullptr)
    {
        if (toggleIfShown) workspace.layout.clickTab (Panel::pianoRoll);
        else               workspace.layout.reveal (Panel::pianoRoll);
        resized();
        if (isPanelShown (Panel::pianoRoll))
            workspace.getComponent (Panel::pianoRoll)->grabKeyboardFocus();
        return;
    }

    if (auto* clip = findMidiClipFor (inspector.selectedTrack); clip != nullptr && timeline.onMidiClipDoubleClicked)
    {
        timeline.onMidiClipDoubleClicked (*clip);
        return;
    }

    // Nothing to open: the empty state, which can make a clip.
    if (toggleIfShown) workspace.layout.clickTab (Panel::pianoRoll);
    else               workspace.layout.reveal (Panel::pianoRoll);
    pianoRollEmpty.update (inspector.selectedTrack);
    resized();
}

void MainComponent::createMidiClipOnSelectedTrack()
{
    auto* audio = dynamic_cast<tracktion::AudioTrack*> (inspector.selectedTrack);
    auto* edit = audioEngine.getEditIfAny();
    if (audio == nullptr || edit == nullptr)
        return;

    // One bar, from the start of the bar the playhead is in.
    auto& tempo = edit->tempoSequence;
    auto bars = tempo.toBarsAndBeats (edit->getTransport().getPosition());
    const auto start = tempo.toTime (tracktion::tempo::BarsAndBeats { bars.bars, {} });
    const auto end   = tempo.toTime (tracktion::tempo::BarsAndBeats { bars.bars + 1, {} });

    if (auto clip = audio->insertMIDIClip ({ start, end }, nullptr))
    {
        timeline.repaint();
        if (timeline.onMidiClipDoubleClicked)
            timeline.onMidiClipDoubleClicked (*clip);
    }
}

void MainComponent::showLoudnessMeter()
{
    if (loudnessWindow == nullptr)
        loudnessWindow = std::make_unique<LoudnessWindow> (audioEngine, [this]
        {
            juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (safe != nullptr)
                    safe->loudnessWindow = nullptr;
            });
        });

    loudnessWindow->toFront (true);
}

void MainComponent::saveProjectAsTemplate()
{
    askTemplateName ("Save as Template", "Name the template. It will appear under File > New from Template.",
                     currentProjectFile.existsAsFile() ? currentProjectFile.getFileNameWithoutExtension()
                                                       : juce::String ("My Template"),
                     "Include clips (otherwise tracks, plugins and routing only)",
                     [this] (const juce::String& name)
                     {
                         return audioEngine.getTemplatesFolder()
                                    .getChildFile (juce::File::createLegalFileName (name.trim()) + ".aerion");
                     },
                     [this] (const juce::String& name, bool withClips)
                     {
                         return audioEngine.saveProjectAsTemplate (name, &projectData, withClips) != juce::File();
                     });
}

void MainComponent::saveTrackAsTemplate (tracktion::Track* track)
{
    if (track == nullptr || track->isMasterTrack())
        return;

    const auto trackID = track->itemID;

    askTemplateName ("Save Track as Template",
                     "Name the track template. It will appear under Track > Insert from Template.",
                     track->getName(),
                     "Include clips (otherwise the track, its plugins and sends only)",
                     [this] (const juce::String& name)
                     {
                         return audioEngine.getTrackTemplatesFolder()
                                    .getChildFile (juce::File::createLegalFileName (name.trim())
                                                   + AudioEngineManager::kTrackTemplateExtension);
                     },
                     [this, trackID] (const juce::String& name, bool withClips)
                     {
                         // Look the track up again: it may have been deleted while the dialog was open.
                         auto* t = tracktion::findTrackForID (audioEngine.getEdit(), trackID);
                         return audioEngine.saveTrackAsTemplate (t, name, withClips) != juce::File();
                     });
}

void MainComponent::insertTrackTemplate (const juce::File& file)
{
    auto selected = timeline.getSelectedTracks();
    if (audioEngine.insertTrackTemplate (file, selected.isEmpty() ? nullptr : selected.getLast()) == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Insert from Template",
                                                "\"" + file.getFileNameWithoutExtension() + "\" could not be inserted.");
        return;
    }

    projectData.syncWithEngine (audioEngine.getEdit());
    timeline.repaint();
    mixer.repaint();
}

void MainComponent::askTemplateName (const juce::String& title, const juce::String& message,
                                     const juce::String& defaultName, const juce::String& includeClipsText,
                                     std::function<juce::File (const juce::String&)> fileForName,
                                     std::function<bool (const juce::String&, bool)> save)
{
    auto* alert = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon);
    alert->addTextEditor ("name", defaultName);
    auto* includeClips = new juce::ToggleButton (includeClipsText);
    includeClips->setSize (360, 24);
    alert->addCustomComponent (includeClips);
    alert->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

    alert->enterModalState (true, juce::ModalCallbackFunction::create (
        [safe = juce::Component::SafePointer<MainComponent> (this), alert, includeClips, title, fileForName, save] (int result)
        {
            std::unique_ptr<juce::AlertWindow> ownedAlert (alert);
            std::unique_ptr<juce::ToggleButton> ownedToggle (includeClips);
            if (safe == nullptr || result != 1)
                return;

            const auto name = alert->getTextEditorContents ("name");
            const auto existing = fileForName (name);
            const bool withClips = includeClips->getToggleState();

            auto doSave = [safe, name, withClips, title, save]
            {
                if (safe == nullptr) return;
                if (! save (name, withClips))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title,
                                                            "The template could not be saved. Try another name.");
            };

            if (! existing.existsAsFile()) { doSave(); return; }

            Dialogs::confirm (title, "A template called \"" + existing.getFileNameWithoutExtension()
                                         + "\" already exists. Replace it?",
                              "Replace", "Cancel", [doSave] (bool replace) { if (replace) doSave(); });
        }), false);
}

void MainComponent::updateTitleBar()
{
    juce::String name = currentProjectFile.existsAsFile()
                        ? currentProjectFile.getFileNameWithoutExtension()
                        : "My Song";
    titleShowsUnsavedChanges = projectHasUnsavedChanges();
    if (titleShowsUnsavedChanges)
        name = "*" + name + "*";
    menuBar.projectTitle = name;
    menuBar.repaint();

    if (auto* dw = findParentComponentOfClass<juce::DocumentWindow>())
        dw->setName (Theme::windowTitle (name));
}

void MainComponent::detachFromObservedEditState()
{
    if (observedEditState.isValid())
    {
        observedEditState.removeListener (this);
        observedEditState = {};
    }
}

void MainComponent::attachToCurrentEditState()
{
    detachFromObservedEditState();
    audioEngine.assignMissingTrackColours();   // projects from before tracks had colours
    observedEditState = audioEngine.getEdit().state;
    observedEditState.addListener (this);
    loadInsertBarHeight();
}

void MainComponent::syncInspectorToTrack (tracktion::Track* track)
{
    if (track != nullptr)
    {
        inspector.trackIndex     = -1;
        inspector.trackName      = track->getName();
        inspector.armed          = audioEngine.isTrackArmed (track);
        inspector.muted          = track->isMuted (false);
        inspector.solo           = track->isSolo  (false);
        inspector.selectedTrack  = track;
    }
    else
    {
        inspector.trackIndex     = -1;
        inspector.trackName      = "(no selection)";
        inspector.armed = inspector.muted = inspector.solo = false;
        inspector.selectedTrack  = nullptr;
    }

    // The insert bar and the Plugin Overview window follow the selected track.
    insertBar.setTrack (track);
    mixer.setSelectedTrack (track);
    if (pluginOverviewWindow != nullptr)
        pluginOverviewWindow->getRack().setTrack (track);
    transport.repaint();

    // The Piano Roll tab showing no clip: open the newly selected track's clip.
    pianoRollEmpty.update (track);
    if (embeddedPianoRoll == nullptr && embeddedPitch == nullptr && isPanelShown (Panel::pianoRoll)
         && findMidiClipFor (track) != nullptr)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr && safe->embeddedPianoRoll == nullptr && safe->embeddedPitch == nullptr)
                safe->showPianoRollTab (false);
        });

    inspector.repaint();
}

void MainComponent::syncToolbarFromEngine()
{
    toolbar.punchEnabled = audioEngine.isPunchEnabled();
    toolbar.pdcEnabled   = audioEngine.isLatencyCompensationEnabled();
    toolbar.countInBars  = audioEngine.getCountInBars();
    toolbar.metronomeEnabled = audioEngine.isMetronomeEnabled();
    toolbar.repaint();
}

void MainComponent::setActiveTool (EditTool tool)
{
    toolbar.activeTool  = tool;
    timeline.activeTool = tool;
    toolbar.repaint();
    timeline.repaint();
}

void MainComponent::setGrid (double interval, bool adaptive)
{
    auto& tree = projectData.getProjectTree();
    tree.setProperty (IDs::snapAdaptive, adaptive, nullptr);
    if (adaptive)
        timeline.syncAdaptiveGrid();
    else
        tree.setProperty (IDs::snapInterval, interval, nullptr);
    syncMenuBarState();
}

void MainComponent::toggleRippleEdit()
{
    timeline.rippleEdit = ! timeline.rippleEdit;
    toolbar.setRippleEdit (timeline.rippleEdit);
}

/** Moves the selected clips by a grid step, or the end of one when `trim` is set. */
void MainComponent::nudgeOrTrimClip (bool trim, double direction)
{
    auto* clip = timeline.selectedClip;
    if (clip == nullptr || isClipTrackFrozenOrFreezing (audioEngine, clip))
        return;

    auto& tree = projectData.getProjectTree();
    const double delta = direction * ((bool) tree.getProperty (IDs::snapEnabled)
                                          ? (double) tree.getProperty (IDs::snapInterval) : 0.1);   // small steps with snap off
    auto& ts = audioEngine.getEdit().tempoSequence;
    const auto before = clip->getPosition().time;
    const double start = ts.toBeats (before.getStart()).inBeats();
    const double end   = ts.toBeats (before.getEnd()).inBeats();

    if (trim)
    {
        clip->setLength (ts.toTime (tracktion::BeatPosition::fromBeats (juce::jmax (start + 0.01, end + delta))) - before.getStart(), true);
        timeline.rippleAfterTrim (*clip, before);
    }
    else
    {
        timeline.nudgeSelectedClips (delta);
    }
    timeline.repaint();
}

/** The open Piano Roll that Quantize and Humanize work in: the active window first. */
PianoRollEditor* MainComponent::editorWithSelectedNotes()
{
    auto usable = [] (PianoRollEditor* editor) { return editor != nullptr && editor->isShowing() && editor->hasSelectedNotes(); };
    for (auto& window : pianoRollWindows)
        if (window != nullptr && window->isActiveWindow() && usable (window->getEditor()))
            return window->getEditor();
    if (usable (embeddedPianoRoll.get()))
        return embeddedPianoRoll.get();
    for (auto& window : pianoRollWindows)
        if (window != nullptr && usable (window->getEditor()))
            return window->getEditor();
    return nullptr;
}

juce::Array<tracktion::Clip*> MainComponent::selectedClipsToEdit()
{
    juce::Array<tracktion::Clip*> clips;
    for (auto* clip : timeline.getSelectedClips())
        if (! isClipTrackFrozenOrFreezing (audioEngine, clip))
            clips.add (clip);
    return clips;
}

/** The notes selected in an open Piano Roll, or else all notes of the selected MIDI clips. */
void MainComponent::humanizeSelection()
{
    if (auto* editor = editorWithSelectedNotes())
        return editor->humanizeSelectedNotes();

    const int notes = audioEngine.humanizeMidiClips (selectedClipsToEdit(), loosenessOf (projectData));
    timeline.repaint();
    if (notes > 0)
        showHintFor (juce::String (notes) + (notes == 1 ? " NOTE" : " NOTES") + " HUMANIZED", "Undo puts them back. Click to hide this.");
    else
        showHintFor ("NOTHING TO HUMANIZE", "Select notes in the Piano Roll, or a MIDI clip in the Timeline, first.");
}

/** The toolbar's Quantize, on the same notes. */
void MainComponent::quantizeSelection()
{
    auto& tree = projectData.getProjectTree();
    const double chosen = tree.getProperty (IDs::quantizeInterval, 0.0);
    const auto feel = quantizeFeelOf (projectData);

    if (auto* editor = editorWithSelectedNotes())
        return editor->quantizeStarts (chosen > 0.0 ? chosen : editor->getSnapInterval(), feel);

    const double step  = chosen > 0.0 ? chosen : (double) tree.getProperty (IDs::snapInterval, 1.0);
    const int    notes = audioEngine.quantizeMidiClips (selectedClipsToEdit(), step, feel);
    timeline.repaint();
    if (notes > 0)
        showHintFor (juce::String (notes) + (notes == 1 ? " NOTE" : " NOTES") + " QUANTIZED TO " + Aerion::Grid::nameOf (step).toUpperCase(),
                     "Undo puts them back. Click to hide this.");
    else
        showHintFor ("NOTHING TO QUANTIZE", "Select notes in the Piano Roll, or a MIDI clip in the Timeline, first.");
}

/** A notice in the toolbar that goes away by itself. */
void MainComponent::showHintFor (const juce::String& text, const juce::String& tooltip)
{
    toolbar.setHint (text, tooltip, [] {});
    juce::Timer::callAfterDelay (5000, [safe = juce::Component::SafePointer<MainComponent> (this), text]
    {
        if (safe != nullptr && safe->toolbar.getHint() == text)
            safe->toolbar.setHint ({}, {}, nullptr);
    });
}

void MainComponent::splitClipsAtPlayhead()
{
    const auto at = tracktion::TimePosition::fromSeconds (audioEngine.getTransportPosition());

    // The selected clips; otherwise every clip under the playhead on the selected tracks.
    juce::Array<tracktion::Clip*> clips = timeline.getSelectedClips();
    if (clips.isEmpty())
        for (auto* t : timeline.getSelectedTracks())
            if (auto* ct = dynamic_cast<tracktion::ClipTrack*> (t))
                for (auto* c : ct->getClips())
                    clips.add (c);

    bool split = false;
    for (auto* clip : clips)
    {
        const auto pos = clip->getPosition();
        if (at <= pos.getStart() || at >= pos.getEnd() || isClipTrackFrozenOrFreezing (audioEngine, clip))
            continue;
        if (auto* ct = clip->getClipTrack())
        {
            if (timeline.isClipSelected (clip))
                timeline.clearSelectedClip();
            ct->splitClip (*clip, at);
            split = true;
        }
    }

    if (split)
        timeline.repaint();
}

void MainComponent::copySelectedClips()
{
    if (audioEngine.copyClips (timeline.getSelectedClips()))
        syncMenuBarState();
}

void MainComponent::cutSelectedClips()
{
    const auto clips = timeline.getSelectedClips();
    if (timeline.rippleEdit ? audioEngine.copyClips (clips) && timeline.deleteSelectedClips()
                            : audioEngine.cutClips (clips))
    {
        timeline.clearSelectedClip();
        timeline.repaint();
        syncMenuBarState();
    }
}

void MainComponent::pasteClipsAtPlayhead()
{
    if (! audioEngine.hasCopiedClips())
        return;

    tracktion::Track* targetTrack = nullptr;
    const auto selectedTracks = timeline.getSelectedTracks();
    if (! selectedTracks.isEmpty())
        targetTrack = selectedTracks[0];
    else if (timeline.selectedClip != nullptr)
        targetTrack = timeline.selectedClip->getTrack();

    const auto pasted = audioEngine.pasteClips (targetTrack, audioEngine.getTransportPosition());
    if (! pasted.isEmpty())
    {
        timeline.setSelectedClips (pasted);
        timeline.repaint();
        mixer.repaint();
        syncMenuBarState();
    }
}

void MainComponent::joinClips (const juce::Array<tracktion::Clip*>& clips)
{
    static const juce::String hint = "JOINING CLIPS";
    const auto folder = currentProjectFile.existsAsFile() ? AudioEngineManager::getMediaFolderFor (currentProjectFile)
                                                          : audioEngine.getUnsavedMediaFolder();
    audioEngine.joinClips (clips, folder, [safe = juce::Component::SafePointer<MainComponent> (this)]
                                          (const juce::Array<tracktion::Clip*>& made, const juce::String& problem)
    {
        if (safe == nullptr)
            return;
        if (safe->toolbar.getHint() == hint)
            safe->toolbar.setHint ({}, {}, nullptr);
        if (problem.isNotEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Join Clips", problem);
        if (made.isEmpty())
            return;
        safe->timeline.setSelectedClips (made);
        safe->timeline.repaint();
        safe->syncMenuBarState();
    });
    if (audioEngine.isJoiningClips())
        toolbar.setHint (hint, "Aerion is writing the joined clip to a new file. Your clips stay as they are until it is ready.", [] {});
}

void MainComponent::captureMidi()
{
    juce::Array<tracktion::Clip*> captured;
    if (const auto problem = audioEngine.captureMidi (getActionTrack(), captured); problem.isNotEmpty())
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Capture MIDI", problem);
    if (captured.isEmpty())
        return;
    timeline.setSelectedClips (captured);
    timeline.repaint();
    syncMenuBarState();
}

void MainComponent::duplicateSelectedClips()
{
    const auto created = audioEngine.duplicateClips (timeline.getSelectedClips());
    if (! created.isEmpty())
    {
        timeline.setSelectedClips (created);
        timeline.repaint();
        syncMenuBarState();
    }
}

void MainComponent::syncMenuBarState()
{
    menuBar.snapInterval     = (double) projectData.getProjectTree().getProperty (IDs::snapInterval, 1.0);
    menuBar.autoCrossfadeMaxMs = (int)  projectData.getProjectTree().getProperty (IDs::autoCrossfadeMaxMs, 120);
    menuBar.mixerDetached    = (mixerWindow != nullptr);

    menuBar.builtInWorkspaceNames.clearQuick();
    for (const auto& l : builtInLayouts())
        menuBar.builtInWorkspaceNames.add (l.name);
    menuBar.customWorkspaceNames.clearQuick();
    for (const auto& l : customLayouts)
        menuBar.customWorkspaceNames.add (l.name);
    menuBar.activeWorkspaceName = activeLayoutName;
    menuBar.lightweightUiChoice  = lightweightUiChoice;
    menuBar.lightweightUiActive  = Theme::lightweightUi();
    menuBar.uiSizeChoice         = uiSizeChoice;
    menuBar.uiSizePercent        = UiScale::currentPercent();
    menuBar.graphicsEngineChoice = (int) graphicsEngine.getChoice();
    menuBar.graphicsEngineInUse  = GraphicsEngine::resolvedEngineName (graphicsEngine.getChoice());

    menuBar.hasSelectedTrack = ! timeline.getSelectedTracks().isEmpty();
    menuBar.hasSelectedClip  = timeline.hasSelectedClips();
    menuBar.hasSelectedChord = timeline.chords.hasSelection();
}

void MainComponent::doOpenProjectChooser()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Open Project...", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects"), "*.aerion");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file.existsAsFile())
                              {
                                  closeAllPianoRolls();
                                  timeline.clearSelectedClip();
                                  detachFromObservedEditState();
                                  audioEngine.loadProject (file, &projectData);
                                  attachToCurrentEditState();
                                  localAI.projectChanged();
                                  currentProjectFile = file;
                                  assistant.projectOpened (file);
                                  markProjectClean();
                                  audioEngine.getRecentProjects().addFile (file);
                                  updateTitleBar();
                                  syncToolbarFromEngine();
                                  projectData.syncWithEngine(audioEngine.getEdit());
                                  syncInspectorToTrack (nullptr);
                                  syncMenuBarState();
                                  mixer.repaint();
                                  timeline.repaint();
                              }
                          });
}

void MainComponent::openProject()
{
    if (! projectHasUnsavedChanges())
    {
        doOpenProjectChooser();
        return;
    }

    Dialogs::askToSaveChanges ("Open Project", "Save changes to the current project?",
        [this] (Dialogs::SaveChoice choice) {
            if (choice == Dialogs::SaveChoice::cancel) return;
            if (choice == Dialogs::SaveChoice::discard) { doOpenProjectChooser(); return; }

            if (currentProjectFile.existsAsFile())
            {
                audioEngine.saveProject(currentProjectFile, &projectData);
                markProjectClean();
                updateTitleBar();
                doOpenProjectChooser();
            }
            else
            {
                saveProjectAs();
            }
        });
}

void MainComponent::requestQuit()
{
    if (! projectHasUnsavedChanges()) { juce::JUCEApplication::getInstance()->quit(); return; }

    Dialogs::askToSaveChanges ("Quit Aerion DAW", "Save changes before quitting?",
        [this] (Dialogs::SaveChoice choice) {
            if (choice == Dialogs::SaveChoice::cancel)
            {
                // Restart Now asked for this quit; a later quit installs the
                // update without opening Aerion again.
                Updates::setRelaunchAfterUpdate (false);
                return;
            }
            if (choice == Dialogs::SaveChoice::save)
            {
                if (currentProjectFile.existsAsFile())
                {
                    audioEngine.saveProject(currentProjectFile, &projectData);
                    markProjectClean();
                }
                else
                {
                    // Need to save to a new file first
                    pendingQuitAfterSave = true;
                    saveProjectAs();
                    return;
                }
            }
            juce::JUCEApplication::getInstance()->quit();
        },
        "Save & Quit", "Discard & Quit");
}

void MainComponent::saveProject()
{
    if (currentProjectFile.existsAsFile())
    {
        audioEngine.saveProject (currentProjectFile, &projectData);
        markProjectClean();
        updateTitleBar();
    }
    else
    {
        saveProjectAs();
    }
}

void MainComponent::saveProjectAs()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Save Project As...", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects"), "*.aerion");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file != juce::File())
                              {
                                  if (file.getFileExtension() != ".aerion")
                                      file = file.getSiblingFile (file.getFileName() + ".aerion");   // "Song v1.2" keeps its .2
                                  assistant.projectSavedAs (file, currentProjectFile);
                                  audioEngine.saveProject (file, &projectData);
                                  currentProjectFile = file;
                                  markProjectClean();
                                  audioEngine.getRecentProjects().addFile (file);
                                  updateTitleBar();

                                  if (pendingNewProjectAfterSave)
                                  {
                                      pendingNewProjectAfterSave = false;
                                      doCreateNewProject();
                                  }

                                  if (pendingQuitAfterSave)
                                  {
                                      pendingQuitAfterSave = false;
                                      juce::JUCEApplication::getInstance()->quit();
                                  }
                              }
                          });
}

void MainComponent::collectAndSaveAs()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Collect & Save As...", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects"), "*.aerion");
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file != juce::File())
                              {
                                  if (file.getFileExtension() != ".aerion")
                                      file = file.getSiblingFile (file.getFileName() + ".aerion");   // "Song v1.2" keeps its .2
                                  assistant.projectSavedAs (file, currentProjectFile);
                                  auto skipped = audioEngine.collectAndSave (file, &projectData);
                                  currentProjectFile = file;
                                  markProjectClean();
                                  audioEngine.getRecentProjects().addFile (file);
                                  updateTitleBar();

                                  if (!skipped.isEmpty())
                                  {
                                      juce::String message = "The following audio files could not be collected:\n\n";
                                      for (const auto& filePath : skipped)
                                          message += filePath + "\n";
                                      message += "\nProject saved, but these clips will need to be re-linked.";
                                      juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                                                               "Missing Audio Files", message);
                                  }
                              }
                          });
}

void MainComponent::importAudioFile()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Import Audio, MIDI or Score...", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects"),
                                                       "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.xml;*.txt;*." + juce::String (Aerion::GuitarPro::kNoteFiles).replace (";", ";*."));
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file.existsAsFile())
                                  bringIntoProject ({ file }, [this] (const juce::Array<juce::File>& ready)
                                  {
                                      if (! importMidiAndKeepAudio (ready, nullptr, 0.0).isEmpty())
                                          audioEngine.importAudioFile (ready[0]);
                                  });
                          });
}

void MainComponent::bringIntoProject (const juce::Array<juce::File>& files, std::function<void (const juce::Array<juce::File>&)> then)
{
    juce::Array<juce::File> far;
    for (auto& f : files)
        if (! AudioEngineManager::isMidiFile (f) && browser.isCloudOrNetwork (f))   // MIDI files are read once and not needed again
            far.add (f);
    if (far.isEmpty())
        return then (files);

    const auto folder = currentProjectFile.existsAsFile() ? AudioEngineManager::getMediaFolderFor (currentProjectFile)
                                                          : audioEngine.getUnsavedMediaFolder();
    const auto what = far.size() == 1 ? far[0].getFileName() : juce::String (far.size()) + " files";
    const auto hint = "COPYING " + (far.size() == 1 ? juce::String ("1 FILE") : juce::String (far.size()) + " FILES") + " INTO THE PROJECT";
    toolbar.setHint (hint, "Copying " + what + " from the cloud or the network, so that the project does not depend on the connection.", [] {});

    BrowserFolders::inBackground ([files, far, folder]
    {
        juce::Array<juce::File> ready;
        for (auto& f : files)
            ready.add (far.contains (f) ? BrowserFolders::copyInto (folder, f) : f);
        return ready;
    },
    [safe = juce::Component::SafePointer<MainComponent> (this), files, hint, project = audioEngine.getEditGeneration(), then = std::move (then)]
    (juce::Array<juce::File>& ready)
    {
        if (safe == nullptr)
            return;
        if (safe->toolbar.getHint() == hint)
            safe->toolbar.setHint ({}, {}, nullptr);
        if (safe->audioEngine.getEditGeneration() != project)
            return;   // another project was opened meanwhile

        juce::StringArray failed;
        for (int i = 0; i < ready.size(); ++i)
            if (ready[i] == juce::File())
                failed.add (files[i].getFileName());
        ready.removeAllInstancesOf (juce::File());
        if (! failed.isEmpty())
            juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Not Copied",
                "Aerion could not copy " + failed.joinIntoString (", ") + " into the project, so it was not added. "
                "Check the connection and the free space on this computer, then try again.");
        if (! ready.isEmpty())
            then (ready);
    });
}

juce::Array<juce::File> MainComponent::importMidiAndKeepAudio (const juce::Array<juce::File>& files,
                                                               tracktion::AudioTrack* target, double time)
{
    juce::Array<juce::File> audio;
    juce::StringArray refused, noNotes;
    bool importedMidi = false;
    for (const auto& f : files)
    {
        if (AudioEngineManager::isMidiFile (f))
        {
            // The first MIDI file may go on the target track; later ones get
            // their own tracks, so clips never land on top of each other.
            if (audioEngine.importMidiFile (f, importedMidi ? nullptr : target, time) != nullptr)
                importedMidi = true;
            else
                noNotes.add (f.getFileName());
        }
        else if (audioEngine.canReadAudioFile (f))
        {
            audio.add (f);
        }
        else
        {
            refused.add (f.getFileName());
        }
    }

    if (importedMidi)
    {
        timeline.repaint();
        mixer.repaint();
    }
    if (! refused.isEmpty() || ! noNotes.isEmpty())
    {
        juce::String message;
        if (! refused.isEmpty())
            message << "Aerion cannot read " << refused.joinIntoString (", ")
                    << ". It imports audio (WAV, AIFF, FLAC, MP3, OGG), MIDI and Guitar Pro 3 to 5 files.";
        if (! noNotes.isEmpty())
            message << (message.isEmpty() ? "" : "\n\n") << noNotes.joinIntoString (", ")
                    << (noNotes.size() == 1 ? " has" : " have") << " no notes, or could not be read.";
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Not Imported", message);
    }
    return audio;
}

void MainComponent::showAudioSettings()
{
    // Wraps the JUCE selector with a "Reset to Recommended Defaults" button so a
    // user who already has a saved (and possibly suboptimal) audio config can
    // get the same plug-and-play settings a first-run user gets, without
    // having to delete the .settings file by hand.
    class AudioSettingsPanel : public juce::Component
    {
    public:
        AudioSettingsPanel (AudioEngineManager& ae, MainComponent& mc, juce::LookAndFeel& lf)
            : audioEngine (ae), mainComponent (mc)
        {
            selector = std::make_unique<juce::AudioDeviceSelectorComponent> (
                audioEngine.getEngine().getDeviceManager().deviceManager,
                0, 2, 0, 2, true, true, true, false);
            selector->setLookAndFeel (&lf);
            addAndMakeVisible (*selector);

            recommendBtn.setButtonText ("Reset Audio Settings");
            recommendBtn.setTooltip ("Wipe saved audio config and fall back to a safe default "
                                     "(ASIO if installed, otherwise Windows Audio shared). "
                                     "Use this if a driver change locked you into a bad sample rate.");
            recommendBtn.setLookAndFeel (&lf);
            recommendBtn.onClick = [this] { audioEngine.applyRecommendedAudioDefaults(); };
            addAndMakeVisible (recommendBtn);

            // Auto-save interval combo
            autoSaveCombo.setLookAndFeel (&lf);
            autoSaveCombo.addItem ("Auto-save: Off", 1);
            autoSaveCombo.addItem ("Auto-save: 1 min", 2);
            autoSaveCombo.addItem ("Auto-save: 2 min", 3);
            autoSaveCombo.addItem ("Auto-save: 5 min", 4);
            autoSaveCombo.addItem ("Auto-save: 10 min", 5);

            // Set current value
            int intervalMins = audioEngine.getAutoSaveIntervalMins();
            if (intervalMins == 0) autoSaveCombo.setSelectedId (1);
            else if (intervalMins == 1) autoSaveCombo.setSelectedId (2);
            else if (intervalMins == 2) autoSaveCombo.setSelectedId (3);
            else if (intervalMins == 5) autoSaveCombo.setSelectedId (4);
            else if (intervalMins == 10) autoSaveCombo.setSelectedId (5);

            autoSaveCombo.onChange = [this]
            {
                int mins = 0;
                switch (autoSaveCombo.getSelectedId())
                {
                    case 1: mins = 0; break;
                    case 2: mins = 1; break;
                    case 3: mins = 2; break;
                    case 4: mins = 5; break;
                    case 5: mins = 10; break;
                }
                audioEngine.setAutoSaveIntervalMins(mins);
                mainComponent.autoSaveIntervalMs = mins > 0 ? mins * 60 * 1000 : 0;
                mainComponent.autoSaveElapsedMs = 0;
            };
            addAndMakeVisible (autoSaveCombo);

            setSize (500, 530);
        }

        ~AudioSettingsPanel() override
        {
            recommendBtn.setLookAndFeel (nullptr);
            autoSaveCombo.setLookAndFeel (nullptr);
            if (selector) selector->setLookAndFeel (nullptr);
        }

        void resized() override
        {
            auto r = getLocalBounds();
            auto bottom = r.removeFromBottom (80).reduced (8, 6);

            // Auto-save combo
            autoSaveCombo.setBounds (bottom.removeFromTop (35));
            bottom.removeFromTop (4);

            // Reset button
            recommendBtn.setBounds (bottom);

            selector->setBounds (r);
        }

    private:
        AudioEngineManager& audioEngine;
        MainComponent& mainComponent;
        std::unique_ptr<juce::AudioDeviceSelectorComponent> selector;
        juce::TextButton recommendBtn;
        juce::ComboBox autoSaveCombo;
    };

    auto* panel = new AudioSettingsPanel (audioEngine, *this, metalLookAndFeel);

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (panel);
    options.dialogTitle                   = "Audio Settings";
    options.dialogBackgroundColour        = Theme::bgPanel;
    options.escapeKeyTriggersCloseButton  = true;
    options.useNativeTitleBar             = false;
    options.resizable                     = false;

    options.launchAsync();
}

void MainComponent::exportMixdown()
{
    juce::Logger::writeToLog ("ExportMixdown: clicked");
    if (clipPitch.isUpdating())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Export Mixdown",
            "Aerion is still making the sound of your last pitch edits. Try again in a moment, so that the export has them.");
        return;
    }
    std::optional<tracktion::TimeRange> sel;
    if (timeline.selectedClip != nullptr)
    {
        juce::Logger::writeToLog ("ExportMixdown: selectedClip=" + timeline.selectedClip->getName());
        sel = tracktion::TimeRange (timeline.selectedClip->getPosition().getStart(),
                                    timeline.selectedClip->getPosition().getEnd());
    }
    else
    {
        juce::Logger::writeToLog ("ExportMixdown: no selectedClip");
    }

    juce::Logger::writeToLog ("ExportMixdown: constructing dialog");
    auto* dialog = new MixdownExportDialog (audioEngine.getEngine(),
                                            audioEngine.getEdit(),
                                            currentProjectFile.existsAsFile() ? currentProjectFile.getFileNameWithoutExtension()
                                                                              : juce::String ("My Song"),   // the title bar's has stars when unsaved
                                            sel);
    juce::Logger::writeToLog ("ExportMixdown: dialog constructed");

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (dialog);
    options.dialogTitle = "Export Mixdown";
    options.dialogBackgroundColour = Theme::bgBase;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = false;
    options.resizable = false;
    options.componentToCentreAround = this;
    juce::Logger::writeToLog ("ExportMixdown: launching async dialog window");
    options.launchAsync();
    juce::Logger::writeToLog ("ExportMixdown: launchAsync returned");
}

void MainComponent::setFollowPlayback (bool shouldFollow)
{
    timeline.setFollowPlayback (shouldFollow);
    if (embeddedPianoRoll != nullptr)
        embeddedPianoRoll->setFollowPlayback (shouldFollow);
    toolbar.followPlayback = shouldFollow;
    toolbar.repaint();

    if (auto* s = audioEngine.getUserSettings())
        s->setValue (kFollowPlaybackKey, shouldFollow);
}

void MainComponent::applyTheme (const Theme::Palette& theme, bool remember)
{
    themeName = theme.name;
    if (remember)
        if (auto* s = audioEngine.getUserSettings())
            s->setValue (kThemeKey, themeName);

    const auto before = Theme::current();
    if (before.sameColours (theme))
        return;

    Theme::setColours (theme);
    metalLookAndFeel.applyTheme();
    Aerion::WindowFrame::startColouringSystemTitleBars (Theme::bgPanel, Theme::textMain, Theme::border);

    // Every window, and the panels that are in none right now.
    auto& desktop = juce::Desktop::getInstance();
    std::vector<juce::Component*> roots;
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        roots.push_back (desktop.getComponent (i));
    for (juce::Component* c : std::initializer_list<juce::Component*> { this, &mixer, embeddedPianoRoll.get(), embeddedPitch.get(), &insertBar, &assistantPanel })
        if (c != nullptr && c->getTopLevelComponent() == c && ! c->isOnDesktop())
            roots.push_back (c);
    for (auto* c : roots)
    {
        Theme::recolour (*c, before, theme);
        c->sendLookAndFeelChange();
        if (auto* window = dynamic_cast<juce::ResizableWindow*> (c))
            window->setBackgroundColour (Theme::bgBase);
    }
}

void MainComponent::applyDensity (int choice)
{
    densityChoice = juce::jlimit (0, 2, choice);
    Theme::density() = Theme::densityFor (densityChoice);
    browser.rebuild();
    resized();
}

void MainComponent::showThemeEditor()
{
    if (themeWindow != nullptr) { themeWindow->toFront (true); return; }

    auto now = Theme::findTheme (themeName).value_or (Theme::builtInThemes().front());
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new ThemeEditorPanel (now, [this] (const Theme::Palette& p) { applyTheme (p); }));
    o.dialogTitle                  = "Edit Theme";
    o.dialogBackgroundColour       = Theme::bgPanel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar            = Theme::nativeTitleBars;
    o.resizable                    = false;
    themeWindow = o.launchAsync();
}

void MainComponent::applyLightweightUi (int choice)
{
    lightweightUiChoice = juce::jlimit (0, 2, choice);

    // Auto: machines with few cores or little memory are the ones where
    // decorative fills and 30 Hz meters cost a noticeable share of the CPU.
    const bool weakMachine = juce::SystemStats::getNumPhysicalCpus() <= 2
                          || juce::SystemStats::getMemorySizeInMegabytes() < 6 * 1024;

    const bool enable = lightweightUiChoice == 1 || (lightweightUiChoice == 0 && weakMachine);
    const bool changed = enable != Theme::lightweightUi();
    Theme::lightweightUi() = enable;

    juce::Logger::writeToLog ("Lightweight UI: "
                              + juce::String (lightweightUiChoice == 0 ? "Auto" : lightweightUiChoice == 1 ? "On" : "Off")
                              + " -> " + (enable ? "on" : "off"));

    if (changed)
    {
        // Cached layers keep their old pixels until invalidated.
        timeline.repaint();
        repaint();
    }

    syncMenuBarState();
}

void MainComponent::applyUiSize (int choice)
{
    uiSizeChoice = choice <= 0 ? 0 : juce::jlimit (UiScale::kMinPercent, UiScale::kMaxPercent, choice);
    const int percent = UiScale::percentFor (uiSizeChoice);

    if (percent != UiScale::currentPercent())
    {
        // Windows keep their size on screen when the scale changes, so the
        // main window would show less of the layout at a larger size. Keep its
        // layout size instead, as far as the display allows.
        auto* window = dynamic_cast<juce::ResizableWindow*> (getTopLevelComponent());
        const auto layoutSize = window != nullptr ? window->getBounds() : juce::Rectangle<int>();

        UiScale::apply (percent);

        if (window != nullptr && ! window->isFullScreen() && ! window->isMinimised())
            if (auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (window->getScreenBounds()))
            {
                const auto area = display->userArea;
                window->setBounds (layoutSize.withPosition (window->getPosition())
                                             .withSize (juce::jmin (layoutSize.getWidth(),  area.getWidth()),
                                                        juce::jmin (layoutSize.getHeight(), area.getHeight()))
                                             .constrainedWithin (area));
            }
    }

    juce::Logger::writeToLog ("UI size: " + (uiSizeChoice == 0 ? juce::String ("Auto") : juce::String (uiSizeChoice) + " %")
                              + " -> " + juce::String (UiScale::currentPercent()) + " %");
    syncMenuBarState();
}

void MainComponent::onDisplayFrame (double nowSec)
{
    const double pos = audioEngine.getTransportPosition();
    const bool playing = audioEngine.isPlaying();
    const bool recording = audioEngine.isRecording();
    const bool lightweight = Theme::lightweightUi();

    // Rates: the playhead every display frame (30 Hz in Lightweight UI);
    // meters, transport readout and live recording rows at most 30 Hz (20 Hz).
    // The 0.9 tolerance keeps a 60 Hz display at exactly every other frame
    // despite timestamp jitter.
    const double playheadIntervalSec = lightweight ? 1.0 / 30.0 : 0.0;
    const double meterIntervalSec    = lightweight ? 1.0 / 20.0 : 1.0 / 30.0;

    // The playhead layer repaints only when it moved to another pixel (playback,
    // locate, scroll or zoom). The Timeline underneath is drawn from its cached
    // layer, so this costs a strip copy.
    if (nowSec - lastPlayheadFrameSec >= playheadIntervalSec * 0.9)
    {
        lastPlayheadFrameSec = nowSec;
        // Follow Playback pages the Timeline first, so the overlay draws the
        // playhead at its new place.
        timeline.followPlayhead (pos, playing);
        transport.syncKey();
        transport.syncChord (audioEngine.getPlayedNotes(), nowSec);
        playheadOverlay.update();

        if (embeddedPianoRoll != nullptr && embeddedPianoRoll->isVisible())
            embeddedPianoRoll->updatePlayhead (pos, playing);
        if (embeddedPitch != nullptr && embeddedPitch->isVisible())
            embeddedPitch->updatePlayhead (pos, playing);
    }

    if (nowSec - lastMeterFrameSec < meterIntervalSec * 0.9)
        return;

    lastMeterFrameSec = nowSec;
    timeline.updateAutomationRecording();
    {
        auto& um = audioEngine.getUndoManager();
        toolbar.setUndoState (um.canUndo(), um.canRedo(), um.getUndoDescription(), um.getRedoDescription());
        toolbar.setAutomationShown (timeline.isAnyAutomationShown());
    }

    // Keep meters running briefly after the transport stops so they fall back
    // to silence instead of freezing at their last level.
    if (playing || recording)
        meterTailUntilSec = nowSec + 1.5;

    if (pos != lastTransportPos || playing != lastIsPlaying)
    {
        transport.repaint();
        lastTransportPos = pos;
        lastIsPlaying = playing;
    }

    if (nowSec < meterTailUntilSec)
    {
        // Only the meters, fader caps and readouts; see Mixer::getPlaybackRepaintRegion.
        mixer.repaintStripMetersArea();
        inspector.repaintMeters();
        transport.repaintMasterMeter();
    }

    // Recording changes waveform data continuously; keep invalidation to live rows.
    if (recording)
        timeline.repaintRecordingRows();
}

void MainComponent::timerCallback()
{
    // Slow chores only; everything that animates runs on the display clock.
    AERION_PROFILE_TICK (profileReporter);

    const auto nowMs = juce::Time::getMillisecondCounter();
    const int elapsedMs = lastChoreMs == 0 ? 0 : (int) (nowMs - lastChoreMs);
    lastChoreMs = nowMs;

    updateJobChip();
    toolbar.refreshExtras();

    // Stopped: refresh the transport CPU / buffer readout so it doesn't look frozen.
    if (! audioEngine.isPlaying() && ! audioEngine.isRecording())
        transport.repaint();

    // Edits made directly on the Edit (clip drags, trims) don't broadcast, so
    // pick up the unsaved-changes marker for the title bar here.
    if (projectHasUnsavedChanges() != titleShowsUnsavedChanges)
        updateTitleBar();

    // Auto-save countdown, in real time rather than ticks.
    if (autoSaveIntervalMs > 0)
    {
        autoSaveElapsedMs += elapsedMs;
        if (autoSaveElapsedMs >= autoSaveIntervalMs)
        {
            autoSaveElapsedMs = 0;
            const bool unsaved = projectHasUnsavedChanges();
            if ((unsaved || autoSaveNeeded) && ! audioEngine.isRecording())
            {
                autoSaveNeeded = unsaved;
                audioEngine.autoSave (&projectData);
            }
        }
    }
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Theme::bgBase);
}

void MainComponent::resized()
{
    auto bounds = getLocalBounds();

    // On macOS the menus are in the system menu bar (see the constructor).
    menuBar.setBounds  (bounds.removeFromTop (menuBar.inMacMenuBar ? 0 : 28));

    pianoRollEmpty.setVisible (false);   // unless it is the Piano Roll's component now
    workspace.apply (bounds, { getHeight(), DAWToolbar::kHeight, Theme::dense (60), InsertRack::kCompactH });
    playheadOverlay.setBounds (timeline.getBounds());

    tabInserts.setToggleState (isInsertBarShown() || isInsertBarDetached(), juce::dontSendNotification);
    const bool inspectorShown = isPanelOpen (Panel::inspector), browserShown = isPanelOpen (Panel::browser);
    if (toolbar.inspectorVisible != inspectorShown || toolbar.browserVisible != browserShown)
    {
        toolbar.inspectorVisible = inspectorShown;
        toolbar.browserVisible   = browserShown;
        toolbar.repaint();
    }

    commandPalette.setBounds (getLocalBounds());
    commandPalette.toFront (false);   // above dividers and tabs made since
}

//==============================================================================
class MainComponent::MixerWindow : public Aerion::PanelWindow
{
public:
    explicit MixerWindow (MainComponent& mc)
        : PanelWindow (juce::String ("Mixer") + Theme::productTitleSuffix(),
                       mc.audioEngine.getUserSettings(), "mixer.window")
    {
        setContentNonOwned (&mc.mixer, false);
        setResizeLimits (420, 260, 8000, 6000);
        onClose = [&mc] { mc.reattachMixer(); };
        onUnhandledKey = [&mc] (const juce::KeyPress& key) { return mc.keyPressedInPanelWindow (key); };
        place (1100, 520);
    }
};

class MainComponent::AssistantWindow : public Aerion::PanelWindow
{
public:
    explicit AssistantWindow (MainComponent& mc)
        : PanelWindow (juce::String ("Refract") + Theme::productTitleSuffix(),
                       mc.audioEngine.getUserSettings(), "assistant.window")
    {
        setContentNonOwned (&mc.assistantPanel, false);
        setResizeLimits (300, 320, 2000, 4000);
        onClose = [&mc] { mc.dockAssistant(); };
        onUnhandledKey = [&mc] (const juce::KeyPress& key) { return mc.keyPressedInPanelWindow (key); };
        place (420, 620);
    }
};

/** The Inspector or the Browser. Things can be dragged out of it into the main window. */
class MainComponent::SidePanelWindow : public Aerion::PanelWindow, public juce::DragAndDropContainer
{
public:
    SidePanelWindow (MainComponent& mc, Panel p)
        : PanelWindow (Aerion::Workspace::getPanelName (p) + Theme::productTitleSuffix(),
                       mc.audioEngine.getUserSettings(), Aerion::Workspace::getPanelId (p) + ".window")
    {
        setContentNonOwned (p == Panel::browser ? static_cast<juce::Component*> (&mc.browser) : &mc.inspector, false);
        setResizeLimits (270, 320, 1600, 6000);
        onClose = [&mc, p] { mc.setPanelInWindow (p, false); };
        onUnhandledKey = [&mc] (const juce::KeyPress& key) { return mc.keyPressedInPanelWindow (key); };
        place (300, 700);
    }
};

void MainComponent::showAssistant()
{
    if (assistantWindow != nullptr)
    {
        assistantWindow->bringForward();
        return;
    }
    if (! isPanelShown (Panel::browser))
        togglePanel (Panel::browser);
    browser.showAssistant();
    assistantPanel.focusInput();
}

void MainComponent::detachAssistant()
{
    if (assistantWindow != nullptr) return;
    browser.setAssistant (nullptr);
    assistantPanel.setDetached (true);
    assistantPanel.setVisible (true);
    assistantWindow = std::make_unique<AssistantWindow> (*this);
    assistantPanel.focusInput();
}

void MainComponent::dockAssistant()
{
    if (assistantWindow == nullptr) return;
    assistantWindow->clearContentComponent();
    assistantWindow.reset();
    assistantPanel.setDetached (false);
    browser.setAssistant (&assistantPanel);
    browser.showAssistant();
}

void MainComponent::bringMixerWindowForward()
{
    if (mixerWindow != nullptr)
        mixerWindow->bringForward();
}

/** Puts the chord in the Transport in the chord lane, a bar long from the
    playhead. When stopped the playhead goes on to its end, for the next one. */
void MainComponent::addPlayedChord()
{
    const auto name = transport.getPlayedChord();
    if (name.isEmpty())
        return;
    auto& ts = audioEngine.getEdit().tempoSequence;
    const bool playing = audioEngine.isPlaying();
    auto beat = ts.toBeats (tracktion::TimePosition::fromSeconds (audioEngine.getTransportPosition())).inBeats();
    if (playing)
        beat = std::round (beat);   // nobody clicks exactly on the beat
    const auto from = ts.toTime (tracktion::BeatPosition::fromBeats (beat));
    const int beats = juce::jmax (1, (int) ts.getTimeSigAt (from).numerator);
    const double start = from.inSeconds(), end = ts.toTime (tracktion::BeatPosition::fromBeats (beat + beats)).inSeconds();

    bool there = false;
    for (auto* c : audioEngine.getChords())
        if (std::abs (c->getPosition().getStart().inSeconds() - start) < 0.005)
        {
            audioEngine.renameChord (*c, name);
            there = true;
            break;
        }
    if (! there)
        audioEngine.addChord (start, end, name);
    if (! timeline.isChordLaneShown())
        timeline.setChordLaneMode ("auto");
    timeline.syncChordLane();
    timeline.repaint();
    if (! playing)
        audioEngine.setTransportPosition (end);
}

bool MainComponent::keyPressedInPanelWindow (const juce::KeyPress& key)
{
    // Delete would act on the clip or track selected in the main window,
    // which may not even be in sight from here.
    return ! audioEngine.getKeymap().matches ("clip.delete", key) && keyPressed (key, nullptr);
}

void MainComponent::detachMixer()
{
    if (mixerWindow != nullptr) return;
    workspace.layout.setFloating (Panel::mixer, true);
    if (workspace.layout.isActive (Panel::mixer))
        workspace.layout.setFolded (Panel::mixer, false);
    removeChildComponent (&mixer);
    mixer.detached = true;
    mixerWindow = std::make_unique<MixerWindow> (*this);
    resized();
}

void MainComponent::reattachMixer()
{
    if (mixerWindow == nullptr) return;
    // Detach from window first so addAndMakeVisible doesn't double-parent.
    mixerWindow->clearContentComponent();
    mixerWindow.reset();
    mixer.detached = false;
    workspace.layout.setFloating (Panel::mixer, false);
    addAndMakeVisible (mixer);
    resized();
}

//==============================================================================
// Workspace layouts

std::vector<MainComponent::WorkspaceLayout> MainComponent::builtInLayouts()
{
    std::vector<WorkspaceLayout> v;

    using Aerion::Workspace::Layout;
    // Editing: everything visible, a compact Mixer under the Timeline.
    v.push_back ({ "Editing",   Layout::fromLegacy ({ false, false, false, false, 240, false }) });
    // Mixing: no Browser, more room for the Mixer, and the insert bar.
    v.push_back ({ "Mixing",    Layout::fromLegacy ({ false, true,  false, false, 480, true }) });
    // Recording: the Inspector for input and monitoring, no Browser, a small Mixer.
    v.push_back ({ "Recording", Layout::fromLegacy ({ false, true,  false, false, 220, false }) });

    return v;
}

MainComponent::WorkspaceLayout MainComponent::captureCurrentLayout (juce::String name) const
{
    WorkspaceLayout l { name, workspace.layout };
    // The insert bar's height belongs to the project, and its window is not reopened.
    if (l.layout->isStacked (Panel::inserts)) l.layout->setSize (Panel::inserts, 0);
    l.layout->setFloating (Panel::inserts, false);
    return l;
}

void MainComponent::applyWorkspaceLayout (const WorkspaceLayout& layout)
{
    const auto places      = layout.layout.value_or (Aerion::Workspace::Layout());
    const auto barHeight   = workspace.layout.isStacked (Panel::inserts) ? workspace.layout.getSize (Panel::inserts) : 0;
    const auto barDetached = isInsertBarDetached();
    workspace.layout = places;
    if (barHeight > 0 && workspace.layout.isStacked (Panel::inserts)) workspace.layout.setSize (Panel::inserts, barHeight);
    workspace.layout.setFloating (Panel::inserts, barDetached);
    setInsertBarShown (isInsertBarShown());

    if (places.getState (Panel::mixer).floating)
    {
        if (! mixer.detached) detachMixer();
    }
    else if (mixer.detached)
        reattachMixer();
    for (auto p : { Panel::inspector, Panel::browser })
        setPanelInWindow (p, places.getState (p).floating);

    activeLayoutName = layout.name;

    resized();
    syncMenuBarState();
    rememberWorkspace();

    if (auto* s = audioEngine.getUserSettings())
    {
        s->setValue ("activeWorkspaceLayout", activeLayoutName);
        s->saveIfNeeded();
    }
}

void MainComponent::resetWorkspace()
{
    if (isInsertBarDetached())
        dockInsertBar (false);
    applyWorkspaceLayout ({});
}

void MainComponent::rememberWorkspace()
{
    if (auto* s = audioEngine.getUserSettings())
        s->setValue ("workspaceCurrent", captureCurrentLayout ({}).layout->toTree().toXmlString (juce::XmlElement::TextFormat().singleLine()));
}

void MainComponent::usePanelPlaces (Panel moved, const Aerion::Workspace::Layout& places)
{
    if (isPanelInWindow (moved)) setPanelInWindow (moved, false);
    const bool wasBar = workspace.layout.isStacked (Panel::inserts);
    workspace.layout = places;
    if (moved == Panel::inserts)
    {
        if (! wasBar) loadInsertBarHeight();   // a bar again: as tall as the project says
        mixer.setRackShown (true);
    }

    // It is no longer the named workspace it began as.
    activeLayoutName.clear();
    if (auto* s = audioEngine.getUserSettings()) s->setValue ("activeWorkspaceLayout", activeLayoutName);
    if (moved == Panel::pianoRoll && embeddedPianoRoll == nullptr && embeddedPitch == nullptr) pianoRollEmpty.update (inspector.selectedTrack);
    resized();
    syncMenuBarState();
    rememberWorkspace();
}

void MainComponent::movePanel (Panel p, std::optional<Panel> target, Aerion::Workspace::Layout::Side side)
{
    auto places = workspace.layout;
    if (target ? places.move (p, *target, side) : places.moveToEdge (p, side)) usePanelPlaces (p, places);
}

bool MainComponent::isTransportAtTop() const
{
    const auto g = workspace.layout.compute ({ 0, 0, 4000, 4000 }, { 4000 });
    const auto place = g.find (Panel::transport);
    return place && place->getY() < 2000;
}

bool MainComponent::canPanelFloat (Panel p) const
{
    // A Piano Roll window shows one clip: there must be one.
    return p != Panel::timeline && ! Aerion::Workspace::isBar (p) && (p != Panel::pianoRoll || embeddedPianoRoll != nullptr || embeddedPitch != nullptr);
}

bool MainComponent::isPanelInWindow (Panel p) const
{
    return p == Panel::mixer     ? mixerWindow != nullptr
         : p == Panel::inserts   ? pluginOverviewWindow != nullptr
         : p == Panel::inspector ? inspectorWindow != nullptr
         : p == Panel::browser   ? browserWindow != nullptr : false;
}

void MainComponent::setPanelInWindow (Panel p, bool inWindow, std::optional<juce::Point<int>> at)
{
    if (inWindow == isPanelInWindow (p) || (inWindow && ! canPanelFloat (p))) return;

    Aerion::PanelWindow* window = nullptr;
    if (p == Panel::mixer)
    {
        if (inWindow) detachMixer(); else reattachMixer();
        window = mixerWindow.get();
    }
    else if (p == Panel::inserts)
    {
        if (inWindow) showPluginOverview(); else dockInsertBar (true);
        window = pluginOverviewWindow.get();
    }
    else if (p == Panel::pianoRoll && embeddedPitch != nullptr)
    {
        auto& clip = embeddedPitch->getClip();
        openPitchWindow (clip);
        closeEmbeddedPianoRoll();
        workspace.layout.setActive (Panel::mixer);
        window = pitchWindows.empty() ? nullptr : pitchWindows.back().window.get();
    }
    else if (p == Panel::pianoRoll)
    {
        auto* clip = embeddedClip;
        openPianoRollWindow (*clip);
        closeEmbeddedPianoRoll();
        workspace.layout.setActive (Panel::mixer);
        window = findPianoRollWindow (*clip);
    }
    else
    {
        auto& own = sideWindow (p);
        juce::Component& panel = p == Panel::browser ? static_cast<juce::Component&> (browser) : inspector;
        workspace.layout.setHidden (p, false);
        workspace.layout.setFloating (p, inWindow);
        if (inWindow)
        {
            removeChildComponent (&panel);
            panel.setVisible (true);
            own = std::make_unique<SidePanelWindow> (*this, p);
            window = own.get();
        }
        else
        {
            own->clearContentComponent();
            own.reset();
            addAndMakeVisible (panel);
        }
    }
    if (window != nullptr && at) window->moveTitleTo (*at);
    resized();
    syncMenuBarState();
    rememberWorkspace();
}

juce::PopupMenu MainComponent::panelMenu (Panel p)
{
    using Side = Aerion::Workspace::Layout::Side;
    juce::PopupMenu m;
    const bool open = isPanelOpen (p);
    m.addItem ("Show", true, open, [this, p] { if (isPanelInWindow (p)) setPanelInWindow (p, false); else togglePanel (p); });
    if (canPanelFloat (p) || isPanelInWindow (p))
        m.addItem ("In Its Own Window", true, isPanelInWindow (p), [this, p] { setPanelInWindow (p, ! isPanelInWindow (p)); });
    m.addSeparator();

    if (Aerion::Workspace::isBar (p))
    {
        m.addItem ("Move to Top",    [this, p] { movePanel (p, {}, Side::above); });
        m.addItem ("Move to Bottom", [this, p] { movePanel (p, {}, Side::below); });
        return m;
    }
    m.addItem ("Move to Left Edge",   [this, p] { movePanel (p, {}, Side::left); });
    m.addItem ("Move to Right Edge",  [this, p] { movePanel (p, {}, Side::right); });
    m.addItem ("Move Above Timeline", [this, p] { movePanel (p, Panel::timeline, Side::above); });
    m.addItem ("Move Below Timeline", [this, p] { movePanel (p, Panel::timeline, Side::below); });
    if (p != Panel::mixer)
        m.addItem ("Move Below Mixer", ! isPanelInWindow (Panel::mixer), false, [this, p]
        {
            auto places = workspace.layout;
            if (! places.move (p, Panel::mixer, Side::below)) return;
            places.reveal (Panel::mixer);   // both in view, also when they were tabs of one panel
            usePanelPlaces (p, places);
        });
    juce::PopupMenu tabs;
    for (auto other : Aerion::Workspace::getAllPanels())
        if (other != p && other != Panel::timeline && ! Aerion::Workspace::isBar (other))
            tabs.addItem (Aerion::Workspace::getPanelName (other), [this, p, other] { movePanel (p, other, Side::tab); });
    m.addSubMenu ("Make a Tab with", tabs);
    return m;
}

void MainComponent::togglePanel (Panel p)
{
    if (isPanelInWindow (p) && (p == Panel::inspector || p == Panel::browser))
    {
        sideWindow (p)->bringForward();
        return;
    }
    workspace.layout.toggle (p);
    resized();
    rememberWorkspace();
}

void MainComponent::applyWorkspaceLayoutByName (const juce::String& name)
{
    for (const auto& l : builtInLayouts())
        if (l.name == name) { applyWorkspaceLayout (l); return; }

    for (const auto& l : customLayouts)
        if (l.name == name) { applyProfile (WorkspaceLayout (l), false); return; }
}

Aerion::Workspace::Profile MainComponent::currentProfile (const juce::String& name) const
{
    auto p = captureCurrentLayout (name);
    for (auto place : Aerion::Arrangement::kPlaces)
        p.buttons[place] = Aerion::Arrangement::toText (place);
    p.keys      = const_cast<AudioEngineManager&> (audioEngine).getKeymap().toXml();
    p.behaviour = Aerion::Behaviour::values();
    p.theme     = Theme::findTheme (themeName);
    return p;
}

void MainComponent::applyProfile (const Aerion::Workspace::Profile& p, bool keepCurrent)
{
    auto state = [this]
    {
        auto now = currentProfile ({});
        now.theme.reset();
        juce::XmlElement xml ("STATE");
        now.addTo (xml);
        return xml.toString();
    };
    // Trying several in a row keeps only the one the user had arranged.
    if (keepCurrent && state() != offeredWorkspace)
    {
        auto kept = currentProfile ("My Workspace before " + (p.name.startsWith ("For ") ? p.name.substring (4).upToLastOccurrenceOf (" users", false, false) : p.name));
        kept.theme.reset();   // themes have names of their own
        std::erase_if (customLayouts, [&kept] (auto& l) { return l.name == kept.name; });
        customLayouts.push_back (std::move (kept));
        persistWorkspaceLayouts();
    }

    for (auto& [place, text] : p.buttons)
        Aerion::Arrangement::set (place, text);
    if (! p.buttons.empty()) buttonsChanged();

    if (p.keys != nullptr)
    {
        auto& keymap = audioEngine.getKeymap();
        keymap.restore (*p.keys);
        keymap.saveTo (audioEngine.getUserSettings());
    }
    if (p.behaviour)
    {
        Aerion::Behaviour::values() = *p.behaviour;
        behaviourChanged();
    }
    if (p.theme)
    {
        auto theme = *p.theme;
        const auto known = Theme::findTheme (theme.name);
        if (! known || ! known->sameColours (theme))
        {
            theme.builtIn = false;
            theme.name = Theme::freeThemeName (theme.name);
            Theme::saveTheme (theme);
        }
        applyTheme (theme);
    }
    if (p.layout) applyWorkspaceLayout (p);
    if (customiseWindow != nullptr)
        if (auto* panel = dynamic_cast<CustomisePanel*> (customiseWindow->getContentComponent())) panel->refresh();
    syncMenuBarState();
    offeredWorkspace = keepCurrent ? state() : juce::String();
}

void MainComponent::loadCustomisation()
{
    auto* s = audioEngine.getUserSettings();
    if (s == nullptr) return;
    isFirstStart = ! s->containsKey ("workspaceCurrent") && ! s->containsKey ("workspaceOffered");
    for (auto place : Aerion::Arrangement::kPlaces)
    {
        const auto key = "buttons." + Aerion::Arrangement::infoOf (place).id;
        Aerion::Arrangement::set (place, s->getValue (key, Aerion::Arrangement::infoOf (place).standard));
    }
    if (auto xml = s->getXmlValue ("behaviour")) Aerion::Behaviour::values() = Aerion::Behaviour::fromXml (*xml);
    else                                         Aerion::Behaviour::values().clear();
}

void MainComponent::buttonsChanged()
{
    if (auto* s = audioEngine.getUserSettings())
        for (auto place : Aerion::Arrangement::kPlaces)
        {
            const auto key = "buttons." + Aerion::Arrangement::infoOf (place).id;
            // Aerion's own is not kept, so it can get better with a new version.
            if (Aerion::Arrangement::isStandard (place)) s->removeValue (key);
            else                                         s->setValue (key, Aerion::Arrangement::toText (place));
        }
    toolbar.resized();
    transport.resized();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &toolbar, &transport, &inspector, &mixer, &timeline })
        c->repaint();
}

void MainComponent::behaviourChanged()
{
    if (auto* s = audioEngine.getUserSettings())
    {
        if (Aerion::Behaviour::values().empty()) s->removeValue ("behaviour");
        else                                     s->setValue ("behaviour", Aerion::Behaviour::toXml (Aerion::Behaviour::values()).get());
    }
}

void MainComponent::applyNewProjectChoices()
{
    projectData.getProjectTree().setProperty (IDs::snapEnabled, Aerion::Behaviour::is ("snap.new", "on"), nullptr);
    const auto grid = Aerion::Behaviour::get ("grid.new");
    setGrid (grid == "adaptive" ? 1.0 : grid.getDoubleValue(), grid == "adaptive");
}

void MainComponent::showCustomise (int page)
{
    if (customiseWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new CustomisePanel ([this] (Aerion::Arrangement::Place) { buttonsChanged(); }, [this] { behaviourChanged(); }));
        o.dialogTitle                  = "Customise Aerion";
        o.dialogBackgroundColour       = Theme::bgPanel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar            = Theme::nativeTitleBars;
        o.resizable                    = false;
        customiseWindow = o.launchAsync();
    }
    customiseWindow->toFront (true);
    if (auto* panel = dynamic_cast<CustomisePanel*> (customiseWindow->getContentComponent()))
    {
        if (page < 0) panel->showBehaviour();
        else          panel->showPlace (page);
    }
}

static void launchChooser (std::vector<Aerion::Workspace::Profile> list, const juce::String& title, const juce::String& text,
                           std::function<void (const Aerion::Workspace::Profile&)> use)
{
    juce::DialogWindow::LaunchOptions o;
    o.content.setOwned (new WorkspaceChooser (std::move (list), text, std::move (use)));
    o.dialogTitle                  = title;
    o.dialogBackgroundColour       = Theme::bgPanel;
    o.escapeKeyTriggersCloseButton = true;
    o.useNativeTitleBar            = Theme::nativeTitleBars;
    o.resizable                    = false;
    o.launchAsync();
}

void MainComponent::showWorkspaceChooser()
{
    if (auto* s = audioEngine.getUserSettings()) s->setValue ("workspaceOffered", true);
    launchChooser (Aerion::Workspace::profilesForUsers(), "Choose a Workspace",
                   "Coming from another DAW? Aerion can arrange its panels, buttons and keys the way you are used to. "
                   "Your present workspace is kept under View > Workspace.",
                   [this] (const Aerion::Workspace::Profile& p) { applyProfile (p, true); });
}

void MainComponent::offerWorkspaceOnFirstStart()
{
    if (std::exchange (isFirstStart, false)) showWorkspaceChooser();
}

void MainComponent::exportWorkspace()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Export Workspace", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                                                           .getChildFile (juce::String ("My Workspace") + Aerion::Workspace::kProfileFileType),
                                                       juce::String ("*") + Aerion::Workspace::kProfileFileType);
    fileChooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || fc.getResult() == juce::File()) return;
            const auto file = fc.getResult().withFileExtension (Aerion::Workspace::kProfileFileType);
            if (! Aerion::Workspace::saveProfile (safe->currentProfile (file.getFileNameWithoutExtension()), file))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Export Workspace",
                                                        "The file could not be written:\n" + file.getFullPathName());
        });
}

void MainComponent::importWorkspace()
{
    fileChooser = std::make_unique<juce::FileChooser> ("Import Workspace", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory),
                                                       juce::String ("*") + Aerion::Workspace::kProfileFileType);
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<MainComponent> (this)] (const juce::FileChooser& fc)
        {
            if (safe == nullptr || ! fc.getResult().existsAsFile()) return;
            if (auto p = Aerion::Workspace::loadProfile (fc.getResult()))
                launchChooser ({ *p }, "Import Workspace", "Choose what to take from this workspace. Your present one is kept under View > Workspace.",
                               [safe] (const Aerion::Workspace::Profile& chosen) { if (safe != nullptr) safe->applyProfile (chosen, true); });
            else
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Import Workspace",
                                                        "This file is not an Aerion workspace, or it is damaged. Nothing was changed.");
        });
}

void MainComponent::saveCurrentWorkspaceLayout()
{
    auto* aw = new juce::AlertWindow ("Save Workspace Layout",
                                      "Enter a name for this layout:",
                                      juce::AlertWindow::NoIcon);
    aw->addTextEditor ("name", "My Layout");
    aw->addButton ("Save",   1);
    aw->addButton ("Cancel", 0);

    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([safe, aw] (int result) mutable
        {
            std::unique_ptr<juce::AlertWindow> owned (aw);
            if (safe == nullptr || result != 1) return;

            auto name = owned->getTextEditorContents ("name").trim();
            if (name.isEmpty()) return;

            auto& self = *safe;

            // Built-in names are reserved.
            for (const auto& b : MainComponent::builtInLayouts())
                if (b.name.equalsIgnoreCase (name)) return;

            // Replace any existing custom layout with the same name.
            for (size_t i = 0; i < self.customLayouts.size(); ++i)
                if (self.customLayouts[i].name.equalsIgnoreCase (name))
                {
                    self.customLayouts.erase (self.customLayouts.begin() + (long) i);
                    break;
                }

            self.customLayouts.push_back (self.captureCurrentLayout (name));
            self.activeLayoutName = name;
            self.persistWorkspaceLayouts();
            self.syncMenuBarState();
        }), false);
}

void MainComponent::deleteWorkspaceLayout (const juce::String& name)
{
    for (size_t i = 0; i < customLayouts.size(); ++i)
        if (customLayouts[i].name == name)
        {
            customLayouts.erase (customLayouts.begin() + (long) i);
            break;
        }

    if (activeLayoutName == name)
        activeLayoutName = {};

    persistWorkspaceLayouts();
    syncMenuBarState();
}

void MainComponent::persistWorkspaceLayouts()
{
    auto* s = audioEngine.getUserSettings();
    if (s == nullptr) return;

    juce::XmlElement root ("Workspaces");
    for (const auto& l : customLayouts)
    {
        l.addTo (*root.createNewChildElement ("Layout"));
    }

    // Not under the key v0.5.6 uses, so that version still finds its own.
    s->setValue ("workspaces", root.toString());
    s->setValue ("activeWorkspaceLayout", activeLayoutName);
    s->saveIfNeeded();
}

void MainComponent::loadWorkspaceLayouts()
{
    customLayouts.clear();

    auto* s = audioEngine.getUserSettings();
    if (s == nullptr) return;

    // Workspaces saved by v0.5.6 or earlier are converted until any are saved here.
    const auto xmlStr = s->containsKey ("workspaces") ? s->getValue ("workspaces") : s->getValue ("workspaceLayouts");
    if (xmlStr.isNotEmpty())
    {
        if (auto xml = juce::XmlDocument::parse (xmlStr))
        {
            for (auto* e : xml->getChildIterator())
            {
                if (! e->hasTagName ("Layout")) continue;

                WorkspaceLayout l;
                l.name = e->getStringAttribute ("name");
                if (e->getFirstChildElement() != nullptr)
                {
                    l = WorkspaceLayout::fromParent (*e);
                    if (! l.layout) continue;   // damaged
                }
                else
                    l.layout = Aerion::Workspace::Layout::fromLegacy ({
                        e->getIntAttribute ("inspectorCollapsed", 0) != 0,
                        e->getIntAttribute ("browserCollapsed", 0) != 0,
                        e->getIntAttribute ("mixerDetached", 0) != 0,
                        e->getIntAttribute ("bottomPanel", 0) == 1,
                        e->getIntAttribute ("mixerHeight", 320),
                        e->getIntAttribute ("insertRackShown", 0) != 0 });

                if (l.name.isNotEmpty())
                    customLayouts.push_back (l);
            }
        }
    }

    activeLayoutName = s->getValue ("activeWorkspaceLayout");
}

bool MainComponent::projectHasUnsavedChanges() const
{
    // Aerion's flag covers edits made through AudioEngineManager; Tracktion's
    // covers every undoable Edit change, including direct ones such as clip
    // drags in the Timeline. Either means the project needs saving.
    return hasUnsavedChanges || audioEngine.hasUnsavedEdits();
}

void MainComponent::markProjectClean()
{
    hasUnsavedChanges = false;
    autoSaveNeeded = true;
    audioEngine.markEditSaved();
}

void MainComponent::editStateChanged()
{
    hasUnsavedChanges = true;
    refreshFromEngine();
}

void MainComponent::engineStatusChanged()
{
    refreshFromEngine();
}

void MainComponent::focusNextPane()
{
    juce::Array<juce::Component*> panes { &toolbar, &timeline, &mixer, &transport };

    for (int i = panes.size(); --i >= 0;)
        if (! panes[i]->isShowing())
            panes.remove (i);

    if (panes.isEmpty())
        return;

    auto* focused = juce::Component::getCurrentlyFocusedComponent();
    int current = -1;

    for (int i = 0; i < panes.size(); ++i)
        if (focused != nullptr && (panes[i] == focused || panes[i]->isParentOf (focused)))
            current = i;

    auto* next = panes[(current + 1) % panes.size()];

    if (next == &mixer)
        mixer.focusFirstStrip();
    else
        next->grabKeyboardFocus(); // a pane that does not take focus itself passes it to its first control
}

void MainComponent::pluginWindowBlocked (const juce::String& pluginName, bool plainControlsOpened)
{
    juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::InfoIcon, "Window Not Opened",
        "On Linux, the windows of iZotope plugins can freeze Aerion, so it does not open them.\n\n"
        + (plainControlsOpened ? "You can change the settings of " + pluginName + " with these plain controls instead."
                               : pluginName + " has no settings that Aerion can show instead. It still runs with the settings it has."));
}

void MainComponent::pluginFaulted (const juce::String& pluginName, PluginFaultMonitor::Stage stage,
                                   const juce::String& reason)
{
    if (stage == PluginFaultMonitor::Stage::processEnded)
    {
        // Every copy of the plugin ran in that process: one message for all.
        const auto now = juce::Time::getMillisecondCounter();
        if (pluginName == lastEndedPlugin && now - lastEndedPluginTime < 2000)
            return;
        lastEndedPlugin = pluginName;
        lastEndedPluginTime = now;

        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Plugin Stopped",
            pluginName + " is a Windows plugin, and the program it runs in has ended.\n\n"
            "Aerion switched the plugin off, so the rest of your session keeps playing. "
            "Your project still saves, with the settings this plugin had when it was last saved. "
            "To use the plugin again, save, restart Aerion and turn it back on.");
        return;
    }

    const auto what = pluginName + " crashed while " + PluginFaultMonitor::describeStage (stage)
                    + " (" + reason + ").\n\n";

    if (stage == PluginFaultMonitor::Stage::processing)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Plugin Crashed",
            what + "Aerion caught the crash and bypassed the plugin, so the rest of your session keeps playing. "
            "Save your project, then restart Aerion before turning the plugin back on: "
            "after a crash its state may be damaged.");
        return;
    }

    juce::String saved;

    if (stage == PluginFaultMonitor::Stage::savingState)
        saved = "Your project still saves, with the settings this plugin had when it was last saved. ";

    juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon, "Plugin Crashed",
        what + "Aerion caught the crash and switched the plugin off for the rest of this session. "
        + saved + "Restart Aerion to use it again.");
}

void MainComponent::refreshFromEngine()
{
    AERION_PROFILE_SCOPE ("MainComponent::editStateChanged");

    const auto syncStartMs = juce::Time::getMillisecondCounterHiRes();

    updateTitleBar();
    projectData.syncWithEngine (audioEngine.getEdit());
    updateClipPitch();
    const auto syncElapsedMs = juce::Time::getMillisecondCounterHiRes() - syncStartMs;
    if (syncElapsedMs > 8.0)
        juce::Logger::writeToLog ("Performance: editStateChanged sync/UI took "
                                  + juce::String (syncElapsedMs, 1) + " ms");

    syncToolbarFromEngine();
    syncMenuBarState();

    auto selected = timeline.getSelectedTracks();
    // Any change in the project comes by here, so the track being worked on must
    // stay: the master, which is never in the timeline selection, or the one
    // clicked last of several.
    auto* shown = inspector.selectedTrack;
    auto* master = audioEngine.getMasterTrack();
    if (shown != nullptr && ((shown == master && selected.isEmpty()) || selected.contains (shown)))
        syncInspectorToTrack (shown);
    else
        syncInspectorToTrack (selected.isEmpty() ? nullptr : selected[0]);

    browser.refresh();
    mixer.repaint();
    timeline.repaint();
    transport.repaint();
}

void MainComponent::valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i)
{
    if (i == IDs::snapEnabled)
    {
        toolbar.snapEnabled = v.getProperty (i);
        toolbar.repaint();
    }
    else if (i == IDs::snapInterval)
    {
        toolbar.snapInterval = v.getProperty (i);
        toolbar.repaint();
    }
    else if (i == IDs::snapAdaptive)
    {
        toolbar.snapAdaptive = (bool) v.getProperty (i);
        toolbar.repaint();
    }
    else if (i == IDs::quantizeInterval)
    {
        toolbar.quantizeInterval = v.getProperty (i);
        toolbar.repaint();
    }
    else if (i == IDs::quantizeStrength || i == IDs::quantizeSwing || i == IDs::humanizeAmount)
    {
        (i == IDs::quantizeStrength ? toolbar.quantizeStrength : i == IDs::quantizeSwing ? toolbar.quantizeSwing : toolbar.humanizeAmount) = v.getProperty (i);
        toolbar.repaint();
    }
    else if (i == IDs::autoCrossfadeEnabled)
    {
        toolbar.autoCrossfadeEnabled = (bool) v.getProperty (i);
        toolbar.repaint();
    }

    // Reactive synchronization: Tracktion Engine -> ProjectData
    if (v.hasType (tracktion::IDs::TRACK) || v.hasType (tracktion::IDs::FOLDERTRACK))
    {
        auto trackID = v.getProperty (tracktion::IDs::id).toString();
        auto trackTree = projectData.getTrackTree (trackID);
        
        if (trackTree.isValid())
        {
            if (i == tracktion::IDs::mute)
                trackTree.setProperty (IDs::mute, v.getProperty(i), nullptr);
            else if (i == tracktion::IDs::solo)
                trackTree.setProperty (IDs::solo, v.getProperty(i), nullptr);
            else if (i == tracktion::IDs::name)
                trackTree.setProperty (IDs::name, v.getProperty(i), nullptr);
        }

        // The Mixer draws names straight from the engine; repaint it even for
        // tracks ProjectData does not mirror.
        if (i == tracktion::IDs::name)
            mixer.repaint();
        else if (i == tracktion::IDs::colour)
            trackColoursChanged();
    }
    else if (v.hasType (tracktion::IDs::PLUGIN))
    {
        if (auto* p = audioEngine.getPluginFor (v))
        {
            if (auto* vp = dynamic_cast<tracktion::VolumeAndPanPlugin*> (p))
            {
                if (auto* t = vp->getOwnerTrack())
                {
                    auto trackID = t->itemID.toString();
                    auto trackTree = projectData.getTrackTree (trackID);
                    if (trackTree.isValid())
                    {
                        if (i == tracktion::IDs::volume)
                        {
                            // Tracktion stores fader position values, not raw gain.
                            // Convert using the native Tracktion formula: db = 20*ln(pos) + 6
                            float nativeVal = v.getProperty (i);
                            float db = (nativeVal > 0.0f) ? (20.0f * std::log (nativeVal)) + 6.0f : -100.0f;
                            trackTree.setProperty (IDs::level, db, nullptr);
                        }
                        else if (i == tracktion::IDs::pan)
                            trackTree.setProperty (IDs::pan, vp->panParam->getCurrentValue(), nullptr);
                    }
                }
            }
        }
    }
}

void MainComponent::closeEmbeddedPianoRoll()
{
    if (embeddedPianoRoll != nullptr)
    {
        removeChildComponent (embeddedPianoRoll.get());
        embeddedPianoRoll.reset();
    }

    if (embeddedPitch != nullptr)
    {
        removeChildComponent (embeddedPitch.get());
        embeddedPitch.reset();
    }

    embeddedClip = nullptr;
    embeddedClipWatch.reset();   // last: it keeps the clip and its track alive
}

PianoRollWindow* MainComponent::findPianoRollWindow (const tracktion::MidiClip& clip) const
{
    for (auto& w : pianoRollWindows)
        if (w->getClip() == &clip)
            return w.get();
    return nullptr;
}

void MainComponent::openPianoRollWindow (tracktion::MidiClip& clip)
{
    if (auto* open = findPianoRollWindow (clip))
    {
        open->bringForward();
        return;
    }

    auto window = std::make_unique<PianoRollWindow> (clip, audioEngine.getEdit(), projectData, audioEngine);
    auto* w = window.get();
    w->onClose = [this, w] { closePianoRollWindow (w, false); };
    w->onUnhandledKey = [this] (const juce::KeyPress& key) { return keyPressedInPanelWindow (key); };
    w->getEditor()->setDetachHandler ([this, safeWindow = juce::Component::SafePointer<PianoRollWindow> (w)]
    {
        // Later: this runs inside the editor's own button click.
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), safeWindow]
        {
            if (safe != nullptr && safeWindow != nullptr)
                safe->closePianoRollWindow (safeWindow.getComponent(), true);
        });
    });
    w->getEditor()->onOpenClip = [this, safeWindow = juce::Component::SafePointer<PianoRollWindow> (w)] (tracktion::MidiClip& other)
    {
        openPianoRollWindow (other);
        if (safeWindow != nullptr) closePianoRollWindow (safeWindow.getComponent(), false);
    };
    pianoRollWindows.push_back (std::move (window));
}

void MainComponent::closePianoRollWindow (PianoRollWindow* window, bool dock)
{
    auto it = std::find_if (pianoRollWindows.begin(), pianoRollWindows.end(),
                            [window] (auto& w) { return w.get() == window; });
    if (it == pianoRollWindows.end())
        return;

    auto* clip = window->getClip();
    tracktion::Clip::Ptr keepAlive (clip);
    pianoRollWindows.erase (it);

    if (dock && clip != nullptr && timeline.onMidiClipDoubleClicked)
    {
        timeline.onMidiClipDoubleClicked (*clip);
    }
}

void MainComponent::closeAllPianoRolls()
{
    closeEmbeddedPianoRoll();
    pianoRollWindows.clear();
    pitchWindows.clear();
}

//== Pitch Editor ==============================================================
void MainComponent::setUpPitchEditing()
{
    clipPitch.getEdit = [this] { return &audioEngine.getEdit(); };
    clipPitch.onSourceChanged = [this] (tracktion::WaveAudioClip& clip)
    {
        audioEngine.forgetThumbnail (clip);
        timeline.repaint();
    };
    clipPitch.onProgress = [this] { updateJobChip(); };
    clipPitch.onProblem = [] (const juce::String& problem)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Pitch Editor",
            "The sound of the pitch edits could not be made. " + problem + "\n\nThe clip plays as it did before.");
    };
    audioEngine.soundIsUpdating = [this] { return clipPitch.isUpdating(); };
    timeline.onPitchCommand = [this] (tracktion::WaveAudioClip& clip, const juce::String& id)
    {
        if (id != "clip.pitchEdits")
        {
            openPitchEditor (clip, id == "clip.correctPitch");
            return;
        }
        auto& um = audioEngine.getUndoManager();
        Aerion::UndoStep::begin (um, "Pitch Edits On / Off");
        Aerion::AI::ClipPitch::setOn (clip, ! Aerion::AI::ClipPitch::isOn (clip), &um);
        updateClipPitch();
    };
}

/** After anything that can change what a clip should play: edits, undo, a load. */
void MainComponent::updateClipPitch()
{
    analysisCache.setProjectFolder (currentProjectFile.existsAsFile() ? currentProjectFile.getParentDirectory() : juce::File());
    clipPitch.update();
}

void MainComponent::openPitchEditor (tracktion::WaveAudioClip& clip, bool correct)
{
    if (const auto why = Aerion::AI::ClipPitch::problemWith (clip); why.isNotEmpty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Pitch Editor", why);
        return;
    }
    updateClipPitch();

    PitchEditor* editor = nullptr;
    for (auto& w : pitchWindows)
        if (&w.window->getEditor().getClip() == &clip)
        {
            w.window->bringForward();
            editor = &w.window->getEditor();
        }

    if (editor == nullptr)
    {
        if (embeddedPitch == nullptr || &embeddedPitch->getClip() != &clip)
        {
            closeEmbeddedPianoRoll();
            embeddedClipWatch = std::make_unique<PianoRollClipWatch> (clip, [this]
            {
                closeEmbeddedPianoRoll();
                workspace.layout.setActive (Panel::mixer);
                resized();
            });
            embeddedPitch = std::make_unique<PitchEditor> (clip, audioEngine, clipPitch);
            addAndMakeVisible (*embeddedPitch);
            embeddedPitch->onDetachRequested = [this]
            {
                // Later: this runs inside the editor's own button click.
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
                {
                    if (safe != nullptr && safe->embeddedPitch != nullptr)
                        safe->setPanelInWindow (Panel::pianoRoll, true);
                });
            };
        }
        workspace.layout.reveal (Panel::pianoRoll);
        resized();
        editor = embeddedPitch.get();
    }
    editor->grabKeyboardFocus();
    if (correct)
        editor->showCorrectPitch();
}

PitchEditor* MainComponent::openPitchWindow (tracktion::WaveAudioClip& clip)
{
    PitchWindow w;
    w.window = std::make_unique<PitchEditorWindow> (clip, audioEngine, clipPitch);
    auto* window = w.window.get();
    window->onClose = [this, window] { closePitchWindow (window, false); };
    window->onUnhandledKey = [this] (const juce::KeyPress& key) { return keyPressedInPanelWindow (key); };
    window->getEditor().onDetachRequested = [this, safeWindow = juce::Component::SafePointer<PitchEditorWindow> (window)]
    {
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this), safeWindow]
        {
            if (safe != nullptr && safeWindow != nullptr) safe->closePitchWindow (safeWindow.getComponent(), true);
        });
    };
    window->getEditor().resized();   // its Dock button
    w.watch = std::make_unique<PianoRollClipWatch> (clip, [this, window] { closePitchWindow (window, false); });
    pitchWindows.push_back (std::move (w));
    return &window->getEditor();
}

void MainComponent::closePitchWindow (PitchEditorWindow* window, bool dock)
{
    const auto it = std::find_if (pitchWindows.begin(), pitchWindows.end(), [window] (auto& w) { return w.window.get() == window; });
    if (it == pitchWindows.end())
        return;
    auto& clip = window->getEditor().getClip();
    tracktion::Clip::Ptr keepAlive (&clip);
    {
        auto closing = std::move (*it);   // the watch goes last: it holds the clip's track
        pitchWindows.erase (it);
        closing.window.reset();
    }
    if (dock)
        openPitchEditor (clip);
}

void MainComponent::trackColoursChanged()
{
    timeline.repaint();
    mixer.repaint();
    inspector.repaint();
    insertBar.repaint();
    if (pluginOverviewWindow != nullptr)
        pluginOverviewWindow->getRack().repaint();
}


