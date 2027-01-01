#include "MainComponent.h"
#include "Views/AboutDialog.h"
#include "Views/KeyboardShortcutsDialog.h"
#include "Views/ThemeEditor.h"
#include "Views/MacroEditor.h"
#include "UserManual.h"

// What each action of AerionActionCatalog does in the main window. Keys, menus,
// toolbar buttons and the Command Palette all run these.

PianoRollEditor* MainComponent::getActivePianoRoll() const
{
    for (auto& window : pianoRollWindows)
        if (window != nullptr && window->isActiveWindow() && window->getEditor() != nullptr)
            return window->getEditor();
    if (embeddedPianoRoll != nullptr && embeddedPianoRoll->isShowing())
        return embeddedPianoRoll.get();
    for (auto& window : pianoRollWindows)
        if (window != nullptr && window->getEditor() != nullptr && window->getEditor()->isShowing())
            return window->getEditor();
    return nullptr;
}

tracktion::Track* MainComponent::getActionTrack() const
{
    if (auto* strip = mixer.getKeyboardTrack())
        return strip;
    return timeline.getSelectedTracks().getFirst();   // null when none is selected
}

void MainComponent::registerActions()
{
    auto always      = std::function<bool()>();
    auto anyClip     = [this] { return timeline.hasSelectedClips(); };
    auto oneClip     = [this] { return timeline.selectedClip != nullptr; };
    auto anySelected = [this] { return ! timeline.getSelectedTracks().isEmpty(); };
    auto anyTrack    = [this] { return getActionTrack() != nullptr; };
    auto setting     = [this] (const juce::Identifier& id, bool fallback)
                       { return (bool) projectData.getProjectTree().getProperty (id, fallback); };
    auto showFolder  = [] (const juce::File& folder) { folder.createDirectory(); folder.revealToUser(); };

    //== File ==================================================================
    actions.add ("file.new",           [this] { createNewProject(); });
    actions.add ("file.open",          [this] { openProject(); });
    actions.add ("file.save",          [this] { saveProject(); });
    actions.add ("file.saveAs",        [this] { saveProjectAs(); });
    actions.add ("file.collect",       [this] { collectAndSaveAs(); });
    actions.add ("file.saveTemplate",  [this] { saveProjectAsTemplate(); });
    actions.add ("file.showTemplates", [this, showFolder] { showFolder (audioEngine.getTemplatesFolder()); });
    actions.add ("file.import",        [this] { importAudioFile(); });
    actions.add ("file.export",        [this] { exportMixdown(); });
    actions.add ("file.clearRecent",   [this] { audioEngine.clearRecentProjects(); });

    //== Edit ==================================================================
    actions.add ("edit.undo", [this] { audioEngine.undo(); }, [this] { return audioEngine.getUndoManager().canUndo(); });
    actions.add ("edit.redo", [this] { audioEngine.redo(); }, [this] { return audioEngine.getUndoManager().canRedo(); });
    actions.add ("edit.snap",
                 [this, setting] { projectData.getProjectTree().setProperty (IDs::snapEnabled, ! setting (IDs::snapEnabled, false), nullptr); },
                 always, [setting] { return setting (IDs::snapEnabled, false); });
    actions.add ("edit.adaptiveGrid", [this] { setGrid (0.0, true); },
                 always, [setting] { return setting (IDs::snapAdaptive, false); });
    actions.add ("edit.ripple", [this] { toggleRippleEdit(); }, always, [this] { return timeline.rippleEdit; });

    //== Transport =============================================================
    actions.add ("transport.playStop", [this]
    {
        if (audioEngine.isPlaying()) audioEngine.stop();
        else                         audioEngine.play();
        transport.repaint();
    });
    actions.add ("transport.stop",   [this] { audioEngine.stop();   transport.repaint(); });
    actions.add ("transport.record", [this] { audioEngine.record(); transport.repaint(); });
    actions.add ("transport.captureMidi", [this] { captureMidi(); });
    actions.add ("transport.keyboardPlaying", [this] { keyboardPlaying.setOn (! keyboardPlaying.isOn()); syncMenuBarState(); },
                 always, [this] { return keyboardPlaying.isOn(); });
    actions.add ("transport.keyGuide", [this] { audioEngine.setKeyGuide (! audioEngine.isKeyGuideOn()); syncMenuBarState(); },
                 always, [this] { return audioEngine.isKeyGuideOn(); });
    actions.add ("transport.goToStart", [this]
    {
        const bool wasPlaying = audioEngine.isPlaying();
        audioEngine.setTransportPosition (0.0);
        timeline.scrollViewToBarOne();
        if (wasPlaying)
            audioEngine.play();
        timeline.repaint();
        transport.repaint();
    });
    for (const bool forwards : { false, true })
        actions.add (forwards ? "transport.nextMarker" : "transport.previousMarker", [this, forwards]
        {
            // While playing, "previous" just after a marker means the one before it.
            const double now = audioEngine.getTransportPosition();
            const double at = audioEngine.findMarker (! forwards && audioEngine.isPlaying() ? now - 0.7 : now, forwards);
            if (at < 0.0)
                return false;
            audioEngine.setTransportPosition (at);
            timeline.repaint();
            transport.repaint();
            return true;
        });
    actions.add ("transport.tapTempo", [this]
    {
        const double bpm = audioEngine.tapTempo (juce::Time::getMillisecondCounterHiRes());
        showHintFor ("TAP TEMPO", bpm > 0.0 ? juce::String (bpm, 1) + " BPM" : juce::String ("Keep tapping on the beat"));
        timeline.repaint();
        transport.repaint();
    });
    actions.add ("transport.goToEnd", [this]
    {
        audioEngine.setTransportPosition (audioEngine.getEdit().getLength().inSeconds());
        timeline.repaint();
        transport.repaint();
    });
    actions.add ("transport.loop", [this] { audioEngine.toggleLoop(); transport.repaint(); },
                 always, [this] { return audioEngine.isLooping(); });
    actions.add ("transport.metronome", [this] { audioEngine.toggleMetronome(); syncToolbarFromEngine(); transport.repaint(); },
                 always, [this] { return audioEngine.isMetronomeEnabled(); });
    actions.add ("transport.metronomeSettings", [this] { toolbar.onShowMetronomeSettings(); });
    actions.add ("transport.follow", [this] { setFollowPlayback (! timeline.isFollowingPlayback()); },
                 always, [this] { return timeline.isFollowingPlayback(); });
    actions.add ("transport.punch", [this] { audioEngine.setPunchEnabled (! audioEngine.isPunchEnabled()); syncToolbarFromEngine(); },
                 always, [this] { return audioEngine.isPunchEnabled(); });
    // Back from the Score's practice speed.
    actions.add ("transport.normalSpeed", [this] { audioEngine.stopSpeedTrainer(); audioEngine.setPracticeSpeed (100); transport.repaint(); },
                 [this] { return audioEngine.getPracticeSpeed() != 100; });

    const std::pair<const char*, int> countIns[] = { { "transport.countInOff", 0 }, { "transport.countIn1", 1 }, { "transport.countIn2", 2 } };
    for (auto [id, bars] : countIns)
        actions.add (id, [this, bars = bars] { audioEngine.setCountInMode (bars); syncToolbarFromEngine(); },
                     always, [this, bars = bars] { return audioEngine.getCountInBars() == bars; });

    //== Tools =================================================================
    const std::pair<const char*, EditTool> tools[] = {
        { "tool.select", EditTool::select }, { "tool.razor", EditTool::razor }, { "tool.comp", EditTool::comp },
        { "tool.draw", EditTool::draw }, { "tool.erase", EditTool::erase }, { "tool.mute", EditTool::mute } };
    for (auto [id, tool] : tools)
        actions.add (id, [this, tool = tool] { setActiveTool (tool); },
                     always, [this, tool = tool] { return toolbar.activeTool == tool; });

    //== Clips =================================================================
    // Chords selected in the chord lane take these before clips do; Paste
    // puts back whichever of the two was copied last.
    auto clipOrChord = [this] { return timeline.hasSelectedClips() || timeline.chords.hasSelection(); };
    actions.add ("clip.copy", [this]
    {
        if (pasteChords = timeline.chords.hasSelection()) timeline.chords.copy();
        else                                              copySelectedClips();
    }, clipOrChord);
    actions.add ("clip.cut", [this]
    {
        if (pasteChords = timeline.chords.hasSelection()) { timeline.chords.copy(); timeline.chords.remove(); }
        else                                              cutSelectedClips();
    }, clipOrChord);
    actions.add ("clip.paste", [this]
    {
        if (pasteChords) timeline.chords.paste (audioEngine.getTransportPosition());
        else             pasteClipsAtPlayhead();
    }, [this] { return pasteChords ? timeline.chords.canPaste() : audioEngine.hasCopiedClips(); });
    auto anyChord = [this] { return ! audioEngine.getChords().empty(); };
    actions.add ("chord.addPlayed",     [this] { addPlayedChord(); }, [this] { return transport.getPlayedChord().isNotEmpty(); });
    actions.add ("chord.toMidi",        [this] { timeline.chords.toMidi(); }, anyChord);
    actions.add ("chord.transposeUp",   [this] { timeline.chords.transpose (1); }, anyChord);
    actions.add ("chord.transposeDown", [this] { timeline.chords.transpose (-1); }, anyChord);
    actions.add ("clip.duplicate", [this] { duplicateSelectedClips(); }, anyClip);
    actions.add ("clip.join",      [this] { joinClips (timeline.getSelectedClips()); },
                 [this] { return audioEngine.canJoinClips (timeline.getSelectedClips()); });
    actions.add ("clip.selectAll", [this] { return timeline.selectAllClips(); });
    actions.add ("clip.split",     [this] { splitClipsAtPlayhead(); });
    actions.add ("clip.quantize",  [this] { quantizeSelection(); });
    actions.add ("clip.humanize",  [this] { humanizeSelection(); });

    struct Nudge { const char* id; bool trim; double direction; };
    for (auto n : { Nudge { "clip.nudgeLeft", false, -1.0 }, Nudge { "clip.nudgeRight", false, 1.0 },
                    Nudge { "clip.trimLeft",  true,  -1.0 }, Nudge { "clip.trimRight",  true,  1.0 } })
        actions.add (n.id, [this, n]
        {
            if (timeline.selectedClip == nullptr)
                return false;
            nudgeOrTrimClip (n.trim, n.direction);
            return true;
        }, oneClip);

    // Clips if any are selected, else the selected tracks.
    actions.add ("clip.delete", [this]
    {
        if (timeline.chords.hasSelection())
        {
            timeline.chords.remove();
            return true;
        }
        if (timeline.hasSelectedClips())
        {
            timeline.deleteSelectedClips();
            syncMenuBarState();
            return true;
        }
        return ! timeline.getSelectedTracks().isEmpty() && actions.perform ("track.delete");
    }, [clipOrChord, anySelected] { return clipOrChord() || anySelected(); });

    for (auto* id : { "clip.detectTempo", "clip.detectKey", "clip.detectChords" })
        actions.add (id, [this, id] { analyseSelectedClip (id); }, anyClip);
    for (auto* id : { "clip.convertToMidi", "clip.separateStems", "clip.breakDown" })   // these need Refract
        actions.add (id, [this, id] { analyseSelectedClip (id); },
                     [this, anyClip] { return timeline.localAIInstalled && anyClip(); });

    // The same commands as the clip's context menu, on the selected audio clip.
    actions.add ("clip.mute", [this] { auto* clip = timeline.selectedClip; return clip != nullptr && timeline.runClipCommand ("clip.mute", clip->itemID); },
                 [this] { return timeline.canMuteSelectedClips(); },
                 [this] { return timeline.selectedClip != nullptr && timeline.selectedClip->isMuted(); });
    for (auto& id : TargetCommands::clipIds())
        if (id != "clip.mute")   // that one is for MIDI clips as well
          actions.add (id, [this, id] { auto* clip = timeline.getCommandClip(); return clip != nullptr && timeline.runClipCommand (id, clip->itemID); },
                     [this, id] { auto* clip = timeline.getCommandClip(); return clip != nullptr && TargetCommands::canRun (id, *clip); },
                     [this, id] { auto* clip = timeline.getCommandClip(); return clip != nullptr && TargetCommands::isOn (id, *clip); });

    //== Audio =================================================================
    actions.add ("audio.crossfade", [this, setting]
    {
        if (! setting (IDs::autoCrossfadeEnabled, true))
            return false;
        if (auto* clip = timeline.selectedClip)
        {
            if (isClipTrackFrozenOrFreezing (audioEngine, clip))
                return true;
            if (auto* t = clip->getTrack())
                timeline.applyAutoCrossfadesForTrack (*t);
        }
        timeline.repaint();
        return true;
    }, [setting, oneClip] { return setting (IDs::autoCrossfadeEnabled, true) && oneClip(); });
    actions.add ("audio.autoCrossfade",
                 [this, setting] { projectData.getProjectTree().setProperty (IDs::autoCrossfadeEnabled, ! setting (IDs::autoCrossfadeEnabled, true), nullptr); },
                 always, [setting] { return setting (IDs::autoCrossfadeEnabled, true); });
    actions.add ("audio.automationFollowsClips",
                 [this] { audioEngine.setAutomationFollowsClips (! audioEngine.isAutomationFollowingClips()); },
                 always, [this] { return audioEngine.isAutomationFollowingClips(); });
    actions.add ("audio.delayCompensation",
                 [this] { audioEngine.setLatencyCompensationEnabled (! audioEngine.isLatencyCompensationEnabled()); syncToolbarFromEngine(); },
                 always, [this] { return audioEngine.isLatencyCompensationEnabled(); });
    actions.add ("audio.rescanPlugins",   [this] { audioEngine.scanPlugins(); browser.refresh(); });
    actions.add ("audio.midiLearn",       [this] { audioEngine.setMidiLearnActive (! audioEngine.isMidiLearnActive()); },
                 always, [this] { return audioEngine.isMidiLearnActive(); });
    const std::pair<const char*, Aerion::KeyboardTouch> touches[] { { "audio.touchLight", Aerion::KeyboardTouch::light },
        { "audio.touchNormal", Aerion::KeyboardTouch::normal }, { "audio.touchHeavy", Aerion::KeyboardTouch::heavy } };
    for (auto& [id, touch] : touches)
        actions.add (id, [this, t = touch] { audioEngine.setKeyboardTouch (t); syncMenuBarState(); },
                     always, [this, t = touch] { return audioEngine.getKeyboardTouch() == t; });
    actions.add ("audio.midiMappings",    [this] { showMidiMappings(); });
    actions.add ("audio.controlSurfaces", [this] { showControlSurfaces(); });
    actions.add ("audio.timecodeSync",    [this] { showSyncWindow(); });
    actions.add ("audio.refractModels",   [this] { showModelManager(); });
    actions.add ("audio.suggestLoopTempo", [this]
    {
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("suggestLoopTempo", ! isLoopTempoSuggestionOn());
    }, always, [this] { return isLoopTempoSuggestionOn(); });

    //== View ==================================================================
    actions.add ("view.zoomIn",          [this] { timeline.zoomHorizontallyBy (1.25); });
    actions.add ("view.zoomOut",         [this] { timeline.zoomHorizontallyBy (0.8); });
    actions.add ("view.zoomInVertical",  [this] { timeline.zoomVerticallyBy (1.25); });
    actions.add ("view.zoomOutVertical", [this] { timeline.zoomVerticallyBy (0.8); });
    actions.add ("view.fitProject",      [this] { timeline.fitProject(); });
    actions.add ("view.fitTracks",       [this] { timeline.fitAllTracks(); });
    actions.add ("view.zoomToLoop", [this]
    {
        if (! timeline.zoomToLoopRange())
            showHintFor ("NO LOOP RANGE", "Alt-click the ruler and drag to make a loop range first.");
    });
    actions.add ("view.automation", [this] { timeline.toggleAllAutomation(); },
                 always, [this] { return timeline.isAnyAutomationShown(); });
    actions.add ("view.nextPane",  [this] { focusNextPane(); });
    actions.add ("app.settings",   [this] { showAudioSettings(); });
    actions.add ("view.inspector", [this] { togglePanel (Panel::inspector); }, always, [this] { return isPanelOpen (Panel::inspector); });
    actions.add ("view.browser",   [this] { togglePanel (Panel::browser); },   always, [this] { return isPanelOpen (Panel::browser); });
    actions.add ("view.mixerWindow",    [this] { if (mixer.detached) reattachMixer(); else detachMixer(); });
    actions.add ("view.meters",         [this] { showLoudnessMeter(); });
    actions.add ("view.pluginOverview", [this] { showPluginOverview(); });
    actions.add ("view.refract",        [this] { if (menuBar.assistantOffered) showAssistant(); }, [this] { return menuBar.assistantOffered; });
    actions.add ("view.timecodeRuler", [this]
    {
        const bool show = ! timeline.rulerShowsTimecode();
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("rulerTimecode", show);
        timeline.setRulerShowsTimecode (show);
    }, always, [this] { return timeline.rulerShowsTimecode(); });
    actions.add ("view.chordLane", [this]
    {
        const juce::String mode = timeline.isChordLaneShown() ? "off" : "on";
        if (auto* s = audioEngine.getUserSettings())
            s->setValue ("chordLane", mode);
        timeline.setChordLaneMode (mode);
    }, always, [this] { return timeline.isChordLaneShown(); });
    actions.add ("view.saveWorkspace",  [this] { saveCurrentWorkspaceLayout(); });
    actions.add ("view.resetWorkspace", [this] { resetWorkspace(); });
    actions.add ("view.editTheme",      [this] { showThemeEditor(); });
    actions.add ("view.customise",      [this] { showCustomise (0); });
    actions.add ("view.behaviour",      [this] { showCustomise (-1); });
    actions.add ("view.workspacePresets", [this] { showWorkspaceChooser(); });
    actions.add ("view.exportWorkspace",  [this] { exportWorkspace(); });
    actions.add ("view.importWorkspace",  [this] { importWorkspace(); });
    actions.add ("view.transportTop",   [this]
    {
        movePanel (Panel::transport, {}, isTransportAtTop() ? Aerion::Workspace::Layout::Side::below : Aerion::Workspace::Layout::Side::above);
    }, always, [this] { return isTransportAtTop(); });

    //== Tracks ================================================================
    auto repaintTracks = [this] { timeline.repaint(); mixer.repaint(); };
    actions.add ("track.mute", [this, repaintTracks]
    {
        auto* t = getActionTrack();
        if (t == nullptr) return false;
        audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::mute, t, timeline.getCommandTracks (t));
        repaintTracks();
        return true;
    }, anyTrack, [this] { auto* t = getActionTrack(); return t != nullptr && t->isMuted (false); });
    actions.add ("track.solo", [this, repaintTracks]
    {
        auto* t = getActionTrack();
        if (t == nullptr) return false;
        audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::solo, t, timeline.getCommandTracks (t));
        repaintTracks();
        return true;
    }, anyTrack, [this] { auto* t = getActionTrack(); return t != nullptr && t->isSolo (false); });
    actions.add ("track.arm", [this, repaintTracks]
    {
        auto* t = getActionTrack();
        if (t == nullptr) return false;
        audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::arm, t, timeline.getCommandTracks (t));
        if (auto* shown = timeline.getSelectedTracks().getFirst(); timeline.getCommandTracks (t).contains (shown))
            syncInspectorToTrack (shown);
        repaintTracks();
        return true;
    }, anyTrack, [this] { auto* t = getActionTrack(); return t != nullptr && audioEngine.isTrackArmed (t); });
    actions.add ("track.clearSolos", [this, repaintTracks] { audioEngine.clearAllSolos(); repaintTracks(); }, [this] { return audioEngine.isAnyTrackSoloed(); });
    actions.add ("track.clearMutes", [this, repaintTracks] { audioEngine.clearAllMutes(); repaintTracks(); }, [this] { return audioEngine.isAnyTrackMuted(); });
    actions.add ("track.addAudio",  [this, repaintTracks] { audioEngine.addAudioTrack(); repaintTracks(); });
    actions.add ("track.addMidi",   [this, repaintTracks] { audioEngine.addMidiTrack();  repaintTracks(); });
    actions.add ("track.addFolder", [this, repaintTracks] { audioEngine.addFolderTrack(); audioEngine.syncFolderRouting(); repaintTracks(); });
    actions.add ("track.delete", [this, repaintTracks]
    {
        if (timeline.getSelectedTracks().isEmpty()) return false;
        timeline.deleteTracks (timeline.getSelectedTracks());
        syncInspectorToTrack (nullptr);
        repaintTracks();
        return true;
    }, anySelected);
    actions.add ("track.saveTemplate",  [this] { if (auto* t = timeline.getSelectedTracks().getFirst()) saveTrackAsTemplate (t); }, anySelected);
    actions.add ("track.showTemplates", [this, showFolder] { showFolder (audioEngine.getTrackTemplatesFolder()); });

    // The same commands as the track's and the strip's context menus.
    for (auto& id : TargetCommands::trackIds())
        actions.add (id, [this, id, repaintTracks]
        {
            auto* t = getActionTrack();
            const bool ran = t != nullptr && TargetCommands::run (id, *t, audioEngine);
            repaintTracks();
            return ran;
        }, [this, id] { auto* t = getActionTrack(); return t != nullptr && TargetCommands::canRun (id, *t, audioEngine); },
           [this, id] { auto* t = getActionTrack(); return t != nullptr && TargetCommands::isOn (id, *t, audioEngine); });

    //== Piano Roll ============================================================
    // Its keys go to the editor itself; these are for the Command Palette.
    for (auto& a : actions.getActions())
        if (a.id.startsWith ("pianoRoll."))
            actions.add (a.id, [this, id = a.id] { auto* editor = getActivePianoRoll(); return editor != nullptr && editor->performAction (id); },
                         [this] { return getActivePianoRoll() != nullptr; });

    //== Help ==================================================================
    actions.add ("app.commandPalette", [this]
    {
        if (commandPalette.isVisible()) commandPalette.close();
        else                            commandPalette.open();
    });
    actions.add ("help.manual", []
    {
        if (! UserManual::open())
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "User Manual",
                "The manual could not be opened. It is saved at:\n" + UserManual::getFile().getFullPathName());
    });
    actions.add ("help.shortcuts",    [this] { KeyboardShortcutsDialog::launch (audioEngine.getKeymap(), audioEngine.getUserSettings()); });
    actions.add ("help.checkUpdates", [this] { updater.checkNow(); });
    actions.add ("help.autoUpdate",   [this] { updater.setAutoCheckEnabled (! updater.isAutoCheckEnabled()); },
                 always, [this] { return updater.isAutoCheckEnabled(); });
    actions.add ("help.about",        [] { AboutDialog::launch(); });

    actions.add ("edit.macros", [this] { showMacroEditor(); });
    registerMacros();

    const auto missing = actions.getMissing();
    jassert (missing.isEmpty());   // an action in the catalogue does nothing
    if (! missing.isEmpty())
        juce::Logger::writeToLog ("Actions without code: " + missing.joinIntoString (", "));
}

