#pragma once
#include <JuceHeader.h>
#include "ProjectData.h"
#include "AudioEngine.h"
#include "GoogleDriveClient.h"
#include "AI/InferenceService.h"
#include "AI/ModelRegistry.h"
#include "AI/ClipAnalysis.h"
#include "AI/ClipToMidi.h"
#include "AI/ClipStems.h"
#include "AerionTooltipWindow.h"
#include "UIComponents.h"
#include "Export/MixdownExportDialog.h"
#include "UI/GraphicsEngine.h"
#include "UI/UiScale.h"
#include "Updates/Updater.h"
#include "Views/ConvertToMidiDialog.h"
#include "Views/AssistantPanel.h"
#include "Views/CommandPalette.h"
#include "Actions/ActionRegistry.h"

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

    // AudioEngineManager::Listener
    void editStateChanged() override;
    void engineStatusChanged() override;
    void pluginFaulted (const juce::String& pluginName, PluginFaultMonitor::Stage, const juce::String& reason) override;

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
    juce::Array<juce::File> importMidiAndKeepAudio (const juce::Array<juce::File>& files,
                                                    tracktion::AudioTrack* target, double time);
    void exportMixdown();
    void showAudioSettings();

    void detachMixer();
    void reattachMixer();

    // Workspace layouts — a named snapshot of the arrangement of panels/windows.
    // Persisted app-wide (not per-project) via appProperties, alongside the keymap.
    struct WorkspaceLayout
    {
        juce::String name;
        bool inspectorCollapsed = false;
        bool browserCollapsed   = false;
        bool mixerDetached      = false;
        int  bottomPanel        = 0;   // 0 = Mixer, 1 = Piano Roll
        int  mixerHeight        = 320;
        bool insertRackShown    = false;
    };

    static std::vector<WorkspaceLayout> builtInLayouts();
    WorkspaceLayout captureCurrentLayout (juce::String name) const;
    void applyWorkspaceLayout (const WorkspaceLayout& layout);
    void applyWorkspaceLayoutByName (const juce::String& name);
    void saveCurrentWorkspaceLayout();
    void deleteWorkspaceLayout (const juce::String& name);
    void loadWorkspaceLayouts();
    void persistWorkspaceLayouts();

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
    void showHintFor (const juce::String& text, const juce::String& tooltip);
    void copySelectedClips();
    void cutSelectedClips();
    void pasteClipsAtPlayhead();
    void duplicateSelectedClips();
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

    /** A horizontal divider to drag: a line across with a grip in the middle,
        lit while the mouse is over it or dragging it. */
    struct DividerGrip : public juce::Component
    {
        static constexpr int kHeight = 8;

        DividerGrip() { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); setRepaintsOnMouseActivity (true); }

        void paint (juce::Graphics& g) override
        {
            const bool lit = isMouseOverOrDragging();
            const auto b = getLocalBounds().toFloat();
            g.setColour (lit ? Theme::active.withAlpha (0.12f) : Theme::bgBase);
            g.fillRect (b);
            g.setColour (lit ? Theme::active.withAlpha (0.7f) : Theme::border.brighter (0.15f));
            g.fillRect (b.withSizeKeepingCentre (b.getWidth(), 1.0f));

            // The grip: a pill with three dots.
            const auto c = b.getCentre();
            const auto pill = juce::Rectangle<float> (44.0f, 6.0f).withCentre (c);
            g.setColour (lit ? Theme::active.withAlpha (0.35f) : Theme::surface);
            g.fillRoundedRectangle (pill, 3.0f);
            g.setColour (lit ? Theme::active : Theme::border.brighter (0.3f));
            g.drawRoundedRectangle (pill.reduced (0.5f), 3.0f, 1.0f);
            g.setColour (lit ? Theme::textMain : Theme::textMuted);
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (juce::Rectangle<float> (2.5f, 2.5f).withCentre (c.translated ((float) i * 7.0f, 0.0f)));
        }
    };

    /** The divider above the Mixer, Piano Roll or Console: drag to resize it. */
    struct MixerResizer : public DividerGrip
    {
        MixerResizer (MainComponent& mc) : owner (mc) {}
        void mouseDown (const juce::MouseEvent&) override
        {
            startHeight = owner.bottomPanelCollapsed ? owner.shownInsertBarHeight : owner.shownMixerHeight;
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            // With the Mixer (or Piano Roll) folded away, this divider sizes the insert bar.
            if (owner.bottomPanelCollapsed)
            {
                owner.insertBarHeight = juce::jmax (InsertRack::kCompactH, startHeight - e.getDistanceFromDragStartY());
                owner.resized();
                return;
            }
            owner.mixerHeightChosen = true;
            owner.mixerHeight = juce::jlimit (100, juce::jmax (140, owner.getHeight() - 400),
                                              startHeight - e.getDistanceFromDragStartY());
            owner.resized();
        }
        void mouseUp (const juce::MouseEvent&) override   { owner.saveInsertBarHeight(); }
        MainComponent& owner;
        int startHeight = 0;
    };

    /** The divider above the insert bar: drag to make the bar (and every
        resizable plugin in it) taller or shorter; the panel above gives way. */
    struct InsertBarResizer : public DividerGrip
    {
        InsertBarResizer (MainComponent& mc) : owner (mc) {}
        void mouseDown (const juce::MouseEvent&) override
        {
            startBar = owner.shownInsertBarHeight;
            startMixer = owner.shownMixerHeight;
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            const int dy = e.getDistanceFromDragStartY();
            owner.insertBarHeight = juce::jmax (InsertRack::kCompactH, startBar - dy);
            if (! owner.bottomPanelCollapsed)
            {
                owner.mixerHeightChosen = true;
                owner.mixerHeight = juce::jmax (100, startMixer + dy);
            }
            owner.resized();
        }
        void mouseUp (const juce::MouseEvent&) override   { owner.saveInsertBarHeight(); }
        MainComponent& owner;
        int startBar = 0, startMixer = 0;
    };

    // Thin clickable strip that collapses/expands the adjacent panel
    struct PanelCollapseBtn : public juce::Component
    {
        bool collapsed = false;
        bool isLeft;   // true = Inspector side, false = Browser side
        std::function<void()> onClick;

        PanelCollapseBtn (bool left) : isLeft (left)
        {
            setMouseCursor (juce::MouseCursor::PointingHandCursor);
        }

        void paint (juce::Graphics& g) override
        {
            auto b = getLocalBounds().toFloat();
            g.setColour (juce::Colour (0xff1a1f2b));
            g.fillRoundedRectangle (b, 3.0f);

            // Arrow chevron
            const float cx = b.getCentreX(), cy = b.getCentreY();
            const float aw = 5.0f, ah = 8.0f;
            bool pointRight = isLeft ? collapsed : !collapsed;
            juce::Path arrow;
            if (pointRight) {
                arrow.addTriangle (cx - aw * 0.5f, cy - ah * 0.5f,
                                   cx + aw * 0.5f, cy,
                                   cx - aw * 0.5f, cy + ah * 0.5f);
            } else {
                arrow.addTriangle (cx + aw * 0.5f, cy - ah * 0.5f,
                                   cx - aw * 0.5f, cy,
                                   cx + aw * 0.5f, cy + ah * 0.5f);
            }
            g.setColour (isMouseOver() ? juce::Colour (0xff63b3ed) : juce::Colour (0xff4a5568));
            g.fillPath (arrow);
        }

        void mouseEnter (const juce::MouseEvent&) override { repaint(); }
        void mouseExit  (const juce::MouseEvent&) override { repaint(); }
        void mouseUp    (const juce::MouseEvent&) override
        {
            collapsed = !collapsed;
            repaint();
            if (onClick) onClick();
        }
    };

    AudioEngineManager audioEngine;
    GoogleDriveClient driveClient;
    // Declared before the service so they outlive its jobs.
    Aerion::AI::AnalysisCache analysisCache;   // tempo / key results per audio file
    Aerion::AI::ClipAnalysis  clipAnalysis { localAI, analysisCache };
    Aerion::AI::ClipToMidi    clipToMidi { localAI, analysisCache };
    Aerion::AI::ClipStems     clipStems { localAI, analysisCache };
    Aerion::AI::InferenceService localAI;   // Local AI jobs; no thread until the first one
    Aerion::AI::ModelRegistry localModels;  // installed with Aerion (Audio > Local AI Models...)
    ProjectData projectData;

    Aerion::ActionRegistry actions;
    CommandPalette commandPalette { actions, audioEngine.getKeymap() };
    DAWMenuBar menuBar;
    std::unique_ptr<DAWMenuBar::SystemMenuBar> systemMenuBar;   // macOS: the menus at the top of the screen
    DAWToolbar toolbar;
    Inspector  inspector { audioEngine, projectData };
    Browser    browser   { audioEngine };

    // The assistant: a tab of the Browser, or a window of its own. Offered only
    // with Refract installed.
    class AssistantWindow;
    Aerion::Assistant::Session assistant { audioEngine, audioEngine.getUserSettings() };
    AssistantPanel assistantPanel { assistant };
    std::unique_ptr<AssistantWindow> assistantWindow;
    void showAssistant();
    void detachAssistant();
    void dockAssistant();

    Timeline   timeline  { audioEngine, projectData };
    Mixer      mixer     { audioEngine, projectData };
    Transport  transport { audioEngine, projectData };
    TimelinePlayheadOverlay playheadOverlay { timeline, audioEngine };

    // The bottom panel (Mixer, Piano Roll, Console). Until the divider is
    // dragged or a workspace is applied it takes kDefaultMixerShare of the
    // window's height: 320 px in an 858 px window, on every screen size.
    static constexpr float kDefaultMixerShare = 320.0f / 858.0f;
    int  mixerHeight       = 320;    // the height asked for; resized() clamps it to the window
    bool mixerHeightChosen = false;  // set by a drag or a workspace
    int  shownMixerHeight  = 320;    // what resized() last laid out
    MixerResizer    mixerResizer    { *this };
    PanelCollapseBtn inspectorToggle { true  };
    PanelCollapseBtn browserToggle   { false };

    enum class BottomPanel { Mixer, PianoRoll };
    BottomPanel bottomPanel = BottomPanel::Mixer;
    std::unique_ptr<PianoRollEditor> embeddedPianoRoll;
    tracktion::MidiClip* embeddedClip = nullptr;
    std::unique_ptr<PianoRollClipWatch> embeddedClipWatch;   // closes the editor when its clip is deleted
    void closeEmbeddedPianoRoll();
    // Piano Rolls in their own windows, one per clip at most.
    std::vector<std::unique_ptr<PianoRollWindow>> pianoRollWindows;
    PianoRollWindow* findPianoRollWindow (const tracktion::MidiClip& clip) const;
    void openPianoRollWindow (tracktion::MidiClip& clip);
    void closePianoRollWindow (PianoRollWindow* window, bool dock);
    /** The embedded editor and every Piano Roll window: before the project goes. */
    void closeAllPianoRolls();
    /** Shortcuts pressed in the Mixer, Piano Roll or Plugin Overview window. */
    bool keyPressedInPanelWindow (const juce::KeyPress& key);
    void trackColoursChanged();
    juce::TextButton tabMixer     { "MIXER" };
    juce::TextButton tabPianoRoll { "PIANO ROLL" };
    juce::TextButton tabInserts   { "INSERTS" };
    // Clicking the shown tab again folds the panel away (the insert bar can stay).
    bool bottomPanelCollapsed = false;

    // The insert bar (plugin overview): the selected track's plugins, under the
    // Mixer or Piano Roll or on its own; as tall as the user drags it.
    InsertRack       insertBar { audioEngine };
    InsertBarResizer insertBarResizer { *this };
    bool insertBarShown       = false;
    int  insertBarHeight      = InsertRack::kCompactH;   // asked for; resized() fits it to the window
    int  shownInsertBarHeight = InsertRack::kCompactH;   // what resized() last laid out
    void loadInsertBarHeight();   // from the open project; new projects start compact
    void setInsertBarShown (bool shown);
    void saveInsertBarHeight();

    std::unique_ptr<PluginOverviewWindow> pluginOverviewWindow;
    void showPluginOverview();     // detaches the insert bar into its own window
    void dockInsertBar (bool show); // closes that window; shows the bar docked if asked
    bool insertBarDetached          = false;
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

    static constexpr int kInspectorW = 260;
    static constexpr int kBrowserW   = 270;
    static constexpr int kToggleW    = 14;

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
    int autoSaveIntervalMs = 5 * 60 * 1000;  // 5 min default

    std::vector<WorkspaceLayout> customLayouts;
    juce::String activeLayoutName;

    // Help -> Check for Updates, and the quiet check after startup.
    Updater updater { audioEngine.getUserSettings() };

    // Display-synced clock for everything that animates during playback. Declared
    // last so it is destroyed first, before anything its callback touches.
    void onDisplayFrame (double nowSec);
    juce::VBlankAttachment displayClock { this, [this] (double nowSec) { onDisplayFrame (nowSec); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
