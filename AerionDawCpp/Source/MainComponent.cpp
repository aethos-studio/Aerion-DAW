#include "MainComponent.h"
#include "UI/GlobalKeys.h"
#include "UI/Dialogs.h"
#include "CrashReporter.h"

namespace te = tracktion;

MainComponent::MainComponent()
{
    const auto ctorStartMs = juce::Time::getMillisecondCounterHiRes();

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
    addAndMakeVisible (mixerResizer);
    addAndMakeVisible (inspectorToggle);
    addAndMakeVisible (browserToggle);

    inspectorToggle.onClick = [this] {
        toolbar.inspectorVisible = !inspectorToggle.collapsed;
        toolbar.repaint();
        resized(); 
    };
    browserToggle.onClick   = [this] {
        toolbar.browserVisible = !browserToggle.collapsed;
        toolbar.repaint();
        resized(); 
    };

    toolbar.onToggleInspector = [this] {
        inspectorToggle.collapsed = !toolbar.inspectorVisible;
        resized();
    };

    toolbar.onToggleBrowser = [this] {
        browserToggle.collapsed = !toolbar.browserVisible;
        resized();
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
    });

    // Defer plugin scan so the main window can appear before the cache load
    // and disk scan starts. The scan runs on a background thread and fires
    // onScanFinished / broadcastChange when done.
    if (audioEngine.shouldRunStartupScan())
        juce::MessageManager::callAsync ([this] { audioEngine.scanPlugins(); });

    // Plugins: add only by dragging from the Browser onto a track header or mixer strip
    // (Browser::mouseDrag). Single-click no longer inserts onto the selection.

    browser.onRescanRequested = [this] { audioEngine.scanPlugins(); browser.repaint(); };

    // The insert bar: its own panel at the bottom, sized as the user left it.
    // It starts hidden each time Aerion opens. The INSERTS tab toggles it.
    addChildComponent (insertBar);
    addChildComponent (insertBarResizer);
    insertBar.onOpenOverviewWindow = [this] { showPluginOverview(); };

    mixer.onRackShownChanged = [this] (bool shown)
    {
        if (insertBarDetached && pluginOverviewWindow != nullptr)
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
    transport.onShowPluginOverview = [this] { showPluginOverview(); };
    transport.onShowTimecodeSettings = [this] { showSyncWindow(); };
    transport.getChannelName = [this]
    {
        auto* t = inspector.selectedTrack;
        return t == nullptr ? juce::String()
             : t == audioEngine.getMasterTrack() ? juce::String ("Master") : t->getName();
    };
    menuBar.onShowPluginOverview = [this] { showPluginOverview(); };

    mixer.onDetachRequested = [this] {
        if (mixer.detached) reattachMixer();
        else                detachMixer();
    };

    browser.onFilePicked = [this] (const juce::File& f) {
        // Selection only for preview/picking; do nothing on single click besides what Browser already does
    };

    browser.onFileDoubleClicked = [this] (const juce::File& f) {
        auto sel = timeline.getSelectedTracks();
        tracktion::AudioTrack* targetTrack = nullptr;
        if (! sel.isEmpty())
            targetTrack = dynamic_cast<tracktion::AudioTrack*> (sel[0]);

        double pos = audioEngine.getTransportPosition();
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
    };

    driveClient.onFileDownloaded = [this] (const juce::File& f) {
        audioEngine.importAudioFile (f);
        timeline.repaint();
        mixer.repaint();
    };

    browser.setDriveClient (&driveClient);

    toolbar.onToggleSnap = [this] {
        projectData.getProjectTree().setProperty (IDs::snapEnabled, ! (bool)projectData.getProjectTree().getProperty (IDs::snapEnabled), nullptr);
    };

    toolbar.onSnapIntervalChanged = [this] (double interval) { setGrid (interval, false); };
    toolbar.onAdaptiveGridChosen  = [this] { setGrid (0.0, true); };
    toolbar.onQuantizeIntervalChanged = [this] (double interval)
    {
        projectData.getProjectTree().setProperty (IDs::quantizeInterval, interval, nullptr);
    };
    toolbar.onQuantize         = [this] { quantizeSelection(); };
    toolbar.onUndo             = [this] { audioEngine.undo(); };
    toolbar.onRedo             = [this] { audioEngine.redo(); };
    toolbar.onToggleRipple     = [this] { toggleRippleEdit(); };
    toolbar.onToggleAutomation = [this] { timeline.toggleAllAutomation(); };
    toolbar.onZoomToProject    = [this] { timeline.fitProject(); };
    toolbar.onZoomToLoop       = [this]
    {
        if (! timeline.zoomToLoopRange())
            showHintFor ("NO LOOP RANGE", "Alt-click the ruler and drag to make a loop range first.");
    };

    toolbar.onToggleAutoCrossfade = [this]
    {
        auto& tree = projectData.getProjectTree();
        tree.setProperty (IDs::autoCrossfadeEnabled,
                          ! (bool) tree.getProperty (IDs::autoCrossfadeEnabled, true),
                          nullptr);
    };

    toolbar.onToggleMetronome = [this] {
        audioEngine.toggleMetronome();
    };

    toolbar.onShowMetronomeSettings = [this] {
        auto popup = std::make_unique<MetronomeSettingsPopup> (audioEngine);
        popup->onOpenAudioSettings = [this] { showAudioSettings(); };
        auto bounds = toolbar.localAreaToGlobal (toolbar.getClickBtnBounds());
        juce::CallOutBox::launchAsynchronously (std::move (popup), bounds, this);
    };

    toolbar.onToolChanged = [this] (EditTool t) { setActiveTool (t); };

    toolbar.onPunchChanged   = [this] (bool on)   { audioEngine.setPunchEnabled (on); };
    toolbar.onPdcChanged     = [this] (bool on)   { audioEngine.setLatencyCompensationEnabled (on); };
    toolbar.onCountInChanged = [this] (int bars)  { audioEngine.setCountInMode (bars); };

    menuBar.recentProjects   = &audioEngine.getRecentProjects();
    menuBar.onNew      = [this] { createNewProject(); };
    menuBar.onSaveAsTemplate      = [this] { saveProjectAsTemplate(); };
    menuBar.onShowTemplatesFolder = [this]
    {
        auto folder = audioEngine.getTemplatesFolder();
        folder.createDirectory();
        folder.revealToUser();
    };
    menuBar.onToggleMidiLearn     = [this] { audioEngine.setMidiLearnActive (! audioEngine.isMidiLearnActive()); };
    menuBar.onShowMidiMappings    = [this] { showMidiMappings(); };
    menuBar.onShowControlSurfaces = [this] { showControlSurfaces(); };
    menuBar.onShowLocalAIModels   = [this] { showModelManager(); };
    menuBar.onShowTimecodeSync    = [this] { showSyncWindow(); };
    menuBar.onRulerTimecodeChanged = [this] (bool showTimecode)
    {
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("rulerTimecode", showTimecode);
        timeline.setRulerShowsTimecode (showTimecode);
        syncMenuBarState();
    };
    if (auto* s = audioEngine.getUserSettings())
        timeline.setRulerShowsTimecode (s->getBoolValue ("rulerTimecode", false));
    menuBar.onToggleSuggestLoopTempo = [this]
    {
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("suggestLoopTempo", ! isLoopTempoSuggestionOn());
        syncMenuBarState();
    };
    menuBar.onShowLoudnessMeter   = [this] { showLoudnessMeter(); };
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

    menuBar.onSaveTrackAsTemplate = [this]
    {
        auto sel = timeline.getSelectedTracks();
        if (! sel.isEmpty()) saveTrackAsTemplate (sel[0]);
    };
    menuBar.onInsertTrackTemplate = [this] (juce::File file) { insertTrackTemplate (file); };
    menuBar.onShowTrackTemplatesFolder = [this]
    {
        auto folder = audioEngine.getTrackTemplatesFolder();
        folder.createDirectory();
        folder.revealToUser();
    };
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
    menuBar.onOpen     = [this] { openProject(); };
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
    menuBar.onClearRecent   = [this] { audioEngine.clearRecentProjects(); };
    menuBar.onCollectSaveAs = [this] { collectAndSaveAs(); };
    menuBar.onSave     = [this] { saveProject(); };
    menuBar.onSaveAs   = [this] { saveProjectAs(); };
    menuBar.onImport   = [this] { importAudioFile(); };
    menuBar.onExportMixdown = [this] { exportMixdown(); };
    menuBar.onSettings = [this] { showAudioSettings(); };

   #if JUCE_MAC
    // Mac users expect the menus at the top of the screen, with About, Check
    // for Updates and Settings in the application menu.
    menuBar.inMacMenuBar = true;
    menuBar.keymap = &audioEngine.getKeymap();   // the application menu's Settings shortcut
    menuBar.setVisible (false);
    systemMenuBar = std::make_unique<DAWMenuBar::SystemMenuBar> (menuBar);
    const auto applicationMenu = systemMenuBar->applicationMenuItems();
    juce::MenuBarModel::setMacMainMenu (systemMenuBar.get(), &applicationMenu);
   #endif

    menuBar.onUndo = [this] { audioEngine.undo(); };
    menuBar.onRedo = [this] { audioEngine.redo(); };
    menuBar.onCopyClips      = [this] { copySelectedClips(); };
    menuBar.onCutClips       = [this] { cutSelectedClips(); };
    menuBar.onPasteClips     = [this] { pasteClipsAtPlayhead(); };
    menuBar.onDuplicateClips = [this] { duplicateSelectedClips(); };

    menuBar.onToggleMetronome       = [this] { audioEngine.toggleMetronome(); syncToolbarFromEngine(); transport.repaint(); };
    menuBar.onShowMetronomeSettings = [this] {
        auto popup = std::make_unique<MetronomeSettingsPopup> (audioEngine);
        popup->onOpenAudioSettings = [this] { showAudioSettings(); };
        juce::CallOutBox::launchAsynchronously (std::move (popup), menuBar.getScreenBounds(), this);
    };
    menuBar.onToggleSnap = [this] {
        projectData.getProjectTree().setProperty (IDs::snapEnabled,
            ! (bool) projectData.getProjectTree().getProperty (IDs::snapEnabled), nullptr);
    };
    menuBar.onSnapIntervalChanged = [this] (double v) { setGrid (v, false); };
    menuBar.onAdaptiveGridChosen  = [this] { setGrid (0.0, true); };
    menuBar.onCountInChanged = [this] (int bars) {
        audioEngine.setCountInMode (bars);
        syncToolbarFromEngine();
    };

    menuBar.onAddAudioTrack  = [this] { audioEngine.addAudioTrack();   timeline.repaint(); mixer.repaint(); };
    menuBar.onAddMidiTrack   = [this] { audioEngine.addMidiTrack();    timeline.repaint(); mixer.repaint(); };
    menuBar.onAddFolderTrack = [this] { audioEngine.addFolderTrack(); audioEngine.syncFolderRouting(); timeline.repaint(); mixer.repaint(); };
    menuBar.onDeleteTrack    = [this] {
        timeline.deleteTracks (timeline.getSelectedTracks());
        syncInspectorToTrack (nullptr);
        timeline.repaint(); mixer.repaint();
    };
    menuBar.onToggleTrackArm  = [this] {
        auto sel = timeline.getSelectedTracks();
        if (sel.isEmpty()) return;
        auto* t = sel[0];
        audioEngine.setTrackArmed (t, ! audioEngine.isTrackArmed (t));
        syncInspectorToTrack (t);
        timeline.repaint();
    };
    menuBar.onToggleTrackMute = [this] {
        auto sel = timeline.getSelectedTracks();
        if (! sel.isEmpty()) { audioEngine.toggleTrackMute (sel[0]); timeline.repaint(); }
    };
    menuBar.onToggleTrackSolo = [this] {
        auto sel = timeline.getSelectedTracks();
        if (! sel.isEmpty()) { audioEngine.toggleTrackSolo (sel[0]); timeline.repaint(); }
    };

    menuBar.onNudgeLeft  = [this] { nudgeOrTrimClip (false, -1.0); };
    menuBar.onNudgeRight = [this] { nudgeOrTrimClip (false,  1.0); };
    menuBar.onTrimLeft   = [this] { nudgeOrTrimClip (true,  -1.0); };
    menuBar.onTrimRight  = [this] { nudgeOrTrimClip (true,   1.0); };
    menuBar.onDeleteEvent = [this] {
        timeline.deleteSelectedClips();
        syncMenuBarState();
    };

    menuBar.onRescanPlugins = [this] { audioEngine.scanPlugins(); browser.repaint(); };
    menuBar.onTogglePdc     = [this] {
        audioEngine.setLatencyCompensationEnabled (! audioEngine.isLatencyCompensationEnabled());
        syncToolbarFromEngine();
    };

    menuBar.onToggleAutoCrossfade = [this]
    {
        auto& tree = projectData.getProjectTree();
        tree.setProperty (IDs::autoCrossfadeEnabled,
                          ! (bool) tree.getProperty (IDs::autoCrossfadeEnabled, true),
                          nullptr);
    };

    menuBar.onToggleAutomationFollowsClips = [this]
    {
        audioEngine.setAutomationFollowsClips (! audioEngine.isAutomationFollowingClips());
        syncMenuBarState();
    };

    menuBar.onAutoCrossfadeMaxChanged = [this] (int ms)
    {
        auto& tree = projectData.getProjectTree();
        tree.setProperty (IDs::autoCrossfadeMaxMs, ms, nullptr);
    };

    menuBar.onPlay      = [this] { if (audioEngine.isPlaying()) audioEngine.stop(); else audioEngine.play(); transport.repaint(); };
    menuBar.onStop      = [this] { audioEngine.stop(); transport.repaint(); };
    menuBar.onRecord    = [this] { audioEngine.record(); transport.repaint(); };
    menuBar.onGoToStart = [this] {
        bool wasPlaying = audioEngine.isPlaying();
        audioEngine.setTransportPosition (0.0);
        timeline.scrollViewToBarOne();
        if (wasPlaying)
            audioEngine.play();
        timeline.repaint();
        transport.repaint();
    };
    menuBar.onGoToEnd = [this] {
        audioEngine.setTransportPosition (audioEngine.getEdit().getLength().inSeconds());
        timeline.repaint();
        transport.repaint();
    };
    menuBar.onViewAction = [this] (const juce::String& id) {
        if      (id == "view.zoomIn")          timeline.zoomHorizontallyBy (1.25);
        else if (id == "view.zoomOut")         timeline.zoomHorizontallyBy (0.8);
        else if (id == "view.zoomInVertical")  timeline.zoomVerticallyBy (1.25);
        else if (id == "view.zoomOutVertical") timeline.zoomVerticallyBy (0.8);
        else if (id == "view.fitProject")      timeline.fitProject();
        else if (id == "view.fitTracks")       timeline.fitAllTracks();
        else if (id == "view.zoomToLoop")      timeline.zoomToLoopRange();
    };
    menuBar.onToggleLoop  = [this] { audioEngine.toggleLoop(); transport.repaint(); };
    timeline.onToggleLoop = [this] { audioEngine.toggleLoop(); transport.repaint(); syncMenuBarState(); };
    menuBar.onTogglePunch = [this] {
        audioEngine.setPunchEnabled (! audioEngine.isPunchEnabled());
        syncToolbarFromEngine();
    };
    menuBar.onToggleFollowPlayback = [this] { setFollowPlayback (! timeline.isFollowingPlayback()); };
    toolbar.onToggleFollowPlayback = [this] { setFollowPlayback (toolbar.followPlayback); };

    menuBar.onToggleInspector = [this] {
        inspectorToggle.collapsed = ! inspectorToggle.collapsed;
        toolbar.inspectorVisible  = ! inspectorToggle.collapsed;
        toolbar.repaint();
        resized();
    };
    menuBar.onToggleBrowser = [this] {
        browserToggle.collapsed = ! browserToggle.collapsed;
        toolbar.browserVisible  = ! browserToggle.collapsed;
        toolbar.repaint();
        resized();
    };
    menuBar.onToggleMixerDetach = [this] {
        if (mixer.detached) reattachMixer();
        else                detachMixer();
    };
    menuBar.onApplyWorkspace  = [this] (juce::String n) { applyWorkspaceLayoutByName (n); };
    menuBar.onSaveWorkspace   = [this] { saveCurrentWorkspaceLayout(); };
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
    menuBar.onShowKeyboardShortcuts = [this] {
        KeyboardShortcutsDialog::launch (audioEngine.getKeymap(), audioEngine.getUserSettings());
    };

    menuBar.onCheckForUpdates        = [this] { updater.checkNow(); };
    menuBar.onAutoUpdateCheckChanged = [this] (bool on) { updater.setAutoCheckEnabled (on); };
    updater.onInstallRequested       = [this] { requestQuit(); };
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
    timeline.onImportFiles = [this] (const juce::Array<juce::File>& dropped,
                                      tracktion::AudioTrack* targetTrack,
                                      double insertTime)
    {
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
    };

    // A plugin dropped on a track (its header or its clips) or on a mixer strip,
    // from the Browser's Plugins tab. With the insert bar showing, that track
    // is selected and the plugin opens in the bar; otherwise in its own window.
    auto addDroppedPlugin = [this] (tracktion::Track* track, const juce::PluginDescription& desc)
    {
        auto p = audioEngine.addPluginToTrack (track, desc);
        if (p == nullptr)
            return;

        if (insertBarShown && AudioEngineManager::getInsertDevices (track).contains (p.get()))
        {
            syncInspectorToTrack (track);
            insertBar.selectPlugin (p.get());
        }
        else
        {
            p->showWindowExplicitly();
        }
    };

    timeline.onPluginDroppedOnTrack = [this, addDroppedPlugin] (tracktion::Track* track,
                                                                 const juce::PluginDescription& desc)
    {
        addDroppedPlugin (track, desc);
        timeline.repaint();
    };

    mixer.onPluginDroppedOnStrip = [this, addDroppedPlugin] (tracktion::Track* track,
                                                              const juce::PluginDescription& desc)
    {
        addDroppedPlugin (track, desc);
        mixer.repaint();
    };

    timeline.onTrackSelected = [this] (tracktion::Track* track)
    {
        syncInspectorToTrack (track);
    };

    timeline.onClipSelected = [this] (tracktion::Clip* clip)
    {
        inspector.setSelectedClip (clip);
    };

    timeline.onSaveTrackAsTemplate = [this] (tracktion::Track* t) { saveTrackAsTemplate (t); };
    mixer.onSaveTrackAsTemplate    = [this] (tracktion::Track* t) { saveTrackAsTemplate (t); };

    mixer.onStripSelected = [this] (tracktion::Track* track)
    {
        if (track != inspector.selectedTrack)
            syncInspectorToTrack (track);
    };

    timeline.onSelectionChanged = [this] (juce::Array<tracktion::Track*> tracks)
    {
        audioEngine.setSelectedTracks (tracks);
    };

    // Initialize auto-save interval from settings
    autoSaveIntervalMs = audioEngine.getAutoSaveIntervalMins() * 60 * 1000;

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

    // Tab buttons for bottom panel (Mixer / Piano Roll / Console switcher)
    addAndMakeVisible (tabMixer);
    addAndMakeVisible (tabPianoRoll);
    addAndMakeVisible (tabInserts);
    addChildComponent (pianoRollEmpty);
    pianoRollEmpty.newClipBtn.onClick = [this] { createMidiClipOnSelectedTrack(); };

    auto setupTab = [](juce::TextButton& btn) {
        btn.setColour (juce::TextButton::buttonColourId,    Theme::surface);
        btn.setColour (juce::TextButton::buttonOnColourId,  Theme::active.withAlpha (0.25f));
        btn.setColour (juce::TextButton::textColourOnId,    Theme::active);
        btn.setColour (juce::TextButton::textColourOffId,   Theme::textMuted);
    };
    setupTab (tabMixer);
    setupTab (tabPianoRoll);
    setupTab (tabInserts);
    tabInserts.setTooltip ("Show or hide the insert bar: the selected track's plugins, working, at the bar's size");
    tabMixer.setTooltip ("Mixer. Click again to fold the panel away");
    tabInserts.onClick = [this]
    {
        if (insertBarDetached && pluginOverviewWindow != nullptr)
            pluginOverviewWindow->bringForward();   // detached: bring its window forward
        else
            setInsertBarShown (! insertBarShown);
    };

    // The shown tab clicked again folds the panel away, leaving the insert bar.
    auto showPanel = [this] (BottomPanel panel)
    {
        // The Mixer in its own window: its tab brings that forward.
        if (panel == BottomPanel::Mixer && mixerWindow != nullptr)
        {
            bringMixerWindowForward();
            return;
        }

        bottomPanelCollapsed = bottomPanel == panel && ! bottomPanelCollapsed;
        bottomPanel = panel;
        resized();
    };
    tabMixer.onClick   = [showPanel] { showPanel (BottomPanel::Mixer); };
    tabPianoRoll.onClick = [this] { showPianoRollTab (true); };

    timeline.onAnalyseClip  = [this] (tracktion::Clip& clip, const juce::String& action) { analyseClip (clip, action); };
    assistant.confirm = [] (const juce::String& title, const juce::String& message, const juce::String& yes, std::function<void (bool)> done)
    {
        Dialogs::confirm (title, message, yes, "Cancel", std::move (done));
    };
    assistant.onProjectChanged = [this] { refreshFromEngine(); };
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
    menuBar.onShowAssistant  = [this] { showAssistant(); };
    if (auto* settings = audioEngine.getUserSettings())
        ModelManagerWindow::turnedOn = settings->getBoolValue (ModelManagerWindow::turnedOnKey, false);
    offerRefract();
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
            bottomPanel = BottomPanel::PianoRoll;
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
            bottomPanel = BottomPanel::Mixer;
            resized();
        });
        embeddedPianoRoll = std::make_unique<PianoRollEditor> (clip, audioEngine.getEdit(), projectData, audioEngine);
        embeddedPianoRoll->setFollowPlayback (timeline.isFollowingPlayback());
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
                safe->bottomPanel = BottomPanel::Mixer;
                safe->resized();
            });
        });

        bottomPanel = BottomPanel::PianoRoll;
        resized();
        embeddedPianoRoll->grabKeyboardFocus();
    };

    setSize (1400, 860);
    updateTitleBar();

    if (auto* s = audioEngine.getUserSettings())
    {
        graphicsEngine.setChoice (GraphicsEngine::choiceFromInt (s->getIntValue (GraphicsEngine::settingsKey, 0)));
        applyLightweightUi (s->getIntValue (kLightweightUiKey, 0));
        uiSizeChoice = s->getIntValue (UiScale::settingsKey, 0);
        setFollowPlayback (s->getBoolValue (kFollowPlaybackKey, true));
    }

    // Restore the last-used workspace layout (built-in or custom) from settings.
    loadWorkspaceLayouts();
    if (activeLayoutName.isNotEmpty())
        applyWorkspaceLayoutByName (activeLayoutName);
    setInsertBarShown (false);   // the insert bar starts hidden, whatever the layout

    // Playhead, meters and readouts run on the display clock (onDisplayFrame);
    // this timer only handles slow chores such as the auto-save countdown.
    startTimerHz (5);

    updater.checkAfterStartup();

    juce::Logger::writeToLog ("Startup: MainComponent ctor completed in "
                              + juce::String (juce::Time::getMillisecondCounterHiRes() - ctorStartMs, 1)
                              + " ms");
}