/** Puts the user's macros among the actions: keys, the Edit menu and the Command Palette. */
void MainComponent::registerMacros()
{
    actions.refreshMacros();
    for (auto& macro : audioEngine.macros)
        actions.add (macro.id, [this, id = macro.id]
        {
            const auto& all = audioEngine.macros;
            const auto it = std::find_if (all.begin(), all.end(), [&] (auto& m) { return m.id == id; });
            if (it == all.end()) return;
            const auto name = it->name;
            const auto outcome = Aerion::Macros::run (*it, actions, audioEngine.getUndoManager());
            if (! outcome.ok())
                showHintFor ("MACRO STOPPED", name + " stopped at step " + juce::String (outcome.failedStep + 1) + ", " + outcome.failedName
                                                + ": it cannot run right now. Undo takes back the steps before it.");
        });
}

void MainComponent::showMacroEditor()
{
    if (macroWindow == nullptr)
    {
        juce::DialogWindow::LaunchOptions o;
        o.content.setOwned (new MacroEditor (audioEngine.macros, audioEngine.getKeymap(),
            [this] (const Aerion::MacroList& list)
            {
                audioEngine.macros = list;
                Aerion::Macros::save (list, audioEngine.getUserSettings());
                registerMacros();
            },
            [this] (const Aerion::Macro& macro) -> juce::String
            {
                if (macro.steps.isEmpty()) return "This macro has no steps yet.";
                const auto outcome = Aerion::Macros::run (macro, actions, audioEngine.getUndoManager());
                return outcome.ok() ? juce::String ("All steps ran.")
                                    : "Stopped at step " + juce::String (outcome.failedStep + 1) + ", " + outcome.failedName + ": it cannot run right now.";
            },
            [this] { actions.perform ("help.shortcuts"); }));
        o.dialogTitle                  = "Macros";
        o.dialogBackgroundColour       = Theme::bgPanel;
        o.escapeKeyTriggersCloseButton = true;
        o.useNativeTitleBar            = Theme::nativeTitleBars;
        o.resizable                    = false;
        macroWindow = o.launchAsync();
    }
    macroWindow->toFront (true);
}
