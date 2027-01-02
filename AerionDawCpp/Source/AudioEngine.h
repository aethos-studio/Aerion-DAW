#pragma once
#include <JuceHeader.h>
#include <bitset>
#include "KeyboardTouch.h"
#include "UI/StartupMark.h"
#include "UndoStep.h"
#include "Actions/Macros.h"
#include "Audio/Scales.h"
#include "Score/SpeedTrainer.h"
#include <map>
#include <optional>
#include <memory>
#include "Keymap.h"
#include "Export/MixdownExportJob.h"
#include "PluginFaultGuard.h"
#include "Audio/LoudnessMeter.h"
#include "Audio/OutputAnalysers.h"
#include "Audio/Timecode.h"
#include "Audio/TapTempo.h"
#include "UI/GridSteps.h"

namespace Aerion { class OutputTap; }

class AudioEngineManager : public juce::ChangeListener,
                           private juce::Timer
{
public:
    struct Listener
    {
        virtual ~Listener() = default;

        /** The project was edited: refresh, and it now has unsaved changes. */
        virtual void editStateChanged() = 0;

        /** Something the UI shows changed without editing the project: the audio
            device finished starting, a plugin scan ended, a project was loaded,
            created or saved, a freeze failed. Defaults to a plain refresh. */
        virtual void engineStatusChanged() { editStateChanged(); }

        /** A hosted plugin crashed while processing audio. It has been
            bypassed and the session kept running. */
        virtual void pluginFaulted (const juce::String& /*pluginName*/, PluginFaultMonitor::Stage, const juce::String& /*reason*/) {}

        /** A plugin's own window would freeze Aerion, so it stayed closed. Aerion's
            plain controls opened instead (told once per session), or nothing if
            the plugin has no settings to show (told every time). */
        virtual void pluginWindowBlocked (const juce::String& /*pluginName*/, bool /*plainControlsOpened*/) {}
    };

    /** Tracktion's own change tracking: true after any undoable edit (clip
        moves, trims, plugin changes, mute/solo...) since the last markEditSaved(). */
    bool hasUnsavedEdits() const;
    void markEditSaved();

    void addListener (Listener* l)      { listeners.add (l); }
    void removeListener (Listener* l)   { listeners.remove (l); }

    AudioEngineManager();
    ~AudioEngineManager() override;

    tracktion::Engine& getEngine() { return engine; }
    tracktion::Edit& getEdit()     { return *edit; }
    tracktion::Edit* getEditIfAny() noexcept { return edit.get(); }

    /** Tracktion's selection, kept in step with the Timeline's selected tracks.
        Control surfaces and Tracktion's clipboard helpers read it. */
    tracktion::SelectionManager& getSelectionManager()  { return selectionManager; }
    void setSelectedTracks (const juce::Array<tracktion::Track*>&);

    AerionKeymap& getKeymap()                   { return keymap; }
    /** The user's macros. After a change: Aerion::Macros::save, and MainComponent::registerMacros. */
    Aerion::MacroList macros;
    juce::PropertiesFile* getUserSettings()     { return appProperties.getUserSettings(); }
    /** The name of the folders with settings, the plugin list and recovery files.
        With AERION_PROFILE set, others: for trying Aerion out without touching
        the user's own. */
    static juce::String profileName (const juce::String& program);

    /** Where the user settings file lives; for reading a setting before the engine exists. */
    static juce::PropertiesFile::Options userSettingsOptions();

    void play()    { if (refusedWithoutDevice()) return; rememberStart(); edit->getTransport().play (false); applyPracticeSpeed(); }
    /** Stops; if the user wants that (Behaviour "stop"), the playhead goes back
        to where playback or recording began. */
    void stop();
    void record()  { if (refusedWithoutDevice()) return; stopSpeedTrainer(); setPracticeSpeed (100); rememberStart(); edit->getTransport().record (false); }
    /** Asked to play or record while no audio device is open: nothing would
        move. With this set, the request is dropped and the user is told. */
    std::function<void()> onNoAudioDevice;
    bool hasAudioDevice() const;
    
    bool isPlaying() const   { return edit->getTransport().isPlaying(); }
    bool isRecording() const { return edit->getTransport().isRecording(); }
    
    double getTransportPosition() const 
    { 
        if (auto* pc = edit->getTransport().getCurrentPlaybackContext())
            return pc->getPosition().inSeconds();
        return edit->getTransport().getPosition().inSeconds(); 
    }
    void setTransportPosition (double seconds) { edit->getTransport().setPosition(tracktion::TimePosition::fromSeconds(seconds)); }

    void setTempo (double bpm);
    /** Sets the project's (first) tempo as one undo step: Analyse > Detect Tempo. */
    void applyDetectedTempo (double bpm);
    void setTimeSig (int numerator, int denominator);
    int getNumTimeSigs() const;
    double getTimeSigStartBeat (int index) const;
    juce::String getTimeSigAtIndex (int index) const;
    void setTimeSigAtBeat (double beat, int numerator, int denominator);
    void setTimeSigAtPosition (double seconds, int numerator, int denominator);
    void removeTimeSigAtIndex (int index);
    void moveTimeSigAtIndexToBeat (int index, double beat);
    int getNumTempos() const;
    double getTempoStartBeat (int index) const;
    double getTempoBpm (int index) const;
    void insertTempoAtBeat (double beat, double bpm);
    /** Sets the tempo from this beat on, as a jump, or as a glide from the tempo
        before. Clips keep their beats. Begins no undo step. */
    void setTempoChange (double beat, double bpm, bool gradual);
    /** Whether the tempo glides to this point from the one before. */
    bool isTempoGradual (int index) const;
    void removeTempoAtIndex (int index);
    void setTempoBpmAtIndex (int index, double bpm);
    void moveTempoAtIndexToBeat (int index, double beat);

    juce::Array<tracktion::AudioTrack*> getAudioTracks();
    juce::Array<tracktion::Track*>      getTopLevelTracks();
    juce::Array<tracktion::Track*>      getMixerTracks();

    /** The track with this itemID, or nullptr. */
    tracktion::Track* findTrackById (const juce::String& id) const;
    /** Whether this pointer, kept from an earlier moment, is still a track of the project. */
    bool isLiveTrack (const tracktion::Track* track) const;
    /** Changes when another project is loaded or begun. */
    uint64_t getEditGeneration() const noexcept   { return editGeneration; }

    /** The track's own colour, the same in every view. Every track is given
        one when it is added (or when an older project is opened), so it stays
        with the track when tracks are moved or deleted. */
    juce::Colour getTrackColour (tracktion::Track*) const;
    /** One undo step for all of `tracks`; pass false to add to the last one. */
    void setTrackColour (const juce::Array<tracktion::Track*>& tracks, juce::Colour, bool newUndoStep = true);
    /** Colours the tracks that have none. A folder gets a colour of its own; a
        track takes the colour of the folder it is in, or else of the nearest
        folder above it. Before the first folder all tracks share one colour.
        Not undoable by itself: undoing "add track" removes the track with it. */
    void assignMissingTrackColours();
    
    void syncFolderRouting();

    /** Tracktion treats a folder as a submix when it has real insert plugins (Volume+Meter vs VCA-only). */
    bool isFolderSubmix (tracktion::FolderTrack* folder) const;
    void setFolderSubmix (tracktion::FolderTrack* folder, bool asSubmix);
    
    // Routing & Sends (Phase 4)
    void addSendToNewBus (tracktion::Track* track);
    void setAuxSendLevelDb (tracktion::AuxSendPlugin* plugin, float db);
    float getAuxSendLevelDb (tracktion::AuxSendPlugin* plugin);
    
    // Snapshots (Phase 5)
    void saveMixSnapshot (const juce::String& name);
    void recallMixSnapshot (const juce::String& name);
    juce::StringArray getMixSnapshotNames();

    tracktion::AudioTrack*  addAudioTrack();
    tracktion::AudioTrack*  addMidiTrack();

    /** A file with notes, by its extension: .mid, .midi, .smf, Guitar Pro's .gp3 to .gp,
        MusicXML, or text that holds tablature. */
    static bool isMidiFile (const juce::File&);
    /** True when Aerion can read the file as audio (a format it knows, and a
        length). Other files are refused rather than becoming empty clips. */
    bool canReadAudioFile (const juce::File&);

    /** Imports a Standard MIDI File at `startTimeSecs`: each track of the file
        that has notes becomes one MIDI clip as long as the file. The first
        goes on `target` when that is a MIDI track (and not frozen); the rest,
        or all when it is not, go on new MIDI tracks named after the file's
        tracks, below `target` or at the end. Notes keep their beat positions,
        so they follow the project tempo; the file's own tempo is not applied.
        One undo step, "Import MIDI File". Returns the first clip, or nullptr
        when the file cannot be read or has no notes. */
    /** Puts a MIDI file on the track a plugin is on, from the bar of the
        playhead or after the clips already there. */
    bool addMidiToTrackOf (juce::AudioProcessor&, const juce::File&);
    tracktion::MidiClip* importMidiFile (const juce::File&, tracktion::AudioTrack* target, double startTimeSecs);

    /** A note for createMidiTrackFromNotes: times in seconds from the clip's
        start; pitchWheel holds (time, 14-bit value, 8192 = centre) events. */
    struct ConvertedNote
    {
        double start = 0.0, length = 0.0;
        int pitch = 60, velocity = 100;
        std::vector<std::pair<double, int>> pitchWheel;
    };

    /** Analyse > Convert to MIDI: adds a MIDI track right below `source`, named
        `name`, with one clip over `range` that holds the notes. One undo step.
        Returns the new track, or nullptr. */
    tracktion::AudioTrack* createMidiTrackFromNotes (tracktion::Track& source, tracktion::TimeRange range,
                                                     const juce::String& name, const std::vector<ConvertedNote>& notes);
    /** Analyse > Separate Stems: adds a folder "<clip> Stems" right below the
        clip's track, with one audio track per stem; each holds a copy of `clip`
        (position, offset, speed, warp, pitch, fades, gain) playing its stem
        file. Mutes `clip`. One undo step. Returns the folder, or nullptr. */
    tracktion::FolderTrack* insertStemsForClip (tracktion::WaveAudioClip& clip, const juce::StringArray& names,
                                                const juce::Array<juce::File>& files);
    /** Analyse > Detect Chords: one marker per chord, named e.g. "Am", over
        `range`. Chord markers already in the range are replaced; other markers
        stay. With `snapToBeats`, a chord change within a quarter beat of a beat
        moves onto it. One undo step. Returns the number of markers written. */
    struct ChordMarker { double start = 0.0, end = 0.0; juce::String name; };
    int writeChordMarkers (tracktion::TimeRange range, const std::vector<ChordMarker>& chords, bool snapToBeats = true);

    // The chord lane. Each edit is one undo step.
    /** The song's chords, in time order. */
    std::vector<tracktion::MarkerClip*> getChords() const;
    tracktion::MarkerClip* findChord (tracktion::EditItemID) const;
    /** Adds a chord from `start` to `end`, or to the next chord if that is
        sooner; one it starts inside is cut short there. */
    tracktion::MarkerClip* addChord (double start, double end, const juce::String& name);
    void renameChord (tracktion::MarkerClip&, const juce::String& name);
    void deleteChord (tracktion::MarkerClip&);
    void clearChords();
    /** Moves where a chord starts, with the end of the one before it if they
        touch. Between those two only. The caller begins the undo step. */
    void setChordStart (tracktion::MarkerClip&, double start);
    void deleteChords (const std::vector<tracktion::EditItemID>&);
    /** Chords by their beats, to copy, paste and move them. */
    struct ChordInBeats { double beat = 0.0, length = 0.0; juce::String name; };
    std::vector<ChordInBeats> getChordsInBeats (const std::vector<tracktion::EditItemID>&) const;
    /** Writes chords over whatever chords are there, after taking `replacing`
        away. What a new chord covers in part keeps the rest of its length. */
    std::vector<tracktion::EditItemID> placeChords (const std::vector<ChordInBeats>&, const juce::String& undoName,
                                                    const std::vector<tracktion::EditItemID>& replacing = {});
    /** Names that cannot be read as a chord stay as they are. */
    void transposeChords (const std::vector<tracktion::EditItemID>&, int semitones);
    /** Writes the chords as notes to a new clip on `track`, or on a new MIDI track
        if that is null. Null if there is nothing to write. One undo step. */
    tracktion::MidiClip* chordsToMidi (const std::vector<tracktion::EditItemID>&, tracktion::AudioTrack* track);
    /** Plays the chord for a moment through `track`, or through the first MIDI
        track. Its notes, or empty if it cannot be read or nothing can play it. */
    std::vector<int> playChord (const juce::String& name, tracktion::AudioTrack* track);
    tracktion::FolderTrack* addFolderTrack();
    tracktion::FolderTrack* groupTracks (const juce::Array<tracktion::Track*>& tracks);
    void deleteTrack (tracktion::Track*);
    /** Deletes tracks with all that belongs to them (what is in a folder, open
        plugin windows, sends to a deleted bus) as one undo step. */
    void deleteTracks (const juce::Array<tracktion::Track*>&);

    // Move track after `preceding` within `folder` (nullptr = top level).
    // preceding = nullptr means insert as first child/top-level item.
    void moveTrackAfter (tracktion::Track* t, tracktion::Track* preceding, tracktion::FolderTrack* folder = nullptr);
    /** The same for several tracks as one undo step. They end up next to each
        other in the order they had; what is in a moved folder stays in it. */
    void moveTracksAfter (const juce::Array<tracktion::Track*>& tracks, tracktion::Track* preceding, tracktion::FolderTrack* folder = nullptr);

    // Record-arm state (per track itemID).
    void setTrackArmed (tracktion::Track*, bool);
    bool isTrackArmed (tracktion::Track*) const;
    float getTrackPeak (tracktion::Track*);
    float getTrackMaxPeak (tracktion::Track*);
    void  clearTrackMaxPeak (tracktion::Track*);

    void toggleTrackMute (tracktion::Track*);
    void toggleTrackSolo (tracktion::Track*);

    enum class TrackSwitch { mute, solo, arm };
    bool isTrackSwitchOn (TrackSwitch, tracktion::Track&) const;
    /** Flips the switch on `first`, and sets it the same way on all `tracks`. */
    void toggleTracks (TrackSwitch, tracktion::Track* first, const juce::Array<tracktion::Track*>& tracks);

    // Undo / Redo
    /** One step back or forward; tells the views, since it can add or remove
        tracks, clips and anything else they show. */
    void undo() { if (edit->getUndoManager().undo()) broadcastChange(); }
    void redo() { if (edit->getUndoManager().redo()) broadcastChange(); }
    juce::UndoManager& getUndoManager() { return edit->getUndoManager(); }

    // Audio Import
    void importAudioFile (const juce::File& file);

    // Insert a clip onto an existing track at a specific time position.
    tracktion::WaveAudioClip* insertAudioClipOnTrack (tracktion::AudioTrack* track,
                                                       const juce::File& file,
                                                       double startTimeSecs);

    // Create a new track and insert the file at the given time position.
    tracktion::AudioTrack* importAudioFileAtPosition (const juce::File& file,
                                                      double startTimeSecs);

    // Project templates: ordinary .aerion files in the Templates folder, opened as untitled.
    juce::File getTemplatesFolder();
    juce::Array<juce::File> getProjectTemplates();
    /** Saves the current project as a template; returns its file, or {} for an unusable name. */
    juce::File saveProjectAsTemplate (const juce::String& name, class ProjectData* projectData, bool includeClips);

    // Track templates: one track (a folder with its sub-tracks), with its
    // plugins and sends, as an .aeriontrack file in Templates/Tracks.
    juce::File getTrackTemplatesFolder();
    juce::Array<juce::File> getTrackTemplates();
    /** Returns the file written, or {} for an unusable name or no track. */
    juce::File saveTrackAsTemplate (tracktion::Track* track, const juce::String& name, bool includeClips);
    /** Inserts the template after `after` (at the end when nullptr), with new
        IDs so it can be inserted any number of times. Returns the new track. */
    tracktion::Track* insertTrackTemplate (const juce::File& file, tracktion::Track* after = nullptr);
    /** Copies each track to right below it: clips, plugins with their settings,
        automation, sends; a folder with everything in it. One undo step. */
    juce::Array<tracktion::Track*> duplicateTracks (const juce::Array<tracktion::Track*>& tracks);
    /** Not the master, and nothing that is frozen or being frozen. */
    bool canDuplicateTrack (tracktion::Track* track) const;
    static constexpr const char* kTrackTemplateExtension = ".aeriontrack";
    /** Removes every clip element below e (project and track templates without clips). */
    static void stripClipsFromXml (juce::XmlElement& e);

    // Waveform Rendering
    /** A clip's new sound is still being made, so what plays now is out of date. */
    std::function<bool()> soundIsUpdating;
    /** The clip plays another file now. */
    void forgetThumbnail (const tracktion::Clip&);
    tracktion::SmartThumbnail& getThumbnailForClip (tracktion::WaveAudioClip& clip, juce::Component& componentToRepaint);

    // Clip processing (non-destructive: clip gain and Tracktion's reverse render)
    static constexpr float kNormaliseTargetDb = -0.1f;
    /** Peak level (linear) of the part of the source the clip plays, or -1 if it can't be read. */
    float measureClipPeak (tracktion::WaveAudioClip& clip);
    /** Sets the clip gain so the clip peaks at kNormaliseTargetDb. False if the clip is silent or unreadable. */
    bool normaliseClip (tracktion::WaveAudioClip& clip);

    // Time-stretch and pitch (SoundTouch)
    static constexpr double kMinClipSpeedRatio     = 0.25;
    static constexpr double kMaxClipSpeedRatio     = 4.0;
    static constexpr float  kMinClipPitchSemitones = -48.0f;
    static constexpr float  kMaxClipPitchSemitones =  48.0f;

    /** Follow Tempo on or off. Turned on for a clip whose file tempo is known
        (knownClipTempo, from Detect Tempo), its beats are counted at that tempo,
        as matchClipToProjectTempo: the clip plays at the project tempo and
        follows every later tempo change. Otherwise the clip keeps the speed it
        plays at now, taken as the project tempo. */
    void setClipAutoTempo      (tracktion::WaveAudioClip& clip, bool followTempo);
    /** The tempo of a clip's audio file if it is known, else 0. Set by MainComponent. */
    std::function<double (tracktion::WaveAudioClip&)> knownClipTempo;
    /** Follow Tempo for a loop whose own tempo is known (detected): its beats
        are counted at `sourceBpm`, so it plays in time with the project. A clip
        that plays its whole file is resized to the loop's length at the
        project tempo. One undo step. */
    void matchClipToProjectTempo (tracktion::WaveAudioClip& clip, double sourceBpm);
    void setClipSpeedRatio     (tracktion::WaveAudioClip& clip, double speedRatio);
    void setClipPitchSemitones (tracktion::WaveAudioClip& clip, float semitones);
    static void syncClipTimeStretchMode (tracktion::AudioClipBase& clip);

    // Audio clip warp markers (WarpTimeManager + SoundTouch)
    void   setClipWarpEnabled   (tracktion::WaveAudioClip& clip, bool enabled);
    int    insertClipWarpMarker (tracktion::WaveAudioClip& clip, double sourceTimeSecs, double warpTimeSecs);
    double moveClipWarpMarker   (tracktion::WaveAudioClip& clip, int markerIndex, double newWarpTimeSecs, bool startTransaction = false);
    void   removeClipWarpMarker (tracktion::WaveAudioClip& clip, int markerIndex);
    void   resetClipWarpMarkers (tracktion::WaveAudioClip& clip);

    // Clip copy, cut, paste and duplicate (Timeline). Preserves relative track
    // and time offsets across tracks, and copies/cuts the automation under each
    // clip when Automation Follows Clips is on.
    bool copyClips (const juce::Array<tracktion::Clip*>& clips);

    /** Moves the notes of the MIDI clips among `clips` to the nearest multiple of
        `stepBeats` in the song, keeping their lengths. One undo step.
        Returns how many notes there were. */
    int quantizeMidiClips (const juce::Array<tracktion::Clip*>& clips, double stepBeats, const Aerion::Grid::Feel& feel = {});
    /** Small random changes of when and how hard notes are played, as one undo
        step. Returns how many notes there were. */
    int humanizeMidiClips (const juce::Array<tracktion::Clip*>& clips, const Aerion::Grid::Looseness&);
    void humanizeNotes (tracktion::MidiClip&, const juce::Array<tracktion::MidiNote*>&, const Aerion::Grid::Looseness&, juce::Random&);

    /** Ripple edit, on one track: moves the clips that start at or after `from`
        by `beats`, with the automation over them (when automation follows
        clips), but not those in `except`. Markers, tempo and other tracks stay. */
    void rippleShift (tracktion::ClipTrack&, tracktion::TimePosition from, double beats, const juce::Array<tracktion::Clip*>& except = {});
    /** Deletes clips and closes the gaps they leave, track by track. A gap that
        another clip still plays in stays open. The caller begins the undo step. */
    void rippleDelete (const juce::Array<tracktion::Clip*>& clips);
    bool cutClips (const juce::Array<tracktion::Clip*>& clips);
    bool hasCopiedClips() const noexcept { return ! clipClipboard.empty(); }
    juce::Array<tracktion::Clip*> pasteClips (tracktion::Track* startTrack, double startTimeSecs);
    juce::Array<tracktion::Clip*> duplicateClips (const juce::Array<tracktion::Clip*>& clips);

    /** Turns the notes played in the last 30 seconds into a clip, although nothing
        was recording. They go to the armed track, else to `preferred`. Played along
        with the song, the clip lies where the notes were played; otherwise it starts
        at the playhead. Returns why there is no clip, or nothing. */
    juce::String captureMidi (tracktion::Track* preferred, juce::Array<tracktion::Clip*>& captured);
    /** Plays a note from the computer's keyboard as a MIDI keyboard would: to the armed
        tracks, and for Capture MIDI. With no track armed for it, `selected` sounds. */
    void playKey (tracktion::Track* selected, int note, float velocity);
    /** The notes held now on every MIDI keyboard and the computer keyboard. */
    std::bitset<128> getPlayedNotes() const;
    /** For notes from MIDI keyboards. Kept with the user's settings. */
    void setKeyboardTouch (Aerion::KeyboardTouch);
    Aerion::KeyboardTouch getKeyboardTouch() const;
    /** Whether the keyboards of Aerion's instruments mark the song's key. */
    void setKeyGuide (bool);
    bool isKeyGuideOn() const noexcept   { return keyGuide; }
    void releaseKey (int note);

    /** Two or more clips of one kind on one track, none of them muted. */
    bool canJoinClips (const juce::Array<tracktion::Clip*>& clips);
    /** Joins the MIDI clips of each track into one clip, and its audio clips into one
        new file in `folder`, as they sound before the track's plugins. One undo step,
        made when the files are ready. `done` gets the new clips, or what went wrong. */
    void joinClips (const juce::Array<tracktion::Clip*>& clips, const juce::File& folder,
                    std::function<void (const juce::Array<tracktion::Clip*>&, const juce::String&)> done);
    bool isJoiningClips() const noexcept   { return joining != nullptr; }

    // Bounce / Freeze
    void freezeTrack (tracktion::AudioTrack* track);
    void unfreezeTrack (tracktion::AudioTrack* track);
    bool isTrackFrozen (tracktion::AudioTrack* track) const;
    bool isTrackFreezing (tracktion::Track* track) const;

    // Persistence
    void saveProject (const juce::File& file, class ProjectData* projectData = nullptr);
    void loadProject (const juce::File& file, class ProjectData* projectData = nullptr);

    /** Names the open project in the user's own data, such as the Refract chats
        about it. Written into the project's file when it is saved. */
    const juce::String& getProjectId() const noexcept   { return projectId; }
    void setProjectId (const juce::String& id)          { projectId = id; }
    /** The open project's file carries the id already. */
    bool isProjectIdSaved() const noexcept              { return projectIdSaved; }
    void createNewProject();

    /** "<Project> Files" beside the project. */
    static juce::File getMediaFolderFor (const juce::File& projectFile);
    /** Where copies wait while the project has never been saved; saving it copies
        what it uses into its own folder. */
    juce::File getUnsavedMediaFolder() const;
    /** Deletes what has been there for a month. Blocks. */
    static void tidyUnsavedMedia (const juce::File& folder);
    /** Copies the files the project uses and `wanted` accepts, and uses the copies.
        Returns those that could not be copied. */
    juce::StringArray copyMediaInto (const juce::File& folder, const std::function<bool (const juce::File&)>& wanted);

    juce::StringArray collectAndSave (const juce::File& projectFile, class ProjectData* projectData = nullptr);
    juce::RecentlyOpenedFilesList& getRecentProjects() { return recentProjects; }
    void clearRecentProjects();

    // Auto-save & Crash Recovery
    bool hasCrashRecovery() const;
    juce::File getRecoveryFile() const;
    /** Keeps a copy of the project for after a crash. Writes in the background,
        and only when something is different from the copy before. */
    void autoSave (class ProjectData* pd);
    /** Waits for a copy that is being written. False if it takes longer. */
    bool finishAutoSave (int waitMs);
    int getAutoSaveIntervalMins() const;
    void setAutoSaveIntervalMins (int mins);

    // Plugins
    void scanPlugins();
    bool isScanningPlugins() const { return scanInFlight.load(); }
    bool shouldRunStartupScan();
    bool areAudioDevicesConnected() const { return audioDevicesConnected; }
    void deletePluginFromBrowserList (const juce::PluginDescription& desc);

    // Boot-time scan progress callbacks. Posted on the message thread.
    std::function<void(juce::String pluginName)> onScanProgress;
    std::function<void()>                        onScanFinished;

    // Internal: invoked on the message thread by the scan worker once it returns.
    // Public so the scan thread (defined in the .cpp anon namespace) can dispatch here
    // via a juce::WeakReference without needing access to private members.
    void notifyScanFinished (bool finishedNormally);

    /** Called when quitting finds a plugin scan that cannot be stopped, just
        before Aerion ends without waiting for it (Aerion starts a downloaded
        installer here). */
    std::function<void()> onForcedQuit;

    tracktion::Plugin::Ptr addPluginToTrack (tracktion::Track* track, const juce::PluginDescription& desc);

    /** A plugin picked in the Browser, perhaps with one of its presets. */
    struct PluginChoice
    {
        juce::PluginDescription device;
        juce::String preset;

        /** As drag and drop carries it; read back by findDevice. */
        juce::String toDragText() const;
    };
    tracktion::Plugin::Ptr addPluginToTrack (tracktion::Track* track, const PluginChoice& choice);

    /** A device the user added and sees in the insert list: a third-party
        plugin. Not Aerion's own plugins (fader, meter, sends, the EQ behind
        the track's quick filters). */
    static bool isInsertDevice (tracktion::Plugin* plugin);
    static juce::Array<tracktion::Plugin*> getInsertDevices (tracktion::Track* track);

    /** Puts a track's plugins in the order the signal needs: the insert
        devices before the fader and meter, and Aerion's own EQ, filters and
        sends after an instrument. The order of the insert devices is kept.
        Projects saved before v0.5.6 have them after the fader, where the fader
        and meter of an instrument track do nothing. Returns true if it moved any. */
    bool fixPluginOrder (tracktion::Track* track);

    /** The scanned plugin and preset a drag from the Browser stands for. */
    std::optional<PluginChoice> findDevice (const juce::String& dragText);

    void removePlugin (tracktion::Plugin* plugin);
    bool isExternalPluginBypassed (tracktion::Plugin* plugin) const;
    /** True while a plugin that crashed is being kept out of processing. */
    bool hasPluginFaulted (tracktion::Plugin* plugin) const;
    PluginFaultMonitor& getPluginFaultMonitor() { return *pluginFaults; }
    void setPluginBypassed (tracktion::Plugin* plugin, bool bypassed);

    /** Audio tracks that can feed `plugin`'s sidechain input (all but its own track). */
    juce::Array<tracktion::AudioTrack*> getSidechainSourceCandidates (tracktion::Plugin& plugin);
    /** Feeds `source` into the plugin's sidechain input; nullptr disconnects it. */
    void setPluginSidechainSource (tracktion::Plugin& plugin, tracktion::AudioTrack* source);
    void moveInsertDevice (tracktion::Track* track, tracktion::Plugin* plugin, int newInsertIndex);
    /** Puts a copy of an insert device, with its settings but without its
        automation, last in `track`'s chain. Null when it cannot go there. */
    tracktion::Plugin::Ptr copyPluginTo (tracktion::Plugin& plugin, tracktion::Track& track);
    bool canCopyPluginTo (tracktion::Plugin& plugin, tracktion::Track& track);

    bool isAnyTrackSoloed() const;
    bool isAnyTrackMuted() const;
    void clearAllSolos();
    void clearAllMutes();

    /** The nearest of the user's markers after or before `from` in seconds, or -1. Chords are not markers here. */
    double findMarker (double from, bool forwards) const;

    /** One tap of Tap Tempo at `ms`. From the third on it sets the tempo, and returns it. */
    double tapTempo (double ms);

    /** A copy of each clip on top of it, in the same order; null where one failed.
        Part of the current undo step. For Alt-drag, which then moves the copies. */
    juce::Array<tracktion::Clip*> copyClipsInPlace (const juce::Array<tracktion::Clip*>& clips);
    /** As moveClipAutomation, but what is under `range` stays there too. */
    void copyClipAutomation (tracktion::Track& from, tracktion::TimeRange range, tracktion::Track& to, tracktion::TimeDuration offset);
    tracktion::Plugin* getPluginFor (juce::ValueTree& v);
    
    // Plugin Presets (Phase 6)
    int  getPluginNumPrograms (tracktion::Plugin* plugin);
    juce::String getPluginProgramName (tracktion::Plugin* plugin, int index);
    void setPluginProgram (tracktion::Plugin* plugin, int index);

    tracktion::Track* getMasterTrack() { return edit->getMasterTrack(); }

    // Transport status helpers
    double getTempoAtPosition (double seconds);
    juce::String getTimeSigAtPosition (double seconds);
    juce::String getBarsBeatsString (double seconds);

    // Transport bar readouts
    /** Where new recordings are written (Tracktion's default filename mask
        resolves to the working folder when there is no Tracktion project). */
    juce::File getRecordingFolder() const;
    /** Seconds of recording left on that drive for the armed tracks (counted as
        stereo 24-bit at the current sample rate, at least one track), or -1. */
    double getRecordTimeRemainingSeconds();

    /** The song's keys: Tracktion's Edit::pitchSequence. The first one starts
        the song; every change after it is a key change. Each edit is one undo step. */
    using ProjectKey = Aerion::Scales::Key;
    struct KeyChange { double beat = 0.0; ProjectKey key; };
    std::vector<KeyChange> getKeyChanges() const;
    int getKeyIndexAt (double beat) const;
    ProjectKey getKeyAt (double seconds) const;
    void setKeyAtIndex (int index, ProjectKey key);
    void addKeyChange (double beat, ProjectKey key);
    void removeKeyChange (int index);
    /** Between its neighbours only. The caller begins the undo step. */
    void moveKeyChange (int index, double beat);
    /** `key` from `start` to `end` in seconds; after that the song goes on in the key it had there. */
    void setKeyForRange (double start, double end, ProjectKey key);

    ProjectKey getProjectKey() const;                       // the first one
    void setProjectKey (ProjectKey key);
    static juce::String getKeyName (ProjectKey key);        // "C", "F#m", "D Dorian", ...
    static juce::String getShortKeyName (ProjectKey key);   // "C", "F#m", "D dor", ...

    /** Its notes are drums, not pitches: Aerion's Drums or another plugin with "drum" in its name. */
    static bool isDrumTrack (tracktion::Track*);

    // Timecode (Audio › Timecode and Sync). The frame rate and the start time
    // belong to the project: Edit state properties, undoable. Project time 0
    // shows as the start time, 01:00:00:00 for a film reel.
    struct TimecodeSettings
    {
        Aerion::Timecode::Rate  rate = Aerion::Timecode::Rate::fps25;
        Aerion::Timecode::Parts start;
        bool operator== (const TimecodeSettings& o) const noexcept { return rate == o.rate && start == o.start; }
        bool operator!= (const TimecodeSettings& o) const noexcept { return ! operator== (o); }
    };
    TimecodeSettings getTimecodeSettings() const;
    void setTimecodeSettings (TimecodeSettings);   // undoable
    /** Project time `seconds` as a timecode label, start time included. */
    juce::String formatTimecode (double seconds) const;
    /** The project time a timecode label stands for (start time taken off);
        empty when the text is not a valid label at the project's rate or
        falls before the start time. */
    std::optional<double> parseTimecode (const juce::String&) const;

    // MIDI Timecode. The ports and Follow MTC are settings of this computer,
    // kept in the user settings; they apply to every project.
    juce::StringArray getMidiOutputPortNames() const;
    juce::StringArray getMidiInputPortNames() const;
    juce::String getMtcOutputPort() const;
    void setMtcOutputPort (const juce::String&);       // empty: send no MTC
    juce::String getMtcInputPort() const;
    void setMtcInputPort (const juce::String&);        // empty: none
    bool isFollowingMtc() const;
    void setFollowMtc (bool);
    /** True when MTC is going out: a port is chosen, it is open and the
        project's rate can be sent (Timecode::canSendMtc). */
    bool isSendingMtc() const;
    /** True when Follow MTC is on and the input port is open. */
    bool isChasingMtc() const;

    // Metronome
    bool isMetronomeEnabled() const;
    void setMetronomeEnabled (bool);
    void toggleMetronome();
    float getMetronomeVolumeDb() const;
    void setMetronomeVolumeDb (float db);
    void setMetronomeAccentEnabled (bool on);
    bool isMetronomeAccentEnabled() const;

    /** Click only while recording, not during plain playback (saved with the project). */
    void setMetronomeRecordingOnly (bool on);
    bool isMetronomeRecordingOnly() const;

    /** Where the click plays. Empty: with the playback on the main output.
        Otherwise the name of another output pair (e.g. a headphone mix on
        outputs 3+4), so playback and click get separate levels and the click
        stays out of the main mix. A user setting, not saved with the project:
        it belongs to the audio interface. Falls back to the main output while
        the chosen pair is turned off or missing. */
    juce::String getClickOutput() const;
    void setClickOutput (const juce::String& outputName);

    /** Enabled output pairs other than the main one, for the click output menu. */
    juce::StringArray getClickOutputChoices() const;

    // Count-in / Pre-roll
    void setCountInMode (int bars);   // 0=off, 1=1bar, 2=2bars
    int  getCountInBars() const;

    // Loop
    bool isLooping() const  { return (bool) edit->getTransport().looping; }
    void toggleLoop()       { auto& tp = edit->getTransport(); tp.looping.setValue (! (bool) tp.looping, nullptr); }

    // Practising: how fast the song plays, in per cent (25 to 150). Pitches, the project's tempo and
    // exports stay as they are; recording always runs at 100. Not saved, and 100 again in the next project.
    int  getPracticeSpeed() const                                   { return practiceSpeed; }
    void setPracticeSpeed (int percent);
    /** Loops from..to (seconds) and plays it from its start. Stopping playback ends it, and brings back
        the loop and the speed there were. False if nothing can play. */
    bool startSpeedTrainer (Aerion::Score::SpeedTrainer::Plan, double from, double to);
    void stopSpeedTrainer();
    const Aerion::Score::SpeedTrainer& getSpeedTrainer() const      { return trainer; }

    // Punch in/out (uses loop range as punch region)
    void setPunchEnabled (bool on);
    bool isPunchEnabled() const { return punchEnabled; }

    // Plugin Delay Compensation
    void setLatencyCompensationEnabled (bool on);
    bool isLatencyCompensationEnabled() const;

    // Multi-channel input routing
    juce::StringArray getInputDeviceNames() const;
    void setTrackInputDevice (tracktion::Track* track, int waveDeviceIdx);
    int  getTrackInputDeviceIdx (tracktion::Track* track) const;

    // MIDI controller routing per track. Index refers to the entry order in
    // getMidiInputDeviceNames(). -1 means "all enabled MIDI controllers" (the
    // Tracktion default).
    juce::StringArray getMidiInputDeviceNames() const;
    void setTrackMidiInputDevice (tracktion::Track* track, int midiDeviceIdx);
    int  getTrackMidiInputDeviceIdx (tracktion::Track* track) const;

    // Per-track input monitoring override.
    //   Auto: monitor when armed, suspend during clip playback (Tracktion's
    //         "automatic" mode - matches the previous always-Auto behaviour).
    //   On  : always monitor while armed (input echo, useful for soft-synth
    //         tracking through plugin FX).
    //   Off : never monitor through the FX chain (e.g. relying on hardware
    //         monitoring from the audio interface).
    enum class MonitorMode { Auto = 0, On = 1, Off = 2 };
    void        setTrackMonitorMode (tracktion::Track* track, MonitorMode mode);
    MonitorMode getTrackMonitorMode (tracktion::Track* track) const;

    // Buffer / CPU info for status bar (ms values from Tracktion DeviceManager)
    struct BufferInfo
    {
        double sampleRate   = 0;
        int    blockSize    = 0;
        float  cpuUsage     = 0;
        double oneBlockMs   = 0; // one audio callback period
        double driverIoMs   = 0; // reported input+output latency (align / monitoring feel)
        bool   hasDevice    = false;
    };
    BufferInfo getBufferInfo() const;

    /** Apply newcomer-friendly audio defaults (best available backend, 48 kHz,
        ~256 sample buffer). Surfaced from the Audio Settings dialog so users
        can recover from a misconfigured `audioDeviceState` without editing
        files. Called automatically on first run. */
    void applyRecommendedAudioDefaults();

    // Pan helpers (range -1..1). No-op for tracks without a VolumeAndPanPlugin (e.g. Master).
    void  setTrackPan (tracktion::Track* track, float pan);
    float getTrackPan (tracktion::Track* track);

    // Automation
    enum class AutomationParamKind { Volume, Pan };
    tracktion::AutomatableParameter* getAutomationParam (tracktion::Track* track, AutomationParamKind kind);

    // Any parameter a track can automate, named by a key that is saved with
    // the project (automation lanes): "volume" and "pan" for the track's own
    // fader and pan, "<plugin ID>/<parameter ID>" for a send or a plugin.
    static constexpr const char* kVolumeParamKey = "volume";
    static constexpr const char* kPanParamKey    = "pan";
    juce::String getAutomationParamKey (tracktion::Track* track, tracktion::AutomatableParameter* param);
    /** The parameter `key` names on `track`, or nullptr (e.g. its plugin was removed). */
    tracktion::AutomatableParameter* findAutomationParam (tracktion::Track* track, const juce::String& key);
    /** Display name for `key`: "Volume", "Pan", or "<plugin>: <parameter>". */
    juce::String getAutomationParamName (tracktion::Track* track, const juce::String& key);

    /** The track's automatable parameters, grouped as the lane chooser shows
        them: its volume and pan first, then each send and plugin in order.
        Meters are left out. */
    struct AutomationParamGroup
    {
        juce::String name;                      // empty for the track's volume and pan
        juce::Array<tracktion::AutomatableParameter*> params;
    };
    juce::Array<AutomationParamGroup> getAutomationParamGroups (tracktion::Track* track);
    /** Keys of the track's parameters that have automation points, in group order. */
    juce::StringArray getAutomatedParamKeys (tracktion::Track* track);

    // Insert rack (under the Mixer): each plugin card shows up to
    // kRackKnobCount of the plugin's parameters as knobs.
    static constexpr int kRackKnobCount = 8;
    /** The parameters the plugin's card shows, in knob order: the ones chosen
        for each knob (saved with the project), the rest filled with the
        plugin's first parameters. Fewer when the plugin has fewer. */
    juce::Array<tracktion::AutomatableParameter*> getRackParameters (tracktion::Plugin& plugin);
    /** Shows `param` on knob `slot`; nullptr gives the knob back to the default fill. */
    void setRackParameter (tracktion::Plugin& plugin, int slot, tracktion::AutomatableParameter* param);
    void resetRackParameters (tracktion::Plugin& plugin);
    /** The parameters a knob can be set to: all of the plugin's, minus MIDI CC stand-ins. */
    static juce::Array<tracktion::AutomatableParameter*> getRackCandidateParameters (tracktion::Plugin& plugin);

    /** True if the plugin has a window of its own (a VST3 or AU); false for built-in ones. */
    static bool hasOwnEditor (tracktion::Plugin& plugin);
    /** See BridgedPluginWatch::windowFreezes. */
    static bool windowIsBlocked (tracktion::ExternalPlugin& plugin);
    /** True if the plugin offers its host settings to change. */
    static bool hasPlainControls (tracktion::ExternalPlugin& plugin);
    void tellWindowBlocked (tracktion::ExternalPlugin& plugin);
    bool toldWindowBlocked = false;
    /** The plugin's own editor, to work with inside the rack. Null if it has
        none, or it failed to open. A plugin has one editor at a time: just
        before its own window opens, PluginWindowListeners must drop theirs. */
    std::unique_ptr<juce::Component> createEmbeddedEditor (tracktion::Plugin& plugin);
    /** Every plugin window passes here first: a bridged Windows plugin gets an auto-save. */
    void beforeOpeningEditor (tracktion::ExternalPlugin& plugin);
    std::function<void()> onAutoSaveNeeded;
    /** Fits an editor from createEmbeddedEditor() to `maxHeight`: resized if the
        plugin allows it, else scaled (VST3 plugins that support scaling);
        a plugin that supports neither keeps its own size. */
    static void fitEmbeddedEditor (juce::Component& embedded, int maxHeight);

    struct PluginWindowListener
    {
        virtual ~PluginWindowListener() = default;
        /** The plugin's own window is about to open: delete any editor of it now. */
        virtual void pluginWindowOpening (tracktion::Plugin&) = 0;
        /** Another view (`by`) is about to show the plugin's editor: delete yours now. */
        virtual void embeddedEditorClaimed (tracktion::EditItemID, PluginWindowListener* /*by*/) {}
        /** `by` no longer shows the plugin's editor: it is free to show again. */
        virtual void embeddedEditorReleased (tracktion::EditItemID, PluginWindowListener* /*by*/) {}
    };
    /** A key that a plugin's own window had no use for. */
    std::function<bool (const juce::KeyPress&)> onPluginWindowKey;
    void addPluginWindowListener (PluginWindowListener* l)      { pluginWindowListeners.add (l); }
    void removePluginWindowListener (PluginWindowListener* l)   { pluginWindowListeners.remove (l); }
    void notifyPluginWindowOpening (tracktion::Plugin& p)       { pluginWindowListeners.call ([&p] (PluginWindowListener& l) { l.pluginWindowOpening (p); }); }
    void notifyEmbeddedEditorClaimed (tracktion::EditItemID id, PluginWindowListener* by)
    {
        pluginWindowListeners.call ([id, by] (PluginWindowListener& l) { if (&l != by) l.embeddedEditorClaimed (id, by); });
    }
    void notifyEmbeddedEditorReleased (tracktion::EditItemID id, PluginWindowListener* by)
    {
        pluginWindowListeners.call ([id, by] (PluginWindowListener& l) { if (&l != by) l.embeddedEditorReleased (id, by); });
    }

    // Automation modes, per track (Tracktion's Track::automationMode, saved
    // with the project). Read plays the curves back. While playing, Touch
    // writes while a control is held, Latch from its first move until playback
    // stops, and Write from the start of playback until it stops, for the
    // parameters in the track's automation lanes and anything else moved.
    void setTrackAutomationMode (tracktion::Track* track, tracktion::AutomationMode mode);
    tracktion::AutomationMode getTrackAutomationMode (tracktion::Track* track) const;
    static juce::String automationModeName (tracktion::AutomationMode mode);
    /** Aerion's own faders and pan controls call these around a drag, so
        Touch stops writing when the control is let go. */
    void beginTrackParamGesture (tracktion::Track* track, AutomationParamKind kind);
    void endTrackParamGesture (tracktion::Track* track, AutomationParamKind kind);
    /** Starts writing the lanes of tracks in Write mode; runs when playback starts. */
    void startWriteModePasses();

    /** Where `value` sits on its lane, 0 (bottom) to 1 (top): the fader's
        scale for volume, -1..1 for pan, the parameter's own range otherwise. */
    static float automationLanePosition (tracktion::AutomatableParameter& param, float value);
    /** Removes points the curve does not need: those that move it by less than
        `tolerance` of the lane's height when left out. Undoable; returns how many. */
    int thinAutomation (tracktion::AutomatableParameter& param, float tolerance = 0.01f);
    void clearAutomation (tracktion::AutomatableParameter& param);

    // Automation follows clips (user setting, on by default): moving a clip
    // in time or to another track takes the automation under it along.
    bool isAutomationFollowingClips();
    void setAutomationFollowsClips (bool shouldFollow);
    static constexpr const char* kAutomationFollowsClipsKey = "automationFollowsClips";
    /** Moves the automation of `from` within `range` by `offset`, onto `to`
        (Tracktion's moveAutomation; on another track, curves are matched by
        plugin name and parameter). */
    void moveClipAutomation (tracktion::Track& from, tracktion::TimeRange range,
                             tracktion::Track& to, tracktion::TimeDuration offset);

    // MIDI learn, through Tracktion's ParameterControlMappings (saved in the
    // Edit). While learn is on, the last parameter touched (a fader, a knob in
    // a plugin's window) is mapped to the next controller moved; learn then
    // turns itself off.
    void setMidiLearnActive (bool shouldBeActive);
    bool isMidiLearnActive();
    /** Turns learn on with this parameter waiting for a controller. */
    void learnParameter (tracktion::AutomatableParameter& param);
    /** "CC 7 · Ch 1", or empty when the parameter has no mapping. */
    juce::String getMidiMappingText (tracktion::AutomatableParameter* param);
    void clearMidiMapping (tracktion::AutomatableParameter* param);
    static juce::String midiControllerText (int controllerID, int channel);

    // Loudness of the final output (after the master inserts and fader),
    // updated 30 times a second. Integrated loudness and the true-peak
    // maximum only count while the transport plays.
    const Aerion::LoudnessReadings& getLoudness() const noexcept   { return loudnessMeter.getReadings(); }
    void resetLoudness();
    /** Spectrum and phase correlation of the same output, updated 30 times a second. */
    const Aerion::SpectrumAnalyser& getSpectrum() const noexcept    { return spectrumAnalyser; }
    const Aerion::CorrelationMeter& getCorrelation() const noexcept { return correlationMeter; }

    // Default MIDI mappings (user settings), applied to new projects and new
    // tracks: the master's volume and pan, and the volume and pan of the
    // Nth audio or MIDI track. Plugin mappings are per project only.
    struct DefaultMappingResult { int saved = 0, skipped = 0; };
    DefaultMappingResult saveMidiMappingsAsDefault();
    void clearDefaultMidiMappings();
    int getNumDefaultMidiMappings();
    /** Adds the defaults that apply to `track` (nullptr: the master) where
        neither the parameter nor the controller is mapped yet. */
    void applyDefaultMidiMappings (tracktion::Track* track);
    static constexpr const char* kDefaultMidiMappingsKey = "midiDefaultMappings";
    struct MidiMappingRow { juce::String controller, parameter; };
    juce::Array<MidiMappingRow> getMidiMappings();
    void removeMidiMapping (int row);
    /** Learn turned on or off, or a mapping was added or removed. */
    std::function<void()> onMidiLearnChanged;

    // Control surfaces: Mackie Control Universal (MCU) + up to 3 XT extenders.
    static constexpr const char* kMackieMcuName = "Mackie Control Universal";
    static constexpr int kMaxMackieExtenders = 3;

    struct ControlSurfaceUnit
    {
        juce::String name;
        juce::String midiInput;
        juce::String midiOutput;
        bool inputConnected  = false;
        bool outputConnected = false;
    };

    bool isMackieControlEnabled() const;
    void setMackieControlEnabled (bool enabled);
    int  getMackieExtenderCount() const;
    void setMackieExtenderCount (int numExtenders);
    juce::Array<ControlSurfaceUnit> getMackieControlUnits() const;
    void setMackieUnitMidiInput  (int unitIndex, const juce::String& portName);
    void setMackieUnitMidiOutput (int unitIndex, const juce::String& portName);
    juce::StringArray getControlSurfaceMidiInputs() const;
    juce::StringArray getControlSurfaceMidiOutputs() const;
    tracktion::ExternalController* getMackieController (int unitIndex = 0) const;

    // Volume Helpers
    static constexpr float kMinVolumeDb  = -60.0f;
    static constexpr float kMaxVolumeDb  =  30.0f;
    static constexpr float kFaderRangeDb = kMaxVolumeDb - kMinVolumeDb;

    void  setTrackVolumeDb (tracktion::Track* track, float db);
    float getTrackVolumeDb (tracktion::Track* track);
    void  ensureVolumeRange (tracktion::Track* track);
    /** Loads an Edit, also a copy to render, with its fader levels above +6 dB,
        which te::loadEditFromState cuts to +6 dB. */
    static std::unique_ptr<tracktion::Edit> loadEdit (tracktion::Engine&, const juce::ValueTree& state, tracktion::Edit::EditRole);
    static void extendVolumeRange (tracktion::AutomatableParameter& volume);

    // Moving an automated volume or pan by hand bypasses its automation curve
    // (kept in the project) until the user re-enables it.
    bool  isTrackAutomationOverridden (tracktion::Track* track);
    void  reenableTrackAutomation (tracktion::Track* track);

    // Filter, Phase and Mono (Phase 1)
    float getTrackHPF (tracktion::Track* track);
    void  setTrackHPF (tracktion::Track* track, float freq);
    float getTrackLPF (tracktion::Track* track);
    void  setTrackLPF (tracktion::Track* track, float freq);
    
    bool  getTrackPhase (tracktion::Track* track);
    void  setTrackPhase (tracktion::Track* track, bool phaseInverted);
    
    bool  getTrackMono (tracktion::Track* track);
    void  setTrackMono (tracktion::Track* track, bool mono);

    // DAW-style dB fader mapping:
    // - long throw for -60..0 dB (fine control where it matters)
    // - medium throw for 0..+6 dB (so +6 isn't glued to 0)
    // - short throw for +6..+30 dB (quick access above that)
    static float getFaderPosFromDb (float db)
    {
        constexpr float splitDb0   = 0.0f;
        constexpr float splitDb6   = 6.0f;
        constexpr float splitPos0  = 0.85f; // where 0 dB lands on the fader travel
        constexpr float splitPos6  = 0.95f; // where +6 dB lands on the fader travel

        db = juce::jlimit (kMinVolumeDb, kMaxVolumeDb, db);

        if (db <= splitDb0)
        {
            const float t = (db - kMinVolumeDb) / (splitDb0 - kMinVolumeDb); // -60..0 -> 0..1
            return juce::jlimit (0.0f, splitPos0, t * splitPos0);
        }

        if (db <= splitDb6)
        {
            const float t = (db - splitDb0) / (splitDb6 - splitDb0); // 0..+6 -> 0..1
            return juce::jlimit (splitPos0, splitPos6, splitPos0 + t * (splitPos6 - splitPos0));
        }

        const float t = (db - splitDb6) / (kMaxVolumeDb - splitDb6); // +6..+30 -> 0..1
        return juce::jlimit (splitPos6, 1.0f, splitPos6 + t * (1.0f - splitPos6));
    }

    static float getDbFromFaderPos (float pos)
    {
        constexpr float splitDb0   = 0.0f;
        constexpr float splitDb6   = 6.0f;
        constexpr float splitPos0  = 0.85f;
        constexpr float splitPos6  = 0.95f;

        pos = juce::jlimit (0.0f, 1.0f, pos);

        if (pos <= splitPos0)
        {
            const float t = (splitPos0 > 0.0f) ? (pos / splitPos0) : 0.0f; // 0..splitPos0 -> 0..1
            return kMinVolumeDb + t * (splitDb0 - kMinVolumeDb);           // -60..0
        }

        if (pos <= splitPos6)
        {
            const float t = (splitPos6 > splitPos0) ? ((pos - splitPos0) / (splitPos6 - splitPos0)) : 0.0f; // splitPos0..splitPos6 -> 0..1
            return splitDb0 + t * (splitDb6 - splitDb0);                                                       // 0..+6
        }

        const float t = (1.0f > splitPos6) ? ((pos - splitPos6) / (1.0f - splitPos6)) : 0.0f; // splitPos6..1 -> 0..1
        return splitDb6 + t * (kMaxVolumeDb - splitDb6);                                       // +6..+30
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    bool refusedWithoutDevice() const   { if (! onNoAudioDevice || hasAudioDevice()) return false; onNoAudioDevice(); return true; }
    juce::String devicesTried;   // the ones that were there when none could be opened
    void timerCallback() override;

    // UI editors use this after direct edit mutations (e.g. MIDI note edits)
    // so dependent views can refresh without exposing broadcastChange().
    void notifyEditContentChanged() { broadcastChange(); }

private:
    friend struct FreezeListener;

    double playStartedAt = 0.0;
    void rememberStart()   { if (! isPlaying() && ! isRecording()) playStartedAt = getTransportPosition(); }
    void addImportFades (tracktion::WaveAudioClip&);

    static std::unique_ptr<tracktion::UIBehaviour> makeUIBehaviour (AudioEngineManager&);
    static std::unique_ptr<tracktion::EngineBehaviour> makeEngineBehaviour();

    tracktion::Engine engine { profileName (ProjectInfo::projectName), makeUIBehaviour (*this), makeEngineBehaviour() };
    Aerion::StartupMark markTracktion { "Tracktion Engine" };
    tracktion::SelectionManager selectionManager { engine };
    juce::ListenerList<PluginWindowListener> pluginWindowListeners;
    PluginFaultMonitor* pluginFaults = nullptr; // owned by the engine's behaviour
    bool handlePluginFault (const void* key, PluginFaultMonitor::Stage, const juce::String& reason);
    std::unique_ptr<tracktion::Edit> edit;

    mutable juce::ApplicationProperties appProperties;
    AerionKeymap keymap;
    bool hadCrash = false;

    juce::ListenerList<Listener> listeners;

    struct EditListener : public tracktion::SelectableListener
    {
        EditListener (AudioEngineManager& m) : owner (m) {}
        void selectableObjectChanged (tracktion::Selectable*) override { owner.broadcastChange(); }
        void selectableObjectAboutToBeDeleted (tracktion::Selectable*) override {}
        AudioEngineManager& owner;
    };
    std::unique_ptr<EditListener> editListener;

    struct CopiedAutomationCurve
    {
        juce::String pluginName;
        int pluginOccurrence = 0;
        juce::String paramID;
        int paramIndex = -1;
        juce::Range<float> valueRange;
        float startValue = 0.0f, endValue = 0.0f;
        float startCurve = 0.0f, endCurve = 0.0f;
        std::vector<tracktion::AutomationCurve::AutomationPoint> points;
    };

    struct CopiedClipEntry
    {
        juce::ValueTree state;
        int trackOffset = 0;
        double relativeStartSecs = 0.0;
        double lengthSecs = 0.0;
        double offsetSecs = 0.0;
        std::vector<CopiedAutomationCurve> automation;
    };

    std::vector<CopiedClipEntry> clipClipboard;

    /** Keys held with playKey, and the track that sounds without being armed. */
    std::map<int, tracktion::SafeSelectable<tracktion::AudioTrack>> heldKeys;
    std::shared_ptr<tracktion::MidiInputDevice> findAllMidiInput() const;
    bool keyGuide = false;
    juce::uint32 lastPlayingAt = 0;         // timerCallback, for captureMidi: when and where the song last played
    double lastPlayingPosition = 0;
    struct ClipJoin;
    std::shared_ptr<ClipJoin> joining;
    void renderNextJoin();
    void finishJoin();
    tracktion::MidiClip* mergeMidi (const juce::Array<tracktion::MidiClip*>& clips);
    void rememberRecentPlugin (const juce::PluginDescription& desc);
    int practiceSpeed = 100;
    Aerion::Score::SpeedTrainer trainer;
    struct BeforeTrainer { int speed = 100; bool looping = false; tracktion::TimeRange loop, passage; double startedAt = 0.0; bool played = false; } beforeTrainer;
    void applyPracticeSpeed();
    void updatePractice();
    bool wasPlayingForAutomation = false;   // timerCallback: start Write passes when play starts
    juce::ReferenceCountedArray<tracktion::AutomatableParameter> paramsInGesture;

    struct MidiLearnWatcher : public tracktion::MidiLearnState::Listener
    {
        MidiLearnWatcher (AudioEngineManager& m);
        void midiLearnStatusChanged (bool) override;
        void midiLearnAssignmentChanged (tracktion::MidiLearnState::ChangeType) override;
        AudioEngineManager& owner;
    };
    std::unique_ptr<MidiLearnWatcher> midiLearnWatcher;

    // Fed with the master bus (before the metronome click is added) by an
    // Aerion::MasterTapNode on the master chain, through masterTap.
    Aerion::LoudnessAnalyser loudnessAnalyser;
    Aerion::LoudnessMeter    loudnessMeter;
    Aerion::SpectrumAnalyser spectrumAnalyser;
    Aerion::CorrelationMeter correlationMeter;
    Aerion::OutputPeak       outputPeak;   // the master meter: the master bus
    std::unique_ptr<Aerion::OutputTap> masterTap;
    void installMasterTap();
    void removeMasterTap();

    // Hands the project's timecode settings to Tracktion (its display format
    // and offset, which its MTC generator and reader use) and switches MTC
    // out and in on the chosen ports. Runs when the project is opened, when
    // a setting changes, and on undo or redo of a timecode change.
    void applySyncToEdit();
    std::unique_ptr<juce::ValueTree::Listener> timecodeStateListener;

    /** "master:volume", "track:3:pan" (1-based among audio tracks), or empty. */
    juce::String defaultMappingTargetFor (tracktion::AutomatableParameter*);
    tracktion::AutomatableParameter* parameterForDefaultTarget (const juce::String& target);
    void storeMidiMappings();

    void broadcastChange();        // the project was edited
    void broadcastStatusChange();  // UI-visible state changed, project did not

    /** Drops meters and thumbnails that refer to the current Edit. Call before
        the Edit is destroyed or replaced. Both are recreated on demand. */
    void releaseEditResources();

    juce::HashMap<juce::String, bool> armedTracks;
    juce::HashMap<juce::String, int>  inputDeviceMap;       // trackID -> waveDeviceIdx
    juce::HashMap<juce::String, int>  midiInputDeviceMap;   // trackID -> midiDeviceIdx
    juce::HashMap<juce::String, int>  monitorModeMap;       // trackID -> MonitorMode int

    bool punchEnabled = false;
    juce::RecentlyOpenedFilesList recentProjects;
    void restoreRuntimeStateFromXml (const juce::XmlElement& runtimeXml);
    void applyRestoredRuntimeStateToEdit();
    void attachEditListenerToCurrentEdit();
    void applyClickOutputToEdit();
    juce::String clickOutputName;      // user setting; empty = main output
    bool clickOutputLoaded = false;
    void syncControlSurfaceBindings();
    void cancelActiveFreezeJobs();

    std::map<uint64_t, std::unique_ptr<tracktion::SmartThumbnail>> thumbnails;

    std::atomic<bool> scanInFlight { false };
    std::unique_ptr<juce::Thread> scanThread;

    /** Stops the scan thread: asks it to, waits waitMs, then ends the scanner
        child process and waits a little longer. False if it is still running,
        in which case it is left alone (destroying a running juce::Thread waits
        for it to finish). */
    bool stopScanThread (int waitMs);
    static constexpr int kScanStopWaitMs      = 2000;
    static constexpr int kScanStopAfterKillMs = 500;

    // Per-track meter subscription. Holds a Plugin::Ptr to keep the
    // LevelMeterPlugin (and its measurer) alive for the lifetime of the
    // Client we registered with it  -  so removeClient in the destructor is
    // always safe, even if the plugin has been removed from the track or
    // the Edit has been torn down.
    struct TrackMeter
    {
        juce::ReferenceCountedObjectPtr<tracktion::LevelMeterPlugin> plugin;
        tracktion::LevelMeasurer::Client client;
        float lastPeakDb = -100.0f;
        float maxPeakDb = -100.0f;
        juce::uint32 lastUpdateMs = 0;

        ~TrackMeter()
        {
            if (plugin != nullptr)
                plugin->measurer.removeClient (client);
        }
    };
    std::map<tracktion::EditItemID, std::unique_ptr<TrackMeter>> trackMeters; // keyed by track
    juce::HashMap<juce::String, bool> freezingTracks;
    std::map<juce::String, std::shared_ptr<MixdownExportJob>> activeFreezeJobs;
    std::map<juce::String, MixdownExportJob::Listener*> activeFreezeListeners;
    uint64_t editGeneration = 0;
    juce::String projectId { juce::Uuid().toString() };
    bool projectIdSaved = false;

public:
    /** The assistant's running measurement (Assistant/MixMeasurement.h); null ends it. */
    std::shared_ptr<void> activeMeasurement;
    /** What it is doing in a plugin's window (Assistant/PluginWindowUse.h); null ends it. */
    std::shared_ptr<void> activeWindowUse;

private:
    TapTempo tapper;

    std::atomic<bool> closing { false };
    bool audioDevicesConnected = false;

    void setupInitialEdit();
    /** A project file without its Edit. */
    std::unique_ptr<juce::XmlElement> createProjectXml (class ProjectData*);

    juce::int64 autoSavedHash = 0;      // only the auto-save's thread uses it
    juce::ThreadPool autoSaver { 1 };   // last, so it ends before what it writes to

    JUCE_DECLARE_WEAK_REFERENCEABLE (AudioEngineManager)
};