MainComponent::~MainComponent()
{
   #if JUCE_MAC
    juce::MenuBarModel::setMacMainMenu (nullptr);
   #endif
    stopTimer();
    audioEngine.onMidiLearnChanged = nullptr;
    midiMappingsWindow = nullptr;
    controlSurfacesWindow = nullptr;
    syncWindow = nullptr;
    modelManagerWindow = nullptr;
    convertToMidiDialog = nullptr;
    loudnessWindow = nullptr;
    pluginOverviewWindow = nullptr;
    closeAllPianoRolls();
    mixerWindow = nullptr;
    assistantWindow = nullptr;
    detachFromObservedEditState();
    projectData.getProjectTree().removeListener (this);
    audioEngine.removeListener (this);
    removeKeyListener (this);
    Aerion::GlobalKeys::remove();
}

bool MainComponent::keyPressed (const juce::KeyPress& key, juce::Component* origin)
{
    auto& km = audioEngine.getKeymap();

    if (embeddedPianoRoll != nullptr && embeddedPianoRoll->isVisible())
    {
        const bool keyCameFromPianoRoll =
            origin == embeddedPianoRoll.get()
            || (origin != nullptr && embeddedPianoRoll->isParentOf (origin))
            || embeddedPianoRoll->hasKeyboardFocus (true);

        if (keyCameFromPianoRoll && embeddedPianoRoll->keyPressed (key))
            return true;
    }

    if (km.matches ("view.nextPane", key)) { focusNextPane(); return true; }
    if (km.matches ("app.settings", key))  { showAudioSettings(); return true; }

    if (km.matches ("edit.undo", key)) { audioEngine.undo(); return true; }
    if (km.matches ("edit.redo", key)) { audioEngine.redo(); return true; }
    if (km.matches ("file.save", key)) { saveProject(); return true; }
    if (km.matches ("file.new",  key)) { if (menuBar.onNew)  menuBar.onNew();  return true; }
    if (km.matches ("file.open", key)) { if (menuBar.onOpen) menuBar.onOpen(); return true; }
    if (km.matches ("transport.record", key)) { audioEngine.record(); transport.repaint(); return true; }

    if (km.matches ("transport.playStop", key))
    {
        if (audioEngine.isPlaying())
            audioEngine.stop();
        else
            audioEngine.play();

        transport.repaint();
        return true;
    }

    // Force a crossfade on the selected clip with any overlapping neighbor.
    if (km.matches ("audio.crossfade", key))
    {
        if ((bool) projectData.getProjectTree().getProperty (IDs::autoCrossfadeEnabled, true))
        {
            if (auto* clip = timeline.selectedClip)
            {
                if (isClipTrackFrozenOrFreezing (audioEngine, clip))
                    return true;

                if (auto* t = clip->getTrack())
                    timeline.applyAutoCrossfadesForTrack (*t);
            }
            timeline.repaint();
            return true;
        }
    }

    const bool nudgeL = km.matches ("clip.nudgeLeft",  key);
    const bool nudgeR = km.matches ("clip.nudgeRight", key);
    const bool trimL  = km.matches ("clip.trimLeft",   key);
    const bool trimR  = km.matches ("clip.trimRight",  key);
    if ((nudgeL || nudgeR || trimL || trimR) && timeline.selectedClip != nullptr)
    {
        nudgeOrTrimClip (trimL || trimR, nudgeL || trimL ? -1.0 : 1.0);
        return true;
    }

    if (km.matches ("transport.follow", key)) { setFollowPlayback (! timeline.isFollowingPlayback()); return true; }

    if (km.matches ("transport.loop", key))      { audioEngine.toggleLoop(); transport.repaint(); syncMenuBarState(); return true; }
    if (km.matches ("transport.metronome", key)) { audioEngine.toggleMetronome(); syncToolbarFromEngine(); syncMenuBarState(); transport.repaint(); return true; }
    if (km.matches ("edit.snap", key))           { if (menuBar.onToggleSnap) menuBar.onToggleSnap(); syncMenuBarState(); return true; }
    if (km.matches ("clip.copy", key))           { copySelectedClips();      return true; }
    if (km.matches ("clip.cut", key))            { cutSelectedClips();       return true; }
    if (km.matches ("clip.paste", key))          { pasteClipsAtPlayhead();   return true; }
    if (km.matches ("clip.duplicate", key))      { duplicateSelectedClips(); return true; }
    if (km.matches ("clip.split", key))          { splitClipsAtPlayhead();   return true; }
    if (km.matches ("clip.detectTempo", key))    { analyseSelectedClip ("clip.detectTempo"); return true; }
    if (km.matches ("clip.detectKey", key))      { analyseSelectedClip ("clip.detectKey");   return true; }
    if (km.matches ("clip.convertToMidi", key))  { analyseSelectedClip ("clip.convertToMidi"); return true; }
    if (km.matches ("clip.separateStems", key))  { analyseSelectedClip ("clip.separateStems"); return true; }
    if (km.matches ("clip.detectChords", key))   { analyseSelectedClip ("clip.detectChords"); return true; }

    if (km.matches ("tool.select", key)) { setActiveTool (EditTool::select); return true; }
    if (km.matches ("tool.razor",  key)) { setActiveTool (EditTool::razor);  return true; }
    if (km.matches ("tool.comp",   key)) { setActiveTool (EditTool::comp);   return true; }
    if (km.matches ("tool.draw",   key)) { setActiveTool (EditTool::draw);   return true; }
    if (km.matches ("tool.erase",  key)) { setActiveTool (EditTool::erase);  return true; }
    if (km.matches ("tool.mute",   key)) { setActiveTool (EditTool::mute);   return true; }
    if (km.matches ("edit.ripple", key))     { toggleRippleEdit();  return true; }
    if (km.matches ("clip.quantize", key))   { quantizeSelection(); return true; }
    if (km.matches ("view.automation", key)) { timeline.toggleAllAutomation(); return true; }

    for (auto& zoom : DAWMenuBar::kZoomActions)
        if (km.matches (zoom.id, key)) { menuBar.onViewAction (zoom.id); return true; }

    if (km.matches ("transport.goToEnd", key)) { menuBar.onGoToEnd(); return true; }

    if (km.matches ("transport.goToStart", key))
    {
        bool wasPlaying = audioEngine.isPlaying();
        audioEngine.setTransportPosition (0.0);
        timeline.scrollViewToBarOne();

        if (wasPlaying)
            audioEngine.play();

        timeline.repaint();
        transport.repaint();
        return true;
    }

    if (km.matches ("clip.delete", key))
    {
        if (timeline.hasSelectedClips())
        {
            timeline.deleteSelectedClips();
            syncMenuBarState();
            return true;
        }
    }

    // With a Mixer strip focused from the keyboard, track keys act on its track.
    if (auto* strip = mixer.getKeyboardTrack())
    {
        if (km.matches ("track.mute", key)) { audioEngine.toggleTrackMute (strip); mixer.repaint(); timeline.repaint(); return true; }
        if (km.matches ("track.solo", key)) { audioEngine.toggleTrackSolo (strip); mixer.repaint(); timeline.repaint(); return true; }
        if (km.matches ("track.arm", key))
        {
            audioEngine.setTrackArmed (strip, ! audioEngine.isTrackArmed (strip));
            mixer.repaint();
            timeline.repaint();
            return true;
        }
    }

    auto selected = timeline.getSelectedTracks();
    if (selected.isEmpty()) return false;

    auto* t = selected[0];

    if (km.matches ("track.mute", key)) { audioEngine.toggleTrackMute (t); timeline.repaint(); return true; }
    if (km.matches ("track.solo", key)) { audioEngine.toggleTrackSolo (t); timeline.repaint(); return true; }
    if (km.matches ("track.arm", key)) {
        audioEngine.setTrackArmed (t, ! audioEngine.isTrackArmed (t));
        syncInspectorToTrack (t);
        timeline.repaint();
        return true;
    }
    if (km.matches ("clip.delete", key))
    {
        timeline.deleteTracks (selected);
        syncInspectorToTrack (nullptr);
        timeline.repaint();
        mixer.repaint();
        return true;
    }

    return false;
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

    // HTDemucs peaks at about 2.7 GB; warn on machines that may start swapping.
    const int memoryMB = juce::SystemStats::getMemorySizeInMegabytes();
    if (memoryMB > 0 && memoryMB < Aerion::AI::ClipStems::minMemoryMB)
    {
        juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, "Separate Stems",
            "Stem Separation needs about 3 GB of free memory, and this computer has "
                + juce::String (juce::roundToInt (memoryMB / 1024.0)) + " GB in all. "
                "It may slow the computer down while it runs. Separate anyway?",
            "Separate", "Cancel", nullptr,
            juce::ModalCallbackFunction::create ([run] (int choice) { if (choice == 1) run(); }));
        return;
    }
    run();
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
    insertBarShown = shown;

    mixer.setRackShown (shown);   // kept in step; calls back here, a no-op
    resized();
}

