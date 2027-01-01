#pragma once
#include <JuceHeader.h>
#include "UI/StartupMark.h"
#include "ProjectData.h"
#include "Workspace/Profile.h"
#include "AudioEngine.h"
#include "GoogleDriveClient.h"
#include "AI/InferenceService.h"
#include "AI/ModelRegistry.h"
#include "AI/ClipAnalysis.h"
#include "AI/ClipToMidi.h"
#include "AI/ClipStems.h"
#include "AI/SongBreakdown.h"
#include "AerionTooltipWindow.h"
#include "UIComponents.h"
#include "Export/MixdownExportDialog.h"
#include "UI/GraphicsEngine.h"
#include "UI/UiScale.h"
#include "UI/KeyboardPlaying.h"
#include "UI/Themes.h"
#include "Updates/Updater.h"
#include "Views/ConvertToMidiDialog.h"
#include "Views/AssistantPanel.h"
#include "Views/CommandPalette.h"
#include "Actions/ActionRegistry.h"
#include "Workspace/WorkspaceHost.h"
#include "Views/ThemeEditor.h"

class MainComponent  : public juce::Component,
                       public juce::DragAndDropContainer,
                       public juce::Timer,
                       public juce::KeyListener,
                       public AudioEngineManager::Listener,
                       public juce::ValueTree::Listener
{
public:
    MainComponent();
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void timerCallback() override;

    // The main window only gets its native peer once it is on the desktop, so
    // the graphics engine choice is applied here rather than in the constructor.
    void parentHierarchyChanged() override { graphicsEngine.apply(); }

    bool keyPressed (const juce::KeyPress& key, juce::Component* origin) override;

    /** Asks a new user once whether they come from another DAW. */
    void offerWorkspaceOnFirstStart();

    // AudioEngineManager::Listener
    void editStateChanged() override;
    void engineStatusChanged() override;
    void pluginFaulted (const juce::String& pluginName, PluginFaultMonitor::Stage, const juce::String& reason) override;
    void pluginWindowBlocked (const juce::String& pluginName, bool plainControlsOpened) override;
    juce::String lastEndedPlugin;
    juce::uint32 lastEndedPluginTime = 0;

    AudioEngineManager& getAudioEngine() { return audioEngine; }
    void requestQuit();

    // juce::ValueTree::Listener
    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i) override;
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override {}
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override {}
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override {}