namespace
{
    const juce::Identifier insertBarHeightID ("aerionInsertBarHeight");   // on the Edit's state
}

void MainComponent::saveInsertBarHeight()
{
    // Each project keeps its own height. A layout change, not an edit of the
    // song: it must not mark the project unsaved.
    auto& edit = audioEngine.getEdit();
    const bool hadChanges = edit.hasChangedSinceSaved();
    edit.state.setProperty (insertBarHeightID, insertBarHeight, nullptr);
    if (! hadChanges)
        edit.resetChangedStatus();
}

void MainComponent::loadInsertBarHeight()
{
    insertBarHeight = juce::jmax ((int) InsertRack::kCompactH,
                                  (int) audioEngine.getEdit().state.getProperty (insertBarHeightID, InsertRack::kCompactH));
    resized();
}

void MainComponent::showPluginOverview()
{
    if (pluginOverviewWindow == nullptr)
    {
        insertBarShownBeforeDetach = insertBarShown;
        insertBarDetached = true;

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
    insertBarDetached = false;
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
    if (embeddedPianoRoll != nullptr)
    {
        if (toggleIfShown)
            bottomPanelCollapsed = bottomPanel == BottomPanel::PianoRoll && ! bottomPanelCollapsed;
        else
            bottomPanelCollapsed = false;
        bottomPanel = BottomPanel::PianoRoll;
        resized();
        if (! bottomPanelCollapsed)
            embeddedPianoRoll->grabKeyboardFocus();
        return;
    }

    if (auto* clip = findMidiClipFor (inspector.selectedTrack); clip != nullptr && timeline.onMidiClipDoubleClicked)
    {
        bottomPanelCollapsed = false;
        timeline.onMidiClipDoubleClicked (*clip);
        return;
    }

    // Nothing to open: the empty state, which can make a clip.
    bottomPanelCollapsed = toggleIfShown && bottomPanel == BottomPanel::PianoRoll && ! bottomPanelCollapsed;
    bottomPanel = BottomPanel::PianoRoll;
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
        bottomPanelCollapsed = false;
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
    if (bottomPanel == BottomPanel::PianoRoll && embeddedPianoRoll == nullptr
         && ! bottomPanelCollapsed && findMidiClipFor (track) != nullptr)
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)]
        {
            if (safe != nullptr && safe->embeddedPianoRoll == nullptr)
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

/** Moves the selected clip by a grid step, or its end when `trim` is set. */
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
        clip->setStart (ts.toTime (tracktion::BeatPosition::fromBeats (juce::jmax (0.0, start + delta))), false, true);
        timeline.rippleAfterMove (*clip, clip->getTrack(), before);
    }
    timeline.repaint();
}

/** The toolbar's Quantize: the notes selected in an open Piano Roll, or else
    all notes of the selected MIDI clips. */
void MainComponent::quantizeSelection()
{
    auto& tree = projectData.getProjectTree();
    const double chosen = tree.getProperty (IDs::quantizeInterval, 0.0);

    auto tryEditor = [&] (PianoRollEditor* editor)
    {
        if (editor == nullptr || ! editor->isShowing() || ! editor->hasSelectedNotes())
            return false;
        editor->quantizeStarts (chosen > 0.0 ? chosen : editor->getSnapInterval());
        return true;
    };
    for (auto& window : pianoRollWindows)
        if (window != nullptr && window->isActiveWindow() && tryEditor (window->getEditor()))
            return;
    if (tryEditor (embeddedPianoRoll.get()))
        return;
    for (auto& window : pianoRollWindows)
        if (window != nullptr && tryEditor (window->getEditor()))
            return;

    juce::Array<tracktion::Clip*> clips;
    for (auto* clip : timeline.getSelectedClips())
        if (! isClipTrackFrozenOrFreezing (audioEngine, clip))
            clips.add (clip);
    const double step  = chosen > 0.0 ? chosen : (double) tree.getProperty (IDs::snapInterval, 1.0);
    const int    notes = audioEngine.quantizeMidiClips (clips, step);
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
    menuBar.snapEnabled      = (bool)   projectData.getProjectTree().getProperty (IDs::snapEnabled);
    menuBar.snapInterval     = (double) projectData.getProjectTree().getProperty (IDs::snapInterval, 1.0);
    menuBar.snapAdaptive     = (bool)   projectData.getProjectTree().getProperty (IDs::snapAdaptive, false);
    menuBar.autoCrossfadeOn  = (bool)   projectData.getProjectTree().getProperty (IDs::autoCrossfadeEnabled, true);
    menuBar.autoCrossfadeMaxMs = (int)  projectData.getProjectTree().getProperty (IDs::autoCrossfadeMaxMs, 120);
    menuBar.automationFollowsClipsOn = audioEngine.isAutomationFollowingClips();
    menuBar.suggestLoopTempo = isLoopTempoSuggestionOn();
    menuBar.metronomeOn     = audioEngine.isMetronomeEnabled();
    menuBar.countInBars      = audioEngine.getCountInBars();
    menuBar.punchEnabled     = audioEngine.isPunchEnabled();
    menuBar.pdcEnabled       = audioEngine.isLatencyCompensationEnabled();
    menuBar.midiLearnOn      = audioEngine.isMidiLearnActive();
    menuBar.loopEnabled      = audioEngine.isLooping();
    menuBar.followPlayback   = timeline.isFollowingPlayback();
    menuBar.rulerTimecode    = timeline.rulerShowsTimecode();
    menuBar.keymap           = &audioEngine.getKeymap();
    menuBar.inspectorVisible = ! inspectorToggle.collapsed;
    menuBar.browserVisible   = ! browserToggle.collapsed;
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
    menuBar.autoUpdateCheck      = updater.isAutoCheckEnabled();
    menuBar.graphicsEngineChoice = (int) graphicsEngine.getChoice();
    menuBar.graphicsEngineInUse  = GraphicsEngine::resolvedEngineName (graphicsEngine.getChoice());

    auto sel = timeline.getSelectedTracks();
    menuBar.hasSelectedTrack = ! sel.isEmpty();
    menuBar.hasSelectedClip  = timeline.hasSelectedClips();
    menuBar.hasClipClipboard = audioEngine.hasCopiedClips();
    if (! sel.isEmpty())
    {
        auto* t = sel[0];
        menuBar.trackArmed = audioEngine.isTrackArmed (t);
        menuBar.trackMuted = t->isMuted (false);
        menuBar.trackSolo  = t->isSolo  (false);
    }
    else
    {
        menuBar.trackArmed = menuBar.trackMuted = menuBar.trackSolo = false;
    }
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
                                      file = file.withFileExtension (".aerion");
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
                                      file = file.withFileExtension (".aerion");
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
    fileChooser = std::make_unique<juce::FileChooser> ("Import Audio or MIDI...", juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Aerion Projects"),
                                                       "*.wav;*.mp3;*.aif;*.aiff;*.flac;*.ogg;*.mid;*.midi");
    fileChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                          [this] (const juce::FileChooser& fc)
                          {
                              auto file = fc.getResult();
                              if (file.existsAsFile() && ! importMidiAndKeepAudio ({ file }, nullptr, 0.0).isEmpty())
                                  audioEngine.importAudioFile (file);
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
                    << ". It imports audio (WAV, AIFF, FLAC, MP3, OGG) and MIDI files.";
        if (! noNotes.isEmpty())
            message << (message.isEmpty() ? "" : "\n\n") << noNotes.joinIntoString (", ")
                    << (noNotes.size() == 1 ? " has" : " have") << " no notes, or could not be read as a MIDI file.";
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
                                            menuBar.projectTitle,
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
        playheadOverlay.update();

        if (embeddedPianoRoll != nullptr && embeddedPianoRoll->isVisible())
            embeddedPianoRoll->updatePlayhead (pos, playing);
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
            if (! audioEngine.isRecording())
                audioEngine.autoSave(&projectData);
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
    toolbar.setBounds  (bounds.removeFromTop (DAWToolbar::kHeight));
    transport.setBounds(bounds.removeFromBottom (60));

    // Inspector (left panel)  -  collapses to zero width, toggle strip stays visible
    {
        const int panelW = inspectorToggle.collapsed ? 0 : kInspectorW;
        auto strip = bounds.removeFromLeft (panelW + kToggleW);
        inspector.setBounds (strip.removeFromLeft (panelW));
        inspector.setVisible (! inspectorToggle.collapsed);
        inspectorToggle.setBounds (strip); // remaining kToggleW px
    }

    // Browser (right panel)
    {
        const int panelW = browserToggle.collapsed ? 0 : kBrowserW;
        auto strip = bounds.removeFromRight (panelW + kToggleW);
        browserToggle.setBounds (strip.removeFromRight (kToggleW));
        browser.setBounds (strip);
        browser.setVisible (! browserToggle.collapsed);
    }

    auto centerBounds = bounds;
    static constexpr int kTabH = 28;

    // Until the divider is dragged or a workspace sets it, the bottom panel
    // takes the same share of the window on every screen.
    if (! mixerHeightChosen)
        mixerHeight = juce::roundToInt ((float) getHeight() * kDefaultMixerShare);
    // Clamped here, not where it is set, so a window that is briefly small
    // (while it opens) does not shrink the height the user chose.
    int bottomH = juce::jlimit (100, juce::jmax (140, getHeight() - 400), mixerHeight);

    // The insert bar takes its height below the panel; the timeline keeps at
    // least 160 px, and the panel gives way before the bar does.
    int barH = 0;
    if (insertBarShown)
    {
        const int room = centerBounds.getHeight() - kTabH - 160;
        const bool panelShown = ! bottomPanelCollapsed && ! (mixer.detached && bottomPanel == BottomPanel::Mixer);
        barH = juce::jlimit (InsertRack::kCompactH, juce::jmax (InsertRack::kCompactH, room - 4 - (panelShown ? 104 : 0)),
                             insertBarHeight);
        if (panelShown)
            bottomH = juce::jlimit (100, juce::jmax (100, room - barH - 8), bottomH);
    }
    shownMixerHeight = bottomH;
    shownInsertBarHeight = barH;

    tabInserts.setToggleState (insertBarShown || insertBarDetached, juce::dontSendNotification);
    const bool insertBarDocked = insertBarShown && ! insertBarDetached;
    auto placeInsertBar = [this, barH, insertBarDocked] (juce::Rectangle<int> area)
    {
        insertBarResizer.setVisible (insertBarDocked);
        insertBar.setVisible (insertBarDocked);
        if (! insertBarDocked)
            return;
        insertBarResizer.setBounds (area.removeFromTop (DividerGrip::kHeight));
        insertBar.setBounds (area.withHeight (barH));
    };

    // The tab strip: same-width tabs with even gaps.
    auto layoutTabStrip = [this] (juce::Rectangle<int> strip)
    {
        constexpr int kTabW = 104, kGap = 6, kInsetY = 3;
        strip = strip.reduced (0, kInsetY).withTrimmedLeft (8);
        for (auto* tab : { &tabMixer, &tabPianoRoll })
        {
            tab->setBounds (strip.removeFromLeft (kTabW));
            strip.removeFromLeft (kGap);
        }
        tabInserts.setBounds (strip.removeFromLeft (kTabW));
    };

    if (! mixer.detached)
    {
        placeInsertBar (insertBarDocked ? centerBounds.removeFromBottom (barH + DividerGrip::kHeight) : juce::Rectangle<int>());

        auto bottomArea = centerBounds.removeFromBottom ((bottomPanelCollapsed ? 0 : bottomH + DividerGrip::kHeight) + kTabH);

        // Tab bar strip
        auto tabStrip = bottomArea.removeFromTop (kTabH);
        layoutTabStrip (tabStrip);
        tabMixer.setToggleState (bottomPanel == BottomPanel::Mixer, juce::dontSendNotification);
        tabPianoRoll.setToggleState (bottomPanel == BottomPanel::PianoRoll, juce::dontSendNotification);

        // Resizer (sizes the insert bar while the panel is folded away)
        mixerResizer.setBounds (bottomPanelCollapsed ? juce::Rectangle<int>() : bottomArea.removeFromTop (DividerGrip::kHeight));

        // Content: the Mixer, the Piano Roll, or its empty state
        mixer.setVisible (false);
        pianoRollEmpty.setVisible (false);
        if (embeddedPianoRoll) { embeddedPianoRoll->setVisible (false); }

        if (bottomPanelCollapsed)
        {
        }
        else if (bottomPanel == BottomPanel::Mixer)
        {
            mixer.setVisible (true);
            mixer.setBounds (bottomArea);
        }
        else if (embeddedPianoRoll != nullptr)
        {
            embeddedPianoRoll->setVisible (true);
            embeddedPianoRoll->setBounds (bottomArea);
        }
        else
        {
            pianoRollEmpty.setVisible (true);
            pianoRollEmpty.setBounds (bottomArea);
        }
    }
    else
    {
        // Mixer detached
        mixerResizer.setBounds (0, 0, 0, 0);
        placeInsertBar (insertBarDocked ? centerBounds.removeFromBottom (barH + DividerGrip::kHeight) : juce::Rectangle<int>());
        auto tabStrip = centerBounds.removeFromBottom (kTabH);
        layoutTabStrip (tabStrip);
        tabMixer.setToggleState (bottomPanel == BottomPanel::Mixer, juce::dontSendNotification);
        tabPianoRoll.setToggleState (bottomPanel == BottomPanel::PianoRoll, juce::dontSendNotification);

        pianoRollEmpty.setVisible (false);
        if (embeddedPianoRoll) embeddedPianoRoll->setVisible (false);

        if (bottomPanelCollapsed)
        {
        }
        else if (embeddedPianoRoll && bottomPanel == BottomPanel::PianoRoll)
        {
            auto prArea = centerBounds.removeFromBottom (bottomH);
            embeddedPianoRoll->setVisible (true);
            embeddedPianoRoll->setBounds (prArea);
        }
        else if (bottomPanel == BottomPanel::PianoRoll)
        {
            pianoRollEmpty.setVisible (true);
            pianoRollEmpty.setBounds (centerBounds.removeFromBottom (juce::jmin (bottomH, 140)));
        }
    }

    timeline.setBounds (centerBounds);
    playheadOverlay.setBounds (centerBounds);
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

void MainComponent::showAssistant()
{
    if (assistantWindow != nullptr)
    {
        assistantWindow->bringForward();
        return;
    }
    if (browserToggle.collapsed && menuBar.onToggleBrowser)
        menuBar.onToggleBrowser();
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

bool MainComponent::keyPressedInPanelWindow (const juce::KeyPress& key)
{
    // Delete would act on the clip or track selected in the main window,
    // which may not even be in sight from here.
    return ! audioEngine.getKeymap().matches ("clip.delete", key) && keyPressed (key, nullptr);
}

void MainComponent::detachMixer()
{
    if (mixerWindow != nullptr) return;
    if (bottomPanel == BottomPanel::Mixer)
        bottomPanelCollapsed = false;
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
    addAndMakeVisible (mixer);
    resized();
}

//==============================================================================
// Workspace layouts

std::vector<MainComponent::WorkspaceLayout> MainComponent::builtInLayouts()
{
    std::vector<WorkspaceLayout> v;

    // Editing — everything visible, compact console under the arrangement.
    v.push_back ({ "Editing",   false, false, false, 0, 240 });
    // Mixing — hide the browser, give the console more room.
    v.push_back ({ "Mixing",    false, true,  false, 0, 480, true });
    // Recording — inspector for input/monitor, browser hidden, small console.
    v.push_back ({ "Recording", false, true,  false, 0, 220 });

    return v;
}

MainComponent::WorkspaceLayout MainComponent::captureCurrentLayout (juce::String name) const
{
    WorkspaceLayout l;
    l.name               = name;
    l.inspectorCollapsed = inspectorToggle.collapsed;
    l.browserCollapsed   = browserToggle.collapsed;
    l.mixerDetached      = mixer.detached;
    l.bottomPanel        = (bottomPanel == BottomPanel::PianoRoll) ? 1 : 0;
    l.mixerHeight        = mixerHeight;
    l.insertRackShown    = insertBarShown;
    return l;
}

void MainComponent::applyWorkspaceLayout (const WorkspaceLayout& layout)
{
    inspectorToggle.collapsed = layout.inspectorCollapsed;
    toolbar.inspectorVisible  = ! layout.inspectorCollapsed;
    browserToggle.collapsed   = layout.browserCollapsed;
    toolbar.browserVisible    = ! layout.browserCollapsed;

    if (layout.bottomPanel == 1)
        bottomPanel = BottomPanel::PianoRoll;
    else
        bottomPanel = BottomPanel::Mixer;

    bottomPanelCollapsed = false;
    setInsertBarShown (layout.insertRackShown);

    // resized() fits it to the window.
    mixerHeight = layout.mixerHeight;
    mixerHeightChosen = true;

    if (layout.mixerDetached && ! mixer.detached)      detachMixer();
    else if (! layout.mixerDetached && mixer.detached) reattachMixer();

    activeLayoutName = layout.name;

    toolbar.repaint();
    resized();
    syncMenuBarState();

    if (auto* s = audioEngine.getUserSettings())
    {
        s->setValue ("activeWorkspaceLayout", activeLayoutName);
        s->saveIfNeeded();
    }
}

void MainComponent::applyWorkspaceLayoutByName (const juce::String& name)
{
    for (const auto& l : builtInLayouts())
        if (l.name == name) { applyWorkspaceLayout (l); return; }

    for (const auto& l : customLayouts)
        if (l.name == name) { applyWorkspaceLayout (l); return; }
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
        auto* e = root.createNewChildElement ("Layout");
        e->setAttribute ("name",               l.name);
        e->setAttribute ("inspectorCollapsed", l.inspectorCollapsed ? 1 : 0);
        e->setAttribute ("browserCollapsed",   l.browserCollapsed   ? 1 : 0);
        e->setAttribute ("mixerDetached",      l.mixerDetached      ? 1 : 0);
        e->setAttribute ("bottomPanel",        l.bottomPanel);
        e->setAttribute ("mixerHeight",        l.mixerHeight);
        e->setAttribute ("insertRackShown",    l.insertRackShown ? 1 : 0);
    }

    s->setValue ("workspaceLayouts", root.toString());
    s->setValue ("activeWorkspaceLayout", activeLayoutName);
    s->saveIfNeeded();
}

void MainComponent::loadWorkspaceLayouts()
{
    customLayouts.clear();

    auto* s = audioEngine.getUserSettings();
    if (s == nullptr) return;

    const auto xmlStr = s->getValue ("workspaceLayouts");
    if (xmlStr.isNotEmpty())
    {
        if (auto xml = juce::XmlDocument::parse (xmlStr))
        {
            for (auto* e : xml->getChildIterator())
            {
                if (! e->hasTagName ("Layout")) continue;

                WorkspaceLayout l;
                l.name               = e->getStringAttribute ("name");
                l.inspectorCollapsed = e->getIntAttribute ("inspectorCollapsed", 0) != 0;
                l.browserCollapsed   = e->getIntAttribute ("browserCollapsed",   0) != 0;
                l.mixerDetached      = e->getIntAttribute ("mixerDetached",       0) != 0;
                l.bottomPanel        = e->getIntAttribute ("bottomPanel", 0);
                l.mixerHeight        = e->getIntAttribute ("mixerHeight", 320);
                l.insertRackShown    = e->getIntAttribute ("insertRackShown", 0) != 0;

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

void MainComponent::pluginFaulted (const juce::String& pluginName, PluginFaultMonitor::Stage stage,
                                   const juce::String& reason)
{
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
    const auto syncElapsedMs = juce::Time::getMillisecondCounterHiRes() - syncStartMs;
    if (syncElapsedMs > 8.0)
        juce::Logger::writeToLog ("Performance: editStateChanged sync/UI took "
                                  + juce::String (syncElapsedMs, 1) + " ms");

    syncToolbarFromEngine();
    syncMenuBarState();

    auto selected = timeline.getSelectedTracks();
    // The master is never in the timeline selection; keep showing it while it is
    // the inspector's track instead of falling back to "(no selection)".
    auto* master = audioEngine.getMasterTrack();
    if (selected.isEmpty() && master != nullptr && inspector.selectedTrack == master)
        syncInspectorToTrack (master);
    else
        syncInspectorToTrack (selected.isEmpty() ? nullptr : selected[0]);

    browser.repaint();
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
        bottomPanelCollapsed = false;
        timeline.onMidiClipDoubleClicked (*clip);
    }
}

void MainComponent::closeAllPianoRolls()
{
    closeEmbeddedPianoRoll();
    pianoRollWindows.clear();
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