private:
    /** F6: moves keyboard focus to the next of toolbar, Timeline, Mixer and transport. */
    void focusNextPane();

    void doCreateNewProject();
    void openTemplate (const juce::File& templateFile);
    void saveProjectAsTemplate();
    void saveTrackAsTemplate (tracktion::Track* track);
    void insertTrackTemplate (const juce::File& file);
    /** The name + "Include clips" dialog both kinds of template use; asks
        before replacing an existing file. save returns false on failure. */
    void askTemplateName (const juce::String& title, const juce::String& message,
                          const juce::String& defaultName, const juce::String& includeClipsText,
                          std::function<juce::File (const juce::String&)> fileForName,
                          std::function<bool (const juce::String&, bool)> save);
    void createNewProject();
    void doOpenProjectChooser();
    void openProject();
    void saveProject();
    void saveProjectAs();
    void collectAndSaveAs();
    void importAudioFile();
    /** Imports the MIDI files among `files` (the first may go on `target`) and
        says which files could not be imported; returns the audio files left. */
    /** Copies the audio files among `files` that are in the cloud or on the
        network into the project, in the background, then hands over the files to
        use. At once when there is nothing to copy. */
    void bringIntoProject (const juce::Array<juce::File>& files, std::function<void (const juce::Array<juce::File>&)> then);

    juce::Array<juce::File> importMidiAndKeepAudio (const juce::Array<juce::File>& files,
                                                    tracktion::AudioTrack* target, double time);
    void exportMixdown();
    void showAudioSettings();

    void detachMixer();
    void reattachMixer();

    // Workspaces: where the panels are, by name. They belong to the user, not the
    // project, and are kept in the settings next to the keymap.
    using Panel = Aerion::Workspace::Panel;
    using WorkspaceLayout = Aerion::Workspace::Profile;

    static std::vector<WorkspaceLayout> builtInLayouts();
    WorkspaceLayout captureCurrentLayout (juce::String name) const;
    void applyWorkspaceLayout (const WorkspaceLayout& layout);
    void applyWorkspaceLayoutByName (const juce::String& name);
    void saveCurrentWorkspaceLayout();
    void deleteWorkspaceLayout (const juce::String& name);
    void loadWorkspaceLayouts();
    /** Uses the parts a workspace has. What it replaces is kept as a workspace
        of its own first, so nothing the user made is lost. */
    void applyProfile (const Aerion::Workspace::Profile&, bool keepCurrent);
    /** Everything as it is now, for sharing. */
    Aerion::Workspace::Profile currentProfile (const juce::String& name) const;
    void showWorkspaceChooser();
    void exportWorkspace();
    void importWorkspace();
    /** Reads what the user chose to show and how Aerion behaves (at startup). */
    void loadCustomisation();
    void buttonsChanged();
    void behaviourChanged();
    void applyNewProjectChoices();
    /** `page`: an Arrangement::Place, or -1 for how Aerion behaves. */
    void showCustomise (int page);
    juce::Component::SafePointer<juce::DialogWindow> customiseWindow;
    bool isFirstStart = false;
    void persistWorkspaceLayouts();
    void resetWorkspace();
    /** Keeps the panels as they are now for the next start. */
    void rememberWorkspace();
    void togglePanel (Panel);

    // Moving panels: by dragging a tab or a grip, or from the panel's menu.
    /** Uses a layout in which `moved` has a new place; it comes back from its own window. */
    void usePanelPlaces (Panel moved, const Aerion::Workspace::Layout&);
    /** No target: along that edge of the window. */
    void movePanel (Panel, std::optional<Panel> target, Aerion::Workspace::Layout::Side);
    bool canPanelFloat (Panel) const;
    bool isPanelInWindow (Panel) const;
    void setPanelInWindow (Panel, bool inWindow, std::optional<juce::Point<int>> screenPosition = {});
    juce::PopupMenu panelMenu (Panel);
    bool isTransportAtTop() const;

    void updateTitleBar();
    void syncToolbarFromEngine();
    void setActiveTool (EditTool);
    /** Splits the selected clip at the playhead, or with no clip selected,
        every clip under the playhead on the selected tracks. */
    void splitClipsAtPlayhead();
    void setGrid (double interval, bool adaptive);
    void toggleRippleEdit();
    void nudgeOrTrimClip (bool trim, double direction);
    void quantizeSelection();
    void humanizeSelection();
    PianoRollEditor* editorWithSelectedNotes();
    juce::Array<tracktion::Clip*> selectedClipsToEdit();
    void showHintFor (const juce::String& text, const juce::String& tooltip);
    void copySelectedClips();
    void cutSelectedClips();
    void pasteClipsAtPlayhead();
    void duplicateSelectedClips();
    void joinClips (const juce::Array<tracktion::Clip*>& clips);
    void captureMidi();
    void syncMenuBarState();

    /** Gives every action of the catalogue its code (MainComponentActions.cpp). */
    void registerActions();
    /** The Piano Roll that note commands act on: the one in the active window,
        else the docked one, else any that is showing. */
    PianoRollEditor* getActivePianoRoll() const;
    /** What M, S and R act on: the Mixer strip with keyboard focus, else the
        first selected track. */
    tracktion::Track* getActionTrack() const;
    void attachToCurrentEditState();
    void detachFromObservedEditState();
    void syncInspectorToTrack (tracktion::Track* track);

    Aerion::StartupMark markStart  { "opening the window" };
    AudioEngineManager audioEngine;
    Aerion::StartupMark markEngine { "the audio engine" };
    GoogleDriveClient driveClient;
    // Declared before the service so they outlive its jobs.
    Aerion::AI::AnalysisCache analysisCache;   // tempo / key results per audio file
    Aerion::AI::ClipAnalysis  clipAnalysis { localAI, analysisCache };
    Aerion::AI::ClipToMidi    clipToMidi { localAI, analysisCache };
    Aerion::AI::ClipStems     clipStems { localAI, analysisCache };
    Aerion::AI::SongListener  songListener { localAI, analysisCache };
    Aerion::AI::ClipPitch     clipPitch { localAI, analysisCache };
    Aerion::AI::InferenceService localAI;   // Local AI jobs; no thread until the first one
    Aerion::AI::ModelRegistry localModels;  // installed with Aerion (Audio > Local AI Models...)
    ProjectData projectData;
    Aerion::StartupMark markLocalAI { "Local AI" };

    Aerion::ActionRegistry actions;
    Aerion::KeyboardPlaying keyboardPlaying;
    CommandPalette commandPalette { actions, audioEngine.getKeymap() };
    DAWMenuBar menuBar;
    std::unique_ptr<DAWMenuBar::SystemMenuBar> systemMenuBar;   // macOS: the menus at the top of the screen
    DAWToolbar toolbar;
    Inspector  inspector { audioEngine, projectData };
    Browser    browser   { audioEngine };
    Aerion::StartupMark markBrowser { "the menus, Inspector and Browser" };

    // The assistant: a tab of the Browser, or a window of its own. Offered only
    // with Refract installed.
    class AssistantWindow;
    Aerion::Assistant::Session assistant { audioEngine, audioEngine.getUserSettings() };
    AssistantPanel assistantPanel { assistant };
    Aerion::StartupMark markAssistant { "Refract" };
    std::unique_ptr<AssistantWindow> assistantWindow;
    void showAssistant();
    void detachAssistant();
    void dockAssistant();

    Timeline   timeline  { audioEngine, projectData };
    Mixer      mixer     { audioEngine, projectData };
    Transport  transport { audioEngine, projectData };
    TimelinePlayheadOverlay playheadOverlay { timeline, audioEngine };
    Aerion::StartupMark markPanels { "the Timeline, Mixer and Transport" };

    Aerion::Workspace::Host workspace { *this };
    bool isPanelShown (Panel p) const   { return workspace.isShown (p); }   // in the main window
    bool isPanelOpen (Panel p) const    { return isPanelShown (p) || isPanelInWindow (p); }

    std::unique_ptr<PianoRollEditor> embeddedPianoRoll;
    tracktion::MidiClip* embeddedClip = nullptr;
    std::unique_ptr<PianoRollClipWatch> embeddedClipWatch;   // closes the editor when its clip is deleted
    void closeEmbeddedPianoRoll();
    // The Pitch Editor takes the Piano Roll's place while an audio clip is open in it.
    struct PitchWindow { std::unique_ptr<PitchEditorWindow> window; std::unique_ptr<PianoRollClipWatch> watch; };
    std::unique_ptr<PitchEditor> embeddedPitch;
    std::vector<PitchWindow> pitchWindows;
    void setUpPitchEditing();
    void registerMacros();
    void showMacroEditor();
    juce::Component::SafePointer<juce::DialogWindow> macroWindow;
    void openPitchEditor (tracktion::WaveAudioClip& clip, bool correct = false);
    PitchEditor* openPitchWindow (tracktion::WaveAudioClip& clip);
    void closePitchWindow (PitchEditorWindow* window, bool dock);
    void updateClipPitch();
    // Piano Rolls in their own windows, one per clip at most.
    std::vector<std::unique_ptr<PianoRollWindow>> pianoRollWindows;
    PianoRollWindow* findPianoRollWindow (const tracktion::MidiClip& clip) const;
    void openPianoRollWindow (tracktion::MidiClip& clip);
    void closePianoRollWindow (PianoRollWindow* window, bool dock);
    /** The embedded editor and every Piano Roll window: before the project goes. */
    void closeAllPianoRolls();
    /** Shortcuts pressed in the Mixer, Piano Roll or Plugin Overview window. */
    bool keyPressedInPanelWindow (const juce::KeyPress& key);
    void addPlayedChord();
    void trackColoursChanged();
    juce::TextButton tabInserts { "INSERTS" };

    // The insert bar (plugin overview): the selected track's plugins, under the
    // Mixer or Piano Roll or on its own; as tall as the user drags it.
    InsertRack       insertBar { audioEngine };
    bool isInsertBarShown() const    { return ! workspace.layout.getState (Panel::inserts).hidden; }
    bool isInsertBarDetached() const { return workspace.layout.getState (Panel::inserts).floating; }
    void loadInsertBarHeight();   // from the open project; new projects start compact
    void setInsertBarShown (bool shown);
    void saveInsertBarHeight();

    std::unique_ptr<PluginOverviewWindow> pluginOverviewWindow;
    void showPluginOverview();     // detaches the insert bar into its own window
    void dockInsertBar (bool show); // closes that window; shows the bar docked if asked
    bool insertBarShownBeforeDetach = false;

    // The Piano Roll tab with no clip open: a hint, and a button that makes a
    // MIDI clip on the selected MIDI track.
    struct PianoRollEmptyState : public juce::Component
    {
        PianoRollEmptyState();
        void paint (juce::Graphics&) override;
        void resized() override;
        void update (tracktion::Track* selected);
        juce::TextButton newClipBtn { "NEW MIDI CLIP" };
        bool midiTrackSelected = false;
    };
    PianoRollEmptyState pianoRollEmpty;
    /** The PIANO ROLL tab: opens the selected track's MIDI clip (the one under the
        playhead, else its first), or shows the empty state. */
    void showPianoRollTab (bool toggleIfShown);
    tracktion::MidiClip* findMidiClipFor (tracktion::Track*);
    void createMidiClipOnSelectedTrack();

    MetalLookAndFeel metalLookAndFeel;
    std::unique_ptr<AerionTooltipWindow> tooltipWindow;

    GraphicsEngine::Policy graphicsEngine;

    double lastTransportPos = -1.0;
    bool lastIsPlaying = false;
    double lastMeterFrameSec = 0.0;
    double lastPlayheadFrameSec = 0.0;

    // View -> Lightweight UI: 0 = Auto, 1 = On, 2 = Off (see Theme::lightweightUi).
    static constexpr const char* kLightweightUiKey = "lightweightUi";
    int lightweightUiChoice = 0;
    void applyLightweightUi (int choice);
    /** Puts a theme on the screen; `remember` keeps it for the next start. */
    void applyTheme (const Theme::Palette&, bool remember = true);
    void applyDensity (int choice);
    void showThemeEditor();
    static constexpr const char* kThemeKey = "theme";
    static constexpr const char* kDensityKey = "density";
    juce::String themeName { "Aerion Dark" };
    int densityChoice = 1;
    juce::Component::SafePointer<juce::DialogWindow> themeWindow;

    // View -> UI Size: 0 = Auto, else percent (see UI/UiScale.h). Main.cpp
    // applies the saved size at startup, before any window opens.
    int uiSizeChoice = 0;
    void applyUiSize (int choice);

    // Transport -> Follow Playback (also the toolbar button and F): the
    // Timeline pages to keep the playhead in view. Off by default; remembered
    // for the user, not the project.
    static constexpr const char* kFollowPlaybackKey = kFollowPlaybackSettingKey;
    void setFollowPlayback (bool shouldFollow);
    double meterTailUntilSec = 0.0;
    juce::uint32 lastChoreMs = 0;

    // Drives periodic profiling reports off the existing chores timer; compiles
    // away entirely unless AERION_ENABLE_PROFILING is on.
    AERION_PROFILE_REPORTER (profileReporter);

    class MixerWindow;
    void bringMixerWindowForward();
    std::unique_ptr<MixerWindow> mixerWindow;
    class SidePanelWindow;
    std::unique_ptr<SidePanelWindow> inspectorWindow, browserWindow;
    std::unique_ptr<SidePanelWindow>& sideWindow (Panel p)   { return p == Panel::browser ? browserWindow : inspectorWindow; }
    std::unique_ptr<MidiMappingsWindow> midiMappingsWindow;
    void showMidiMappings();
    std::unique_ptr<ControlSurfacesWindow> controlSurfacesWindow;
    void showControlSurfaces();
    std::unique_ptr<SyncWindow> syncWindow;   // Audio > Timecode and Sync...
    void showSyncWindow();
    std::unique_ptr<ModelManagerWindow> modelManagerWindow;
    void showModelManager();
    /** Shows Refract's tools where they belong, or takes them away. */
    void offerRefract();
    // Analyse > Detect Tempo / Detect Key (action: "clip.detectTempo" / "clip.detectKey")
    void analyseClip (tracktion::Clip& clip, const juce::String& action);
    void analyseSelectedClip (const juce::String& action);
    void showAnalysisResult (const Aerion::AI::ClipAnalysisResult& result);
    // Analyse > Convert to MIDI...: asks for the Basic Pitch model if needed,
    // runs it, then shows the preview dialog.
    void convertClipToMidi (tracktion::EditItemID clipID);
    void showConvertToMidi (const Aerion::AI::MidiConversion& conversion);
    void separateClipStems (tracktion::EditItemID clipID);
    void insertSeparatedStems (const Aerion::AI::StemResult& result);
    // Runs `then`, on computers with little memory only once the user agrees.
    // `refused` is called when they do not.
    void confirmStemMemory (const juce::String& title, std::function<void()> then, std::function<void()> refused = {});
    // Analyse > Break Down Song, and the assistant's tool of that name. `done`
    // gets the breakdown, with an error when there is none.
    void breakDownClip (tracktion::EditItemID clipID, std::function<void (const Aerion::AI::SongBreakdown&)> done);
    void showSongBreakdown (const Aerion::AI::SongBreakdown&);
    std::unique_ptr<juce::DocumentWindow> songBreakdownWindow;
    std::unique_ptr<ConvertToMidiDialog> convertToMidiDialog;
    Aerion::AI::BasicPitch::Settings midiConversionSettings;   // the dialog's last settings
    // While a Local AI job runs, the toolbar shows its name and progress;
    // clicking it cancels the job.
    void updateJobChip();
    juce::String jobChipText;
    // After a short loop is imported: detect its tempo and, if it differs from
    // the project's, offer Follow Tempo in the toolbar (Audio > Suggest Tempo
    // for Imported Loops turns it off).
    void suggestLoopTempo (tracktion::WaveAudioClip* clip);
    bool isLoopTempoSuggestionOn();
    int loopHintToken = 0;
    std::unique_ptr<LoudnessWindow> loudnessWindow;
    void showLoudnessMeter();

    std::unique_ptr<juce::FileChooser> fileChooser;

    juce::File currentProjectFile;
    juce::ValueTree observedEditState;
    bool hasUnsavedChanges = false;          // set by editStateChanged; see projectHasUnsavedChanges()
    bool titleShowsUnsavedChanges = false;

    bool projectHasUnsavedChanges() const;
    void markProjectClean();
    void refreshFromEngine();
    bool pendingNewProjectAfterSave = false;
    bool pendingQuitAfterSave = false;

    int autoSaveElapsedMs = 0;
    bool autoSaveNeeded = true;   // once more after saving or opening, then only while there are unsaved changes
    int autoSaveIntervalMs = 5 * 60 * 1000;  // 5 min default

    std::vector<WorkspaceLayout> customLayouts;
    juce::String offeredWorkspace;   // the state right after one was applied; see applyProfile
    juce::String activeLayoutName;
    bool pasteChords = false;   // chords were copied last, not clips

    // Help -> Check for Updates, and the quiet check after startup.
    Updater updater { audioEngine.getUserSettings() };

    // Display-synced clock for everything that animates during playback. Declared
    // last so it is destroyed first, before anything its callback touches.
    void onDisplayFrame (double nowSec);
    juce::VBlankAttachment displayClock { this, [this] (double nowSec) { onDisplayFrame (nowSec); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
