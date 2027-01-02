#pragma once

// Arranger Timeline and its playhead overlay.

#include "../UI/HashMix.h"
#include "../Workspace/Arrangement.h"
#include "../Behaviour.h"
#include "ViewShared.h"
#include "TargetCommands.h"
#include "PluginManagerWindow.h"
#include "PianoRoll.h"
#include "ChordLane.h"
#include "KeyMenu.h"
#include "../AutomationLanes.h"
#include "../Audio/ClipGainEnvelope.h"
#include <set>

//==============================================================================
class Timeline : public juce::Component,
                 public juce::FileDragAndDropTarget,
                 public juce::DragAndDropTarget,
                 public juce::ScrollBar::Listener,
                 public juce::ValueTree::Listener,
                 public AudioEngineManager::Listener,
                 public juce::TooltipClient,
                 private juce::AsyncUpdater
{
public:
    enum class DragMode : int;

    static constexpr int kHeaderWidth = 250;
    // How far a clip's drawing reaches past its body: drop shadow, 2 px
    // selection outline, anti-aliasing.
    static constexpr float kClipPaintMargin = 3.0f;
    static constexpr int kRulerSigH        = 18;  // time signature flags
    static constexpr int kRulerBeatH       = 24;  // bar.beat labels + ticks
    static constexpr int kLoopBarH         = 7;   // the loop range, along the top of the bar numbers
    static constexpr int kRulerBotH        = 24;  // tempo lane + clock-time labels
    static constexpr int kRulerLaneLabelW  = 72; // left gutter for SIG / TEMPO lane labels
    static constexpr int kRulerTopH        = kRulerSigH + kRulerBeatH;
    static constexpr int kRulerH           = kRulerTopH + kRulerBotH;
    static constexpr int kChordLaneH       = 24;  // under the ruler, while the song has chords
    static constexpr int kRulerContentX    = kHeaderWidth + kRulerLaneLabelW;
    static constexpr int kHeaderBarH  = 32;
    static constexpr int kTrackH      = 80;    // default lane height; the full header fits
    static constexpr int kMinTrackH   = 56;    // name and M / S / R / A still fit, FX is hidden
    static constexpr int kMaxTrackH   = 400;
    // Vertical zoom scales every lane's saved height for display, within these
    // limits. Below kMinTrackH the header is a single line (name, M / S / R / A).
    static constexpr int    kMinZoomedTrackH = 24;
    static constexpr int    kMaxZoomedTrackH = 800;
    static constexpr double kMinVerticalZoom = 0.3;   // the default 80 px lane at 24 px
    static constexpr double kMaxVerticalZoom = 3.0;
    static constexpr double kMinPxPerSec     = 1.0;
    static constexpr double kMaxPxPerSec     = 2000.0;
    static constexpr int kResizeGrabH = 4;     // grab zone around a lane's bottom edge, each side

    struct TrackHeightPreset { const char* name; int height; };
    static constexpr TrackHeightPreset kTrackHeightPresets[] = {
        { "Small", kMinTrackH }, { "Normal", kTrackH }, { "Large", 140 }, { "Huge", 240 } };
    static constexpr int kNumTrackHeightPresets = (int) std::size (kTrackHeightPresets);
    static constexpr int kFooterH     = 28;
    static constexpr int kVScrollW    = 12;

    std::function<void(tracktion::Track*)> onTrackSelected;
    std::function<void(tracktion::Clip*)>  onClipSelected;
    std::function<void(juce::Array<tracktion::Track*>)> onSelectionChanged;
    std::function<void()> onToggleLoop;
    std::function<void()> onAddTrack;
    std::function<void()> onAddMidiTrack;
    std::function<void()> onAddFolder;
    std::function<void(tracktion::Track*)> onSaveTrackAsTemplate;
    /** A double-click on a track header away from its name (the name renames). */
    std::function<void(tracktion::Track*)> onTrackHeaderDoubleClicked;
    std::function<void(const juce::File&)> onImportFile; // legacy single-file path (menu import)
    // Position-aware drop: files + target track (nullptr = create new) + time position
    std::function<void(const juce::Array<juce::File>&,
                       tracktion::AudioTrack*,
                       double)> onImportFiles;
    // Plugin dropped on a track header from the Browser Plugins tab
    std::function<void(tracktion::Track*, const AudioEngineManager::PluginChoice&)> onPluginDroppedOnTrack;
    std::function<void(const AudioEngineManager::PluginChoice&)> onInstrumentDroppedBelowTracks;
    // MIDI clip double-clicked in timeline (MainComponent uses this for embedded Piano Roll)
    std::function<void(tracktion::MidiClip&)> onMidiClipDoubleClicked;
    /** The same, when the user wants it in a window (Behaviour "double.midi"). */
    std::function<void (tracktion::MidiClip&)> onOpenMidiClipInWindow;
    // Clip menu Analyse items; the action is a keymap ID ("clip.detectTempo",
    // "clip.detectKey", "clip.convertToMidi", "clip.separateStems", "clip.detectChords").
    std::function<void(tracktion::Clip&, const juce::String& action)> onAnalyseClip;
    std::function<void (const juce::Array<tracktion::Clip*>&)> onJoinClips;
    /** One of TargetCommands::isPitchCommand, on a clip. */
    std::function<void (tracktion::WaveAudioClip&, const juce::String& id)> onPitchCommand;
    // False when Local AI was not chosen in the installer: its items leave the
    // Analyse menu (tempo, key and chords are Aerion's own DSP and stay).
    bool localAIInstalled = true;

    Timeline(AudioEngineManager& ae, ProjectData& pd) : audioEngine(ae), projectData(pd)
    {
        // Rendered into a cached layer: paint() runs only for areas this component
        // invalidates. The playhead lives on TimelinePlayheadOverlay above it, so
        // moving it redraws from the cache. paint() fills every pixel, hence opaque.
        setOpaque (true);
        auto* layer = new CachedLayer (*this);
        layer->setUnderlay ([] { return Theme::backgroundMid(); });
        setCachedComponentImage (layer);

        projectData.getProjectTree().addListener (this);
        audioEngine.addListener (this);
        snapEnabled = projectData.getProjectTree().getProperty (IDs::snapEnabled);
        snapInterval = projectData.getProjectTree().getProperty (IDs::snapInterval);

        addAndMakeVisible (horizontalScrollBar);
        horizontalScrollBar.setRangeLimits (0.0, 3600.0); // 1 hour max
        horizontalScrollBar.addListener (this);

        addAndMakeVisible (verticalScrollBar);
        verticalScrollBar.addListener (this);

        // Footer: horizontal zoom (time) and vertical zoom (all track heights),
        // as separate sliders. Double-click either one to reset it.
        addAndMakeVisible (zoomSlider);
        zoomSlider.setRange (kMinPxPerSec, kMaxPxPerSec, 0.0);
        zoomSlider.setSkewFactorFromMidPoint (100.0);
        zoomSlider.setValue (pxPerSec, juce::dontSendNotification);
        zoomSlider.setDoubleClickReturnValue (true, 100.0);
        zoomSlider.setTooltip ("Horizontal zoom (time)");
        zoomSlider.setTitle ("Horizontal zoom");
        zoomSlider.onValueChange = [this] {
            const double start = getStartTime();
            pxPerSec = zoomSlider.getValue();
            scrollPx = pixelsForStartTime (start);
            repaint();
            updateScrollBar();
        };

        addAndMakeVisible (verticalZoomSlider);
        verticalZoomSlider.setRange (kMinVerticalZoom, kMaxVerticalZoom, 0.0);
        verticalZoomSlider.setSkewFactorFromMidPoint (1.0);
        verticalZoomSlider.setValue (verticalZoom, juce::dontSendNotification);
        verticalZoomSlider.setDoubleClickReturnValue (true, 1.0);
        verticalZoomSlider.setTooltip ("Vertical zoom (track heights)");
        verticalZoomSlider.setTitle ("Vertical zoom");
        verticalZoomSlider.onValueChange = [this] { setVerticalZoom (verticalZoomSlider.getValue()); };

        addChildComponent (trackNameEditor);
        trackNameEditor.setColour (juce::TextEditor::backgroundColourId, Theme::surface);
        trackNameEditor.setColour (juce::TextEditor::outlineColourId, Theme::active);
        trackNameEditor.setColour (juce::TextEditor::textColourId, Theme::textMain);
        trackNameEditor.onReturnKey = [this] { commitTrackRename(); };
        trackNameEditor.onFocusLost = [this] { commitTrackRename(); };
        trackNameEditor.onEscapeKey = [this] { trackNameEditor.setVisible (false); };

        addChildComponent (rulerValueEditor);
        rulerValueEditor.setColour (juce::TextEditor::backgroundColourId, Theme::surface);
        rulerValueEditor.setColour (juce::TextEditor::outlineColourId, Theme::active);
        rulerValueEditor.setColour (juce::TextEditor::textColourId, Theme::textMain);
        rulerValueEditor.setJustification (juce::Justification::centred);
        rulerValueEditor.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
        rulerValueEditor.onReturnKey = [this] { commitRulerValueEdit(); };
        rulerValueEditor.onFocusLost = [this] { commitRulerValueEdit(); };
        rulerValueEditor.onEscapeKey = [this] { cancelRulerValueEdit(); };

        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::NormalCursor);

        setTitle ("Timeline");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        headerProxySync.onUpdate = [this] { syncHeaderProxies(); };
        clipProxySync.onTimer = [this] { syncClipProxies(); };
    }

    ~Timeline() override
    {
        cancelPendingUpdate();
        if (selectedClipState.isValid())
            selectedClipState.removeListener (this);
        projectData.getProjectTree().removeListener (this);
        audioEngine.removeListener (this);
    }

    void setSelectedClip (tracktion::Clip* clip, bool keepExtra = false)
    {
        if (! keepExtra)
            extraSelectedClipIDs.clear();
        else if (clip != nullptr)
            extraSelectedClipIDs.erase (clip->itemID);

        if (selectedClipState.isValid())
            selectedClipState.removeListener (this);

        const bool changed = clip != selectedClip;
        if (clip != nullptr)
            chords.clearSelection();
        selectedClip = clip;
        if (changed && onClipSelected)
            onClipSelected (clip);
        selectedClipState = (clip != nullptr ? clip->state : juce::ValueTree());
        selectedClipRebindPending = false;

        if (selectedClipState.isValid())
            selectedClipState.addListener (this);
    }

    void setSelectedClips (const juce::Array<tracktion::Clip*>& clips)
    {
        extraSelectedClipIDs.clear();
        tracktion::Clip* primary = nullptr;
        for (auto* c : clips)
        {
            if (c == nullptr)
                continue;
            if (primary == nullptr)
                primary = c;
            else if (c != primary)
                extraSelectedClipIDs.insert (c->itemID);
        }
        setSelectedClip (primary, true);
    }

    bool isClipSelected (const tracktion::Clip* clip) const
    {
        return clip != nullptr
            && (clip == selectedClip || extraSelectedClipIDs.count (clip->itemID) > 0);
    }

    bool hasSelectedClips() const
    {
        return ! getSelectedClips().isEmpty();
    }

    juce::Array<tracktion::Clip*> getSelectedClips() const
    {
        juce::Array<tracktion::Clip*> out;
        auto& ed = audioEngine.getEdit();
        if (selectedClip != nullptr && tracktion::containsClip (ed, selectedClip))
            out.add (selectedClip);

        for (const auto& id : extraSelectedClipIDs)
            if (auto* c = tracktion::findClipForID (ed, id))
                if (! out.contains (c))
                    out.add (c);

        return out;
    }

    void toggleClipInSelection (tracktion::Clip* clip)
    {
        if (clip == nullptr)
            return;

        if (clip == selectedClip)
        {
            tracktion::Clip* promoted = nullptr;
            for (auto it = extraSelectedClipIDs.begin(); it != extraSelectedClipIDs.end();)
            {
                if (auto* c = tracktion::findClipForID (audioEngine.getEdit(), *it))
                {
                    promoted = c;
                    extraSelectedClipIDs.erase (it);
                    break;
                }
                it = extraSelectedClipIDs.erase (it);
            }
            setSelectedClip (promoted, true);
            return;
        }

        if (extraSelectedClipIDs.erase (clip->itemID) > 0)
            return;

        if (selectedClip == nullptr)
            setSelectedClip (clip, false);
        else
            extraSelectedClipIDs.insert (clip->itemID);
    }

    void deleteTracks (const juce::Array<tracktion::Track*>& tracks)
    {
        // First: the clips on these tracks, and in these folders, go with them.
        clearSelectedClip();
        for (auto* t : tracks)
            if (t != nullptr)
                selectedIds.removeString (t->itemID.toString());

        audioEngine.deleteTracks (tracks);
        if (onTrackSelected) onTrackSelected (nullptr);
        repaint();
    }

    bool deleteSelectedClips()
    {
        juce::Array<tracktion::Clip*> editable;
        for (auto* c : getSelectedClips())
            if (! isClipTrackFrozenOrFreezing (audioEngine, c))
                editable.add (c);

        if (editable.isEmpty())
            return false;

        Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Delete Clips");
        clearSelectedClip();
        if (rippleEdit)
            audioEngine.rippleDelete (editable);
        else
            for (auto* c : editable)
                c->removeFromParent();
        repaint();
        return true;
    }

    /** Ripple Edit: deleting, moving or trimming a clip takes the later clips on
        its track along. Off in every new session, as it moves clips out of view. */
    bool rippleEdit = false;

    /** The selected clips on their way to another place: all move by the same
        number of beats and rows. Those on frozen tracks stay behind. */
    struct MovingClip { tracktion::Clip::Ptr clip; tracktion::TimeRange from; tracktion::Track::Ptr track; };
    std::vector<MovingClip> movingClips;   // the first is the one under the mouse
    int previewRows = 0;                   // how many tracks up or down they would land if dropped now
    tracktion::Track* previewTarget = nullptr;   // while the clips are drawn on the track they are over
    bool clipsMoved = false;
    bool copyOnMove = false;               // Alt was held: copies move, the clips stay
    std::vector<tracktion::Clip::Ptr> copiedFrom;   // the clips that stayed, once there are copies

    void beginMovingClips()
    {
        movingClips.clear();
        copiedFrom.clear();
        clipsMoved = copyOnMove = false;
        previewRows = 0;
        for (auto* c : getSelectedClips())
            if (! isClipTrackFrozenOrFreezing (audioEngine, c))
                movingClips.push_back ({ c, c->getPosition().time, c->getTrack() });
    }

    /** The first real movement: one undo step, and with Alt the copies that go instead of the clips. */
    void startMovingClips()
    {
        const bool several = movingClips.size() > 1;
        Aerion::UndoStep::begin (audioEngine.getUndoManager(), juce::String (copyOnMove ? "Copy Clip" : "Move Clip") + (several ? "s" : ""));
        if (! copyOnMove)
            return;

        juce::Array<tracktion::Clip*> originals, selection;
        for (auto& m : movingClips)
            originals.add (m.clip.get());
        const auto copies = audioEngine.copyClipsInPlace (originals);
        std::vector<MovingClip> moving;
        for (size_t i = 0; i < movingClips.size(); ++i)
            if (auto* copy = copies[(int) i])
            {
                copiedFrom.push_back (movingClips[i].clip);
                moving.push_back ({ copy, movingClips[i].from, movingClips[i].track });
                selection.add (copy);
            }
        movingClips = std::move (moving);
        setSelectedClips (selection);
        setMouseCursor (juce::MouseCursor::CopyingCursor);
    }

    /** Puts the clips `beats` from where they began; none goes before the start of the song. */
    void shiftMovingClips (double beats)
    {
        if (movingClips.empty())
            return;
        auto& ts = audioEngine.getEdit().tempoSequence;
        for (auto& m : movingClips)
            beats = juce::jmax (beats, -ts.toBeats (m.from.getStart()).inBeats());
        if (! clipsMoved && std::abs (beats) > 1.0e-9)
        {
            clipsMoved = true;
            startMovingClips();
        }
        for (auto& m : movingClips)
            m.clip->setStart (ts.toTime (tracktion::BeatPosition::fromBeats (juce::jmax (0.0, ts.toBeats (m.from.getStart()).inBeats() + beats))), false, true);
    }

    /** The visible tracks that hold clips, from the top. */
    juce::Array<tracktion::AudioTrack*> clipLanes()
    {
        juce::Array<tracktion::AudioTrack*> lanes;
        for (auto& row : getVisibleRows())
            if (auto* t = dynamic_cast<tracktion::AudioTrack*> (row.track))
                lanes.add (t);
        return lanes;
    }

    static int laneOf (const juce::Array<tracktion::AudioTrack*>& lanes, const MovingClip& m)
    {
        return lanes.indexOf (dynamic_cast<tracktion::AudioTrack*> (m.track.get()));
    }

    /** How far the clips can go of `rows` tracks up or down: fewer when there are
        none left, and none at all onto a frozen track. */
    int rowsAllowed (const std::vector<MovingClip>& moving, int rows)
    {
        const auto lanes = clipLanes();
        for (auto& m : moving)
            if (const int lane = laneOf (lanes, m); lane >= 0)
                rows = juce::jlimit (-lane, lanes.size() - 1 - lane, rows);
        for (auto& m : moving)
            if (const int lane = laneOf (lanes, m); lane >= 0 && rows != 0)
                if (auto* to = lanes[lane + rows]; audioEngine.isTrackFrozen (to) || audioEngine.isTrackFreezing (to))
                    rows = 0;
        return rows;
    }

    /** As many tracks up or down as the mouse is from the clip it took. */
    int rowsTo (juce::Point<int> p)
    {
        if (movingClips.empty() || p.x < kHeaderWidth || p.y < rulerH() || p.y >= laneBottom())
            return 0;
        const int targetY = p.y - rulerH() + scrollY;
        int index = 0, from = -1, to = -1;
        for (auto& row : getVisibleRows())
            if (dynamic_cast<tracktion::AudioTrack*> (row.track) != nullptr)
            {
                if (row.track == movingClips.front().track.get()) from = index;
                if (targetY >= row.y && targetY < row.y + row.height) to = index;
                ++index;
            }
        return from >= 0 && to >= 0 ? to - from : 0;
    }

    /** Where a moving clip lands on the other track, while the mouse is over one. */
    juce::Rectangle<float> previewBodyOf (const MovingClip& m, int* sourceY = nullptr, tracktion::Track** target = nullptr)
    {
        if (previewRows == 0)
            return {};
        const auto lanes = clipLanes();
        const int lane = laneOf (lanes, m);
        if (lane < 0 || ! juce::isPositiveAndBelow (lane + previewRows, lanes.size()))
            return {};
        const auto pos = m.clip->getPosition();
        juce::Rectangle<float> body;
        for (auto& row : getVisibleRows())
        {
            const int y = laneTop() + row.y - scrollY;
            if (row.track == lanes[lane] && sourceY != nullptr)
                *sourceY = y;
            if (row.track == lanes[lane + previewRows] && target != nullptr)
                *target = row.track;
            if (row.track == lanes[lane + previewRows])
                body = clipBodyArea (y, getLaneHeight (row.track), timeToX (pos.getStart().inSeconds()), (float) (pos.getLength().inSeconds() * pxPerSec));
        }
        return body;
    }

    juce::Rectangle<int> previewPaintBounds()
    {
        juce::Rectangle<int> area;
        for (auto& m : movingClips)
            if (const auto body = previewBodyOf (m); ! body.isEmpty())
                area = area.getUnion (body.expanded (kClipPaintMargin).getSmallestIntegerContainer());
        return area.getIntersection ({ kHeaderWidth, laneTop(), getWidth() - kHeaderWidth, laneBottom() - laneTop() });
    }

    /** Whether a clip has left its own row for the one under the mouse. What Alt copies stays. */
    bool isOverOtherTrack (const tracktion::Clip* clip) const
    {
        return dragMode == DragMode::move && previewRows != 0 && (clipsMoved || ! copyOnMove) && isMoving (clip);
    }

    bool isMoving (const tracktion::Clip* clip) const
    {
        return std::any_of (movingClips.begin(), movingClips.end(), [clip] (auto& m) { return m.clip.get() == clip; });
    }

    /** The clips a little see-through on the track they would be dropped on, waveform and all. */
    void paintMovePreview (juce::Graphics& g)
    {
        if (dragMode != DragMode::move || previewRows == 0)
            return;
        juce::Graphics::ScopedSaveState lanesOnly (g);
        g.reduceClipRegion (kHeaderWidth, laneTop(), getWidth() - kHeaderWidth - kVScrollW, laneBottom() - laneTop());
        for (auto& m : movingClips)
        {
            int sourceY = 0;
            tracktion::Track* target = nullptr;
            const auto body = previewBodyOf (m, &sourceY, &target);
            auto* track = m.clip->getTrack();
            if (track == nullptr || body.isEmpty() || ! g.clipRegionIntersects (body.expanded (kClipPaintMargin).getSmallestIntegerContainer()))
                continue;
            {
                // Its own row, drawn again where it would land and cut to the clip.
                // The header buttons' places are noted while a row is drawn: they stay.
                const auto buttons = trackButtonCache[track->itemID.toString()];
                juce::Graphics::ScopedSaveState s (g);
                juce::Path shape;
                shape.addRoundedRectangle (body, 6.0f);
                g.reduceClipRegion (shape);
                g.beginTransparencyLayer (0.8f);
                g.addTransform (juce::AffineTransform::translation (0.0f, body.getY() - (float) (sourceY - 1)));
                {
                    const juce::ScopedValueSetter<tracktion::Track*> there (previewTarget, target, nullptr);
                    drawTrackRow (g, track, 0, 0, sourceY);
                }
                g.endTransparencyLayer();
                trackButtonCache[track->itemID.toString()] = buttons;
            }
            g.setColour (Theme::active.withAlpha (0.85f));
            g.drawRoundedRectangle (body.reduced (0.75f), 6.0f, 1.5f);
        }
    }

    /** The end of a move: `rows` tracks up or down, as far as they can go, then
        automation, Ripple Edit and crossfades. */
    void finishMovingClips (int rows)
    {
        const juce::ScopedValueSetter<bool> copying (copyOnMove, copyOnMove, false);
        const auto stayed = std::exchange (copiedFrom, {});
        if (movingClips.empty())
            return;
        auto moving = movingClips;

        const auto lanes = clipLanes();
        rows = rowsAllowed (moving, rows);
        if (rows == 0 && ! clipsMoved)
        {
            movingClips.clear();
            return;
        }

        if (! clipsMoved)
        {
            startMovingClips();   // straight up or down
            moving = movingClips;
        }
        movingClips.clear();
        if (moving.empty())
            return;

        // Brought back to where they came from: no copies on top of the clips.
        if (copyOnMove && rows == 0 && std::abs (beatsBetween (moving.front().from.getStart(), moving.front().clip->getPosition().getStart())) < 1.0e-6)
        {
            clearSelectedClip();
            for (auto& m : moving)
                m.clip->removeFromParent();
            juce::Array<tracktion::Clip*> back;
            for (auto& c : stayed)
                back.add (c.get());
            setSelectedClips (back);
            return;
        }

        juce::Array<tracktion::Clip*> selection;
        for (auto* c : getSelectedClips())
            selection.add (c);
        juce::ReferenceCountedArray<tracktion::Clip> keep;   // a clip leaves its track on the way to another
        for (auto* c : selection)
            keep.add (c);
        if (rows != 0)
        {
            for (auto& m : moving)
                if (const int lane = laneOf (lanes, m); lane >= 0)
                    m.clip->moveTo (*lanes[lane + rows]);
            setSelectedClips (selection);
        }

        // Those furthest along the move go first, so none lands on what has yet to move.
        const bool later = moving.front().clip->getPosition().getStart() > moving.front().from.getStart();
        std::stable_sort (moving.begin(), moving.end(), [&] (auto& a, auto& b)
        {
            if (rows != 0 && laneOf (lanes, a) != laneOf (lanes, b))
                return rows > 0 ? laneOf (lanes, a) > laneOf (lanes, b) : laneOf (lanes, a) < laneOf (lanes, b);
            return later ? a.from.getStart() > b.from.getStart() : a.from.getStart() < b.from.getStart();
        });

        // The automation under the clips goes where they went. Rippling to the
        // right, the later clips make room for it first.
        const bool roomFirst = later && rows == 0 && ! copyOnMove;
        if (roomFirst)
            rippleAfterMoving (moving);
        if (audioEngine.isAutomationFollowingClips())
            for (auto& m : moving)
                if (auto* to = m.clip->getTrack(); to != nullptr && m.track != nullptr)
                {
                    const auto offset = m.clip->getPosition().getStart() - m.from.getStart();
                    if (copyOnMove) audioEngine.copyClipAutomation (*m.track, m.from, *to, offset);
                    else            audioEngine.moveClipAutomation (*m.track, m.from, *to, offset);
                }
        if (! roomFirst && ! copyOnMove)   // a copy leaves no gap
            rippleAfterMoving (moving);

        if ((bool) projectData.getProjectTree().getProperty (IDs::autoCrossfadeEnabled, true))
        {
            juce::Array<tracktion::Track*> tracks;
            for (auto& m : moving)
                tracks.addIfNotAlreadyThere (m.clip->getTrack());
            for (auto* t : tracks)
                if (t != nullptr)
                    applyAutoCrossfadesForTrack (*t);
        }
    }

    /** Ripple Edit after a move: the clips after the last one that moved go along
        with it; where clips left for another track, their gaps close. */
    void rippleAfterMoving (const std::vector<MovingClip>& moving)
    {
        if (! rippleEdit)
            return;
        juce::Array<tracktion::Clip*> except;
        std::map<tracktion::ClipTrack*, std::vector<const MovingClip*>> byTrack;
        for (auto& m : moving)
        {
            except.add (m.clip.get());
            if (auto* t = dynamic_cast<tracktion::ClipTrack*> (m.track.get()))
                byTrack[t].push_back (&m);
        }
        for (auto& [track, clips] : byTrack)
        {
            std::sort (clips.begin(), clips.end(), [] (auto* a, auto* b) { return a->from.getEnd() > b->from.getEnd(); });
            if (clips.front()->clip->getTrack() == track)
                audioEngine.rippleShift (*track, clips.front()->from.getEnd(),
                                         beatsBetween (clips.front()->from.getStart(), clips.front()->clip->getPosition().getStart()), except);
            else
                for (auto* m : clips)
                    audioEngine.rippleShift (*track, m->from.getEnd(), beatsBetween (m->from.getEnd(), m->from.getStart()), except);
        }
    }

    /** Moves every selected clip in time, as the arrow keys do. */
    void nudgeSelectedClips (double beats)
    {
        beginMovingClips();
        shiftMovingClips (beats);
        finishMovingClips (0);
        repaint();
    }

    bool selectAllClips()
    {
        juce::Array<tracktion::Clip*> all;
        if (selectedClip != nullptr)
            all.add (selectedClip);   // stays the one the Inspector shows
        for (auto* t : tracktion::getAudioTracks (audioEngine.getEdit()))
            for (auto* c : t->getClips())
                all.addIfNotAlreadyThere (c);
        setSelectedClips (all);
        repaint();
        return ! all.isEmpty();
    }

    /** The same after a trim. Trimming the start keeps the clip where it began. */
    void rippleAfterTrim (tracktion::Clip& clip, tracktion::TimeRange before)
    {
        auto* track = clip.getClipTrack();
        if (! rippleEdit || track == nullptr)
            return;
        const auto now = clip.getPosition();
        if (now.getStart() != before.getStart())
            audioEngine.rippleShift (*track, juce::jmin (now.getStart(), before.getStart()),
                                     beatsBetween (now.getStart(), before.getStart()));
        else
            audioEngine.rippleShift (*track, before.getEnd(), beatsBetween (before.getEnd(), now.getEnd()), { &clip });
    }

    double beatsBetween (tracktion::TimePosition a, tracktion::TimePosition b) const
    {
        auto& ts = audioEngine.getEdit().tempoSequence;
        return (ts.toBeats (b) - ts.toBeats (a)).inBeats();
    }

    /** Tracks that can have automation lanes. */
    juce::Array<tracktion::Track*> getAutomatableTracks() const
    {
        juce::Array<tracktion::Track*> tracks;
        for (auto* t : tracktion::getAllTracks (audioEngine.getEdit()))
            if (dynamic_cast<tracktion::AudioTrack*> (t) != nullptr)
                tracks.add (t);
        return tracks;
    }

    bool isAnyAutomationShown() const
    {
        for (auto* t : getAutomatableTracks())
            if (AutomationLanes::isShown (*t))
                return true;
        return false;
    }

    /** Hides every automation lane; or, with none showing, shows those of all
        automated tracks. With no automation yet: a Volume lane on the selected
        tracks, or on all of them. */
    void toggleAllAutomation()
    {
        const auto tracks = getAutomatableTracks();
        if (isAnyAutomationShown())
        {
            for (auto* t : tracks)
                AutomationLanes::setShown (*t, false);
            automationLanesChanged();
            return;
        }

        juce::Array<tracktion::Track*> show;
        for (auto* t : tracks)
            if (! AutomationLanes::get (*t).empty() || ! audioEngine.getAutomatedParamKeys (t).isEmpty())
                show.add (t);
        if (show.isEmpty())
            for (auto* t : getSelectedTracks())
                if (tracks.contains (t))
                    show.add (t);
        for (auto* t : show.isEmpty() ? tracks : show)
            showAutomatedParameters (*t);
    }

    /** With the adaptive grid, sets the step for the current zoom. */
    void syncAdaptiveGrid()
    {
        auto& tree = projectData.getProjectTree();
        if (! (bool) tree.getProperty (IDs::snapAdaptive, false))
            return;
        auto& ts = audioEngine.getEdit().tempoSequence;
        const double beat = ts.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, getStartTime()))).inBeats();
        const double step = Aerion::Grid::adaptiveStep (pxPerBeatAt (ts, beat));
        if (! Aerion::Grid::same (step, (double) tree.getProperty (IDs::snapInterval, 1.0)))
            tree.setProperty (IDs::snapInterval, step, nullptr);
    }

    void clearSelectedClip()
    {
        extraSelectedClipIDs.clear();
        setSelectedClip (nullptr);
        dragMode = DragMode::none;
    }

    tracktion::Clip* findClipWithState (const juce::ValueTree& state) const
    {
        if (! state.isValid())
            return nullptr;

        for (auto* t : tracktion::getAllTracks (audioEngine.getEdit()))
            if (auto* a = dynamic_cast<tracktion::AudioTrack*> (t))
                for (auto* c : a->getClips())
                    if (c != nullptr && c->state == state)
                        return c;

        return nullptr;
    }

    /** Scroll the timeline so bar 1 aligns with the start of the content area. */
    void scrollViewToBarOne()
    {
        scrollTo (0.0, scrollY);
        updateScrollBar();
    }

    juce::MouseCursor getMouseCursor() override
    {
        if (hoveredTempoNodeIndex >= 0)
            return juce::MouseCursor::UpDownLeftRightResizeCursor;
        if (resizeTrack != nullptr || hoverResizeTrack != nullptr)
            return juce::MouseCursor::UpDownResizeCursor;
        if (hoverDragMode == DragMode::loopStart || hoverDragMode == DragMode::loopEnd)
            return juce::MouseCursor::LeftRightResizeCursor;
        if (hoverDragMode == DragMode::loopMove)
            return juce::MouseCursor::DraggingHandCursor;
        if (activeTool == EditTool::razor || activeTool == EditTool::draw)
            return juce::MouseCursor::CrosshairCursor;
        if (activeTool == EditTool::erase || activeTool == EditTool::mute)
            return juce::MouseCursor::PointingHandCursor;
        if (hoverDragMode == DragMode::trimLeft || hoverDragMode == DragMode::trimRight)
            return juce::MouseCursor::LeftRightResizeCursor;
        if (hoverDragMode == DragMode::fadeLeft || hoverDragMode == DragMode::fadeRight)
            return juce::MouseCursor::LeftRightResizeCursor;
        if (hoverDragMode == DragMode::warpMarker || hoverDragMode == DragMode::chordEdge)
            return juce::MouseCursor::LeftRightResizeCursor;
        if (hoverDragMode == DragMode::clipGainPoint)
            return juce::MouseCursor::PointingHandCursor;
        if (hoverDragMode == DragMode::move)
            return juce::MouseCursor::DraggingHandCursor;

        return juce::MouseCursor::NormalCursor;
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        // Tempo-node hover feedback (resize cursor + node highlight).
        {
            const int th = getTempoNodeAt (e.getPosition());
            if (th != hoveredTempoNodeIndex)
            {
                hoveredTempoNodeIndex = th;
                setMouseCursor (getMouseCursor());
                repaint (tempoLaneArea());
            }
        }

        // A lane's bottom edge in the header column resizes the track or automation lane.
        int edgeLane = -1;
        if (auto* edgeTrack = getResizeEdgeAt (e.getPosition(), edgeLane); edgeTrack != hoverResizeTrack)
        {
            hoverResizeTrack = edgeTrack;
            setMouseCursor (getMouseCursor());
        }

        if (activeTool == EditTool::razor)
        {
            // The hairline sits on the grid when snap is on, so the strips to
            // invalidate are where it was drawn and where it goes, not the mouse.
            const int oldLineX = juce::roundToInt (razorLineX (lastMouseX));
            lastMouseX = e.x;
            const int newLineX = juce::roundToInt (razorLineX (lastMouseX));

            if (newLineX != oldLineX)
            {
                repaint (juce::jmax (kHeaderWidth, oldLineX - 2), 0, 5, getHeight());
                repaint (juce::jmax (kHeaderWidth, newLineX - 2), 0, 5, getHeight());
            }
        }
        else if (activeTool == EditTool::select)
        {
            lastMouseX = e.x;

            auto newHover = chords.isEdgeAt (e.getPosition()) ? DragMode::chordEdge : getLoopPartAt (e.getPosition());
            if (e.x >= kHeaderWidth && e.y >= rulerH() && e.y < laneBottom() && e.x < getWidth() - kVScrollW)
            {
                if (auto* clip = getClipAt (e.getPosition()))
                    if (! isClipTrackFrozenOrFreezing (audioEngine, clip))
                    {
                        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (clip);
                        const auto cb = wave != nullptr ? getWaveClipBodyBounds (*wave) : juce::Rectangle<float>();

                        if (wave != nullptr && ClipGainEnvelope::isShown (*wave)
                            && hitTestClipGainPoint (*wave, clipGainCurveArea (cb), e.getPosition()) >= 0)
                            newHover = DragMode::clipGainPoint;
                        else if (wave != nullptr && wave->getWarpTime()
                                 && hitTestWarpMarker (*wave, cb, e.getPosition()) >= 0)
                            newHover = DragMode::warpMarker;
                        else
                            newHover = getSmartToolDragModeFor (*clip, e.getPosition());
                    }
            }

            if (newHover != hoverDragMode)
            {
                hoverDragMode = newHover;
                setMouseCursor (getMouseCursor());
            }
        }
        else
        {
            lastMouseX = e.x;
            if (const auto part = getLoopPartAt (e.getPosition()); hoverDragMode != part)
            {
                hoverDragMode = part;
                setMouseCursor (getMouseCursor());
            }
        }
    }

    void commitTrackRename()
    {
        if (trackBeingRenamed != nullptr)
        {
            trackBeingRenamed->setName (trackNameEditor.getText());
            if (onSelectionChanged) onSelectionChanged (getSelectedTracks());
            trackBeingRenamed = nullptr;
        }
        trackNameEditor.setVisible (false);
        repaint();
    }

    void commitRulerValueEdit()
    {
        if (! rulerValueEditor.isVisible())
            return;

        if (editingTempoIndex >= 0)
        {
            const double bpm = rulerValueEditor.getText().getDoubleValue();
            if (bpm >= 20.0 && bpm <= 300.0)
                audioEngine.setTempoBpmAtIndex (editingTempoIndex, bpm);
        }
        else if (editingTimeSigIndex >= 0)
        {
            const juce::String sig = rulerValueEditor.getText().trim();
            const int numerator = sig.upToFirstOccurrenceOf ("/", false, false).getIntValue();
            const int denominator = sig.fromFirstOccurrenceOf ("/", false, false).getIntValue();
            if (numerator > 0 && denominator > 0)
            {
                const double beat = audioEngine.getTimeSigStartBeat (editingTimeSigIndex);
                audioEngine.setTimeSigAtBeat (beat, numerator, denominator);
            }
        }

        cancelRulerValueEdit();
        repaint();
    }

    void cancelRulerValueEdit()
    {
        rulerValueEditor.setVisible (false);
        editingTempoIndex = -1;
        editingTimeSigIndex = -1;
    }

    void beginTempoBpmEdit (int index, juce::Rectangle<int> bounds)
    {
        if (index < 0 || index >= audioEngine.getNumTempos())
            return;

        trackNameEditor.setVisible (false);
        editingTempoIndex = index;
        editingTimeSigIndex = -1;
        rulerValueEditor.setInputRestrictions (0, "0123456789.");
        rulerValueEditor.setText (juce::String (audioEngine.getTempoBpm (index), 0), false);
        rulerValueEditor.setBounds (bounds.expanded (2, 1));
        rulerValueEditor.setVisible (true);
        rulerValueEditor.grabKeyboardFocus();
        rulerValueEditor.selectAll();
    }

    void beginTimeSigEdit (int index, juce::Rectangle<int> bounds)
    {
        if (index < 0 || index >= audioEngine.getNumTimeSigs())
            return;

        trackNameEditor.setVisible (false);
        editingTimeSigIndex = index;
        editingTempoIndex = -1;
        rulerValueEditor.setInputRestrictions (0, "0123456789/");
        rulerValueEditor.setText (audioEngine.getTimeSigAtIndex (index), false);
        rulerValueEditor.setBounds (bounds.expanded (2, 1));
        rulerValueEditor.setVisible (true);
        rulerValueEditor.grabKeyboardFocus();
        rulerValueEditor.selectAll();
    }

    enum class DragMode : int { none, move, trimLeft, trimRight, fadeLeft, fadeRight, clipGainPoint, warpMarker, loopStart, loopEnd, loopMove, marker, tempoNode, timeSigNode, chordEdge, chordLane, keyChange, marquee };
    DragMode dragMode = DragMode::none;

    // The box drawn over clips to select them. It starts at a time and a height
    // in the track list, so it stays put when the view scrolls under it.
    double marqueeTime = 0.0;
    int marqueeY = 0;
    juce::Rectangle<int> marqueeBox;                    // on screen; empty until the mouse has moved
    juce::Array<tracktion::Clip*> marqueeBase;          // what Shift or Ctrl adds to
    tracktion::EditItemID clickedInGroup;               // a click without a drag selects just this one

    void dragMarquee (juce::Point<int> to)
    {
        const juce::Rectangle<int> area (kHeaderWidth, laneTop(), getWidth() - kHeaderWidth - kVScrollW, laneBottom() - laneTop());
        const juce::Point<int> from (juce::roundToInt (timeToX (marqueeTime)), laneTop() + marqueeY - scrollY);
        if (marqueeBox.isEmpty() && from.getDistanceFrom (to) < 4)
            return;
        const auto before = marqueeBox;
        const auto whole = juce::Rectangle<int>::leftTopRightBottom (juce::jmin (from.x, to.x), juce::jmin (from.y, to.y),
                                                                    juce::jmax (from.x, to.x) + 1, juce::jmax (from.y, to.y) + 1);
        marqueeBox = whole.getIntersection (area);

        juce::Array<tracktion::Clip*> found (marqueeBase);
        for (auto& row : getVisibleRows())
            if (auto* t = dynamic_cast<tracktion::ClipTrack*> (row.track))
                for (auto* c : t->getClips())
                {
                    const auto pos = c->getPosition();
                    if (clipBodyArea (laneTop() + row.y - scrollY, getLaneHeight (row.track), timeToX (pos.getStart().inSeconds()),
                                      (float) (pos.getLength().inSeconds() * pxPerSec)).intersects (whole.toFloat()))
                        found.addIfNotAlreadyThere (c);
                }

        // The clip the Inspector shows stays the same for as long as it is in the box.
        if (const int shown = found.indexOf (selectedClip); shown > 0)
            found.move (shown, 0);
        const auto now = getSelectedClips();
        bool same = now.size() == found.size();
        for (auto* c : found)
            same = same && now.contains (c);
        if (! same)
        {
            setSelectedClips (found);
            repaint();
        }
        else
            repaint (before.getUnion (marqueeBox).expanded (2));
    }

    void paintMarquee (juce::Graphics& g) const
    {
        if (dragMode != DragMode::marquee || marqueeBox.isEmpty())
            return;
        g.setColour (Theme::active.withAlpha (0.12f));
        g.fillRect (marqueeBox);
        g.setColour (Theme::active.withAlpha (0.75f));
        g.drawRect (marqueeBox.toFloat(), 1.0f);
    }
    DragMode hoverDragMode = DragMode::none;
    double loopGrabOffset = 0.0;    // from the loop range's start to the mouse, in seconds
    bool paintedLooping = false;

    // Track resize by dragging a lane's bottom edge in the header column.
    // hoverResizeTrack is only compared, never dereferenced.
    tracktion::Track* hoverResizeTrack = nullptr;
    tracktion::Track* resizeTrack = nullptr;
    juce::Array<tracktion::Track*> resizeGroup;
    int resizeStartY = 0, resizeStartH = kTrackH;
    int resizeAutoLane = -1;   // >= 0: resizing that automation lane of resizeTrack
    bool wasRecordingAutomation = false;   // updateAutomationRecording

    /** A lane's or an automation lane's bottom edge under `pos` in the header column. */
    tracktion::Track* getResizeEdgeAt (juce::Point<int> pos, int& autoLane)
    {
        autoLane = -1;
        if (auto* t = getAutoLaneEdgeAt (pos, autoLane))
            return t;
        autoLane = -1;
        return getLaneEdgeTrackAt (pos);
    }
    tracktion::MarkerClip* draggingMarker = nullptr;
    bool chordLaneShown = false;                      // see syncChordLane
    juce::String chordLaneMode { "auto" };
    int draggingKey = -1;
    bool keyDragged = false;
    double dragOffset = 0;
    double dragStartVal = 0;
    tracktion::TimeRange clipMoveStartRange;          // a clip move's start: automation follows it
    int selectedTempoIndex = -1;
    int selectedTimeSigIndex = -1;
    int editingTempoIndex = -1;
    int editingTimeSigIndex = -1;
    double tempoDragStartBpm = 120.0;
    int tempoDragStartY = 0;
    int hoveredTempoNodeIndex = -1;

    DragMode getSmartToolDragModeFor (tracktion::Clip& clip, juce::Point<int> pos) const
    {
        const float edgeThreshold = 8.0f;
        const float hSize = 6.0f;

        const float clipX = timeToX ((float) clip.getPosition().getStart().inSeconds());
        const float clipW = (float) clip.getPosition().getLength().inSeconds() * pxPerSec;

        int rowTopInComp = 0;
        for (auto& row : const_cast<Timeline*> (this)->getVisibleRows())
            if (row.track == clip.getTrack())
                { rowTopInComp = rulerH() + row.y - scrollY; break; }

        const float clipTopY = (float) rowTopInComp - 1.0f;   // clipBodyArea's top
        const bool onFadeInDot  = (pos.x >= clipX                && pos.x <= clipX + hSize
                                   && pos.y >= clipTopY          && pos.y <= clipTopY + hSize);
        const bool onFadeOutDot = (pos.x >= clipX + clipW - hSize && pos.x <= clipX + clipW
                                   && pos.y >= clipTopY          && pos.y <= clipTopY + hSize);

        if (dynamic_cast<tracktion::WaveAudioClip*> (&clip) != nullptr)
        {
            if (onFadeInDot)  return DragMode::fadeLeft;
            if (onFadeOutDot) return DragMode::fadeRight;
        }

        if (pos.x >= clipX && pos.x <= clipX + edgeThreshold)
            return DragMode::trimLeft;
        if (pos.x >= clipX + clipW - edgeThreshold && pos.x <= clipX + clipW)
            return DragMode::trimRight;
        return DragMode::move;
    }

    // When two wave events overlap, auto-create a crossfade by setting
    // the left event's fade-out and right event's fade-in to the overlap duration.
    static bool shouldOverwriteFadeIn (tracktion::WaveAudioClip& clip)
    {
        // Never clobber a user fade. Only overwrite if this fade was auto-set.
        return (bool) clip.state.getProperty ("aerionAutoFadeIn", false);
    }

    static bool shouldOverwriteFadeOut (tracktion::WaveAudioClip& clip)
    {
        return (bool) clip.state.getProperty ("aerionAutoFadeOut", false);
    }

    void applyAutoCrossfadesForTrack (tracktion::Track& track)
    {
        auto* audio = dynamic_cast<tracktion::AudioTrack*> (&track);
        if (audio == nullptr)
            return;

        if (audioEngine.isTrackFrozen (audio) || audioEngine.isTrackFreezing (audio))
            return;

        juce::Array<tracktion::WaveAudioClip*> waves;
        for (auto* c : audio->getClips())
            if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (c))
                waves.add (w);

        if (waves.size() < 2)
            return;

        std::sort (waves.begin(), waves.end(),
                   [] (auto* a, auto* b)
                   {
                       return a->getPosition().getStart().inSeconds() < b->getPosition().getStart().inSeconds();
                   });

        const int maxMs = (int) projectData.getProjectTree().getProperty (IDs::autoCrossfadeMaxMs, 120);
        const double maxFadeSecs = juce::jlimit (0.0, 5.0, (double) maxMs / 1000.0);

        for (int i = 0; i < waves.size() - 1; ++i)
        {
            auto* left  = waves[i];
            auto* right = waves[i + 1];
            if (left == nullptr || right == nullptr)
                continue;

            const double leftStart  = left->getPosition().getStart().inSeconds();
            const double leftEnd    = left->getPosition().getEnd().inSeconds();
            const double rightStart = right->getPosition().getStart().inSeconds();
            const double rightEnd   = right->getPosition().getEnd().inSeconds();

            const double overlap = leftEnd - rightStart;
            if (overlap <= 0.0)
                continue;

            // Clamp overlap to both clip lengths so fades never exceed content.
            const double leftLen  = juce::jmax (0.01, leftEnd - leftStart);
            const double rightLen = juce::jmax (0.01, rightEnd - rightStart);
            const double fadeSecs = juce::jmin (overlap, juce::jmin (leftLen, rightLen));
            const double clamped  = juce::jmin (fadeSecs, maxFadeSecs);
            if (clamped <= 0.0)
                continue;

            // Fade-out on left
            const double leftExisting = left->getFadeOut().inSeconds();
            if (leftExisting <= 0.0 || shouldOverwriteFadeOut (*left))
            {
                left->setFadeOut (tracktion::TimeDuration::fromSeconds (clamped));
                left->state.setProperty ("aerionAutoFadeOut", true, nullptr);
            }

            // Fade-in on right
            const double rightExisting = right->getFadeIn().inSeconds();
            if (rightExisting <= 0.0 || shouldOverwriteFadeIn (*right))
            {
                right->setFadeIn (tracktion::TimeDuration::fromSeconds (clamped));
                right->state.setProperty ("aerionAutoFadeIn", true, nullptr);
            }
        }
    }

    // -- FileDragAndDropTarget ------------------------------------------------
    bool isInterestedInFileDrag (const juce::StringArray&) override { return true; }

    void fileDragEnter (const juce::StringArray& files, int x, int y) override
    {
        fileDragFiles  = files;
        fileDragActive = true;
        updateFileDragState (x, y);
        repaint();
    }

    void fileDragMove (const juce::StringArray& files, int x, int y) override
    {
        fileDragFiles = files;
        updateFileDragState (x, y);
        repaint();
    }

    void fileDragExit (const juce::StringArray&) override
    {
        fileDragActive       = false;
        fileDragTargetRowIdx = -1;
        repaint();
    }

    void filesDropped (const juce::StringArray& files, int x, int y) override
    {
        fileDragActive = false;
        updateFileDragState (x, y);

        juce::Array<juce::File> fileArray;
        for (auto& s : files)
            fileArray.add (juce::File (s));

        tracktion::AudioTrack* targetTrack = nullptr;
        if (fileDragTargetRowIdx >= 0)
        {
            auto rows = getVisibleRows();
            if (fileDragTargetRowIdx < rows.size())
                targetTrack = dynamic_cast<tracktion::AudioTrack*> (rows[fileDragTargetRowIdx].track);
        }

        if (onImportFiles)
            onImportFiles (fileArray, targetTrack, fileDragSnappedTime);
        else if (onImportFile)               // fallback for legacy callers
            for (auto& f : fileArray)
                onImportFile (f);

        fileDragTargetRowIdx = -1;
        repaint();
    }

    // -- DragAndDropTarget (plugin drag from Browser) -------------------------
    bool isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        return d.description.toString().startsWith ("PLUGIN:");
    }

    void itemDragEnter (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        pluginDragActive = true;
        const auto device = audioEngine.findDevice (d.description.toString());
        instrumentDragged = device.has_value() && device->device.isInstrument;
        updatePluginDragTarget (d.localPosition.x, d.localPosition.y);
        repaint();
    }

    void itemDragMove (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        updatePluginDragTarget (d.localPosition.x, d.localPosition.y);
        repaint();
    }

    void itemDragExit (const juce::DragAndDropTarget::SourceDetails&) override
    {
        pluginDragActive    = false;
        pluginDragTargetRow = -1;
        repaint();
    }

    void itemDropped (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        pluginDragActive = false;
        updatePluginDragTarget (d.localPosition.x, d.localPosition.y);

        if (pluginDragTargetRow >= 0 && onPluginDroppedOnTrack)
        {
            auto rows = getVisibleRows();
            if (pluginDragTargetRow < rows.size())
            {
                auto* track = rows[pluginDragTargetRow].track;
                if (auto device = audioEngine.findDevice (d.description.toString()))
                    onPluginDroppedOnTrack (track, *device);
            }
        }
        else if (pluginDragBelowTracks && onInstrumentDroppedBelowTracks)
        {
            if (auto device = audioEngine.findDevice (d.description.toString()))
                onInstrumentDroppedBelowTracks (*device);
        }

        pluginDragBelowTracks = false;

        pluginDragTargetRow = -1;
        repaint();
    }

    void scrollBarMoved (juce::ScrollBar* bar, double newRangeStart) override
    {
        if (bar == &horizontalScrollBar)     scrollTo (pixelsForStartTime (newRangeStart), scrollY);
        else if (bar == &verticalScrollBar)  scrollTo (scrollPx, (int) newRangeStart);
    }

    void repaintRecordingRows()
    {
        bool repaintedAny = false;
        auto rows = getVisibleRows();
        for (auto& row : rows)
        {
            if (row.track != nullptr && audioEngine.isTrackArmed (row.track))
            {
                repaint (0, rulerH() + row.y - scrollY - 1, getWidth(), row.height + 1);   // - 1: clip frames on the separator above
                repaintedAny = true;
            }
        }

        if (! repaintedAny)
            requestTimelineRefresh (false);
    }

    int contentHeight() const
    {
        int totalH = 0;
        auto top = audioEngine.getTopLevelTracks();
        
        std::function<void(tracktion::Track*)> addHeight = [&](tracktion::Track* t) {
            totalH += getTrackHeight (t);
            if (auto* f = dynamic_cast<tracktion::FolderTrack*>(t))
                if (! collapsedFolders.contains (f->itemID.toString()))
                    for (auto* child : f->getAllAudioSubTracks(false))
                        addHeight (child);
        };

        for (auto* t : top)
            addHeight (t);

        return totalH;
    }

    /** The ruler's height: its three rows, and the chord lane while it shows. */
    int rulerH()     const { return kRulerH + (chordLaneShown ? kChordLaneH : 0); }
    int laneTop()    const { return rulerH(); }
    int laneBottom() const { return getHeight() - kFooterH; }

    juce::Rectangle<int> tempoLaneArea() const
    {
        return { kHeaderWidth, kRulerTopH, juce::jmax (0, getWidth() - kHeaderWidth - kVScrollW), kRulerBotH };
    }

    // -- Loop bar -------------------------------------------------------------

    /** The loop range's bar, along the top of the bar numbers. */
    juce::Rectangle<float> loopBarArea() const
    {
        const auto range = audioEngine.getEdit().getTransport().getLoopRange();
        const float x0 = timeToX (range.getStart().inSeconds()), x1 = timeToX (range.getEnd().inSeconds());
        return { x0, (float) kRulerSigH + 1.0f, juce::jmax (0.0f, x1 - x0), (float) kLoopBarH };
    }

    /** What a press at `p` takes hold of: an end of the loop range, all of it, or nothing. */
    DragMode getLoopPartAt (juce::Point<int> p) const
    {
        const auto bar = loopBarArea();
        if (! beatRulerArea().contains (p) || (float) p.y > bar.getBottom() + 2.0f || bar.getWidth() <= 0.0f)
            return DragMode::none;

        // A short range keeps a middle to hold: its ends are grabbed from outside too.
        const float x = (float) p.x, inside = juce::jmin (8.0f, bar.getWidth() / 3.0f);
        if (x > bar.getX() - 6.0f && x < bar.getX() + inside)
            return DragMode::loopStart;
        if (x > bar.getRight() - inside && x < bar.getRight() + 6.0f)
            return DragMode::loopEnd;
        return x >= bar.getX() && x <= bar.getRight() ? DragMode::loopMove : DragMode::none;
    }

    void drawLoopBar (juce::Graphics& g)
    {
        const auto bar = loopBarArea();
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (beatRulerArea());

        const bool on = audioEngine.getEdit().getTransport().looping;
        const auto colour = on ? Theme::active : Theme::textMuted.withAlpha (0.45f);
        g.setColour (colour);
        g.fillRoundedRectangle (bar, 2.0f);
        for (const float x : { bar.getX(), bar.getRight() - 1.0f })
            g.fillRect (x, bar.getY(), 1.0f, (float) (kRulerTopH - kRulerSigH) - 1.0f);

        // The grips on its ends.
        if (bar.getWidth() >= 18.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (on ? 0.95f : 0.6f));
            for (const float x : { bar.getX() + 3.0f, bar.getRight() - 4.0f })
                g.fillRect (x, bar.getY() + 1.5f, 1.0f, bar.getHeight() - 3.0f);
        }
    }

    juce::String getTooltip() override
    {
        if (const auto text = chords.getTooltip (getMouseXYRelative()); text.isNotEmpty())
            return text;
        if (getLoopPartAt (getMouseXYRelative()) == DragMode::none)
            return {};
        return juce::String ("Loop range (") + (audioEngine.isLooping() ? "on" : "off")
                 + "). Drag an end to change it or the middle to move it; double-click turns Loop on or off.";
    }

    // -- Chord lane -----------------------------------------------------------

    juce::Rectangle<int> chordLaneArea() const
    {
        return { kHeaderWidth, kRulerH, juce::jmax (0, getWidth() - kHeaderWidth - kVScrollW),
                 chordLaneShown ? kChordLaneH : 0 };
    }

    /** "auto": while the song has chords. "on" and "off": as the user chose in the View menu. */
    void setChordLaneMode (const juce::String& mode)
    {
        chordLaneMode = mode;
        syncChordLane();
    }

    bool isChordLaneShown() const noexcept   { return chordLaneShown; }

    void syncChordLane()
    {
        const bool wanted = chordLaneMode == "on" || (chordLaneMode != "off" && ! audioEngine.getChords().empty());
        if (wanted == chordLaneShown)
            return;
        chordLaneShown = wanted;
        if (! wanted)
            chords.clearSelection();
        chords.area = chordLaneArea();
        resized();
        repaint();
    }

    /** The first selected MIDI track. */
    tracktion::AudioTrack* getSelectedMidiTrack() const
    {
        for (auto* t : getSelectedTracks())
            if (auto* at = dynamic_cast<tracktion::AudioTrack*> (t); at != nullptr && (bool) at->state.getProperty (IDs::isMidiTrack, false))
                return at;
        return nullptr;
    }

    double snapTime (double t) const
    {
        if (! snapEnabled || snapInterval <= 0.0)
            return t;
        auto& ts = audioEngine.getEdit().tempoSequence;
        const double beat = ts.toBeats (tracktion::TimePosition::fromSeconds (t)).inBeats();
        return ts.toTime (tracktion::BeatPosition::fromBeats (std::round (beat / snapInterval) * snapInterval)).inSeconds();
    }

    juce::Rectangle<int> beatRulerArea() const
    {
        return { kHeaderWidth, kRulerSigH, juce::jmax (0, getWidth() - kHeaderWidth - kVScrollW), kRulerBeatH };
    }

    juce::Rectangle<int> timeSigLaneArea() const
    {
        return { kHeaderWidth, 0, juce::jmax (0, getWidth() - kHeaderWidth - kVScrollW), kRulerSigH };
    }

    int getTimeSigNodeAt (juce::Point<int> p) const
    {
        if (! timeSigLaneArea().contains (p))
            return -1;

        if (audioEngine.getNumTimeSigs() > 0
            && audioEngine.getTimeSigStartBeat (0) <= 0.0001)
        {
            auto rootArea = timeSigLaneArea().withWidth (kRulerLaneLabelW).withTrimmedLeft (20);
            if (rootArea.contains (p))
                return 0;
        }

        for (int i = audioEngine.getNumTimeSigs(); --i >= 0;)
        {
            if (i == 0 && audioEngine.getTimeSigStartBeat (0) <= 0.0001)
                continue;

            const double beat = audioEngine.getTimeSigStartBeat (i);
            const float x = timeToX (audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds());
            if (std::abs ((float) p.x - x) <= 8.0f)
                return i;
        }

        return -1;
    }

    /** A key's flag in the time signatures' row, once the song changes key. The
        key at the left edge of the view stays pinned there. */
    juce::Rectangle<int> keyFlagBounds (const std::vector<AudioEngineManager::KeyChange>& keys, int index) const
    {
        if (keys.size() < 2)
            return {};
        auto& ts = audioEngine.getEdit().tempoSequence;
        auto xOf = [&] (int i) { return (int) timeToX (ts.toTime (tracktion::BeatPosition::fromBeats (keys[(size_t) i].beat)).inSeconds()); };
        const auto area = timeSigLaneArea().withTrimmedLeft (kRulerLaneLabelW);
        const int w = 10 + (int) std::ceil (Theme::uiSize (8.0f).withStyle (juce::Font::bold).getStringWidthFloat (AudioEngineManager::getShortKeyName (keys[(size_t) index].key)));
        int x = index == 0 ? area.getX() - 1 : xOf (index);
        const int next = index + 1 < (int) keys.size() ? xOf (index + 1) : getWidth();
        if (x < area.getX())   // pinned until the next key needs the room
        {
            if (next < area.getX() + w + 6)
                return {};
            x = area.getX();
        }
        if (x > area.getRight())
            return {};
        for (int i = 1; i < audioEngine.getNumTimeSigs(); ++i)   // beside a time signature at the same bar
            if (const int sx = (int) timeToX (ts.toTime (tracktion::BeatPosition::fromBeats (audioEngine.getTimeSigStartBeat (i))).inSeconds()); std::abs (sx - x) < 34)
                x = juce::jmax (x, sx + 34);
        return { x + 4, area.getY() + 2, w, 12 };
    }

    int getKeyFlagAt (juce::Point<int> p) const
    {
        const auto keys = audioEngine.getKeyChanges();
        for (int i = (int) keys.size(); --i >= 0;)
            if (keyFlagBounds (keys, i).contains (p))
                return i;
        return -1;
    }

    void drawKeyFlags (juce::Graphics& g) const
    {
        const auto keys = audioEngine.getKeyChanges();
        for (int i = 0; i < (int) keys.size(); ++i)
        {
            const auto flag = keyFlagBounds (keys, i);
            if (flag.isEmpty())
                continue;
            g.setColour (Theme::accent.withAlpha (0.85f));
            g.fillRoundedRectangle (flag.toFloat(), 2.0f);
            g.setColour (Theme::textOn (Theme::accent));
            g.setFont (Theme::uiSize (8.0f).withStyle (juce::Font::bold));
            g.drawText (AudioEngineManager::getShortKeyName (keys[(size_t) i].key), flag, juce::Justification::centred, false);
        }
    }

    /** Changes the key at `index`, or with -1 adds a change at `beat`. */
    void showKeyMenuAt (double beat, int index)
    {
        const auto keys = audioEngine.getKeyChanges();
        juce::PopupMenu menu;
        Aerion::KeyMenu::addTo (menu, index >= 0 ? std::optional (keys[(size_t) index].key) : std::nullopt);
        if (index > 0)
        {
            menu.addSeparator();
            menu.addItem (1, "Remove Key Change");
        }
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
            [safe = juce::Component::SafePointer<Timeline> (this), beat, index] (int result) { if (safe != nullptr) safe->keyMenuChosen (result, beat, index); });
    }

    void keyMenuChosen (int result, double beat, int index)
    {
        const auto keys = audioEngine.getKeyChanges();
        if (index >= (int) keys.size())
            return;
        const auto now = Aerion::KeyMenu::chosen (result);
        const int in = index >= 0 ? index : audioEngine.getKeyIndexAt (beat);
        auto timeOf = [this] (double b) { return audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (b)).inSeconds(); };
        const double from = timeOf (index >= 0 ? keys[(size_t) index].beat : beat);
        const double to = in + 1 < (int) keys.size() ? timeOf (keys[(size_t) in + 1].beat) : 1.0e9;
        if (result == 1)
            audioEngine.removeKeyChange (index);
        else if (now && index >= 0)
            audioEngine.setKeyAtIndex (index, *now);
        else if (now)
            audioEngine.addKeyChange (beat, *now);
        repaint();
        if (now)
            Aerion::KeyMenu::offerToTransposeChords (*this, audioEngine, keys[(size_t) in].key, *now, from, to);
    }

    double getBarStartBeatForX (float x) const
    {
        auto& ts = audioEngine.getEdit().tempoSequence;
        const double time = juce::jmax (0.0, xToTime (x));
        auto barsAndBeats = ts.toBarsAndBeats (tracktion::TimePosition::fromSeconds (time));
        barsAndBeats.beats = tracktion::BeatDuration();
        return ts.toBeats (ts.toTime (barsAndBeats)).inBeats();
    }

    void showTimeSigMenuAt (double beat, int existingIndex = -1)
    {
        const int kBase = 100;
        const char* presets[] = { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "9/8", "12/8" };
        constexpr int kPresetCount = 8;
        juce::PopupMenu menu;
        const auto current = existingIndex >= 0 ? audioEngine.getTimeSigAtIndex (existingIndex) : juce::String();

        for (int i = 0; i < kPresetCount; ++i)
            menu.addItem (kBase + i, presets[i], true, current == presets[i]);

        if (existingIndex > 0)
        {
            menu.addSeparator();
            menu.addItem (1, "Remove time signature change");
        }
        if (existingIndex < 0)
        {
            juce::PopupMenu keyMenu;
            Aerion::KeyMenu::addTo (keyMenu, std::nullopt);
            menu.addSeparator();
            menu.addSubMenu ("Key Change Here", keyMenu);
        }

        const auto mouse = juce::Desktop::getMousePosition();
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ mouse.x, mouse.y, 1, 1 }),
            [this, beat, existingIndex](int result)
            {
                if (Aerion::KeyMenu::chosen (result))
                {
                    keyMenuChosen (result, beat, -1);
                    return;
                }

                if (result == 1 && existingIndex > 0)
                {
                    audioEngine.removeTimeSigAtIndex (existingIndex);
                    selectedTimeSigIndex = -1;
                    repaint();
                    return;
                }

                if (result >= kBase)
                {
                    const char* presets[] = { "2/4", "3/4", "4/4", "5/4", "6/8", "7/8", "9/8", "12/8" };
                    constexpr int kPresetCount = 8;
                    const int idx = result - kBase;
                    if (idx >= 0 && idx < kPresetCount)
                    {
                        const juce::String sig (presets[idx]);
                        const int numerator = sig.upToFirstOccurrenceOf ("/", false, false).getIntValue();
                        const int denominator = sig.fromFirstOccurrenceOf ("/", false, false).getIntValue();
                        audioEngine.setTimeSigAtBeat (beat, numerator, denominator);
                        selectedTimeSigIndex = audioEngine.getEdit().tempoSequence.indexOfTimeSig (
                            &audioEngine.getEdit().tempoSequence.getTimeSigAt (tracktion::BeatPosition::fromBeats (beat)));
                        repaint();
                    }
                }
            });
    }

    float tempoBpmToY (double bpm) const
    {
        auto area = tempoLaneArea().reduced (0, 3);
        const double norm = juce::jmap (juce::jlimit (20.0, 300.0, bpm), 20.0, 300.0, 1.0, 0.0);
        return area.getY() + (float) norm * area.getHeight();
    }

    int getTempoNodeAt (juce::Point<int> p) const
    {
        if (! tempoLaneArea().contains (p))
            return -1;

        for (int i = audioEngine.getNumTempos(); --i >= 0;)
        {
            const double beat = audioEngine.getTempoStartBeat (i);
            if (i == 0 && beat <= 0.0001)
            {
                if (tempoLaneArea().withWidth (kRulerLaneLabelW).contains (p))
                    return 0;
                continue;
            }

            const float x = timeToX (audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds());
            const float y = tempoBpmToY (audioEngine.getTempoBpm (i));
            if (std::abs ((float) p.x - x) <= 7.0f && std::abs ((float) p.y - y) <= 7.0f)
                return i;
        }

        return -1;
    }

    juce::Rectangle<int> getTempoBpmLabelBounds (int index) const
    {
        return getTempoBpmEditBounds (index);
    }

    juce::Rectangle<int> getTempoBpmEditBounds (int index) const
    {
        if (index < 0 || index >= audioEngine.getNumTempos())
            return {};

        const auto area = tempoLaneArea();
        if (index == 0 && audioEngine.getTempoStartBeat (0) <= 0.0001)
        {
            const auto labelArea = area.withWidth (kRulerLaneLabelW);
            return labelArea.withTrimmedTop (labelArea.getHeight() / 2).reduced (2, 0);
        }

        const double beat = audioEngine.getTempoStartBeat (index);
        const double time = audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
        const float x = timeToX (time);
        const juce::String bpmText = juce::String (audioEngine.getTempoBpm (index), 0);
        const int pillW = juce::jmax (22, (int) Theme::uiSize (8.0f).getStringWidth (bpmText) + 8);
        return { (int) (x - (float) pillW * 0.5f), area.getY() + 1, pillW, 11 };
    }

    int getTempoBpmLabelAt (juce::Point<int> p) const
    {
        for (int i = 0; i < audioEngine.getNumTempos(); ++i)
            if (getTempoBpmLabelBounds (i).contains (p))
                return i;

        return -1;
    }

    juce::Rectangle<int> getTimeSigLabelBounds (int index) const
    {
        if (index < 0 || index >= audioEngine.getNumTimeSigs())
            return {};

        const auto area = timeSigLaneArea();
        const auto labelArea = area.withWidth (kRulerLaneLabelW);
        const double beat = audioEngine.getTimeSigStartBeat (index);
        const bool isRoot = (index == 0 && beat <= 0.0001);

        if (isRoot)
            return labelArea.withTrimmedLeft (20).reduced (2, 2);

        const double time = audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
        const float anchorX = timeToX (time);
        if (anchorX < (float) labelArea.getRight() || anchorX > getWidth() - kVScrollW)
            return {};

        return { (int) anchorX + 4, area.getY() + 2, 32, 12 };
    }

    int getTimeSigLabelAt (juce::Point<int> p) const
    {
        for (int i = 0; i < audioEngine.getNumTimeSigs(); ++i)
            if (getTimeSigLabelBounds (i).contains (p))
                return i;

        return -1;
    }

    void drawTempoLane (juce::Graphics& g)
    {
        auto area = tempoLaneArea();
        if (area.isEmpty())
            return;

        auto labelArea   = area.withWidth (kRulerLaneLabelW);
        auto contentArea = area.withTrimmedLeft (kRulerLaneLabelW);

        g.setColour (Theme::surface.withAlpha (0.45f));
        g.fillRect (area);
        g.setColour (Theme::surface.withAlpha (0.92f));
        g.fillRect (labelArea);
        g.setColour (Theme::border.withAlpha (0.35f));
        g.drawHorizontalLine (area.getBottom() - 1, (float) area.getX(), (float) area.getRight());
        g.setColour (Theme::border.withAlpha (0.22f));
        g.drawVerticalLine (contentArea.getX(), (float) area.getY(), (float) area.getBottom());

        const auto titleArea = labelArea.withHeight (labelArea.getHeight() / 2);
        const auto valueArea = labelArea.withTrimmedTop (labelArea.getHeight() / 2);

        g.setColour (Theme::textMuted.withAlpha (0.65f));
        g.setFont (Theme::uiSize (7.5f).withStyle (juce::Font::bold));
        g.drawText ("TEMPO", titleArea.reduced (4, 0), juce::Justification::centredLeft);

        if (audioEngine.getNumTempos() > 0 && audioEngine.getTempoStartBeat (0) <= 0.0001)
        {
            g.setColour (Theme::textMain.withAlpha (0.88f));
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText (juce::String (audioEngine.getTempoBpm (0), 0),
                        valueArea.reduced (4, 0), juce::Justification::centredLeft);
        }

        juce::Path curve;
        bool started = false;
        float heldY = 0.0f;
        for (int i = 0; i < audioEngine.getNumTempos(); ++i)
        {
            const double beat = audioEngine.getTempoStartBeat (i);
            if (i == 0 && beat <= 0.0001)
                continue;

            const double time = audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
            const float x = timeToX (time);
            if (x < (float) contentArea.getX() || x > getWidth() + 20.0f)
                continue;

            const float y = tempoBpmToY (audioEngine.getTempoBpm (i));
            if (! started) { curve.startNewSubPath (x, y); started = true; }
            else
            {
                if (! audioEngine.isTempoGradual (i))
                    curve.lineTo (x, heldY);   // a jump, not a glide
                curve.lineTo (x, y);
            }
            heldY = y;
        }

        if (! started && audioEngine.getNumTempos() > 0)
        {
            const float x = (float) contentArea.getX();
            const float y = tempoBpmToY (audioEngine.getTempoBpm (0));
            curve.startNewSubPath (x, y);
            started = true;
        }

        if (! curve.isEmpty())
        {
            g.setColour (Theme::active.withAlpha (0.55f));
            g.strokePath (curve, juce::PathStrokeType (1.25f));
        }

        for (int i = 0; i < audioEngine.getNumTempos(); ++i)
        {
            const double beat = audioEngine.getTempoStartBeat (i);
            if (i == 0 && beat <= 0.0001)
                continue;

            const double time = audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
            const float x = timeToX (time);
            if (x < (float) contentArea.getX() || x > getWidth() - kVScrollW)
                continue;

            const double bpm = audioEngine.getTempoBpm (i);
            const float y = tempoBpmToY (bpm);
            const bool selected = (i == selectedTempoIndex);
            const bool hovered  = (i == hoveredTempoNodeIndex);

            g.setColour (Theme::border.withAlpha (0.35f));
            g.drawLine (x, (float) area.getY(), x, (float) kRulerTopH, 1.0f);

            const auto c = selected ? Theme::accent
                         : hovered  ? Theme::accent.brighter (0.15f)
                                    : Theme::active;
            const float r = (selected || hovered) ? 5.5f : 4.5f;
            g.setColour (c.withAlpha (0.95f));
            g.fillEllipse (x - r, y - r, r * 2.0f, r * 2.0f);
            g.setColour ((hovered && ! selected) ? Theme::textMain.withAlpha (0.7f)
                                                 : juce::Colours::black.withAlpha (0.6f));
            g.drawEllipse (x - r, y - r, r * 2.0f, r * 2.0f, 1.0f);

            const juce::String bpmText = juce::String (bpm, 0);
            const int pillW = juce::jmax (22, (int) Theme::uiSize (8.0f).getStringWidth (bpmText) + 8);
            juce::Rectangle<float> pill (x - (float) pillW * 0.5f, area.getY() + 1.0f, (float) pillW, 11.0f);
            g.setColour (Theme::surface.withAlpha (0.92f));
            g.fillRoundedRectangle (pill, 2.0f);
            g.setColour (c.withAlpha (selected ? 0.95f : 0.65f));
            g.drawRoundedRectangle (pill, 2.0f, 1.0f);
            g.setColour (selected ? Theme::textMain : Theme::textMuted);
            g.setFont (Theme::uiSize (8.0f).withStyle (selected ? juce::Font::bold : juce::Font::plain));
            g.drawText (bpmText, pill.toNearestInt(), juce::Justification::centred);
        }
    }

    void drawTimeSigLane (juce::Graphics& g)
    {
        auto area = timeSigLaneArea();
        if (area.isEmpty())
            return;

        auto labelArea   = area.withWidth (kRulerLaneLabelW);
        auto contentArea = area.withTrimmedLeft (kRulerLaneLabelW);

        g.setColour (juce::Colours::black.withAlpha (0.12f));
        g.fillRect (area);
        g.setColour (Theme::surface.withAlpha (0.92f));
        g.fillRect (labelArea);
        g.setColour (Theme::border.withAlpha (0.22f));
        g.drawHorizontalLine (area.getBottom() - 1, (float) area.getX(), (float) area.getRight());
        g.drawVerticalLine (contentArea.getX(), (float) area.getY(), (float) area.getBottom());

        g.setColour (Theme::textMuted.withAlpha (0.65f));
        g.setFont (Theme::uiSize (7.5f).withStyle (juce::Font::bold));
        g.drawText ("SIG", labelArea.withWidth (20).reduced (2, 0), juce::Justification::centredLeft);

        for (int i = 0; i < audioEngine.getNumTimeSigs(); ++i)
        {
            const double beat = audioEngine.getTimeSigStartBeat (i);
            const double time = audioEngine.getEdit().tempoSequence.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
            const auto sig = audioEngine.getTimeSigAtIndex (i);
            const bool selected = i == selectedTimeSigIndex;
            const bool isRoot = (i == 0 && beat <= 0.0001);

            juce::Rectangle<float> flag;
            float anchorX = 0.0f;

            if (isRoot)
            {
                flag = labelArea.withTrimmedLeft (20).reduced (2.0f, 2.0f).toFloat();
                anchorX = flag.getCentreX();
            }
            else
            {
                anchorX = timeToX (time);
                if (anchorX < (float) contentArea.getX() || anchorX > getWidth() - kVScrollW)
                    continue;

                flag = { anchorX + 4.0f, area.getY() + 2.0f, 32.0f, 12.0f };
            }

            g.setColour ((selected ? Theme::accent : Theme::meterYellow).withAlpha (selected ? 0.96f : 0.76f));
            g.fillRoundedRectangle (flag, 2.0f);
            g.setColour (selected ? Theme::accent.brighter (0.25f) : juce::Colours::black.withAlpha (0.55f));
            g.drawRoundedRectangle (flag, 2.0f, selected ? 1.5f : 1.0f);

            if (! isRoot)
            {
                g.setColour (Theme::border.withAlpha (0.35f));
                g.drawLine (anchorX, (float) area.getBottom() - 1.0f, anchorX, (float) kRulerTopH, 1.0f);
            }

            g.setColour (juce::Colours::black.withAlpha (0.82f));
            g.setFont (Theme::uiSize (8.0f).withStyle (juce::Font::bold));
            g.drawText (sig, flag.toNearestInt(), juce::Justification::centred);
        }
    }

    double pixelsForStartTime (double seconds) const
    {
        return std::floor (juce::jmax (0.0, seconds) * pxPerSec + 0.5);
    }

    int clampScrollY (int y) const
    {
        const int visibleH = juce::jmax (1, laneBottom() - laneTop());
        return juce::jlimit (0, juce::jmax (0, contentHeight() - visibleH), y);
    }

    /** Every scroll goes through here. Moves the cached pixels of the lane area
        when it can, so only the strip scrolled into view is drawn again;
        otherwise repaints everything. Returns true when pixels were moved. */
    bool scrollTo (double newScrollPx, int newScrollY)
    {
        // On a scaled display only steps of whole physical pixels can reuse
        // pixels, so positions stay on that grid (4 px at 125 %). The bottom
        // of the content stays reachable.
        if (const int step = scrollStep(); step > 1)
        {
            newScrollPx = std::round (newScrollPx / step) * step;
            if (newScrollY < clampScrollY (std::numeric_limits<int>::max()))
                newScrollY = juce::jmax (0, newScrollY / step * step);
        }

        const double dx = scrollPx - newScrollPx;
        const int    dy = scrollY - newScrollY;

        if (dx == 0.0 && dy == 0)
            return false;

        scrollPx = newScrollPx;
        scrollY  = newScrollY;

        if (scrollCachedPixels ((int) dx, dy))
            return true;

        repaint();
        return false;
    }

    double getScrollPx() const   { return scrollPx; }
    int    getScrollY() const    { return scrollY; }

    /** Transport › Follow Playback. Turning it on brings the playhead into
        view on the next frame of playback. */
    void setFollowPlayback (bool shouldFollow)
    {
        followPlayback = shouldFollow;
        followPlayheadInView = true;
    }

    bool isFollowingPlayback() const noexcept   { return followPlayback; }

    /** View › Ruler Time: the clock labels in the bottom ruler row show
        SMPTE timecode (the project's rate and start time) instead of
        minutes and seconds. */
    void setRulerShowsTimecode (bool shouldShow)
    {
        if (rulerTimecode == shouldShow)
            return;
        rulerTimecode = shouldShow;
        repaint (kHeaderWidth, 0, getWidth() - kHeaderWidth, rulerH());
    }

    bool rulerShowsTimecode() const noexcept   { return rulerTimecode; }

    /** Called every display frame. With Follow Playback on, while playing,
        pages the view when the playhead runs off it, so the playhead shows
        again near the left edge. The same when it jumps out of view (a loop
        going round, playback starting somewhere else). A scroll by the user
        that leaves the playhead out of view is respected until the playhead
        is back in view or jumps. */
    void followPlayhead (double seconds, bool playing)
    {
        syncChordLane();   // undo, redo and opening a project change it too
        syncAdaptiveGrid();
        if (const bool on = audioEngine.isLooping(); std::exchange (paintedLooping, on) != on)
            repaint (0, 0, getWidth(), rulerH());
        const bool jumped = ! followWasPlaying
                         || seconds < followLastSeconds - 0.001
                         || seconds > followLastSeconds + 0.5;
        const bool scrolledByUser = scrollPx != followScrollPx;
        followWasPlaying  = playing;
        followLastSeconds = seconds;
        followScrollPx    = scrollPx;

        if (! followPlayback || ! playing)
            return;

        const float x = timeToX (seconds);
        const float left  = (float) kHeaderWidth;
        const float right = (float) (getWidth() - kVScrollW);

        if (x >= left && x < right)
        {
            followPlayheadInView = true;
            const float centre = std::floor ((left + right) * 0.5f);
            if (! scrolledByUser && x > centre + 1.0f && Aerion::Behaviour::is ("follow", "centre"))
            {
                scrollTo (pixelsForStartTime (seconds - (double) (centre - left) / pxPerSec), scrollY);
                updateScrollBar();
                followScrollPx = scrollPx;
            }
            return;
        }

        if (! jumped && (scrolledByUser || ! followPlayheadInView))
        {
            followPlayheadInView = false;
            return;
        }

        const double viewSeconds = (double) (right - left) / pxPerSec;
        scrollTo (pixelsForStartTime (seconds - 0.05 * viewSeconds), scrollY);
        updateScrollBar();
        followScrollPx = scrollPx;
        followPlayheadInView = true;
    }

    /** Scroll positions are multiples of this many logical pixels: 1 at
        100 %, more on a scaled display (CachedLayer::getWholePixelStep). */
    int scrollStep() const
    {
        if (auto* layer = dynamic_cast<CachedLayer*> (getCachedComponentImage()))
            return layer->getWholePixelStep();
        return 1;
    }

    /** Shows a track's automation lanes, as its A button does: the lanes it
        had, or a Volume lane. */
    void showAutomationLane (tracktion::Track& track)
    {
        if (AutomationLanes::get (track).empty())
            AutomationLanes::add (track, defaultAutomationParamFor (track));
        AutomationLanes::setShown (track, true);
        automationLanesChanged();
    }

    /** Shows a lane for `paramKey` below the track (adding it if needed). */
    void showAutomationLane (tracktion::Track& track, const juce::String& paramKey)
    {
        if (! AutomationLanes::contains (track, paramKey))
            AutomationLanes::add (track, paramKey);
        AutomationLanes::setShown (track, true);
        automationLanesChanged();
    }

    /** While automation is being written its curves change: redraws the lanes
        in view, and once more when writing ends (MainComponent, at meter rate). */
    void updateAutomationRecording()
    {
        const bool recording = audioEngine.getEdit().getAutomationRecordManager().isRecordingAutomation();

        if (recording || wasRecordingAutomation)
            for (auto& row : getVisibleRows())
                for (auto& lane : getAutoLaneLayouts (row.track, rulerH() + row.y - scrollY))
                    if (lane.top + lane.height > laneTop() && lane.top < laneBottom())
                        repaint (getAutomationCurveArea (lane).getIntersection ({ 0, laneTop(), getWidth(), laneBottom() - laneTop() }));

        wasRecordingAutomation = recording;
    }

    /** Adds lanes for every parameter of the track that has automation. */
    void showAutomatedParameters (tracktion::Track& track)
    {
        for (auto& key : audioEngine.getAutomatedParamKeys (&track))
            if (! AutomationLanes::contains (track, key))
                AutomationLanes::add (track, key);
        if (AutomationLanes::get (track).empty())
            AutomationLanes::add (track, defaultAutomationParamFor (track));
        AutomationLanes::setShown (track, true);
        automationLanesChanged();
    }

    void hideAutomationLanes (tracktion::Track& track)
    {
        AutomationLanes::setShown (track, false);
        automationLanesChanged();
    }

    /** Things drawn at a fixed place on screen (drag previews, the razor line,
        a value tooltip, editors) would be carried along by moving pixels. */
    bool canScrollByCopying() const
    {
        return ! dragging && ! fileDragActive && ! pluginDragActive
            && dragMode == DragMode::none
            && activeTool != EditTool::razor && activeTool != EditTool::comp
            && ! currentTooltip.isValid
            && ! trackNameEditor.isVisible() && ! rulerValueEditor.isVisible()
            && ! audioEngine.isRecording();
    }

    /** Scroll by moving the cached lane pixels (see CachedLayer::scroll).
        Everything in the lane area is drawn at positions that move by exactly
        the scroll distance: whole-pixel scroll steps, timeToX on a 1/256 px
        grid, clip edges and waveform tiles at whole pixels, and a flat lane
        background. A horizontal scroll redraws the ruler, whose labels are
        laid out per view. */
    bool scrollCachedPixels (int dx, int dy)
    {
        auto* layer = dynamic_cast<CachedLayer*> (getCachedComponentImage());

        if (layer == nullptr || (dx != 0 && dy != 0) || ! canScrollByCopying())
            return false;

        const juce::Rectangle<int> lanes (dx != 0 ? kHeaderWidth : 0, laneTop(),
                                          getWidth() - kVScrollW - (dx != 0 ? kHeaderWidth : 0),
                                          laneBottom() - laneTop());

        if (! layer->scroll (lanes, dx, dy))
            return false;

        if (dx != 0)
        {
            layer->invalidateOnly ({ kHeaderWidth, 0, getWidth() - kHeaderWidth, rulerH() });
            // Automation lanes mark the current value at the right edge: redraw
            // the edge, and the place the moved pixels carried the old mark to.
            const juce::Rectangle<int> valueMarks (lanes.getRight() - 4, lanes.getY(), 4, lanes.getHeight());
            layer->invalidateOnly (valueMarks);
            layer->invalidateOnly (valueMarks.translated (dx, 0));
        }

        layer->repaintKeepingContents();
        return true;
    }

    void updateScrollBar()
    {
        double totalLen = audioEngine.getEdit().getLength().inSeconds() + 60.0;
        double viewLen  = (getWidth() - kHeaderWidth - kVScrollW) / pxPerSec;
        horizontalScrollBar.setRangeLimits (0.0, totalLen);
        horizontalScrollBar.setCurrentRange (getStartTime(), viewLen);

        int visibleH = juce::jmax (1, laneBottom() - laneTop());
        int totalH   = juce::jmax (visibleH, contentHeight());
        verticalScrollBar.setRangeLimits (0.0, (double) totalH);
        verticalScrollBar.setCurrentRange ((double) scrollY, (double) visibleH);

        // Clamp scrollY when content shrinks.
        scrollTo (scrollPx, clampScrollY (scrollY));
    }

    void resized() override
    {
        const int barY = getHeight() - kFooterH + 6;
        horizontalScrollBar.setBounds (kHeaderWidth, barY, getWidth() - kHeaderWidth - kVScrollW, 14);
        // Each slider follows a small glyph painted in paint(): ↔ and ↕.
        const int sliderW = (kHeaderWidth - 20 - 2 * kZoomGlyphW - 8) / 2;
        zoomSlider.setBounds (10 + kZoomGlyphW, barY, sliderW, 14);
        verticalZoomSlider.setBounds (zoomSlider.getRight() + 8 + kZoomGlyphW, barY, sliderW, 14);
        verticalScrollBar.setBounds (getWidth() - kVScrollW, laneTop(), kVScrollW, laneBottom() - laneTop());
        updateScrollBar();
    }

    // Positions are rounded to 1/256 px (the software renderer's subpixel
    // grid) with floor (v + 0.5), so scrolling by whole pixels moves every
    // position by exactly that many pixels and cached pixels can be reused
    // (scrollCachedPixels).
    float timeToX (double t) const
    {
        const double x = t * pxPerSec - scrollPx;
        return (float) kHeaderWidth + (float) (std::floor (x * 256.0 + 0.5) / 256.0);
    }

    double xToTime (float x) const { return ((double) (x - kHeaderWidth) + scrollPx) / pxPerSec; }

    /** Time at the left edge of the lane area. */
    double getStartTime() const { return scrollPx / pxPerSec; }

    double pxPerBeatAt (tracktion::TempoSequence& ts, double beat) const
    {
        const double t0 = ts.toTime (tracktion::BeatPosition::fromBeats (beat)).inSeconds();
        const double t1 = ts.toTime (tracktion::BeatPosition::fromBeats (beat + 1.0)).inSeconds();
        return (t1 - t0) * pxPerSec;
    }

    static tracktion::tempo::BarsAndBeats barsAndBeatsAtBeat (tracktion::TempoSequence& ts, double beat)
    {
        return ts.toBarsAndBeats (ts.toTime (tracktion::BeatPosition::fromBeats (beat)));
    }

    float barBeatToX (tracktion::TempoSequence& ts, int barIndex, int beatInBar) const
    {
        tracktion::tempo::BarsAndBeats bb;
        bb.bars = barIndex;
        bb.beats = tracktion::BeatDuration::fromBeats ((double) beatInBar);
        return timeToX (ts.toTime (ts.toBeats (bb)).inSeconds());
    }

    int beatsPerBarAt (tracktion::TempoSequence& ts, int barIndex) const
    {
        tracktion::tempo::BarsAndBeats bb;
        bb.bars = barIndex;
        bb.beats = tracktion::BeatDuration {};
        const double time = ts.toTime (ts.toBeats (bb)).inSeconds();
        return juce::jmax (1, (int) ts.getTimeSigAt (tracktion::TimePosition::fromSeconds (time)).numerator);
    }

    double absoluteBeatAt (tracktion::TempoSequence& ts, int barIndex, int beatInBar) const
    {
        tracktion::tempo::BarsAndBeats bb;
        bb.bars = barIndex;
        bb.beats = tracktion::BeatDuration::fromBeats ((double) beatInBar);
        return ts.toBeats (bb).inBeats();
    }

    /** A click on a track's header: alone it selects that track, with Ctrl / Cmd
        it adds or removes it, with Shift it selects all from the last clicked
        track to this one (Ctrl + Shift adds them). True if it is now selected. */
    bool selectClickedTrack (tracktion::Track& clicked, const juce::ModifierKeys& mods)
    {
        const auto id = clicked.itemID.toString();
        auto rows = getVisibleRows();
        auto rowOf = [&rows] (const juce::String& wanted)
        {
            for (int i = 0; i < rows.size(); ++i)
                if (rows.getReference (i).track->itemID.toString() == wanted)
                    return i;
            return -1;
        };

        const int from = mods.isShiftDown() ? rowOf (selectionAnchorId) : -1;
        if (from >= 0)
        {
            const int to = rowOf (id);
            if (! mods.isCommandDown())
                selectedIds.clearQuick();
            for (int i = juce::jmin (from, to); i <= juce::jmax (from, to); ++i)
                selectedIds.addIfNotAlreadyThere (rows.getReference (i).track->itemID.toString());
        }
        else
        {
            if (! mods.isCommandDown())
                selectedIds.clearQuick();
            if (selectedIds.contains (id)) selectedIds.removeString (id);
            else                           selectedIds.add (id);
            selectionAnchorId = id;
        }

        const auto selected = getSelectedTracks();
        const bool isSelected = selectedIds.contains (id);
        if (onSelectionChanged) onSelectionChanged (selected);
        if (onTrackSelected)    onTrackSelected (isSelected ? &clicked : selected.getLast());
        repaint();
        return isSelected;
    }

    /** The track clicked somewhere else, such as the Mixer. Several selected
        tracks stay selected if it is one of them. The master has no header here:
        then nothing is selected, so that no other track seems to be. */
    void followSelectedTrack (tracktion::Track& t)
    {
        const auto id = t.itemID.toString();
        if (selectedIds.contains (id))
            return;
        selectedIds.clearQuick();
        if (! t.isMasterTrack())
            selectedIds.add (selectionAnchorId = id);
        if (onSelectionChanged) onSelectionChanged (getSelectedTracks());
        repaint();
    }

    /** What a command on `t` applies to: every selected track when it is one of
        them, otherwise that track alone. */
    juce::Array<tracktion::Track*> getCommandTracks (tracktion::Track* t) const
    {
        auto selected = getSelectedTracks();
        return selected.contains (t) ? selected : juce::Array<tracktion::Track*> { t };
    }

    juce::Array<tracktion::Track*> getSelectedTracks() const
    {
        juce::Array<tracktion::Track*> result;
        auto top = audioEngine.getTopLevelTracks();

        std::function<tracktion::Track*(tracktion::Track*, const juce::String&)> findById =
            [&findById] (tracktion::Track* track, const juce::String& id) -> tracktion::Track*
            {
                if (track == nullptr)
                    return nullptr;

                if (track->itemID.toString() == id)
                    return track;

                if (auto* folder = dynamic_cast<tracktion::FolderTrack*> (track))
                    for (auto* child : folder->getAllAudioSubTracks (false))
                        if (auto* found = findById (child, id))
                            return found;

                return nullptr;
            };

        for (auto& id : selectedIds)
            for (auto* t : top)
                if (auto* found = findById (t, id)) { result.add(found); break; }
        return result;
    }

    int getSelectedIndex() const
    {
        if (selectedIds.isEmpty()) return -1;
        auto rows = const_cast<Timeline*> (this)->getVisibleRows();
        for (int i = 0; i < rows.size(); ++i)
            if (rows[i].track != nullptr && rows[i].track->itemID.toString() == selectedIds[0])
                return i;
        return -1;
    }

    void paint(juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("Timeline::paint");

        trimWaveformCache();
        trackButtonCache.clear();  // Clear button bounds cache before repainting
        currentTooltip.isValid = false;

        AERION_PROFILE_SECTION (chromeZone, "Timeline.chrome");
        {
            // The lane area scrolls by moving its pixels (scrollCachedPixels), so
            // its background must not depend on where it is on screen: flat, not
            // the window gradient.
            juce::Graphics::ScopedSaveState s (g);
            g.excludeClipRegion ({ 0, laneTop(), getWidth(), laneBottom() - laneTop() });
            Theme::fillBackgroundGradient (g, getLocalBounds());
        }
        g.setColour (Theme::backgroundMid());
        g.fillRect (0, laneTop(), getWidth(), laneBottom() - laneTop());

        // Header column action bar (+ Track / + MIDI / + Folder)
        int btnW = (kHeaderWidth - 24) / 3;
        addTrackBtn     = juce::Rectangle<int>(8,               4, btnW, kHeaderBarH - 8);
        addMidiTrackBtn = juce::Rectangle<int>(8 + btnW + 4,    4, btnW, kHeaderBarH - 8);
        addFolderBtn    = juce::Rectangle<int>(8 + (btnW + 4)*2, 4, btnW, kHeaderBarH - 8);

        // Header column (slightly raised)
        Theme::fillVerticalGradient (g, { 0, 0, kHeaderWidth, kHeaderBarH },
                                     Theme::bgPanel.brighter (0.08f), Theme::bgPanel.darker (0.06f));
        // Borders next to the lane area are crisp 1 px fills on their own side:
        // an anti-aliased line on the edge would put half a pixel into the lanes,
        // which scroll by moving pixels (scrollCachedPixels).
        g.setColour(Theme::border);
        g.fillRect (kHeaderWidth - 1, 0, 1, kHeaderBarH);

        drawHeaderButton(g, addTrackBtn,     "+ Audio", Theme::accent);
        drawHeaderButton(g, addMidiTrackBtn, "+ MIDI",  Theme::shade() == 1.0f ? Theme::masterColour : Theme::textMuted);
        drawHeaderButton(g, addFolderBtn,    "+ Folder", Theme::active);
        AERION_PROFILE_SECTION_END (chromeZone);

        AERION_PROFILE_SECTION (rulerZone, "Timeline.ruler");

        // Ruler (right of header bar)
        Theme::fillVerticalGradient (g, { kHeaderWidth, 0, getWidth() - kHeaderWidth, rulerH() },
                                     Theme::bgPanel.brighter (0.09f), Theme::bgPanel.darker (0.06f));
        g.setColour(Theme::border);
        g.fillRect (0, rulerH() - 1, getWidth(), 1);
        g.drawLine((float)kHeaderWidth, 0.0f, (float)getWidth(), 0.0f);

        auto& transport = audioEngine.getEdit().getTransport();
        auto loopRange = transport.getLoopRange();
        float loopX0 = timeToX (loopRange.getStart().inSeconds());
        float loopX1 = timeToX (loopRange.getEnd().inSeconds());

        // The loop range through all rows of the ruler; its bar is drawn last.
        if (const float from = juce::jmax ((float) kHeaderWidth, loopX0), to = juce::jmin ((float) (getWidth() - kVScrollW), loopX1); to > from)
        {
            const bool on = transport.looping;
            g.setColour (Theme::active.withAlpha (on ? 0.16f : 0.05f));
            g.fillRect (from, 0.0f, to - from, (float) rulerH());
        }

        // Draw Markers
        if (auto* mt = audioEngine.getEdit().getMarkerTrack())
        {
            for (auto* clip : mt->getClips())
            {
                if (auto* marker = dynamic_cast<tracktion::MarkerClip*> (clip))
                {
                    float mx = timeToX (marker->getPosition().getStart().inSeconds());
                    if (mx >= kHeaderWidth && mx < getWidth() - kVScrollW)
                    {
                        if ((bool) marker->state.getProperty (IDs::chordMarker, false))
                            continue;   // drawn in the chord lane

                        g.setColour (Theme::accent.withAlpha (0.85f));
                        g.fillRoundedRectangle (mx, (float) kRulerSigH + 2.0f, 10.0f, 10.0f, 2.0f); // Flag
                        g.fillRect (mx + 0.5f, (float) kRulerSigH + 2.0f, 1.0f, 18.0f);              // Pole
                        g.setColour (Theme::textMain);
                        g.setFont (Theme::uiSize (9.0f));
                        g.drawText (marker->getName(), (int) mx + 12, kRulerSigH + 2, 60, 12, juce::Justification::left);
                    }
                }
            }
        }

        g.setFont (Theme::uiSize (10.0f));

        auto& ts = audioEngine.getEdit().tempoSequence;
        const auto startBB = ts.toBarsAndBeats (tracktion::TimePosition::fromSeconds (getStartTime()));
        const auto endBB   = ts.toBarsAndBeats (tracktion::TimePosition::fromSeconds (xToTime ((float) getWidth())));
        const int startBar = juce::jmax (0, (int) startBB.bars);
        const int endBar   = (int) endBB.bars + 1;

        double minPxPerBeat = pxPerBeatAt (ts, absoluteBeatAt (ts, startBar, 0));
        double minPxPerBar  = minPxPerBeat * beatsPerBarAt (ts, startBar);
        for (int ti = 0; ti < ts.getNumTempos(); ++ti)
        {
            if (auto* tempo = ts.getTempo (ti))
            {
                const double beat = tempo->getStartBeat().inBeats();
                minPxPerBeat = juce::jmin (minPxPerBeat, pxPerBeatAt (ts, beat));
            }
        }
        for (int bar = startBar; bar <= endBar; ++bar)
        {
            const int bpb = beatsPerBarAt (ts, bar);
            const double barPx = pxPerBeatAt (ts, absoluteBeatAt (ts, bar, 0)) * (double) bpb;
            minPxPerBar = juce::jmin (minPxPerBar, barPx);
        }

        int barLabelStep = 1;
        while (minPxPerBar * (double) barLabelStep < 70.0)
            barLabelStep *= 2;

        const bool showBeatLabels    = (minPxPerBeat >= 28.0);
        const bool showSubBeatLabels = (minPxPerBeat * 0.25 >= 24.0);
        const bool showBeatGrid      = (minPxPerBeat >= 20.0);

        // Musical bar/beat ruler — respects time-signature and tempo changes.
        for (int bar = startBar; bar <= endBar; ++bar)
        {
            const int beatsPerBar = beatsPerBarAt (ts, bar);
            const bool labelThisBar = ((bar % barLabelStep) == 0);

            for (int beatInBar = 0; beatInBar < beatsPerBar; ++beatInBar)
            {
                const float x = barBeatToX (ts, bar, beatInBar);
                if (x + 1.0f < (float) kRulerContentX) continue;
                if (x > (float) getWidth()) break;

                const bool isBarLine = (beatInBar == 0);
                const double absBeat = absoluteBeatAt (ts, bar, beatInBar);
                const double localPxPerBeat = pxPerBeatAt (ts, absBeat);

                if (x + 1.0f >= (float) kRulerContentX)
                {
                    const float tickH = isBarLine ? (float) kRulerBeatH : 8.0f;
                    g.setColour (Theme::border.withAlpha (isBarLine ? 1.0f : 0.45f));
                    g.drawLine (x, (float) kRulerTopH - tickH, x, (float) kRulerTopH);
                }

                if (x + 3.0f >= (float) kRulerContentX)
                {
                    if (isBarLine && labelThisBar)
                    {
                        g.setColour (Theme::textMain.withAlpha (0.9f));
                        g.setFont (Theme::uiSize (10.0f).boldened());
                        g.drawText (juce::String::formatted ("%d.1", bar + 1),
                                    (int) x + 3, kRulerSigH + 3, 36, kRulerBeatH - 4, juce::Justification::left);
                    }
                    else if (! isBarLine && showBeatLabels && localPxPerBeat >= 24.0)
                    {
                        g.setColour (Theme::textMuted.withAlpha (0.72f));
                        g.setFont (Theme::uiSize (9.0f));
                        g.drawText (juce::String::formatted ("%d.%d", bar + 1, beatInBar + 1),
                                    (int) x + 3, kRulerSigH + 3, 28, kRulerBeatH - 4, juce::Justification::left);
                    }
                }

                if (isBarLine && bar > 0 && labelThisBar && x + 3.0f >= (float) kRulerContentX + 48.0f)
                {
                    const double posSeconds = ts.toTime (tracktion::BeatPosition::fromBeats (absBeat)).inSeconds();
                    const int totalMs = juce::roundToInt (posSeconds * 1000.0);
                    const juce::String timeStr = rulerTimecode
                        ? audioEngine.formatTimecode (posSeconds)
                        : juce::String::formatted ("%d:%02d.%03d",
                                                   (totalMs / 1000) / 60,
                                                   (totalMs / 1000) % 60,
                                                   totalMs % 1000);
                    g.setColour (Theme::textMuted.withAlpha (0.6f));
                    g.setFont (Theme::uiSize (8.5f));
                    g.drawText (timeStr, (int) x + 3, kRulerTopH + 3, 70, kRulerBotH - 5,
                                juce::Justification::left);
                }
            }
        }

        // Sub-beat ticks: quarter-note subdivisions inside each beat when zoomed in.
        if (showSubBeatLabels)
        {
            for (int bar = startBar; bar <= endBar; ++bar)
            {
                const int beatsPerBar = beatsPerBarAt (ts, bar);
                for (int beatInBar = 0; beatInBar < beatsPerBar; ++beatInBar)
                {
                    const double absBeat = absoluteBeatAt (ts, bar, beatInBar);
                    if (pxPerBeatAt (ts, absBeat) * 0.25 < 12.0)
                        continue;

                    for (int sub = 1; sub < 4; ++sub)
                    {
                        const double subPos = absBeat + (double) sub * 0.25;
                        const float x = timeToX (ts.toTime (tracktion::BeatPosition::fromBeats (subPos)).inSeconds());
                        if (x + 1.0f < (float) kRulerContentX || x > (float) getWidth())
                            continue;

                        g.setColour (Theme::border.withAlpha (0.22f));
                        g.drawLine (x, (float) kRulerTopH - 4.0f, x, (float) kRulerTopH);
                    }
                }
            }
        }

        // Separator line between top and bottom bands
        g.setColour (Theme::border.withAlpha (0.4f));
        g.drawHorizontalLine (kRulerTopH, (float)kHeaderWidth, (float)getWidth());

        drawTimeSigLane (g);
        drawKeyFlags (g);
        drawTempoLane (g);
        chords.area = chordLaneArea();
        chords.paint (g);
        drawLoopBar (g);
        AERION_PROFILE_SECTION_END (rulerZone);

        auto top = audioEngine.getTopLevelTracks();

        // Clip the lane area so rows don't paint over the footer (zoom slider / hscroll bar).
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (0, laneTop(), getWidth() - kVScrollW, laneBottom() - laneTop());

            // Draw vertical bar/beat grid lines through the track lane body
            {
                AERION_PROFILE_SCOPE ("Timeline.grid");

                gridLines.clear();
                for (int bar = startBar; bar <= endBar + 1; ++bar)
                {
                    const float gx = barBeatToX (ts, bar, 0);
                    if (gx < (float) kHeaderWidth || gx > (float) getWidth())
                        continue;
                    gridLines.push_back ({ (int) gx, 0.15f });
                }

                if (showBeatGrid)
                {
                    for (int bar = startBar; bar <= endBar; ++bar)
                    {
                        const int beatsPerBar = beatsPerBarAt (ts, bar);
                        for (int beatInBar = 1; beatInBar < beatsPerBar; ++beatInBar)
                        {
                            const float gx = barBeatToX (ts, bar, beatInBar);
                            if (gx < (float) kHeaderWidth || gx > (float) getWidth())
                                continue;
                            gridLines.push_back ({ (int) gx, 0.07f });
                        }
                    }
                }
                drawGridLines (g, laneTop(), laneBottom() - laneTop(), 1.0f);
            }

            {
                AERION_PROFILE_SCOPE ("Timeline.rows");

                int y = laneTop() - scrollY;
                for (int i = 0; i < top.size(); ++i)
                    y = drawTrackRow (g, top[i], i, /*indent*/ 0, y);
            }

            paintMovePreview (g);

            if (top.isEmpty()) {
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (13.0f));
                g.drawText ("No tracks yet. Add one with the buttons above, or drop a file or an instrument here.",
                            0, rulerH(), getWidth(), 60, juce::Justification::centred);
            }

            if (dragging)
            {
                if (dropDetachToTopLevel)
                {
                    g.setColour (Theme::accent.withAlpha (0.22f));
                    g.fillRect (0, rulerH(), 14, laneBottom() - rulerH());
                    g.setColour (Theme::active.withAlpha (0.85f));
                    g.drawVerticalLine (14, (float) rulerH(), (float) laneBottom());
                }
                else if (dropFolderTarget != nullptr)
                {
                    for (auto& row : getVisibleRows())
                    {
                        if (row.track == dropFolderTarget)
                        {
                            int ry = rulerH() + row.y - scrollY;
                            g.setColour (Theme::active.withAlpha (0.18f));
                            g.fillRect (0, ry, getWidth() - kVScrollW, row.height);
                            g.setColour (Theme::active);
                            g.drawRect (0, ry, getWidth() - kVScrollW, row.height, 2);
                            break;
                        }
                    }
                }
                else if (dropPreviewY >= 0)
                {
                    g.setColour (Theme::active);
                    g.fillRect (0.0f, (float) dropPreviewY - 1.0f, (float) (getWidth() - kVScrollW), 2.0f);
                }
            }

            // -- File-drag ghost preview -----------------------------------
            if (fileDragActive)
            {
                auto rows = getVisibleRows();
                float gx  = timeToX (fileDragSnappedTime);
                float gw  = juce::jmax (20.0f, (float) (fileDragPreviewLength * pxPerSec));

                if (fileDragTargetRowIdx >= 0 && fileDragTargetRowIdx < rows.size())
                {
                    auto& row = rows.getReference (fileDragTargetRowIdx);
                    int ry = rulerH() + row.y - scrollY;

                    // Row highlight
                    g.setColour (Theme::active.withAlpha (0.12f));
                    g.fillRect (kHeaderWidth, ry, getWidth() - kHeaderWidth - kVScrollW, row.height);
                    g.setColour (Theme::active.withAlpha (0.65f));
                    g.drawRect (kHeaderWidth, ry, getWidth() - kHeaderWidth - kVScrollW, row.height, 1);

                    // Ghost clip
                    juce::Rectangle<float> gc (gx, (float) ry + 4.0f, gw, (float) row.height - 8.0f);
                    g.setColour (Theme::active.withAlpha (0.30f));
                    g.fillRoundedRectangle (gc, 4.0f);
                    g.setColour (Theme::active.withAlpha (0.85f));
                    g.drawRoundedRectangle (gc, 4.0f, 1.5f);
                    g.setColour (Theme::textMain.withAlpha (0.85f));
                    g.setFont (Theme::uiSize (10.0f));
                    g.drawText (juce::String (fileDragSnappedTime, 2) + "s",
                                (int) gx + 5, (int) gc.getY() + 3, 60, 12,
                                juce::Justification::left);
                }
                else
                {
                    // New-track zone: draw accent line below last track + ghost shape
                    int lineY = rows.isEmpty()
                                    ? laneTop() + 4
                                    : rulerH() + rows.getLast().y + rows.getLast().height - scrollY + 2;
                    g.setColour (Theme::active.withAlpha (0.85f));
                    g.fillRect (kHeaderWidth, lineY, getWidth() - kHeaderWidth - kVScrollW, 2);

                    juce::Rectangle<float> gc (gx, (float) lineY + 3.0f, gw, (float) kTrackH - 8.0f);
                    g.setColour (Theme::active.withAlpha (0.25f));
                    g.fillRoundedRectangle (gc, 4.0f);
                    g.setColour (Theme::active.withAlpha (0.75f));
                    g.drawRoundedRectangle (gc, 4.0f, 1.5f);
                }
            }

            // -- An instrument over the empty space: it gets a track of its own
            if (pluginDragActive && pluginDragBelowTracks)
            {
                const auto rows = getVisibleRows();
                const int ry = rulerH() + (rows.isEmpty() ? 0 : rows.getLast().y + rows.getLast().height) - scrollY;
                const auto lane = juce::Rectangle<int> (0, ry, getWidth() - kVScrollW, kTrackH).toFloat().reduced (1.5f);
                g.setColour (Theme::accent.withAlpha (0.10f));
                g.fillRoundedRectangle (lane, 5.0f);
                g.setColour (Theme::accent.withAlpha (0.95f));
                g.drawRoundedRectangle (lane, 5.0f, 1.5f);
                const auto badge = juce::Rectangle<float> (110.0f, 18.0f).withCentre ({ (float) kHeaderWidth * 0.5f, lane.getCentreY() });
                g.fillRoundedRectangle (badge, 9.0f);
                g.setColour (Theme::bgBase);
                g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                g.drawText ("+ NEW TRACK", badge, juce::Justification::centred, false);
            }

            // -- Plugin-drag highlight on track header ---------------------
            if (pluginDragActive && pluginDragTargetRow >= 0)
            {
                auto rows = getVisibleRows();
                if (pluginDragTargetRow < rows.size())
                {
                    auto& row = rows.getReference (pluginDragTargetRow);
                    int ry = rulerH() + row.y - scrollY;
                    // The whole lane takes the drop, header and clips alike.
                    const auto lane = juce::Rectangle<int> (0, ry, getWidth() - kVScrollW, row.height).toFloat().reduced (1.5f);
                    g.setColour (Theme::accent.withAlpha (0.07f));
                    g.fillRoundedRectangle (lane, 5.0f);
                    g.setColour (Theme::accent.withAlpha (0.16f));
                    g.fillRoundedRectangle (lane.withWidth ((float) kHeaderWidth - 2.0f), 5.0f);
                    g.setColour (Theme::accent.withAlpha (0.22f));
                    g.drawRoundedRectangle (lane, 5.0f, 4.0f);
                    g.setColour (Theme::accent.withAlpha (0.95f));
                    g.drawRoundedRectangle (lane, 5.0f, 1.5f);

                    // A badge in the header: what the drop does.
                    const auto badge = juce::Rectangle<float> (juce::jmin ((float) kHeaderWidth - 16.0f, 110.0f), 18.0f)
                                           .withCentre ({ (float) kHeaderWidth * 0.5f, (float) ry + (float) row.height * 0.5f });
                    g.setColour (Theme::accent);
                    g.fillRoundedRectangle (badge, 9.0f);
                    g.setColour (Theme::bgBase);
                    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                    g.drawText ("+ ADD INSERT", badge, juce::Justification::centred, false);
                }
            }
        }

        // Footer band background.
        g.setColour (Theme::bgPanel);
        g.fillRect (0, getHeight() - kFooterH, getWidth(), kFooterH);
        g.setColour (Theme::border);
        g.fillRect (0, getHeight() - kFooterH, getWidth(), 1);
        paintZoomGlyph (g, zoomSlider.getBounds().withX (zoomSlider.getX() - kZoomGlyphW).withWidth (kZoomGlyphW), false);
        paintZoomGlyph (g, verticalZoomSlider.getBounds().withX (verticalZoomSlider.getX() - kZoomGlyphW).withWidth (kZoomGlyphW), true);

        // The playhead is drawn by TimelinePlayheadOverlay, not here, so that
        // moving it never invalidates this component's cached layer.

        // Razor hairline preview
        if (activeTool == EditTool::razor && lastMouseX >= kHeaderWidth && lastMouseX < getWidth() - kVScrollW)
        {
            const float drawX = razorLineX (lastMouseX);

            g.setColour (Theme::accent.withAlpha (0.6f));
            g.drawLine (drawX, (float) rulerH(), drawX, (float) (getHeight() - kFooterH), 1.0f);
        }

        // Draw the tooltip after all other drawing is done
        if (currentTooltip.isValid)
        {
            juce::Font font = Theme::uiSize (12.0f);
            g.setFont (font);
            g.setColour (Theme::surface);
            g.fillRoundedRectangle (currentTooltip.bounds.toFloat(), 3.0f);
            g.setColour (Theme::border);
            g.drawRoundedRectangle (currentTooltip.bounds.toFloat(), 3.0f, 1.0f);
            g.setColour (Theme::textMain);
            g.drawText (currentTooltip.text, currentTooltip.bounds, juce::Justification::centred);
        }

        if (headerLayoutSignature() != syncedHeaderLayout)
            headerProxySync.triggerAsyncUpdate();
        if (! clipProxySync.isTimerRunning())
            clipProxySync.startTimer (kClipProxyDelayMs);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        paintMarquee (g);
        headerProxies.paintFocusRing (g);
        clipProxies.paintFocusRing (g);
    }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return headerProxies; }
    const Accessibility::ProxyPool& getAccessibleClips() const noexcept    { return clipProxies; }

    /** Brings the accessible controls up to date with the last paint now (for tests). */
    void syncAccessibleControlsNow() { headerProxySync.cancelPendingUpdate(); syncHeaderProxies(); syncClipProxies(); }

    /** Where the razor's hairline is drawn for a mouse x: on the grid when snap is on. */
    float razorLineX (int mouseX)
    {
        float x = (float) mouseX;

        if ((bool) projectData.getProjectTree().getProperty (IDs::snapEnabled, true))
        {
            const double interval = (double) projectData.getProjectTree().getProperty (IDs::snapInterval, 1.0);
            auto& ts = audioEngine.getEdit().tempoSequence;
            const auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (xToTime (x)));
            const double snapped = std::round (beats.inBeats() / interval) * interval;
            x = timeToX (ts.toTime (tracktion::BeatPosition::fromBeats (snapped)).inSeconds());
        }

        return x;
    }

    /** A double-headed arrow before a zoom slider: sideways for time, upright for height. */
    static void paintZoomGlyph (juce::Graphics& g, juce::Rectangle<int> area, bool vertical)
    {
        auto c = area.toFloat().getCentre();
        const float half = 5.0f, head = 3.0f;
        juce::Path p;
        if (vertical)
        {
            p.startNewSubPath (c.x, c.y - half); p.lineTo (c.x, c.y + half);
            p.startNewSubPath (c.x - head, c.y - half + head); p.lineTo (c.x, c.y - half); p.lineTo (c.x + head, c.y - half + head);
            p.startNewSubPath (c.x - head, c.y + half - head); p.lineTo (c.x, c.y + half); p.lineTo (c.x + head, c.y + half - head);
        }
        else
        {
            p.startNewSubPath (c.x - half, c.y); p.lineTo (c.x + half, c.y);
            p.startNewSubPath (c.x - half + head, c.y - head); p.lineTo (c.x - half, c.y); p.lineTo (c.x - half + head, c.y + head);
            p.startNewSubPath (c.x + half - head, c.y - head); p.lineTo (c.x + half, c.y); p.lineTo (c.x + half - head, c.y + head);
        }
        g.setColour (Theme::textMuted);
        g.strokePath (p, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    static void drawHeaderButton (juce::Graphics& g, juce::Rectangle<int> b,
                                  const juce::String& label, juce::Colour col)
    {
        g.setColour(col.withAlpha(0.18f));
        g.fillRoundedRectangle(b.toFloat(), 4.0f);
        g.setColour(col);
        g.drawRoundedRectangle(b.toFloat(), 4.0f, 1.0f);
        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        g.drawText(label, b, juce::Justification::centred);
    }

    struct RowInfo {
        tracktion::Track* track;
        tracktion::FolderTrack* parent;  // nullptr = top-level
        int y;
        int height;
        int indent;
    };

    juce::Array<RowInfo> getVisibleRows()
    {
        juce::Array<RowInfo> rows;
        int currentRowY = 0;
        auto top = audioEngine.getTopLevelTracks();

        std::function<void(tracktion::Track*, tracktion::FolderTrack*, int)> addTrack =
            [&](tracktion::Track* t, tracktion::FolderTrack* parentFolder, int indent) {
            int th = getTrackHeight (t);
            rows.add ({ t, parentFolder, currentRowY, th, indent });
            currentRowY += th;

            if (auto* f = dynamic_cast<tracktion::FolderTrack*>(t))
                if (! collapsedFolders.contains (f->itemID.toString()))
                    for (auto* child : f->getAllAudioSubTracks (false))
                        addTrack (child, f, indent + 16);
        };

        for (auto* t : top)
            addTrack (t, nullptr, 0);

        return rows;
    }

    /** The area a clip's drawing covers on screen, matching drawTrackRow's
        layout, clipped to the lane area. Empty if the clip's track is not in
        the visible row list (e.g. inside a collapsed folder). */
    juce::Rectangle<int> getClipPaintBounds (tracktion::Clip& clip)
    {
        auto* track = clip.getTrack();
        for (auto& row : getVisibleRows())
        {
            if (row.track != track)
                continue;

            const auto pos = clip.getPosition();
            const auto body = clipBodyArea (laneTop() + row.y - scrollY, getLaneHeight (track),
                                            timeToX (pos.getStart().inSeconds()),
                                            (float) (pos.getLength().inSeconds() * pxPerSec));

            return body.expanded (kClipPaintMargin).getSmallestIntegerContainer()
                       .getIntersection ({ kHeaderWidth, laneTop(),
                                           getWidth() - kHeaderWidth, laneBottom() - laneTop() });
        }

        return {};
    }

    /** A clip's body in a lane whose top is at `y`: its frame lies on the
        separator rows above and below the lane (the last pixel row of the row
        above, and of this lane), the same rows as the header's edges, so the
        clip and the track header line up. */
    static juce::Rectangle<float> clipBodyArea (int y, int laneH, float x, float w)
    {
        return { x, (float) (y - 1), w, (float) (laneH + 1) };
    }

    static bool isClipEditDrag (DragMode m)
    {
        return m == DragMode::move || m == DragMode::trimLeft || m == DragMode::trimRight
            || m == DragMode::fadeLeft || m == DragMode::fadeRight
            || m == DragMode::clipGainPoint || m == DragMode::warpMarker;
    }

    double getEffectiveWaveSpeed (const tracktion::WaveAudioClip& wave) const
    {
        double effectiveSpeed = juce::jmax (0.01, wave.getSpeedRatio());
        if (wave.getAutoTempo())
        {
            const double srcSecs = wave.getSourceLength().inSeconds();
            const double beats   = wave.getLoopInfo().getNumBeats();
            const double editBpm = audioEngine.getEdit().tempoSequence.getTempoAt (wave.getPosition().getStart()).getBpm();
            if (srcSecs > 0.0 && beats > 0.0 && editBpm > 0.0)
                effectiveSpeed = (srcSecs * editBpm) / (beats * 60.0);
        }
        return effectiveSpeed;
    }

    static double clipRelTimeToWarpTime (const tracktion::WaveAudioClip& wave, double effectiveSpeed, double relClipSecs)
    {
        return (wave.getPosition().getOffset().inSeconds() + relClipSecs) * effectiveSpeed;
    }

    static double warpTimeToClipRelTime (const tracktion::WaveAudioClip& wave, double effectiveSpeed, double warpSecs)
    {
        return (warpSecs / juce::jmax (0.01, effectiveSpeed)) - wave.getPosition().getOffset().inSeconds();
    }

    static float warpTimeToScreenX (const tracktion::WaveAudioClip& wave, double effectiveSpeed,
                                    double warpSecs, juce::Rectangle<float> cb)
    {
        const double clipLen = wave.getPosition().getLength().inSeconds();
        if (clipLen <= 1.0e-6)
            return cb.getX();
        return cb.getX() + (float) (warpTimeToClipRelTime (wave, effectiveSpeed, warpSecs) / clipLen) * cb.getWidth();
    }

    static double screenXToWarpTime (const tracktion::WaveAudioClip& wave, double effectiveSpeed,
                                     float x, juce::Rectangle<float> cb)
    {
        const double clipLen = wave.getPosition().getLength().inSeconds();
        if (cb.getWidth() <= 1.0f || clipLen <= 0.0)
            return juce::jmax (0.0, clipRelTimeToWarpTime (wave, effectiveSpeed, 0.0));
        const double relT = juce::jlimit (0.0, clipLen, ((double) (x - cb.getX()) / (double) cb.getWidth()) * clipLen);
        return juce::jmax (0.0, clipRelTimeToWarpTime (wave, effectiveSpeed, relT));
    }

    int hitTestWarpMarker (const tracktion::WaveAudioClip& wave, juce::Rectangle<float> cb, juce::Point<int> p) const
    {
        if (! wave.getWarpTime() || cb.isEmpty() || ! cb.contains (p.toFloat()))
            return -1;

        const double effectiveSpeed = getEffectiveWaveSpeed (wave);
        const auto& markers = wave.getWarpTimeManager().getMarkers();
        const bool inTopHandleBand = (float) p.y <= cb.getY() + 18.0f;
        const float hitRadius = inTopHandleBand ? 6.5f : 4.0f;

        int bestIdx = -1;
        float bestDist = hitRadius + 1.0f;

        for (int i = 0; i < markers.size(); ++i)
        {
            const float mx = warpTimeToScreenX (wave, effectiveSpeed, markers.getUnchecked (i)->warpTime.inSeconds(), cb);
            // Leave the left/right 8 px clip trim zones free for trimming.
            if (mx < cb.getX() + 8.0f || mx > cb.getRight() - 8.0f)
                continue;

            const float dist = std::abs ((float) p.x - mx);
            if (dist <= hitRadius && dist < bestDist)
            {
                bestDist = dist;
                bestIdx  = i;
            }
        }
        return bestIdx;
    }

    static juce::Rectangle<float> clipGainCurveArea (juce::Rectangle<float> cb)
    {
        return cb.reduced (3.0f, 4.0f);
    }

    static float clipGainTimeToX (double relTimeSecs, double clipLenSecs, juce::Rectangle<float> area)
    {
        if (clipLenSecs <= 1.0e-6)
            return area.getX();
        return area.getX() + (float) juce::jlimit (0.0, 1.0, relTimeSecs / clipLenSecs) * area.getWidth();
    }

    static double clipGainXToTime (float x, double clipLenSecs, juce::Rectangle<float> area)
    {
        if (area.getWidth() <= 1.0f || clipLenSecs <= 0.0)
            return 0.0;
        return juce::jlimit (0.0, clipLenSecs, ((double) (x - area.getX()) / (double) area.getWidth()) * clipLenSecs);
    }

    static float clipGainDbToY (float db, juce::Rectangle<float> area)
    {
        return area.getBottom() - ClipGainEnvelope::posFromDb (db) * area.getHeight();
    }

    static float clipGainYToDb (float y, juce::Rectangle<float> area)
    {
        if (area.getHeight() <= 1.0f)
            return 0.0f;
        const float pos = juce::jlimit (0.0f, 1.0f, (area.getBottom() - y) / area.getHeight());
        return ClipGainEnvelope::dbFromPos (pos);
    }

    juce::Rectangle<float> getWaveClipBodyBounds (const tracktion::WaveAudioClip& wave)
    {
        auto* track = wave.getTrack();
        for (auto& row : getVisibleRows())
        {
            if (row.track != track)
                continue;

            const auto pos = wave.getPosition();
            auto cb = clipBodyArea (laneTop() + row.y - scrollY, getLaneHeight (track),
                                    timeToX ((float) pos.getStart().inSeconds()),
                                    (float) (pos.getLength().inSeconds() * pxPerSec));
            return cb.withLeft (std::floor (cb.getX() + 0.5f)).withRight (std::floor (cb.getRight() + 0.5f));
        }
        return {};
    }

    int hitTestClipGainPoint (const tracktion::WaveAudioClip& wave, juce::Rectangle<float> envArea, juce::Point<int> p) const
    {
        if (envArea.isEmpty())
            return -1;
        const auto pts = ClipGainEnvelope::getPoints (wave);
        const double clipLen = wave.getPosition().getLength().inSeconds();
        constexpr float radius = 7.0f;
        for (int i = 0; i < (int) pts.size(); ++i)
        {
            const float px = clipGainTimeToX (pts[(size_t) i].timeSecs, clipLen, envArea);
            const float py = clipGainDbToY (pts[(size_t) i].db, envArea);
            if (juce::Point<float> (px, py).getDistanceFrom (p.toFloat()) <= radius)
                return i;
        }
        return -1;
    }

    /** A track's saved lane height: what its bottom edge was dragged to, saved
        with the project on the track's state (IDs::laneHeight), kTrackH by default. */
    static int getStoredLaneHeight (const tracktion::Track* t)
    {
        return juce::jlimit (kMinTrackH, kMaxTrackH, (int) t->state.getProperty (IDs::laneHeight, kTrackH));
    }

    /** A track's lane height on screen: its saved height at the vertical zoom. */
    int getLaneHeight (const tracktion::Track* t) const
    {
        const int stored = getStoredLaneHeight (t);
        if (verticalZoom == 1.0)
            return stored;
        return juce::jlimit (kMinZoomedTrackH, kMaxZoomedTrackH, juce::roundToInt (stored * verticalZoom));
    }

    //== Zoom ==================================================================
    double getPixelsPerSecond() const noexcept { return pxPerSec; }
    double getVerticalZoom() const noexcept    { return verticalZoom; }

    /** Sets the vertical zoom (1.0 = saved heights). The track at the top of
        the view stays there. */
    void setVerticalZoom (double zoom)
    {
        zoom = juce::jlimit (kMinVerticalZoom, kMaxVerticalZoom, zoom);
        verticalZoomSlider.setValue (zoom, juce::dontSendNotification);
        if (zoom == verticalZoom)
            return;

        // Find the row at the top of the view and how far into it the view starts.
        tracktion::Track* topTrack = nullptr;
        double intoRow = 0.0;
        for (auto& row : getVisibleRows())
            if (scrollY < row.y + row.height)
            {
                topTrack = row.track;
                intoRow = (double) (scrollY - row.y) / juce::jmax (1, row.height);
                break;
            }

        verticalZoom = zoom;

        int newScrollY = 0;
        for (auto& row : getVisibleRows())
            if (row.track == topTrack)
            {
                newScrollY = row.y + juce::roundToInt (intoRow * row.height);
                break;
            }

        scrollY = clampScrollY (newScrollY);
        trackNameEditor.setVisible (false);
        repaint();
        updateScrollBar();
    }

    /** Zooms vertically by `factor` (e.g. 1.25 in, 0.8 out). */
    void zoomVerticallyBy (double factor)   { setVerticalZoom (verticalZoom * factor); }

    /** Zooms horizontally by `factor`, around the playhead when it is in view,
        otherwise around the middle of the view. */
    void zoomHorizontallyBy (double factor)
    {
        float x = (float) (kHeaderWidth + (getWidth() - kHeaderWidth - kVScrollW) / 2);
        const float playheadX = timeToX (audioEngine.getTransportPosition());
        if (playheadX >= (float) kHeaderWidth && playheadX < (float) (getWidth() - kVScrollW))
            x = playheadX;
        zoomAround (x, factor);
    }

    /** The largest vertical zoom at which every visible track fits the view. */
    void fitAllTracks()
    {
        const int visibleH = juce::jmax (1, laneBottom() - laneTop());
        const double saved = verticalZoom;
        double lo = kMinVerticalZoom, hi = kMaxVerticalZoom;

        // Heights are rounded and clamped per track, so search rather than divide.
        for (int i = 0; i < 24; ++i)
        {
            verticalZoom = (lo + hi) * 0.5;
            if (contentHeight() <= visibleH) lo = verticalZoom;
            else                             hi = verticalZoom;
        }
        verticalZoom = saved;

        setVerticalZoom (lo);
        scrollTo (scrollPx, 0);
        updateScrollBar();
    }

    /** Shows `start` to `end` (seconds) across the lane area. */
    void zoomToTimeRange (double start, double end)
    {
        const double length = end - start;
        const int viewW = getWidth() - kHeaderWidth - kVScrollW;
        if (length <= 0.0 || viewW <= 0)
            return;

        // A little room either side, so the edges are not under the scrollbars.
        const double margin = length * 0.02;
        pxPerSec = juce::jlimit (kMinPxPerSec, kMaxPxPerSec, viewW / (length + 2.0 * margin));
        zoomSlider.setValue (pxPerSec, juce::dontSendNotification);
        scrollPx = pixelsForStartTime (start - margin);
        repaint();
        requestTimelineRefresh (true);
    }

    /** Fits the whole project (its last clip, or the first minute when empty) across the view. */
    void fitProject()
    {
        const double length = audioEngine.getEdit().getLength().inSeconds();
        zoomToTimeRange (0.0, length > 1.0 ? length : 60.0);
    }

    /** Fits the loop range across the view; false when there is none. */
    bool zoomToLoopRange()
    {
        const auto range = audioEngine.getEdit().getTransport().getLoopRange();
        if (range.getLength().inSeconds() <= 0.0)
            return false;
        zoomToTimeRange (range.getStart().inSeconds(), range.getEnd().inSeconds());
        return true;
    }

    /** The whole row: the lane plus its automation lanes when shown. */
    int getTrackHeight (tracktion::Track* t) const
    {
        int h = getLaneHeight (t);
        for (auto& lane : AutomationLanes::getVisible (*t))
            h += getAutoLaneHeight (lane.height);
        return h;
    }

    /** An automation lane's height on screen: its saved height at the vertical zoom. */
    int getAutoLaneHeight (int stored) const
    {
        if (verticalZoom == 1.0)
            return stored;
        return juce::jlimit (kMinZoomedTrackH, kMaxZoomedTrackH, juce::roundToInt (stored * verticalZoom));
    }

    /** Where a track's shown automation lanes are, for a row whose top is at `rowY`. */
    struct AutoLaneLayout
    {
        int index;
        juce::String param;
        int top, height;
    };

    std::vector<AutoLaneLayout> getAutoLaneLayouts (tracktion::Track* t, int rowY) const
    {
        std::vector<AutoLaneLayout> layouts;
        int y = rowY + getLaneHeight (t);
        int index = 0;
        for (auto& lane : AutomationLanes::getVisible (*t))
        {
            const int h = getAutoLaneHeight (lane.height);
            layouts.push_back ({ index++, lane.param, y, h });
            y += h;
        }
        return layouts;
    }

    /** The track and automation lane whose bottom edge is under `pos` in the
        header column, or nullptr. Dragging that edge resizes the lane. */
    tracktion::Track* getAutoLaneEdgeAt (juce::Point<int> pos, int& laneIndex)
    {
        if (pos.x < 0 || pos.x >= kHeaderWidth || pos.y < laneTop() || pos.y >= laneBottom())
            return nullptr;

        const int targetY = pos.y - rulerH() + scrollY;
        for (auto& row : getVisibleRows())
        {
            if (row.y > targetY + kResizeGrabH)
                break;
            for (auto& lane : getAutoLaneLayouts (row.track, row.y))
                if (std::abs (targetY - (lane.top + lane.height)) <= kResizeGrabH)
                {
                    laneIndex = lane.index;
                    return row.track;
                }
        }
        return nullptr;
    }

    /** Lanes were shown, hidden, added, removed or resized: lay out again and
        mark the project changed (lanes are saved with it). */
    void automationLanesChanged()
    {
        audioEngine.getEdit().markAsChanged();
        updateScrollBar();
        repaint();
    }

    /** The parameter a track's first lane shows: its volume, or the first
        parameter it has (an organisational folder has no volume). */
    juce::String defaultAutomationParamFor (tracktion::Track& track)
    {
        if (audioEngine.findAutomationParam (&track, AudioEngineManager::kVolumeParamKey) != nullptr)
            return AudioEngineManager::kVolumeParamKey;
        for (auto& g : audioEngine.getAutomationParamGroups (&track))
            for (auto* p : g.params)
                return audioEngine.getAutomationParamKey (&track, p);
        return AudioEngineManager::kVolumeParamKey;
    }

    /** What a new lane added with + shows: the first of volume, pan, automated
        parameters, then any parameter, that has no lane yet. */
    juce::String nextAutomationParamFor (tracktion::Track& track)
    {
        juce::StringArray candidates { AudioEngineManager::kVolumeParamKey, AudioEngineManager::kPanParamKey };
        candidates.addArray (audioEngine.getAutomatedParamKeys (&track));
        for (auto& g : audioEngine.getAutomationParamGroups (&track))
            for (auto* p : g.params)
                candidates.add (audioEngine.getAutomationParamKey (&track, p));

        for (auto& key : candidates)
            if (audioEngine.findAutomationParam (&track, key) != nullptr && ! AutomationLanes::contains (track, key))
                return key;
        return defaultAutomationParamFor (track);
    }

    /** The track whose lane's bottom edge is under `pos` in the header
        column, or nullptr. Dragging that edge resizes the track. */
    tracktion::Track* getLaneEdgeTrackAt (juce::Point<int> pos)
    {
        if (pos.x < 0 || pos.x >= kHeaderWidth || pos.y < laneTop() || pos.y >= laneBottom())
            return nullptr;

        const int targetY = pos.y - rulerH() + scrollY;
        for (auto& row : getVisibleRows())
        {
            const int edge = row.y + getLaneHeight (row.track);
            if (std::abs (targetY - edge) <= kResizeGrabH)
                return row.track;
            if (row.y > targetY + kResizeGrabH)
                break;
        }
        return nullptr;
    }

    /** Sets lane heights and lays the Timeline out again. The Edit is marked
        changed (heights are saved with the project) but not through the undo
        manager: resizing a track is not an edit to undo. */
    bool setLaneHeights (const juce::Array<tracktion::Track*>& tracks, int height)
    {
        height = juce::jlimit (kMinTrackH, kMaxTrackH, height);
        bool changed = false;
        for (auto* t : tracks)
        {
            if (getStoredLaneHeight (t) == height)
                continue;
            if (height == kTrackH)
                t->state.removeProperty (IDs::laneHeight, nullptr);
            else
                t->state.setProperty (IDs::laneHeight, height, nullptr);
            changed = true;
        }

        if (changed)
        {
            updateScrollBar();
            repaint();
        }
        return changed;
    }

    /** setLaneHeights for a finished gesture: marks the project changed. */
    void commitLaneHeights (const juce::Array<tracktion::Track*>& tracks, int height)
    {
        if (setLaneHeights (tracks, height))
            audioEngine.getEdit().markAsChanged();
    }

    /** The tracks a resize of `t` applies to: all selected tracks when `t` is
        one of them, otherwise just `t`. */
    juce::Array<tracktion::Track*> getResizeGroup (tracktion::Track* t)
    {
        auto selected = getSelectedTracks();
        if (selected.contains (t))
            return selected;
        return { t };
    }

    /** Where a track header's parts go, for a lane `laneH` tall whose top is
        at `y`. At kMinTrackH and up: the name, M / S / R / A below it, and the
        FX badge from kTrackH. Shorter (zoomed out): one line, with the buttons
        at the right. */
    struct HeaderLayout
    {
        bool compact = false;
        juce::Rectangle<int> name, chevron, submixBadge, m, s, r, a, fx, mode;

        juce::Rectangle<int>& areaOf (const juce::String& id)
        {
            return id == "mute" ? m : id == "solo" ? s : id == "arm" ? r : id == "automation" ? a : id == "mode" ? mode : fx;
        }
    };

    static HeaderLayout getHeaderLayout (int y, int laneH, int indent)
    {
        HeaderLayout l;
        const auto& shown = Aerion::Arrangement::get (Aerion::Arrangement::Place::tracks);
        const int textX = 14 + indent;
        l.compact = laneH < kMinTrackH;

        if (! l.compact)
        {
            l.name        = { textX, y + 8, kHeaderWidth - textX - 8, 20 };
            l.chevron     = { textX - 10, y + 10, 10, 10 };
            l.submixBadge = { kHeaderWidth - 22, y + 6, 14, 14 };
            int x = textX;
            for (auto& id : shown)
            {
                if (id == "fx") continue;
                const int w = id == "mode" ? 46 : 24;   // automation mode
                l.areaOf (id) = { x, y + 32, w, 22 };
                x += w + 4;
            }
            if (laneH >= kTrackH && shown.contains ("fx"))
                l.fx = { textX, y + (x > textX ? 56 : 32), 76, 20 };
            return l;
        }

        const int bh = juce::jmin (20, laneH - 6);
        const int by = y + (laneH - bh) / 2;
        const int bw = 20, step = 22;
        const int numButtons = shown.size() - (shown.contains ("fx") ? 1 : 0) - (shown.contains ("mode") ? 1 : 0);
        const int firstX = kHeaderWidth - 8 - numButtons * step + (step - bw);
        int x = firstX;
        for (auto& id : shown)
            if (id != "fx" && id != "mode")
            {
                l.areaOf (id) = { x, by, bw, bh };
                x += step;
            }
        l.submixBadge = { firstX - 20, y + (laneH - 14) / 2, 14, 14 };
        l.chevron     = { textX - 10, y + (laneH - 10) / 2, 10, 10 };
        l.name        = { textX, by, l.submixBadge.getX() - 4 - textX, bh };
        return l;
    }

    /** Everything inside a folder in one picture on the folder's own lane: the
        waveforms of its audio clips added up, and the notes of its MIDI clips.
        Muted clips and tracks are left out. Kept in tiles like a clip's waveform,
        counted from the start of the song. */
    void drawFolderOverview (juce::Graphics& g, tracktion::FolderTrack& folder, juce::Colour colour, juce::Rectangle<int> area)
    {
        AERION_PROFILE_SCOPE ("Timeline.folderOverview");

        struct Part
        {
            double start, end, offset = 0.0, speed = 1.0, length = 0.0, fadeIn = 0.0, fadeOut = 0.0;
            float gain = 1.0f;
            tracktion::WaveAudioClip* wave = nullptr;
            tracktion::SmartThumbnail* thumb = nullptr;
            tracktion::WarpTimeManager* warp = nullptr;
            tracktion::MidiClip* midi = nullptr;
        };
        std::vector<Part> parts;
        int lowest = 127, highest = 0;
        juce::uint64 hash = 1469598103934665603ull;   // of all that the picture shows
        const auto add = [&hash] (auto value)
        {
            juce::uint64 bits = 0;
            static_assert (sizeof (value) <= sizeof (bits));
            std::memcpy (&bits, &value, sizeof (value));
            hash = (hash ^ bits) * 1099511628211ull;
            hash ^= hash >> 29;
        };

        const auto& tempo = audioEngine.getEdit().tempoSequence;
        for (auto* t : folder.getAllAudioSubTracks (true))
        {
            auto* audio = dynamic_cast<tracktion::AudioTrack*> (t);
            if (audio == nullptr || audio->isMuted (false))
                continue;
            juce::File recording;   // still being written
            if (audioEngine.isRecording() && audioEngine.isTrackArmed (audio))
                for (auto* input : audioEngine.getEdit().getEditInputDevices().getDevicesForTargetTrack (*audio))
                    if (input->isRecordingActive (audio->itemID))
                        recording = input->getRecordingFile (audio->itemID);

            for (auto* clip : audio->getClips())
            {
                if (clip->isMuted())
                    continue;
                const auto pos = clip->getPosition();
                Part p { pos.getStart().inSeconds(), pos.getEnd().inSeconds() };
                add (p.start); add (p.end);
                if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (clip))
                {
                    if (recording != juce::File() && wave->getOriginalFile() == recording)
                        continue;
                    p.wave    = wave;
                    p.thumb   = &audioEngine.getThumbnailForClip (*wave, *this);
                    p.offset  = pos.getOffset().inSeconds();
                    p.speed   = getEffectiveWaveSpeed (*wave);
                    p.gain    = juce::Decibels::decibelsToGain (wave->getGainDB());
                    p.fadeIn  = wave->getFadeIn().inSeconds();
                    p.fadeOut = wave->getFadeOut().inSeconds();
                    if (wave->getIsReversed())
                        p.length = tracktion::AudioFile (audioEngine.getEngine(), wave->getOriginalFile()).getLength();
                    else if (wave->getWarpTime())
                        p.warp = &wave->getWarpTimeManager();
                    add (p.offset); add (p.speed); add (p.gain); add (p.fadeIn); add (p.fadeOut); add (p.length);
                    add (p.warp != nullptr ? (juce::int64) p.warp->getHash() : (juce::int64) 0);
                    add (wave->state[tracktion::IDs::source].toString().hashCode64());
                    add (p.thumb->getNumSamplesFinished());
                }
                else if (auto* midi = dynamic_cast<tracktion::MidiClip*> (clip))
                {
                    p.midi = midi;
                    add (tempo.toBeats (pos.getEnd()).inBeats());
                    for (auto* note : midi->getSequence().getNotes())
                    {
                        lowest  = juce::jmin (lowest, note->getNoteNumber());
                        highest = juce::jmax (highest, note->getNoteNumber());
                        add (note->getStartBeat().inBeats()); add (note->getLengthBeats().inBeats()); add (note->getNoteNumber());
                    }
                }
                else
                    continue;
                parts.push_back (p);
            }
        }
        if (parts.empty() || area.isEmpty())
            return;

        auto& entry = waveformCache[folder.itemID.getRawID()];
        entry.lastPaint = paintCount;
        const bool software = isSoftwareContext (g);
        const float scale = physicalScaleOf (g);
        if (entry.source != (juce::int64) hash || entry.colour != colour || entry.height != area.getHeight() || entry.software != software
            || ! juce::approximatelyEqual (entry.scale, scale) || ! juce::approximatelyEqual (entry.pxPerSec, pxPerSec))
        {
            entry.tiles.clear();
            entry.source   = (juce::int64) hash;
            entry.colour   = colour;
            entry.height   = area.getHeight();
            entry.software = software;
            entry.scale    = scale;
            entry.pxPerSec = pxPerSec;
        }

        const int zero = (int) std::floor (timeToX (0.0) + 0.5f);
        const int firstTile = juce::jmax (0, (area.getX() - zero) / kWaveTileW), lastTile = (area.getRight() - 1 - zero) / kWaveTileW;
        juce::Graphics::ScopedSaveState state (g);
        g.reduceClipRegion (area);

        for (int tile = firstTile; tile <= lastTile; ++tile)
        {
            const int left = tile * kWaveTileW;
            if (! g.clipRegionIntersects ({ zero + left, area.getY(), kWaveTileW, area.getHeight() }))
                continue;
            const int physX0 = juce::roundToInt ((float) left * scale);
            auto& image = entry.tiles[tile];
            if (image.isNull())
            {
                const int w = juce::jmax (1, juce::roundToInt ((float) (left + kWaveTileW) * scale) - physX0);
                const int h = juce::jmax (1, juce::roundToInt ((float) area.getHeight() * scale));
                image = makeImageFor (software, juce::Image::ARGB, w, h, true);
                juce::Graphics ig (image);
                const double perPixel = 1.0 / (scale * pxPerSec), from = physX0 * perPixel;
                const auto toPixel = [&] (double seconds) { return (int) std::floor (juce::jlimit (-1.0, w + 1.0, (seconds - from) / perPixel) + 0.5); };

                juce::RectangleList<int> covered;
                juce::RectangleList<float> notes;
                std::vector<float> power ((size_t) w, 0.0f);
                for (const auto& p : parts)
                {
                    const int a = juce::jmax (0, toPixel (p.start)), b = juce::jmin (w, toPixel (p.end));
                    if (b <= a)
                        continue;
                    covered.add (a, 0, b - a, h);
                    if (p.midi != nullptr)
                    {
                        const auto first = tempo.toBeats (tracktion::TimePosition::fromSeconds (p.start));
                        const double range = juce::jmax (12, highest - lowest + 1);
                        const float noteH = juce::jlimit (1.0f, 5.0f * scale, (float) (h / range));
                        for (auto* note : p.midi->getSequence().getNotes())
                        {
                            const auto at = [&] (double beat) { return (float) toPixel (juce::jlimit (p.start, p.end, tempo.toTime (first + tracktion::BeatDuration::fromBeats (beat)).inSeconds())); };
                            const float x0 = at (note->getStartBeat().inBeats()), x1 = at (note->getEndBeat().inBeats());
                            if (x1 > x0 && x1 >= 0.0f && x0 <= (float) w)
                                notes.addWithoutMerging ({ x0, (float) (h - (note->getNoteNumber() - lowest + 1) / range * h), x1 - x0, noteH });
                        }
                        continue;
                    }
                    const int channels = p.thumb->getNumChannels();
                    for (int x = a; x < b; ++x)
                    {
                        const double in = from + x * perPixel - p.start;
                        double s0 = (p.offset + in) * p.speed, s1 = s0 + perPixel * p.speed;
                        if (p.length > 0.0)
                            std::tie (s0, s1) = std::pair (p.length - s1, p.length - s0);
                        else if (p.warp != nullptr)
                        {
                            s0 = p.warp->warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (s0)).inSeconds();
                            s1 = p.warp->warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (s1)).inSeconds();
                        }
                        float peak = 0.0f;
                        for (int c = 0; c < channels; ++c)
                        {
                            float low = 0.0f, high = 0.0f;
                            p.thumb->getApproximateMinMax (s0, s1, c, low, high);
                            peak = juce::jmax (peak, std::abs (low), std::abs (high));
                        }
                        peak *= p.gain;
                        if (p.fadeIn > 0.0 && in < p.fadeIn)                     peak *= (float) juce::jmax (0.0, in / p.fadeIn);
                        if (p.fadeOut > 0.0 && p.end - p.start - in < p.fadeOut) peak *= (float) juce::jmax (0.0, (p.end - p.start - in) / p.fadeOut);
                        power[(size_t) x] += peak * peak;   // sounds that have nothing to do with each other add up so
                    }
                }

                ig.setColour (waveBackground (colour).withAlpha (0.75f));
                ig.fillRectList (covered);
                juce::RectangleList<float> bars;
                for (int x = 0; x < w; ++x)
                    if (power[(size_t) x] > 0.0f)
                    {
                        const float half = juce::jmax (0.5f, juce::jmin (1.0f, std::sqrt (power[(size_t) x])) * (float) h * 0.5f);
                        bars.addWithoutMerging ({ (float) x, (float) h * 0.5f - half, 1.0f, half * 2.0f });
                    }
                ig.setColour (colour.interpolatedWith (juce::Colours::white, 0.45f));
                ig.fillRectList (bars);
                ig.setColour (juce::Colours::white.withAlpha (0.6f));
                ig.fillRectList (notes);
            }
            drawPhysicalImage (g, image, scale, { zero, area.getY() }, { physX0, 0 });
        }

        for (auto it = entry.tiles.begin(); it != entry.tiles.end();)
            it = (it->first < firstTile - 8 || it->first > lastTile + 8) ? entry.tiles.erase (it) : std::next (it);
    }

    int drawTrackRow(juce::Graphics& g, tracktion::Track* track, int topIndex, int indent, int y)
    {
        auto* folder = dynamic_cast<tracktion::FolderTrack*>(track);
        auto* audio  = dynamic_cast<tracktion::AudioTrack*>(track);
        // A clip on its way to another track has that one's height and colour already.
        int   rowH   = getTrackHeight (previewTarget != nullptr ? previewTarget : track);
        const int laneH = getLaneHeight (previewTarget != nullptr ? previewTarget : track);
        const auto layout = getHeaderLayout (y, laneH, indent);

        AERION_PROFILE_COUNT ("Timeline.rowsVisited", 1);

        // mouseDown hit-tests the M/S/R/A buttons through this cache, so it has
        // to be populated even for rows we are about to skip drawing - otherwise
        // culling would silently stop those buttons responding.
        {
            auto& cached = trackButtonCache[track->itemID.toString()];
            cached = { track, layout.m, layout.s, layout.r, layout.a, layout.mode, {} };
            cached.anchor = layout.m.isEmpty() ? layout.name : layout.m;
            for (auto& lane : getAutoLaneLayouts (track, y))
            {
                const auto header = getAutoLaneHeader (lane.top, lane.height);
                cached.lanes.push_back ({ lane.param, header.param, header.add, header.remove });
            }
        }

        // Rows outside the invalidated region still cost a full walk of their
        // clips, waveform cache lookups and engine queries even though every
        // drawing call is thrown away by the clip. Skip that work, but keep
        // advancing y and still descend into folder children, which may be
        // visible even when their parent row is not.
        // From y - 1: clip frames reach up onto the row above's separator (clipBodyArea).
        if (! g.clipRegionIntersects (juce::Rectangle<int> (0, y - 1, getWidth(), rowH + 1)))
        {
            y += rowH;

            if (folder != nullptr && ! collapsedFolders.contains (folder->itemID.toString()))
                for (auto* child : folder->getAllAudioSubTracks (false))
                    y = drawTrackRow (g, child, topIndex, indent + 16, y);

            return y;
        }

        AERION_PROFILE_COUNT ("Timeline.rowsDrawn", 1);

        // The row test above is vertical only. Partial repaints (playhead strip,
        // dragged clip) are narrow but span many rows, so also skip the header
        // and any clip that lies entirely left or right of the invalidated area.
        // Direct2D does not discard off-clip drawing cheaply, so this matters
        // more there than with the software renderer. clipRegionIntersects tests
        // each invalidated rectangle, not their combined bounding box.

        const juce::Colour tColor = audioEngine.getTrackColour (previewTarget != nullptr ? previewTarget : track);
        bool isSel = selectedIds.contains(track->itemID.toString());
        const bool isAuto = AutomationLanes::isShown (*track);

        // Lane bg: every other row a little lighter, and a breath of the track's
        // colour across the whole row. Mixed here and filled as one solid colour,
        // with the grid drawn on it again: see-through fills this wide were the
        // largest part of a full repaint.
        AERION_PROFILE_SECTION (laneZone, "Timeline.laneFill");
        const float stripe = topIndex % 2 == 1 ? 0.2f : 0.0f, tint = folder != nullptr ? 0.12f : 0.06f;
        g.setColour (Theme::backgroundMid().interpolatedWith (Theme::bgPanel, stripe).interpolatedWith (tColor, tint).withAlpha (1.0f));
        g.fillRect (kHeaderWidth, y, getWidth() - kHeaderWidth, rowH);
        drawGridLines (g, y, rowH, (1.0f - stripe) * (1.0f - tint));
        // Separators fill the row's last pixel row, one crisp line that clip
        // frames and the header's edge share.
        g.setColour(Theme::border.withAlpha(0.3f));
        g.fillRect (kHeaderWidth, y + rowH - 1, getWidth() - kHeaderWidth, 1);
        AERION_PROFILE_SECTION_END (laneZone);

        // Header
        juce::Rectangle<int> hb(0, y, kHeaderWidth, rowH);
        if (g.clipRegionIntersects (hb))
        {
            AERION_PROFILE_SCOPE ("Timeline.rowHeader");
            g.setColour(isSel ? Theme::surface : Theme::bgPanel);
            g.fillRect(hb);
            g.setColour (tColor.withAlpha (isSel ? 0.26f : folder != nullptr ? 0.16f : 0.10f));
            g.fillRect (hb);
            g.setColour(Theme::border);
            g.fillRect (0, y + rowH - 1, kHeaderWidth, 1);
            g.fillRect (kHeaderWidth - 1, y, 1, rowH);

            g.setColour(tColor);
            const bool submixFolder = folder != nullptr && audioEngine.isFolderSubmix (folder);
            const float barW = isSel ? 7.0f : 5.0f;
            g.fillRect((float)indent, (float)y, barW, (float)rowH);

            g.setColour(Theme::textMain);
            g.setFont (Theme::uiSize (layout.compact ? 11.5f : 13.0f).withStyle (juce::Font::bold));

            if (folder != nullptr)
            {
                // Draw expand/collapse chevron
                auto chevronR = layout.chevron;
                g.setColour (Theme::textMuted);
                juce::Path p;
                if (collapsedFolders.contains (folder->itemID.toString())) {
                    p.startNewSubPath (chevronR.getX() + 2, chevronR.getY());
                    p.lineTo (chevronR.getRight(), chevronR.getCentreY());
                    p.lineTo (chevronR.getX() + 2, chevronR.getBottom());
                } else {
                    p.startNewSubPath (chevronR.getX(), chevronR.getY() + 2);
                    p.lineTo (chevronR.getCentreX(), chevronR.getBottom());
                    p.lineTo (chevronR.getRight(), chevronR.getY() + 2);
                }
                g.strokePath (p, juce::PathStrokeType (1.5f));
                g.setColour (Theme::textMain);
            }

            juce::String label = track->getName();
            if (folder != nullptr && ! submixFolder)
                label += "  [GROUP]";
            g.drawText (label, layout.name, juce::Justification::centredLeft, true);

            if (submixFolder)
            {
                auto br = layout.submixBadge;
                g.setColour (tColor.withAlpha (0.45f));
                g.fillRoundedRectangle (br.toFloat(), 2.0f);
                g.setColour (Theme::textMain);
                g.setFont (Theme::uiSize (9.0f).boldened());
                g.drawText ("S", br, juce::Justification::centred);
            }

            // M / S / R / A buttons (top row), FX button below. Bounds were cached
            // for hit-testing above, before the row-culling early-out.
            const auto& btns = trackButtonCache[track->itemID.toString()];
            const auto mB = btns.m;
            const auto sB = btns.s;
            const auto rB = btns.r;
            const auto aB = btns.a;

            bool isMute = track->isMuted(false);
            bool isSolo = track->isSolo(false);
            bool isArm  = audioEngine.isTrackArmed(track);

            if (! mB.isEmpty()) paintLetterButton (g, mB, "M", isMute, Theme::meterYellow);
            if (! sB.isEmpty()) paintLetterButton (g, sB, "S", isSolo, Theme::accent);
            if (! rB.isEmpty()) paintLetterButton (g, rB, "R", isArm,  Theme::recordRed);
            if (! aB.isEmpty()) paintLetterButton (g, aB, "A", isAuto, Theme::active);

            if (! layout.mode.isEmpty())
                drawAutomationModeButton (g, layout.mode, audioEngine.getTrackAutomationMode (track));

            // Below kTrackH the FX badge does not fit; the inserts stay in
            // the Inspector and the Mixer.
            if (! layout.fx.isEmpty())
                drawFxBadge (g, layout.fx, track->pluginList.size());

            if (audio != nullptr && ! layout.compact)
            {
                const bool frozen = audioEngine.isTrackFrozen (audio);
                const bool freezing = audioEngine.isTrackFreezing (audio);
                if (frozen || freezing)
                {
                    auto badge = juce::Rectangle<int> (kHeaderWidth - 88, y + laneH - 24, 76, 18);
                    const auto badgeColour = freezing ? Theme::meterYellow : Theme::accent;
                    g.setColour (badgeColour.withAlpha (0.20f));
                    g.fillRoundedRectangle (badge.toFloat(), 4.0f);
                    g.setColour (badgeColour.withAlpha (0.95f));
                    g.drawRoundedRectangle (badge.toFloat(), 4.0f, 1.0f);
                    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                    g.drawText (freezing ? "FREEZING..." : "FROZEN", badge, juce::Justification::centred);
                }
            }
        }

        // Automation lanes (one parameter each, editable).
        for (auto& lane : getAutoLaneLayouts (track, y))
            if (previewTarget == nullptr && g.clipRegionIntersects ({ 0, lane.top, getWidth(), lane.height }))
                drawAutomationLane (g, track, lane);

        if (folder != nullptr && previewTarget == nullptr && g.clipRegionIntersects ({ kHeaderWidth, y, getWidth() - kHeaderWidth, laneH }))
            drawFolderOverview (g, *folder, tColor, { kHeaderWidth, y + 2, getWidth() - kHeaderWidth - kVScrollW, laneH - 5 });

        // Clips (audio tracks only)
        if (audio != nullptr)
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (kHeaderWidth, y - 1, getWidth() - kHeaderWidth, rowH + 1);   // clipBodyArea reaches y - 1

            if (activeTool == EditTool::comp)
            {
                // Draw in sub-lanes
                juce::Array<double> laneEndTimes;
                auto clips = audio->getClips();
                for (auto* clip : clips)
                {
                    double startT = clip->getPosition().getStart().inSeconds();
                    double endT   = clip->getPosition().getEnd().inSeconds();
                    if (previewTarget != nullptr ? ! isMoving (clip) : isOverOtherTrack (clip))
                        continue;

                    int laneIdx = 0;
                    while (laneIdx < laneEndTimes.size() && laneEndTimes[laneIdx] > startT)
                        laneIdx++;
                    
                    if (laneIdx == laneEndTimes.size())
                        laneEndTimes.add (endT);
                    else
                        laneEndTimes.set (laneIdx, endT);

                    float subLaneH = (float) (laneH - 10) / (float) juce::jmax (1, laneEndTimes.size());
                    float clipY = (float) y + 5.0f + (float) laneIdx * subLaneH;
                    
                    juce::Rectangle<float> cb (timeToX (startT), clipY, (float) (endT - startT) * pxPerSec, laneH - 2.0f);
                    if (cb.getRight() < kHeaderWidth || cb.getX() > getWidth()) continue;
                    if (! g.clipRegionIntersects (cb.expanded (kClipPaintMargin).getSmallestIntegerContainer())) continue;

                    g.setColour (tColor.withAlpha (clip->isMuted() ? 0.15f : 0.6f));
                    g.fillRoundedRectangle (cb, 2.0f);
                    g.setColour (Theme::border.withAlpha (clip->isMuted() ? 0.3f : 1.0f));
                    g.drawRoundedRectangle (cb, 2.0f, 1.0f);
                    
                    g.setColour (Theme::textMain.withAlpha (clip->isMuted() ? 0.4f : 0.9f));
                    g.setFont (Theme::uiSize (9.0f));
                    g.drawText (clip->getName(), cb.reduced (4, 1).toNearestInt(), juce::Justification::centredLeft);
                }
            }
            else
            {
                AERION_PROFILE_COUNT ("Timeline.clipsVisited", audio->getClips().size());

                for (auto* clip : audio->getClips())
                {
                    if (previewTarget != nullptr ? ! isMoving (clip) : isOverOtherTrack (clip))
                        continue;

                    auto start = (float)clip->getPosition().getStart().inSeconds();
                    auto len   = (float)clip->getPosition().getLength().inSeconds();

                    // Real-time recording expansion: if the engine is recording and this track is armed,
                    // check if this clip's file matches an active recording destination.
                    tracktion::RecordingThumbnailManager::Thumbnail::Ptr recThumb;
                    if (audioEngine.isRecording() && audioEngine.isTrackArmed (audio))
                    {
                        if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (clip))
                        {
                            for (auto idi : audioEngine.getEdit().getEditInputDevices().getDevicesForTargetTrack (*audio))
                            {
                                if (idi->isRecordingActive (audio->itemID))
                                {
                                    auto rf = idi->getRecordingFile (audio->itemID);
                                    if (rf == wave->getAudioFile().getFile())
                                    {
                                        recThumb = audioEngine.getEngine().getRecordingThumbnailManager().getThumbnailFor (rf);
                                        double cur = audioEngine.getTransportPosition();
                                        if (cur > start)
                                            len = juce::jmax ((float)len, (float)(cur - start));
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    auto cb = clipBodyArea (y, laneH, timeToX (start), len * pxPerSec);

                    // Whole-pixel clip edges, so the frame and waveform are copied
                    // from cached images rather than resampled at fractional offsets.
                    // floor (x + 0.5), not std::round: a scroll by whole pixels must
                    // move every edge by exactly that much (see scrollCachedPixels).
                    cb = cb.withLeft (std::floor (cb.getX() + 0.5f)).withRight (std::floor (cb.getRight() + 0.5f));

                    if (cb.getRight() < kHeaderWidth || cb.getX() > getWidth()) continue;
                    if (! g.clipRegionIntersects (cb.expanded (kClipPaintMargin).getSmallestIntegerContainer())) continue;

                    // Clip styling: subtle shadow, rich gradient, crisp highlight.
                    AERION_PROFILE_SECTION (frameZone, "Timeline.clipFrame");
                    // A waveform covers everything but the frame's edge.
                    const auto covered = dynamic_cast<tracktion::WaveAudioClip*> (clip) != nullptr ? cb.reduced (2).toNearestInt()
                                                                                                    : juce::Rectangle<int>();
                    clipFrames.draw (g, cb, tColor, isClipSelected (clip), clip->isMuted(), covered);
                    AERION_PROFILE_SECTION_END (frameZone);

                    if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*>(clip))
                    {
                        double offset  = wave->getPosition().getOffset().inSeconds();
                        double clipLen = (double) len;

                        // Crop to visible viewport  -  avoids rendering enormous rects
                        // for long clips at high zoom (e.g. a 30s clip at 2000px/s = 60000px wide)
                        auto innerCb    = cb.reduced (2);
                        auto viewportCb = innerCb.getIntersection (
                            juce::Rectangle<float> ((float) kHeaderWidth, innerCb.getY(),
                                                    (float) (getWidth() - kHeaderWidth - kVScrollW),
                                                    innerCb.getHeight()));

                        if (! viewportCb.isEmpty() && innerCb.getWidth() > 0.0f)
                        {
                            AERION_PROFILE_SCOPE ("Timeline.waveform");
                            // innerCb has whole-pixel edges (cb is rounded above).
                            const int fullW = (int) innerCb.getWidth();
                            const int h     = juce::jmax (1, (int) innerCb.getHeight());
                            const int waveX = (int) innerCb.getX();
                            const int waveY = (int) innerCb.getY();

                            juce::int64 samplesNow = 0;
                            if (recThumb != nullptr)
                                samplesNow = recThumb->thumb->getNumSamplesFinished();
                            else
                                samplesNow = audioEngine.getThumbnailForClip (*wave, *this).getNumSamplesFinished();

                            auto& entry = waveformCache[wave->itemID.getRawID()];
                            entry.lastPaint = paintCount;
                            const auto source = recThumb != nullptr ? 0 : wave->state[tracktion::IDs::source].toString().hashCode64();
                            const bool softwareCtx = isSoftwareContext (g);
                            const float scale = physicalScaleOf (g);
                            // Capped so a heavily boosted clip still shows its shape.
                            const float waveGain = recThumb != nullptr ? 1.0f
                                                 : juce::jlimit (0.0f, 4.0f, juce::Decibels::decibelsToGain (wave->getGainDB()));
                            const bool reversed = recThumb == nullptr && wave->getIsReversed();
                            const bool warped   = recThumb == nullptr && ! reversed && wave->getWarpTime();
                            const tracktion::HashCode warpHash = warped
                                ? (wave->getWarpTimeManager().getHash() ^ (tracktion::HashCode) 0x517cc1b727220a95LL)
                                : 0;
                            const double effectiveSpeed = recThumb != nullptr ? 1.0 : getEffectiveWaveSpeed (*wave);
                            const double sourceLen = reversed ? tracktion::AudioFile (audioEngine.getEngine(), wave->getOriginalFile()).getLength()
                                                              : 0.0;
                            if (entry.colour != tColor || entry.width != fullW || entry.height != h || entry.software != softwareCtx
                                || ! juce::approximatelyEqual (entry.scale, scale)
                                || ! juce::approximatelyEqual (entry.pxPerSec, pxPerSec)
                                || ! juce::approximatelyEqual (entry.offset, offset)
                                || ! juce::approximatelyEqual (entry.clipLen, clipLen)
                                || ! juce::approximatelyEqual (entry.speed, effectiveSpeed)
                                || ! juce::approximatelyEqual (entry.gain, waveGain)
                                || entry.reversed != reversed
                                || entry.warpHash != warpHash
                                || entry.source != source
                                || entry.samplesLoaded != samplesNow)
                            {
                                entry.gain          = waveGain;
                                entry.reversed      = reversed;
                                entry.warpHash      = warpHash;
                                entry.speed         = effectiveSpeed;
                                entry.tiles.clear();
                                entry.pxPerSec      = pxPerSec;
                                entry.offset        = offset;
                                entry.clipLen       = clipLen;
                                entry.width         = fullW;
                                entry.colour        = tColor;
                                entry.height        = h;
                                entry.software      = softwareCtx;
                                entry.scale         = scale;
                                entry.source        = source;
                                entry.samplesLoaded = samplesNow;
                            }

                            const int firstTile = juce::jmax (0, ((int) viewportCb.getX() - waveX) / kWaveTileW);
                            const int lastTile  = juce::jmin ((fullW - 1) / kWaveTileW,
                                                              ((int) std::ceil (viewportCb.getRight()) - 1 - waveX) / kWaveTileW);

                            for (int tile = firstTile; tile <= lastTile; ++tile)
                            {
                                const int tileX = tile * kWaveTileW;
                                const int tileW = juce::jmin (kWaveTileW, fullW - tileX);
                                const juce::Rectangle<int> onScreen (waveX + tileX, waveY, tileW, h);

                                if (! g.clipRegionIntersects (onScreen))
                                    continue;

                                // The tile in physical pixels (the same as logical
                                // at 100 %), cut at whole physical pixels from the
                                // waveform's left edge so neighbouring tiles meet.
                                const int physX0 = juce::roundToInt ((float) tileX * scale);
                                const int physX1 = juce::roundToInt ((float) (tileX + tileW) * scale);
                                const int physW  = juce::jmax (1, physX1 - physX0);
                                const int physH  = juce::jmax (1, juce::roundToInt ((float) h * scale));

                                auto& image = entry.tiles[tile];
                                if (image.isNull())
                                {
                                    const double audioStart    = (offset + (double) physX0 / scale * clipLen / (double) fullW) * effectiveSpeed;
                                    const double audioDuration = ((double) physW / scale * clipLen / (double) fullW) * effectiveSpeed;

                                    // Opaque and matched to the renderer, so drawing it is a plain copy.
                                    image = makeImageFor (softwareCtx, juce::Image::RGB, physW, physH, false);
                                    juce::Graphics ig (image);
                                    auto drawWave = [&] ()
                                    {
                                        if (recThumb != nullptr)
                                        {
                                            recThumb->thumb->drawChannels (ig, { 0, 0, physW, physH }, audioStart, audioStart + audioDuration, 1.0f);
                                        }
                                        else if (warped && audioDuration > 1.0e-9)
                                        {
                                            auto& thumb = audioEngine.getThumbnailForClip (*wave, *this);
                                            auto& wtm   = wave->getWarpTimeManager();
                                            const double warpEnd = audioStart + audioDuration;

                                            std::vector<double> splits;
                                            splits.reserve ((size_t) wtm.getMarkers().size() + 2);
                                            splits.push_back (audioStart);
                                            for (auto* wm : wtm.getMarkers())
                                            {
                                                const double wt = wm->warpTime.inSeconds();
                                                if (wt > audioStart + 1.0e-7 && wt < warpEnd - 1.0e-7)
                                                    splits.push_back (wt);
                                            }
                                            splits.push_back (warpEnd);

                                            for (size_t si = 0; si + 1 < splits.size(); ++si)
                                            {
                                                const double w0 = splits[si];
                                                const double w1 = splits[si + 1];
                                                const int px0 = juce::jlimit (0, physW, juce::roundToInt ((float) (((w0 - audioStart) / audioDuration) * (double) physW)));
                                                const int px1 = juce::jlimit (px0, physW, juce::roundToInt ((float) (((w1 - audioStart) / audioDuration) * (double) physW)));
                                                if (px1 <= px0)
                                                    continue;

                                                const auto s0 = wtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (w0));
                                                const auto s1 = wtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (w1));
                                                if (s1 > s0)
                                                    thumb.drawChannel (ig, { px0, 0, px1 - px0, physH }, { s0, s1 }, 0, waveGain);
                                            }
                                        }
                                        else
                                        {
                                            // A reversed clip's offset counts from the end of the
                                            // source, so draw the mirrored source range flipped.
                                            auto& thumb = audioEngine.getThumbnailForClip (*wave, *this);
                                            const double start = reversed ? sourceLen - audioStart - audioDuration : audioStart;
                                            tracktion::TimeRange vRange (tracktion::TimePosition::fromSeconds (start),
                                                                         tracktion::TimeDuration::fromSeconds (audioDuration));
                                            juce::Graphics::ScopedSaveState flip (ig);
                                            if (reversed)
                                                ig.addTransform (juce::AffineTransform::scale (-1.0f, 1.0f).translated ((float) physW, 0.0f));
                                            thumb.drawChannel (ig, { 0, 0, physW, physH }, vRange, 0, waveGain);
                                        }
                                    };
                                    const float thicken = (float) juce::jmax (1, juce::roundToInt (scale));

                                    // The track's colour, dark behind and light in front,
                                    // so the waveform reads the same in every colour.
                                    ig.fillAll (waveBackground (tColor));
                                    ig.setColour (tColor.interpolatedWith (juce::Colours::white, 0.62f));
                                    drawWave();
                                    {
                                        juce::Graphics::ScopedSaveState ss (ig);
                                        ig.addTransform (juce::AffineTransform::translation (0.0f, -thicken));
                                        drawWave();
                                    }
                                    {
                                        juce::Graphics::ScopedSaveState ss (ig);
                                        ig.addTransform (juce::AffineTransform::translation (0.0f,  thicken));
                                        drawWave();
                                    }
                                }

                                drawPhysicalImage (g, image, scale, { waveX, waveY }, { physX0, 0 });
                            }

                            // Keep the tiles near the view; a long clip at high zoom
                            // would otherwise collect hundreds of them while scrolling.
                            const int keepFrom = firstTile - 8, keepTo = lastTile + 8;
                            for (auto it = entry.tiles.begin(); it != entry.tiles.end();)
                                it = (it->first < keepFrom || it->first > keepTo) ? entry.tiles.erase (it) : std::next (it);
                        }

                        AERION_PROFILE_SCOPE ("Timeline.clipExtras");
                        // Fade curves (drawn over full unclipped clip bounds)
                        g.setColour (juce::Colours::white.withAlpha (0.4f));
                        float fi = (float) wave->getFadeIn().inSeconds() * pxPerSec;
                        float fo = (float) wave->getFadeOut().inSeconds() * pxPerSec;
                        if (fi > 0) {
                            juce::Path p;
                            p.startNewSubPath (cb.getX(), cb.getBottom());
                            p.lineTo (cb.getX() + fi, cb.getY());
                            g.strokePath (p, juce::PathStrokeType (1.0f));
                        }
                        if (fo > 0) {
                            juce::Path p;
                            p.startNewSubPath (cb.getRight(), cb.getBottom());
                            p.lineTo (cb.getRight() - fo, cb.getY());
                            g.strokePath (p, juce::PathStrokeType (1.0f));
                        }

                        // Handles (Top-left, Top-right for fades)
                        g.setColour (juce::Colours::white);
                        float hSize = 6.0f;
                        g.fillRect (cb.getX(), cb.getY(), hSize, hSize);
                        g.fillRect (cb.getRight() - hSize, cb.getY(), hSize, hSize);

                        // Warp Audio overlay: faint detected transient ticks + draggable warp markers
                        if (recThumb == nullptr && wave->getWarpTime() && cb.getWidth() > 10.0f)
                        {
                            juce::Graphics::ScopedSaveState warpClip (g);
                            g.reduceClipRegion (cb.reduced (1.0f).getSmallestIntegerContainer());

                            auto& wtm = wave->getWarpTimeManager();
                            const double effSpeed = getEffectiveWaveSpeed (*wave);
                            const auto transients = wtm.getTransientTimes();

                            if (! transients.first && ! transientPollScheduled)
                            {
                                transientPollScheduled = true;
                                juce::Timer::callAfterDelay (250, [safe = juce::Component::SafePointer<Timeline> (this)]
                                {
                                    if (safe != nullptr)
                                    {
                                        safe->transientPollScheduled = false;
                                        safe->requestTimelineRefresh (false);
                                    }
                                });
                            }

                            g.setColour (Theme::textMain.withAlpha (0.20f));
                            for (const auto& srcTransient : transients.second)
                            {
                                const double wt = wtm.sourceTimeToWarpTime (srcTransient).inSeconds();
                                const float tx  = warpTimeToScreenX (*wave, effSpeed, wt, cb);
                                if (tx > cb.getX() + 2.0f && tx < cb.getRight() - 2.0f)
                                    g.drawLine (tx, cb.getY() + 3.0f, tx, cb.getBottom() - 3.0f, 1.0f);
                            }

                            const auto& markers = wtm.getMarkers();
                            for (int i = 0; i < markers.size(); ++i)
                            {
                                const double wt = markers.getUnchecked (i)->warpTime.inSeconds();
                                const float mx  = warpTimeToScreenX (*wave, effSpeed, wt, cb);
                                if (mx < cb.getX() + 2.0f || mx > cb.getRight() - 2.0f)
                                    continue;

                                const bool activeMarker = (draggingWarpClipID == wave->itemID && draggingWarpMarkerIdx == i);
                                const auto col = activeMarker ? Theme::accent : Theme::meterYellow;

                                g.setColour (col.withAlpha (activeMarker ? 0.95f : 0.80f));
                                g.drawLine (mx, cb.getY() + 2.0f, mx, cb.getBottom() - 2.0f, activeMarker ? 1.5f : 1.15f);

                                juce::Path head;
                                head.addTriangle (mx - 4.5f, cb.getY() + 2.0f,
                                                  mx + 4.5f, cb.getY() + 2.0f,
                                                  mx,        cb.getY() + 10.0f);
                                g.setColour (col);
                                g.fillPath (head);
                                g.setColour (juce::Colours::black.withAlpha (0.55f));
                                g.strokePath (head, juce::PathStrokeType (0.9f));

                                if (activeMarker)
                                {
                                    currentTooltip.text = juce::String (wt, 3) + " s";
                                    juce::Font font = Theme::uiSize (12.0f);
                                    const int tw = font.getStringWidth (currentTooltip.text) + 10;
                                    currentTooltip.bounds = juce::Rectangle<int> ((int) mx - tw / 2, (int) cb.getY() - 22, tw, 18);
                                    currentTooltip.isValid = true;
                                }
                            }
                        }

                        // Per-clip real-time gain envelope curve and node handles
                        const bool gainEnvShown  = recThumb == nullptr && ClipGainEnvelope::isShown (*wave);
                        const bool gainEnvHasPts = recThumb == nullptr && ClipGainEnvelope::hasPoints (*wave);
                        if (gainEnvShown || gainEnvHasPts)
                        {
                            const auto envArea = clipGainCurveArea (cb);
                            if (envArea.getWidth() > 4.0f && envArea.getHeight() > 8.0f)
                            {
                                juce::Graphics::ScopedSaveState envClip (g);
                                g.reduceClipRegion (cb.reduced (1.0f).getSmallestIntegerContainer());

                                const float yZero = clipGainDbToY (0.0f, envArea);
                                if (gainEnvShown)
                                {
                                    g.setColour (Theme::textMuted.withAlpha (0.32f));
                                    g.drawLine (envArea.getX(), yZero, envArea.getRight(), yZero, 1.0f);
                                }

                                const auto pts = ClipGainEnvelope::getPoints (*wave);
                                juce::Path envPath;
                                if (pts.empty())
                                {
                                    envPath.startNewSubPath (envArea.getX(), yZero);
                                    envPath.lineTo (envArea.getRight(), yZero);
                                }
                                else
                                {
                                    envPath.startNewSubPath (envArea.getX(), clipGainDbToY (pts.front().db, envArea));
                                    for (const auto& pt : pts)
                                        envPath.lineTo (clipGainTimeToX (pt.timeSecs, clipLen, envArea),
                                                        clipGainDbToY (pt.db, envArea));
                                    envPath.lineTo (envArea.getRight(), clipGainDbToY (pts.back().db, envArea));
                                }

                                g.setColour (Theme::accent.withAlpha (gainEnvShown ? 0.90f : 0.55f));
                                g.strokePath (envPath, juce::PathStrokeType (gainEnvShown ? 1.75f : 1.25f));

                                if (gainEnvShown)
                                {
                                    for (int i = 0; i < (int) pts.size(); ++i)
                                    {
                                        const float px = clipGainTimeToX (pts[(size_t) i].timeSecs, clipLen, envArea);
                                        const float py = clipGainDbToY (pts[(size_t) i].db, envArea);
                                        const bool activePt = (draggingGainEnvClipID == wave->itemID && draggingGainEnvPointIdx == i);
                                        const float r = activePt ? 5.0f : 3.5f;
                                        g.setColour (Theme::bgBase);
                                        g.fillEllipse (px - r - 1.0f, py - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
                                        g.setColour (Theme::accent);
                                        g.fillEllipse (px - r, py - r, r * 2.0f, r * 2.0f);

                                        if (activePt)
                                        {
                                            const float dbVal = pts[(size_t) i].db;
                                            currentTooltip.text = dbVal <= (ClipGainEnvelope::kMinDb + 0.05f)
                                                ? juce::String ("-inf dB")
                                                : juce::String::formatted ("%+.1f dB", dbVal);
                                            juce::Font font = Theme::uiSize (12.0f);
                                            const int tw = font.getStringWidth (currentTooltip.text) + 10;
                                            currentTooltip.bounds = juce::Rectangle<int> ((int) px - tw / 2, (int) py - 24, tw, 18);
                                            currentTooltip.isValid = true;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    else if (auto* midi = dynamic_cast<tracktion::MidiClip*>(clip))
                    {
                        // Reaper-style MIDI item: a small piano-roll preview inside the item,
                        // with beat divisions and note bars anchored to their real clip beats.
                        auto innerCb = cb.reduced (3.0f, 16.0f).withTrimmedBottom (2.0f);
                        if (innerCb.getHeight() <= 8.0f)
                            innerCb = cb.reduced (3.0f);

                        g.setColour (juce::Colours::black.withAlpha (clip->isMuted() ? 0.42f : 0.30f));
                        g.fillRoundedRectangle (innerCb, 3.0f);

                        const auto& ts = audioEngine.getEdit().tempoSequence;
                        const double clipStartBeat = ts.toBeats (midi->getPosition().getStart()).inBeats();
                        const double clipEndBeat   = ts.toBeats (midi->getPosition().getEnd()).inBeats();
                        const double clipBeats     = juce::jmax (0.001, clipEndBeat - clipStartBeat);

                        const double minorStep = (snapEnabled && snapInterval > 0.0) ? snapInterval : 0.25;
                        double visibleMinorStep = minorStep;
                        while (visibleMinorStep * pxPerSec * (len / clipBeats) < 4.0)
                            visibleMinorStep *= 2.0;

                        for (double beat = visibleMinorStep; beat < clipBeats; beat += visibleMinorStep)
                        {
                            const float x = innerCb.getX() + (float) (beat / clipBeats) * innerCb.getWidth();
                            const bool isBeat = std::abs (beat - std::round (beat)) < 0.0001;
                            g.setColour (Theme::border.withAlpha (isBeat ? 0.24f : 0.14f));
                            g.drawLine (x, innerCb.getY(), x, innerCb.getBottom(), 1.0f);
                        }

                        for (int i = 1; i < 6; ++i)
                        {
                            const float yLane = innerCb.getY() + innerCb.getHeight() * (float) i / 6.0f;
                            g.setColour (Theme::border.withAlpha (0.08f));
                            g.drawLine (innerCb.getX(), yLane, innerCb.getRight(), yLane, 1.0f);
                        }

                        auto& seq = midi->getSequence();
                        auto notes = seq.getNotes();

                        if (notes.size() > 0)
                        {
                            // Find note range (pitch)
                            int minNote = 127, maxNote = 0;
                            for (auto* note : notes) {
                                minNote = juce::jmin(minNote, note->getNoteNumber());
                                maxNote = juce::jmax(maxNote, note->getNoteNumber());
                            }

                            int noteRange = juce::jmax(12, maxNote - minNote + 1);

                            // Draw notes as small rectangles
                            for (auto* note : notes) {
                                int pitch = note->getNoteNumber();
                                double startBeat = note->getStartBeat().inBeats();
                                double endBeat = note->getEndBeat().inBeats();
                                if (endBeat <= 0.0 || startBeat >= clipBeats)
                                    continue;

                                startBeat = juce::jlimit (0.0, clipBeats, startBeat);
                                endBeat   = juce::jlimit (0.0, clipBeats, endBeat);

                                float noteY = innerCb.getBottom() - (float)(pitch - minNote + 1) / (float) noteRange * innerCb.getHeight();
                                float noteH = juce::jlimit (2.0f, 7.0f, innerCb.getHeight() / (float) noteRange);
                                float noteX = innerCb.getX() + (float)(startBeat / clipBeats) * innerCb.getWidth();
                                float noteW = (float)((endBeat - startBeat) / clipBeats) * innerCb.getWidth();

                                g.setColour (juce::Colours::white.withAlpha (clip->isMuted() ? 0.32f : 0.78f));
                                g.fillRoundedRectangle (noteX, noteY - noteH, juce::jmax (2.0f, noteW), noteH, 1.5f);
                            }
                        }
                        else
                        {
                            // Empty MIDI clip
                            g.setColour(juce::Colours::white.withAlpha(0.26f));
                            g.setFont(Theme::uiSize(9.0f));
                            g.drawText("MIDI", innerCb, juce::Justification::centred);
                        }
                    }

                    {
                        AERION_PROFILE_SCOPE ("Timeline.clipText");
                        g.setColour(Theme::textMain);
                        g.setFont (Theme::uiSize (10.0f));
                        g.drawText(clip->getName(), cb.reduced(6, 2).toNearestInt(), juce::Justification::topLeft);
                    }

                    if (audio != nullptr && (audioEngine.isTrackFrozen (audio) || audioEngine.isTrackFreezing (audio)))
                    {
                        const bool freezing = audioEngine.isTrackFreezing (audio);
                        auto tag = juce::Rectangle<float> (cb.getRight() - 74.0f, cb.getY() + 5.0f, 66.0f, 17.0f);
                        const auto tagColour = freezing ? Theme::meterYellow : Theme::accent;
                        g.setColour (juce::Colours::black.withAlpha (0.34f));
                        g.fillRoundedRectangle (tag, 4.0f);
                        g.setColour (tagColour.withAlpha (0.95f));
                        g.drawRoundedRectangle (tag, 4.0f, 1.0f);
                        g.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold));
                        g.drawText (freezing ? "FREEZING" : "FROZEN", tag.toNearestInt(), juce::Justification::centred);
                    }
                }
            }
        }

        // Live-recording overlay: while the engine is actively writing to this track,
        // Tracktion only commits the WaveAudioClip on stop, so getClips() is empty during
        // capture. Render the in-flight RecordingThumbnailManager::Thumbnail directly so
        // the user sees the waveform grow live during recording.
        if (audio != nullptr && audioEngine.isRecording())
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (kHeaderWidth, y - 1, getWidth() - kHeaderWidth, rowH + 1);   // clipBodyArea reaches y - 1

            for (auto* idi : audioEngine.getEdit().getEditInputDevices().getDevicesForTargetTrack (*audio))
            {
                if (idi == nullptr || ! idi->isRecordingActive (audio->itemID))
                    continue;

                const auto recFile = idi->getRecordingFile (audio->itemID);
                if (recFile == juce::File()) continue;

                auto recThumb = audioEngine.getEngine().getRecordingThumbnailManager().getThumbnailFor (recFile);
                if (recThumb == nullptr || recThumb->thumb == nullptr) continue;

                const double startSec = idi->getPunchInTime (audio->itemID).inSeconds();
                const double nowSec   = audioEngine.getTransportPosition();
                if (nowSec <= startSec) continue;

                const float startX = timeToX ((float) startSec);
                const float endX   = timeToX ((float) nowSec);
                if (endX <= startX) continue;

                auto cb = clipBodyArea (y, laneH, startX, endX - startX);
                if (cb.getRight() < kHeaderWidth || cb.getX() > getWidth()) continue;

                {
                    auto shadow = cb.translated (0.0f, 1.0f);
                    g.setColour (juce::Colours::black.withAlpha (0.35f));
                    g.fillRoundedRectangle (shadow, 6.0f);
                }

                juce::ColourGradient grad (Theme::recordRed.brighter (0.20f), cb.getX(), cb.getY(),
                                           Theme::recordRed.darker   (0.30f), cb.getX(), cb.getBottom(), false);
                grad.addColour (0.18, Theme::recordRed.brighter (0.30f));
                g.setGradientFill (grad);
                g.fillRoundedRectangle (cb, 6.0f);

                g.setColour (Theme::recordRed.brighter (0.5f).withAlpha (0.95f));
                g.drawRoundedRectangle (cb, 6.0f, 1.5f);

                g.setColour (juce::Colours::white.withAlpha (0.18f));
                g.drawLine (cb.getX() + 2.0f, cb.getY() + 1.0f, cb.getRight() - 2.0f, cb.getY() + 1.0f, 1.0f);

                auto innerCb = cb.reduced (2);
                auto viewportCb = innerCb.getIntersection (
                    juce::Rectangle<float> ((float) kHeaderWidth, innerCb.getY(),
                                            (float) (getWidth() - kHeaderWidth - kVScrollW),
                                            innerCb.getHeight()));
                if (! viewportCb.isEmpty() && innerCb.getWidth() > 0.0f)
                {
                    const double clipLen      = nowSec - startSec;
                    const double fullW        = (double) innerCb.getWidth();
                    const double audioStart   = (double) (viewportCb.getX() - innerCb.getX()) * clipLen / fullW;
                    const double audioEnd     = audioStart + (double) viewportCb.getWidth() * clipLen / fullW;

                    juce::Rectangle<int> wfArea (juce::roundToInt (viewportCb.getX()),
                                                 juce::roundToInt (viewportCb.getY()),
                                                 juce::jmax (1, juce::roundToInt (viewportCb.getWidth())),
                                                 juce::jmax (1, juce::roundToInt (viewportCb.getHeight())));

                    auto drawWave = [&] ()
                    {
                        recThumb->thumb->drawChannels (g, wfArea, audioStart, audioEnd, 1.0f);
                    };
                    g.setColour (juce::Colours::white.withAlpha (0.95f));
                    drawWave();
                    {
                        juce::Graphics::ScopedSaveState ss (g);
                        g.addTransform (juce::AffineTransform::translation (0.0f, -1.0f));
                        g.setColour (juce::Colours::white.withAlpha (0.7f));
                        drawWave();
                    }
                    {
                        juce::Graphics::ScopedSaveState ss (g);
                        g.addTransform (juce::AffineTransform::translation (0.0f,  1.0f));
                        g.setColour (juce::Colours::white.withAlpha (0.7f));
                        drawWave();
                    }
                }

                g.setColour (Theme::textMain);
                g.setFont (Theme::uiSize (10.0f).boldened());
                g.drawText ("REC", cb.reduced (6, 2).toNearestInt(), juce::Justification::topLeft);
            }
        }

        // ── Live MIDI recording overlay ──────────────────────────────────────────
        if (audio != nullptr && audioEngine.isRecording())
        {
            bool isMidiTrack = (bool) audio->state.getProperty (IDs::isMidiTrack, false);
            if (isMidiTrack && audioEngine.isTrackArmed (audio))
            {
                // From where recording began, which need not be at a clip: one is made on stop.
                auto& take = readLiveMidiTake (*audio);
                const double recStartSec = take.start;

                if (take.active)
                {
                    juce::Graphics::ScopedSaveState ss (g);
                    g.reduceClipRegion (kHeaderWidth, y - 1, getWidth() - kHeaderWidth, rowH + 1);   // clipBodyArea reaches y - 1

                    const double nowSec = audioEngine.getTransportPosition();
                    if (nowSec > recStartSec)
                    {
                        const float startX = timeToX ((float) recStartSec);
                        const float endX   = timeToX ((float) nowSec);
                        auto cb = clipBodyArea (y, laneH, startX, endX - startX);

                        if (cb.getRight() >= kHeaderWidth && cb.getX() <= (float)getWidth())
                        {
                            // Shadow
                            g.setColour (juce::Colours::black.withAlpha (0.35f));
                            g.fillRoundedRectangle (cb.translated (0, 1), 6.0f);

                            // Body — red gradient
                            juce::ColourGradient grad (
                                Theme::recordRed.brighter (0.20f), cb.getX(), cb.getY(),
                                Theme::recordRed.darker   (0.30f), cb.getX(), cb.getBottom(), false);
                            grad.addColour (0.18, Theme::recordRed.brighter (0.30f));
                            g.setGradientFill (grad);
                            g.fillRoundedRectangle (cb, 6.0f);

                            // Outline
                            g.setColour (Theme::recordRed.brighter (0.5f).withAlpha (0.95f));
                            g.drawRoundedRectangle (cb, 6.0f, 1.5f);

                            // Top highlight
                            g.setColour (juce::Colours::white.withAlpha (0.18f));
                            g.drawLine (cb.getX()+2, cb.getY()+1, cb.getRight()-2, cb.getY()+1, 1.0f);

                            // Draw MIDI notes as minimap
                            if (! take.notes.empty())
                            {
                                int minNote = 127, maxNote = 0;
                                for (auto& n : take.notes)
                                {
                                    minNote = juce::jmin (minNote, n.pitch);
                                    maxNote = juce::jmax (maxNote, n.pitch);
                                }
                                const int noteRange = juce::jmax (1, maxNote - minNote + 4);
                                auto innerCb = cb.reduced (2);

                                for (auto& n : take.notes)
                                {
                                    const double from = juce::jlimit (recStartSec, nowSec, n.start);
                                    const double to   = juce::jlimit (from, nowSec, n.end < 0.0 ? nowSec : n.end);
                                    const float noteX = timeToX (from), noteW = timeToX (to) - noteX;
                                    const float noteY = innerCb.getBottom() - (float) (n.pitch - minNote + 1) / (float) noteRange * innerCb.getHeight();
                                    const float noteH = innerCb.getHeight() / (float) noteRange;
                                    g.setColour (juce::Colours::white.withAlpha (0.85f));
                                    g.fillRect (noteX, noteY - noteH, juce::jmax (1.5f, noteW), noteH);
                                }
                            }

                            // Label
                            g.setColour (Theme::textMain);
                            g.setFont (Theme::uiSize (10.0f).boldened());
                            g.drawText ("REC", cb.reduced (6, 2).toNearestInt(), juce::Justification::topLeft);
                        }
                    }
                }
            }
        }

        y += rowH;

        if (folder != nullptr && ! collapsedFolders.contains (folder->itemID.toString()))
            for (auto* child : folder->getAllAudioSubTracks(false))
                y = drawTrackRow(g, child, topIndex, indent + 16, y);

        return y;
    }

    /** The notes recorded on a track since recording began, for the REC block. */
    struct LiveMidiTake
    {
        struct Note { int pitch = 0; double start = 0.0, end = -1.0; };   // end < 0: still held
        std::vector<const void*> sources;                                 // one queue for each input; new ones are a new take
        std::vector<Note> notes;
        double start = 0.0;
        bool active = false;
    };
    std::map<tracktion::EditItemID, LiveMidiTake> liveMidiTakes;

    LiveMidiTake& readLiveMidiTake (tracktion::AudioTrack& track)
    {
        auto& take = liveMidiTakes[track.itemID];
        std::vector<std::shared_ptr<choc::fifo::SingleReaderSingleWriterFIFO<juce::MidiMessage>>> queues;
        std::vector<const void*> sources;
        double start = std::numeric_limits<double>::max();
        for (auto* in : audioEngine.getEdit().getEditInputDevices().getDevicesForTargetTrack (track))
            if (in != nullptr && in->isRecordingActive (track.itemID))
                if (auto queue = in->getRecordingNotes (track.itemID))
                {
                    start = juce::jmin (start, in->getPunchInTime (track.itemID).inSeconds());
                    sources.push_back (queue.get());
                    queues.push_back (std::move (queue));
                }

        take.active = ! queues.empty();
        if (! take.active) return take;
        if (sources != take.sources || ! juce::exactlyEqual (start, take.start))
        {
            take.notes.clear();
            take.sources = sources;
            take.start = start;
        }

        juce::MidiMessage m;
        for (auto& queue : queues)
            while (queue->pop (m))
            {
                if (m.isNoteOn())
                    take.notes.push_back ({ m.getNoteNumber(), m.getTimeStamp(), -1.0 });
                else if (m.isNoteOff())
                    for (auto n = take.notes.rbegin(); n != take.notes.rend(); ++n)
                        if (n->pitch == m.getNoteNumber() && n->end < 0.0) { n->end = juce::jmax (n->start, m.getTimeStamp()); break; }
            }
        return take;
    }

    static void drawFxBadge (juce::Graphics& g, juce::Rectangle<int> b, int numPlugins)
    {
        bool on = numPlugins > 0;
        juce::ColourGradient grad (Theme::active.withAlpha (on ? 0.35f : 0.18f), b.getX(), b.getY(),
                                    Theme::active.withAlpha (on ? 0.18f : 0.08f), b.getX(), b.getBottom(), false);
        g.setGradientFill (grad);
        g.fillRoundedRectangle (b.toFloat(), 3.0f);
        g.setColour (Theme::active.withAlpha (on ? 1.0f : 0.6f));
        g.drawRoundedRectangle (b.toFloat(), 3.0f, 1.0f);
        g.setColour (on ? Theme::active : Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        g.drawText ("FX", b, juce::Justification::centred);
    }

    // ---- Automation lanes ----
    // Each lane has a header in the header column (the parameter it shows,
    // + to add a lane below, x to remove it) and its curve to the right,
    // aligned to the ruler. Lane tops are in component coordinates.
    enum class AutoScale { volume, pan, normalised };

    static AutoScale autoScaleFor (const tracktion::AutomatableParameter* param)
    {
        if (auto* vp = dynamic_cast<tracktion::VolumeAndPanPlugin*> (param->getPlugin()))
        {
            if (param == vp->volParam.get()) return AutoScale::volume;
            if (param == vp->panParam.get()) return AutoScale::pan;
        }
        return AutoScale::normalised;
    }

    juce::Rectangle<int> getAutomationCurveArea (const AutoLaneLayout& lane) const
    {
        return { kHeaderWidth, lane.top,
                 juce::jmax (0, getWidth() - kHeaderWidth - kVScrollW), lane.height };
    }

    struct AutoLaneHeader { juce::Rectangle<int> param, add, remove; };

    static AutoLaneHeader getAutoLaneHeader (int top, int height)
    {
        AutoLaneHeader h;
        const int bh = juce::jmax (12, juce::jmin (20, height - 6));
        const int by = top + juce::jmin (6, (height - bh) / 2);
        h.remove = { kHeaderWidth - 8 - 20, by, 20, bh };
        h.add    = { h.remove.getX() - 24, by, 20, bh };
        h.param  = { 14, by, h.add.getX() - 6 - 14, bh };
        return h;
    }

    float valueToY (tracktion::AutomatableParameter* param,
                    float value,
                    juce::Rectangle<int> area) const
    {
        switch (autoScaleFor (param))
        {
            case AutoScale::pan:
                return (float) area.getCentreY() - (juce::jlimit (-1.0f, 1.0f, value) * (float) area.getHeight() * 0.45f);

            case AutoScale::volume:
            {
                // Native value -> dB (Tracktion's formula) -> fader position -> Y
                float db = (value > 0.0f) ? (20.0f * std::log (value)) + 6.0f : -100.0f;
                float sPos = AudioEngineManager::getFaderPosFromDb (db);
                return (float) area.getBottom() - (sPos * (float) area.getHeight());
            }

            case AutoScale::normalised:
                break;
        }

        const auto& range = param->valueRange;
        const float norm = range.convertTo0to1 (juce::jlimit (range.start, range.end, value));
        return (float) area.getBottom() - (norm * (float) area.getHeight());
    }

    float yToValue (tracktion::AutomatableParameter* param,
                    float y,
                    juce::Rectangle<int> area) const
    {
        switch (autoScaleFor (param))
        {
            case AutoScale::pan:
                return juce::jlimit (-1.0f, 1.0f, (float) (area.getCentreY() - y) / (area.getHeight() * 0.45f));

            case AutoScale::volume:
            {
                // Y -> fader position -> dB -> native value (Tracktion's formula)
                float sPos = juce::jlimit (0.0f, 1.0f, (float) (area.getBottom() - y) / (float) area.getHeight());
                float db = AudioEngineManager::getDbFromFaderPos (sPos);
                return (db > -100.0f) ? std::exp ((db - 6.0f) / 20.0f) : 0.0f;
            }

            case AutoScale::normalised:
                break;
        }

        const float norm = juce::jlimit (0.0f, 1.0f, (float) (area.getBottom() - y) / (float) area.getHeight());
        return snapAutomationValue (param, param->valueRange.convertFrom0to1 (norm));
    }

    static float snapAutomationValue (tracktion::AutomatableParameter* param, float value)
    {
        return param->isDiscrete() ? param->snapToState (value) : value;
    }

    /** "+2.5 dB", "L 30", or the parameter's own text with its unit. */
    static juce::String automationValueText (tracktion::AutomatableParameter* param, float value)
    {
        switch (autoScaleFor (param))
        {
            case AutoScale::pan:
            {
                const int percent = (int) std::round (value * 100.0f);
                if (percent == 0) return "C";
                return percent < 0 ? juce::String::formatted ("L %d", -percent)
                                   : juce::String::formatted ("R %d", percent);
            }

            case AutoScale::volume:
            {
                const float db = (value > 0.0f) ? (20.0f * std::log (value)) + 6.0f : -100.0f;
                if (db < AudioEngineManager::kMinVolumeDb + 1.0f) return "-inf dB";
                return juce::String::formatted ("%+.1f dB", db);
            }

            case AutoScale::normalised:
                break;
        }

        auto text = param->valueToString (value);
        const auto label = param->getLabel();
        if (label.isNotEmpty() && ! text.endsWith (label))
            text << " " << label;
        return text;
    }

    void drawAutomationLane (juce::Graphics& g, tracktion::Track* track, const AutoLaneLayout& lane)
    {
        const int laneTopY = lane.top;
        const int laneH = lane.height;
        auto curveArea = getAutomationCurveArea (lane);

        // Background bands (header + curve area), a line above each lane.
        g.setColour (Theme::bgPanel.withAlpha (0.55f));
        g.fillRect (juce::Rectangle<int> (0, laneTopY, kHeaderWidth, laneH));
        g.setColour (juce::Colours::black.withAlpha (0.22f));
        g.fillRect (curveArea);
        g.setColour (Theme::border);
        g.fillRect (0, laneTopY, getWidth(), 1);
        g.fillRect (kHeaderWidth - 1, laneTopY, 1, laneH);

        auto* param = audioEngine.findAutomationParam (track, lane.param);
        const auto header = getAutoLaneHeader (laneTopY, laneH);

        // Header: the parameter (click to choose another), + and x.
        g.setColour (Theme::surface);
        g.fillRoundedRectangle (header.param.toFloat(), 3.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (header.param.toFloat(), 3.0f, 1.0f);

        auto textR = header.param.reduced (6, 0);
        auto arrowR = textR.removeFromRight (8).toFloat();
        g.setColour (param != nullptr ? Theme::textMain : Theme::textMuted);
        g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
        g.drawText (param != nullptr ? audioEngine.getAutomationParamName (track, lane.param) : juce::String ("(parameter removed)"),
                    textR, juce::Justification::centredLeft, true);

        juce::Path arrow;
        arrow.addTriangle (arrowR.getX(), arrowR.getCentreY() - 2.0f,
                           arrowR.getRight(), arrowR.getCentreY() - 2.0f,
                           arrowR.getCentreX(), arrowR.getCentreY() + 2.5f);
        g.setColour (Theme::textMuted);
        g.fillPath (arrow);

        paintLetterButton (g, header.add, "+", false, Theme::active);
        paintLetterButton (g, header.remove, juce::String::fromUTF8 ("\xc3\x97"), false, Theme::active);

        if (param == nullptr)
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (11.0f));
            g.drawText ("The plugin of this lane was removed: choose another parameter, or remove the lane.",
                        curveArea, juce::Justification::centred);
            return;
        }

        const bool isPan = autoScaleFor (param) == AutoScale::pan;
        auto& curve = param->getCurve();
        const int n = curve.getNumPoints();

        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (curveArea);

        // The path runs through the nearest point beyond each edge of the view,
        // or level past the edge before the first and after the last point. It
        // is not anchored at the view's edges, so its shape does not depend on
        // the scroll position (scrollCachedPixels moves these pixels). Points up
        // to edgeMargin outside the view count, as their dots reach into it.
        const float edgeMargin = 8.0f;
        const double tLeft  = xToTime ((float) curveArea.getX() - edgeMargin);
        const double tRight = xToTime ((float) curveArea.getRight() + edgeMargin);
        auto pointTime = [&] (int i) { return curve.getPointTime (i).inSeconds(); };
        auto pointPos  = [&] (int i)
        {
            return juce::Point<float> (timeToX (pointTime (i)), valueToY (param, curve.getPointValue (i), curveArea));
        };

        juce::Path path;

        if (n == 0)
        {
            const float y = valueToY (param, curve.getValueAt (tracktion::TimePosition()), curveArea);
            path.startNewSubPath ((float) curveArea.getX() - edgeMargin, y);
            path.lineTo ((float) curveArea.getRight() + edgeMargin, y);
        }
        else
        {
            int first = 0;
            while (first < n && pointTime (first) < tLeft) ++first;
            int last = n - 1;
            while (last >= 0 && pointTime (last) > tRight) --last;

            const int from = juce::jmax (0, first - 1);
            const int to   = juce::jmin (n - 1, last + 1);

            if (from == first) // no point left of the view: level line in from the edge
                path.startNewSubPath ((float) curveArea.getX() - edgeMargin, pointPos (from).y);
            else
                path.startNewSubPath (pointPos (from));

            for (int i = (from == first ? from : from + 1); i <= to; ++i)
                path.lineTo (pointPos (i));

            if (to == last) // no point right of the view: level line out past the edge
                path.lineTo ((float) curveArea.getRight() + edgeMargin, pointPos (to).y);
        }

        g.setColour (Theme::active.withAlpha (0.7f));
        g.strokePath (path, juce::PathStrokeType (1.6f));

        // Centre line for pan (helps visualise centre).
        if (isPan)
        {
            float yMid = valueToY (param, 0.0f, curveArea);
            g.setColour (Theme::textMuted.withAlpha (0.35f));
            g.drawLine ((float) curveArea.getX(), yMid, (float) curveArea.getRight(), yMid, 1.0f);
        }

        // Points.
        for (int i = 0; i < n; ++i)
        {
            double pt = curve.getPointTime (i).inSeconds();
            if (pt < tLeft || pt > tRight) continue;
            float px = timeToX (pt);
            float py = valueToY (param, curve.getPointValue (i), curveArea);
            const float r = (draggingParam == param && draggingPointIdx == i) ? 5.0f : 3.5f;
            g.setColour (Theme::bgBase);
            g.fillEllipse (px - r - 1.0f, py - r - 1.0f, (r + 1.0f) * 2.0f, (r + 1.0f) * 2.0f);
            g.setColour (Theme::active);
            g.fillEllipse (px - r, py - r, r * 2.0f, r * 2.0f);

            if (draggingParam == param && draggingPointIdx == i)
            {
                currentTooltip.text = automationValueText (param, curve.getPointValue (i));

                juce::Font font = Theme::uiSize (12.0f);
                int tw = font.getStringWidth (currentTooltip.text) + 10;
                currentTooltip.bounds = juce::Rectangle<int> ((int)px - tw / 2, (int)py - 24, tw, 18);
                currentTooltip.isValid = true;
            }
        }

        // Current parameter value indicator on the right edge.
        float yNow = valueToY (param, param->getCurrentBaseValue(), curveArea);
        g.setColour (Theme::active.withAlpha (0.45f));
        g.fillRect ((float) (curveArea.getRight() - 4), yNow - 1.0f, 4.0f, 2.0f);
    }

    int hitTestAutomationPoint (tracktion::AutomatableParameter* param,
                                juce::Rectangle<int> curveArea,
                                juce::Point<int> p) const
    {
        if (param == nullptr) return -1;
        auto& curve = param->getCurve();
        const int n = curve.getNumPoints();
        const float radius = 7.0f;
        for (int i = 0; i < n; ++i)
        {
            double pt = curve.getPointTime (i).inSeconds();
            float px = timeToX (pt);
            float py = valueToY (param, curve.getPointValue (i), curveArea);
            if (juce::Point<float> (px, py).getDistanceFrom (p.toFloat()) <= radius)
                return i;
        }
        return -1;
    }

    /** The track's automation mode: plain in Read, lit while it would write. */
    static void drawAutomationModeButton (juce::Graphics& g, juce::Rectangle<int> r, tracktion::AutomationMode mode)
    {
        const auto colour = mode == tracktion::AutomationMode::write ? Theme::recordRed : Theme::meterYellow;
        paintLetterButton (g, r, AudioEngineManager::automationModeName (mode),
                           mode != tracktion::AutomationMode::read, colour);
    }

    void addAutomationModeItems (juce::PopupMenu& menu, tracktion::Track& track, int firstID)
    {
        using M = tracktion::AutomationMode;
        const auto current = audioEngine.getTrackAutomationMode (&track);
        const std::pair<M, const char*> modes[] = {
            { M::read,  "Read: play the automation back" },
            { M::touch, "Touch: write while a control is held" },
            { M::latch, "Latch: write from the first move until stop" },
            { M::write, "Write: write the lanes from play until stop" } };

        for (int i = 0; i < 4; ++i)
            menu.addItem (firstID + i, modes[i].second, true, modes[i].first == current);
    }

    static tracktion::AutomationMode automationModeForItem (int index)
    {
        using M = tracktion::AutomationMode;
        const M modes[] = { M::read, M::touch, M::latch, M::write };
        return modes[juce::jlimit (0, 3, index)];
    }

    void showAutomationModeMenu (tracktion::Track& track, juce::Rectangle<int> screenArea)
    {
        juce::PopupMenu menu;
        menu.addSectionHeader ("Automation Mode");
        addAutomationModeItems (menu, track, 1);

        juce::Component::SafePointer<Timeline> safe (this);
        const auto trackID = track.itemID;
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea),
            [safe, trackID] (int chosen)
            {
                if (safe == nullptr || chosen < 1 || chosen > 4)
                    return;
                if (auto* t = tracktion::findTrackForID (safe->audioEngine.getEdit(), trackID))
                {
                    safe->audioEngine.setTrackAutomationMode (t, automationModeForItem (chosen - 1));
                    safe->repaint();
                }
            });
    }

    /** The parameter chooser of a lane: the track's volume and pan, then a
        submenu per send and plugin. Parameters with automation are marked. */
    void showAutomationParamMenu (tracktion::Track& track, int laneIndex, juce::Rectangle<int> screenArea)
    {
        const auto lanes = AutomationLanes::get (track);
        if (laneIndex < 0 || laneIndex >= (int) lanes.size())
            return;

        const auto current = lanes[(size_t) laneIndex].param;
        const auto automated = audioEngine.getAutomatedParamKeys (&track);
        const auto marker = juce::String::fromUTF8 ("  \xe2\x80\xa2");   // bullet

        juce::PopupMenu menu;
        juce::StringArray keys;   // item ID - 1

        auto addParam = [&] (juce::PopupMenu& m, const juce::String& key, const juce::String& name)
        {
            keys.add (key);
            m.addItem (keys.size(), automated.contains (key) ? name + marker : name, true, key == current);
        };

        for (auto& group : audioEngine.getAutomationParamGroups (&track))
        {
            if (group.name.isEmpty())
            {
                for (auto* p : group.params)
                {
                    const auto key = audioEngine.getAutomationParamKey (&track, p);
                    addParam (menu, key, audioEngine.getAutomationParamName (&track, key));
                }
                menu.addSeparator();
                continue;
            }

            juce::PopupMenu sub;
            bool hasCurrent = false, hasAutomated = false;
            for (auto* p : group.params)
            {
                const auto key = audioEngine.getAutomationParamKey (&track, p);
                hasCurrent   = hasCurrent   || key == current;
                hasAutomated = hasAutomated || automated.contains (key);
                addParam (sub, key, p->getParameterName());
            }
            menu.addSubMenu (hasAutomated ? group.name + marker : group.name, sub, true, nullptr, hasCurrent);
        }

        constexpr int kShowAutomated = 1000000, kRemoveLane = 1000001, kHideLanes = 1000002,
                      kThin = 1000003, kClear = 1000004;
        auto* currentParam = audioEngine.findAutomationParam (&track, current);
        const int numPoints = currentParam != nullptr ? currentParam->getCurve().getNumPoints() : 0;
        menu.addSeparator();
        menu.addItem (kThin, "Thin Automation", numPoints > 2);
        menu.addItem (kClear, "Clear Automation", numPoints > 0);
        menu.addSeparator();
        menu.addItem (kShowAutomated, "Show Automated Parameters");
        menu.addItem (kRemoveLane, "Remove Lane");
        menu.addItem (kHideLanes, "Hide Automation Lanes");

        juce::Component::SafePointer<Timeline> safe (this);
        const auto trackID = track.itemID;
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea),
            [safe, trackID, laneIndex, keys] (int chosen)
            {
                if (safe == nullptr || chosen == 0)
                    return;
                auto* t = tracktion::findTrackForID (safe->audioEngine.getEdit(), trackID);
                if (t == nullptr)
                    return;

                if (chosen == kThin || chosen == kClear)
                {
                    const auto lanes = AutomationLanes::get (*t);
                    if (laneIndex < (int) lanes.size())
                        if (auto* p = safe->audioEngine.findAutomationParam (t, lanes[(size_t) laneIndex].param))
                        {
                            if (chosen == kThin) safe->audioEngine.thinAutomation (*p);
                            else                 safe->audioEngine.clearAutomation (*p);
                        }
                    safe->repaint();
                }
                else if (chosen == kShowAutomated) safe->showAutomatedParameters (*t);
                else if (chosen == kHideLanes)     safe->hideAutomationLanes (*t);
                else if (chosen == kRemoveLane)
                {
                    AutomationLanes::remove (*t, laneIndex);
                    safe->automationLanesChanged();
                }
                else if (chosen >= 1 && chosen <= keys.size())
                {
                    AutomationLanes::setParam (*t, laneIndex, keys[chosen - 1]);
                    safe->automationLanesChanged();
                }
            });
    }

    bool handleAutomationMouseDown (const juce::MouseEvent& e)
    {
        const int targetY = e.y - rulerH() + scrollY;

        for (auto& row : getVisibleRows())
        {
            if (targetY < row.y || targetY >= row.y + row.height)
                continue;

            auto* track = row.track;
            for (auto& lane : getAutoLaneLayouts (track, rulerH() + row.y - scrollY))
            {
                if (e.y < lane.top || e.y >= lane.top + lane.height)
                    continue;

                if (e.x < kHeaderWidth)
                {
                    const auto header = getAutoLaneHeader (lane.top, lane.height);
                    if (e.mods.isPopupMenu() || header.param.contains (e.getPosition()))
                    {
                        showAutomationParamMenu (*track, lane.index, localAreaToGlobal (header.param));
                    }
                    else if (header.add.contains (e.getPosition()))
                    {
                        AutomationLanes::add (*track, nextAutomationParamFor (*track), lane.index + 1);
                        automationLanesChanged();
                    }
                    else if (header.remove.contains (e.getPosition()))
                    {
                        AutomationLanes::remove (*track, lane.index);
                        automationLanesChanged();
                    }
                    return true; // other clicks in a lane header do nothing
                }

                auto curveArea = getAutomationCurveArea (lane);
                if (! curveArea.contains (e.getPosition()))
                    return true;

                auto* param = audioEngine.findAutomationParam (track, lane.param);
                if (param == nullptr)
                    return true;

                auto& curve = param->getCurve();
                int hit = hitTestAutomationPoint (param, curveArea, e.getPosition());

                if (e.mods.isPopupMenu())
                {
                    if (hit >= 0)
                    {
                        curve.removePoint (hit);
                        repaint();
                    }
                    return true;
                }

                if (activeTool == EditTool::erase)
                {
                    if (hit >= 0)
                    {
                        Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Erase Automation Point");
                        curve.removePoint (hit);
                        repaint();
                    }
                    return true;
                }

                if (activeTool == EditTool::draw)
                {
                    Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Draw Automation");
                    drawingAutomation = true;
                    drawLastX = e.x;
                }

                if (hit < 0)
                {
                    // Extend the volume range before storing the point value.
                    if (autoScaleFor (param) == AutoScale::volume)
                        audioEngine.ensureVolumeRange (track);
                    float val = yToValue (param, (float) e.y, curveArea);
                    auto t = tracktion::TimePosition::fromSeconds (juce::jmax (0.0, xToTime ((float) e.x)));
                    hit = curve.addPoint (t, val, 0.0f);
                }

                // Not a gesture on the parameter: editing the curve must not
                // start a Touch or Latch pass while playing.
                automationGestureActive = true;
                draggingParam     = param;
                draggingPointIdx  = hit;
                draggingCurveArea = curveArea;
                automationDragStartY   = e.y;
                automationDragStartVal = curve.getPointValue (hit);
                repaint();
                return true;
            }

            return false; // the track's own lane
        }

        return false;
    }

    void mouseDown(const juce::MouseEvent& e) override
    {
        snapEnabled  = (bool)   projectData.getProjectTree().getProperty (IDs::snapEnabled,  true);
        snapInterval = (double) projectData.getProjectTree().getProperty (IDs::snapInterval, 1.0);
        // Footer / vertical scrollbar  -  don't interfere.
        if (e.y >= laneBottom() || e.x >= getWidth() - kVScrollW) return;

        // A lane's bottom edge in the header column: resize the track (and
        // the other selected tracks when it is selected).
        if (! e.mods.isPopupMenu())
        {
            int edgeLane = -1;
            if (auto* edgeTrack = getResizeEdgeAt (e.getPosition(), edgeLane))
            {
                resizeTrack    = edgeTrack;
                resizeAutoLane = edgeLane;
                resizeStartY   = e.y;
                if (edgeLane >= 0)
                {
                    resizeGroup  = { edgeTrack };
                    resizeStartH = AutomationLanes::get (*edgeTrack)[(size_t) edgeLane].height;
                }
                else
                {
                    resizeGroup  = getResizeGroup (edgeTrack);
                    resizeStartH = getStoredLaneHeight (edgeTrack);
                }
                return;
            }
        }

        if (activeTool == EditTool::comp)
        {
            auto rows = getVisibleRows();
            int targetY = e.y - rulerH() + scrollY;
            for (auto& row : rows)
            {
                if (targetY >= row.y && targetY < row.y + row.height)
                {
                    if (auto* audio = dynamic_cast<tracktion::AudioTrack*> (row.track))
                    {
                        juce::Array<double> laneEndTimes;
                        for (auto* clip : audio->getClips())
                        {
                            double startT = clip->getPosition().getStart().inSeconds();
                            double endT   = clip->getPosition().getEnd().inSeconds();
                            int laneIdx = 0;
                            while (laneIdx < laneEndTimes.size() && laneEndTimes[laneIdx] > startT) laneIdx++;
                            if (laneIdx == laneEndTimes.size()) laneEndTimes.add (endT);
                            else laneEndTimes.set (laneIdx, endT);

                            float laneH = (float) (getLaneHeight (row.track) - 10) / (float) juce::jmax (1, laneEndTimes.size());
                            float clipY = (float) row.y + 5.0f + (float) laneIdx * laneH;
                            float screenY = (float) rulerH() + clipY - (float) scrollY;
                            juce::Rectangle<float> cb (timeToX (startT), screenY, (float) (endT - startT) * pxPerSec, laneH - 2.0f);
                            
                            if (cb.contains (e.position.toFloat()))
                            {
                                for (auto* other : audio->getClips())
                                    if (other->getPosition().time.overlaps (clip->getPosition().time))
                                        other->setMuted (other != clip);
                                repaint();
                                return;
                            }
                        }
                    }
                }
            }
            return;
        }

        // + Audio / + MIDI / + Folder bar
        if (e.y < kHeaderBarH && e.x < kHeaderWidth)
        {
            if (addTrackBtn.contains(e.getPosition()))  { if (onAddTrack)  onAddTrack();  return; }
            if (addMidiTrackBtn.contains(e.getPosition())) { if (onAddMidiTrack) onAddMidiTrack(); return; }
            if (addFolderBtn.contains(e.getPosition())) { if (onAddFolder) onAddFolder(); return; }
            return;
        }

        // Ruler -> seek / loop / markers
        if (e.y < rulerH()) {
            if (chordLaneArea().contains (e.getPosition()))
            {
                trackNameEditor.setVisible (false);
                cancelRulerValueEdit();
                chords.mouseDown (e);
                dragMode = DragMode::chordLane;
                return;
            }

            if (tempoLaneArea().contains (e.getPosition()))
            {
                const int tempoIndex = getTempoNodeAt (e.getPosition());
                if (tempoIndex >= 0)
                {
                    selectedTempoIndex = tempoIndex;
                    if (e.mods.isPopupMenu())
                    {
                        audioEngine.removeTempoAtIndex (tempoIndex);
                        selectedTempoIndex = -1;
                        repaint();
                        return;
                    }

                    dragMode = DragMode::tempoNode;
                    tempoDragStartBpm = audioEngine.getTempoBpm (tempoIndex);
                    tempoDragStartY = e.y;
                    repaint();
                    return;
                }

                return;
            }

            if (timeSigLaneArea().contains (e.getPosition()))
            {
                if (const int key = getKeyFlagAt (e.getPosition()); key >= 0)
                {
                    draggingKey = key;
                    keyDragged = false;
                    if (e.mods.isPopupMenu())
                        showKeyMenuAt (0.0, key);
                    else
                        dragMode = DragMode::keyChange;
                    return;
                }

                const int timeSigIndex = getTimeSigNodeAt (e.getPosition());
                if (timeSigIndex >= 0)
                {
                    selectedTimeSigIndex = timeSigIndex;
                    selectedTempoIndex = -1;

                    if (e.mods.isPopupMenu())
                    {
                        if (timeSigIndex > 0)
                            audioEngine.removeTimeSigAtIndex (timeSigIndex);
                        selectedTimeSigIndex = -1;
                        repaint();
                        return;
                    }

                    dragMode = DragMode::timeSigNode;
                    repaint();
                    return;
                }

                if (e.mods.isPopupMenu())
                {
                    showTimeSigMenuAt (getBarStartBeatForX ((float) e.x));
                    return;
                }

                return;
            }

            auto& transport = audioEngine.getEdit().getTransport();
            auto loopRange = transport.getLoopRange();

            if (const auto part = getLoopPartAt (e.getPosition()); part != DragMode::none && ! e.mods.isPopupMenu()
                                                                   && ! e.mods.isAltDown() && ! e.mods.isShiftDown())
            {
                dragMode = part;
                loopGrabOffset = xToTime ((float) e.x) - loopRange.getStart().inSeconds();
                return;
            }

            // Markers come before the rest of the ruler (they are on top)
            if (auto* mt = audioEngine.getEdit().getMarkerTrack())
            {
                auto clips = mt->getClips();
                for (auto* clip : clips)
                {
                    if (auto* marker = dynamic_cast<tracktion::MarkerClip*> (clip);
                        marker != nullptr && ! (bool) marker->state.getProperty (IDs::chordMarker, false))
                    {
                        float mx = timeToX (marker->getPosition().getStart().inSeconds());
                        if (std::abs (e.x - mx) < 10.0f) {
                            if (e.mods.isRightButtonDown()) {
                                marker->removeFromParent();
                                repaint();
                                return;
                            }
                            dragMode = DragMode::marker;
                            draggingMarker = marker;
                            return;
                        }
                    }
                }
            }

            if (e.mods.isAltDown()) {
                double t = xToTime ((float) e.x);
                if (snapEnabled) {
                    auto& ts = audioEngine.getEdit().tempoSequence;
                    auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (t));
                    double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                    t = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
                }
                transport.setLoopRange ({ tracktion::TimePosition::fromSeconds (t), tracktion::TimePosition::fromSeconds (t + 0.1) });
                dragMode = DragMode::loopEnd;
                repaint();
                return;
            }

            if (e.mods.isShiftDown()) {
                if (auto* mt = audioEngine.getEdit().getMarkerTrack()) {
                    double t = xToTime ((float) e.x);
                    if (snapEnabled) {
                        auto& ts = audioEngine.getEdit().tempoSequence;
                        auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (t));
                        double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                        t = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
                    }
                    juce::String name = juce::String ("Marker ") + juce::String (mt->getClips().size() - (int) audioEngine.getChords().size() + 1);
                    mt->insertNewClip (tracktion::TrackItem::Type::marker, name, { tracktion::TimePosition::fromSeconds (t), tracktion::TimePosition::fromSeconds (t + 1.0) }, nullptr);
                    repaint();
                }
                return;
            }

            if (beatRulerArea().contains (e.getPosition()))
            {
                audioEngine.setTransportPosition (juce::jmax (0.0, xToTime ((float) e.x)));
                repaint();
            }
            return;
        }

        if (handleAutomationMouseDown (e))
            return;

        if (e.x < kHeaderWidth)
        {
            int targetY = e.y - rulerH() + scrollY;
            auto rows = getVisibleRows();
            
            for (int i = 0; i < rows.size(); ++i)
            {
                auto& row = rows.getReference (i);
                if (targetY >= row.y && targetY < row.y + row.height)
                {
                    const int rowTop = rulerH() + row.y - scrollY;
                    const auto layout = getHeaderLayout (rowTop, getLaneHeight (row.track), row.indent);
                    auto* clickedTrack = row.track;
                    auto* folder = dynamic_cast<tracktion::FolderTrack*> (row.track);

                    // Chevron hit test for folders
                    if (folder != nullptr)
                    {
                        // A little wider than drawn: it is small.
                        if (layout.chevron.expanded (3).contains (e.getPosition()))
                        {
                            juce::String fid = folder->itemID.toString();
                            if (collapsedFolders.contains (fid)) collapsedFolders.removeString (fid);
                            else                                  collapsedFolders.add (fid);
                            updateScrollBar();
                            repaint();
                            return;
                        }
                    }

                    // Right-click  -  context menu.
                    if (e.mods.isPopupMenu())
                    {
                        showTrackContextMenu (clickedTrack, e.getScreenPosition());
                        return;
                    }

                    // M / S / R / A hits - use cached button bounds
                    auto trackId = clickedTrack->itemID.toString();
                    auto it = trackButtonCache.find(trackId);
                    if (it != trackButtonCache.end())
                    {
                        auto& btns = it->second;
                        if (btns.m.contains(e.getPosition())) {
                            audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::mute, clickedTrack, getCommandTracks (clickedTrack)); repaint(); return;
                        }
                        if (btns.s.contains(e.getPosition())) {
                            audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::solo, clickedTrack, getCommandTracks (clickedTrack)); repaint(); return;
                        }
                        if (btns.r.contains(e.getPosition())) {
                            audioEngine.toggleTracks (AudioEngineManager::TrackSwitch::arm, clickedTrack, getCommandTracks (clickedTrack));
                            repaint();
                            return;
                        }
                        if (btns.a.contains(e.getPosition())) {
                            if (AutomationLanes::isShown (*clickedTrack)) hideAutomationLanes (*clickedTrack);
                            else                                          showAutomationLane (*clickedTrack);
                            return;
                        }
                    }

                    if (layout.mode.contains (e.getPosition()))
                    {
                        showAutomationModeMenu (*clickedTrack, localAreaToGlobal (layout.mode));
                        return;
                    }

                    // FX hit.
                    if (layout.fx.contains (e.getPosition()))
                    {
                        auto* w = new PluginManagerWindow (clickedTrack, audioEngine);
                        w->toFront(true);
                        return;
                    }

                    // One of several selected tracks: they stay selected, so that all can be
                    // dragged. A click without a drag selects this one alone (mouseUp).
                    selectOnMouseUp = selectedIds.size() > 1 && selectedIds.contains (clickedTrack->itemID.toString())
                                        && ! e.mods.isCommandDown() && ! e.mods.isShiftDown();
                    if (! selectOnMouseUp && ! selectClickedTrack (*clickedTrack, e.mods))
                        return;   // taken out of the selection: nothing to drag

                    dragging             = true;
                    dragSourceTrack      = clickedTrack;
                    dropInsertBeforeRowIdx = -1;
                    dropFolderTarget     = nullptr;
                    dropFolderAsFirstChild = false;
                    dropDetachToTopLevel = false;
                    dropPreviewY         = -1;
                    repaint();
                    return;
                }
            }
            
            selectedIds.clearQuick();
            if (onSelectionChanged) onSelectionChanged({});
            if (onTrackSelected)    onTrackSelected(nullptr);
            repaint();
            return;
        }

        if (activeTool == EditTool::razor)
        {
            if (auto* clip = getClipAt(e.getPosition()))
            {
                if (isClipTrackFrozenOrFreezing (audioEngine, clip))
                    return;

                if (auto* ct = clip->getClipTrack())
                {
                    double t = xToTime ((float) e.x);
                    if (snapEnabled)
                    {
                        auto& ts = audioEngine.getEdit().tempoSequence;
                        auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (t));
                        double snappedBeats = std::round (beats.inBeats() / snapInterval) * snapInterval;
                        t = ts.toTime (tracktion::BeatPosition::fromBeats (snappedBeats)).inSeconds();
                    }
                    ct->splitClip (*clip, tracktion::TimePosition::fromSeconds (t));
                    repaint();
                }
            }
            return;
        }

        if (! e.mods.isPopupMenu())
        {
            if (activeTool == EditTool::erase || activeTool == EditTool::mute)
            {
                if (auto* clip = getClipAt (e.getPosition()))
                {
                    const bool erase = activeTool == EditTool::erase;
                    Aerion::UndoStep::begin (audioEngine.getUndoManager(), erase ? "Erase Clips" : "Mute Clips");
                    muteToolState = ! clip->isMuted();
                    applyClipTool (e.getPosition());
                    // Dragging goes on to the next clips; not while rippling, where
                    // the next clip slides under the mouse by itself.
                    toolGesture = ! (erase && rippleEdit);
                }
                return;
            }

            if (activeTool == EditTool::draw && getClipAt (e.getPosition()) == nullptr)
            {
                beginDrawingClip (e.getPosition());
                return;
            }
        }

        if (auto* clickedWave = dynamic_cast<tracktion::WaveAudioClip*> (getClipAt (e.getPosition()));
            clickedWave != nullptr
            && ! e.mods.isCommandDown()
            && ! isClipTrackFrozenOrFreezing (audioEngine, clickedWave))
        {
            const auto cb = getWaveClipBodyBounds (*clickedWave);

            if (ClipGainEnvelope::isShown (*clickedWave))
            {
                const auto envArea = clipGainCurveArea (cb);
                const int hitPt = hitTestClipGainPoint (*clickedWave, envArea, e.getPosition());
                if (hitPt >= 0)
                {
                    if (! isClipSelected (clickedWave))
                        setSelectedClip (clickedWave, false);

                    if (e.mods.isPopupMenu())
                    {
                        Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Remove Clip Gain Point");
                        ClipGainEnvelope::removePoint (*clickedWave, hitPt, &audioEngine.getUndoManager());
                        dragMode = DragMode::none;
                        repaint();
                        return;
                    }

                    const auto pts = ClipGainEnvelope::getPoints (*clickedWave);
                    Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Edit Clip Gain Envelope");
                    draggingGainEnvClipID   = clickedWave->itemID;
                    draggingGainEnvPointIdx = hitPt;
                    gainEnvDragStartY       = e.y;
                    gainEnvDragStartDb      = hitPt < (int) pts.size() ? pts[(size_t) hitPt].db : 0.0f;
                    dragMode = DragMode::clipGainPoint;
                    repaint();
                    return;
                }
            }

            if (clickedWave->getWarpTime())
            {
                const int hitMarker = hitTestWarpMarker (*clickedWave, cb, e.getPosition());
                if (hitMarker >= 0)
                {
                    if (! isClipSelected (clickedWave))
                        setSelectedClip (clickedWave, false);

                    if (e.mods.isPopupMenu() || e.mods.isAltDown())
                    {
                        audioEngine.removeClipWarpMarker (*clickedWave, hitMarker);
                        dragMode = DragMode::none;
                        repaint();
                        return;
                    }

                    Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Move Warp Marker");
                    draggingWarpClipID    = clickedWave->itemID;
                    draggingWarpMarkerIdx = hitMarker;
                    dragMode = DragMode::warpMarker;
                    repaint();
                    return;
                }
            }
        }

        if (e.mods.isPopupMenu())
        {
            if (auto* clicked = getClipAt (e.getPosition()))
            {
                if (! isClipSelected (clicked))
                {
                    setSelectedClip (clicked, false);
                }
                else if (clicked != selectedClip)
                {
                    if (selectedClip != nullptr)
                        extraSelectedClipIDs.insert (selectedClip->itemID);
                    setSelectedClip (clicked, true);
                }
                dragMode = DragMode::none;
                repaint();

                if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (clicked))
                    showAudioClipContextMenu (*wave, e.getScreenPosition());
                else
                    showClipContextMenu (*clicked, e.getScreenPosition());
                return;
            }

            if (audioEngine.hasCopiedClips() && e.x >= kHeaderWidth && e.y >= rulerH() && e.y < laneBottom())
            {
                const int targetY = e.y - rulerH() + scrollY;
                for (const auto& row : getVisibleRows())
                {
                    if (targetY >= row.y && targetY < row.y + row.height)
                    {
                        if (auto* ct = dynamic_cast<tracktion::ClipTrack*> (row.track))
                        {
                            double pasteTime = juce::jmax (0.0, xToTime ((float) e.x));
                            if (snapEnabled)
                            {
                                auto& ts = audioEngine.getEdit().tempoSequence;
                                const auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (pasteTime));
                                const double snapped = std::round (beats.inBeats() / snapInterval) * snapInterval;
                                pasteTime = ts.toTime (tracktion::BeatPosition::fromBeats (snapped)).inSeconds();
                            }

                            const bool editable = ! isClipTrackFrozenOrFreezing (audioEngine, nullptr)
                                               && ! audioEngine.isTrackFreezing (ct)
                                               && (dynamic_cast<tracktion::AudioTrack*> (ct) == nullptr
                                                   || ! audioEngine.isTrackFrozen (dynamic_cast<tracktion::AudioTrack*> (ct)));
                            juce::PopupMenu m;
                            m.addItem (1, "Paste" + audioEngine.getKeymap().menuHint ("clip.paste"), editable);
                            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                                [safe = juce::Component::SafePointer<Timeline> (this), trackId = ct->itemID, pasteTime] (int r)
                                {
                                    if (safe == nullptr || r != 1)
                                        return;
                                    if (auto* dst = tracktion::findTrackForID (safe->audioEngine.getEdit(), trackId))
                                    {
                                        safe->setSelectedClips (safe->audioEngine.pasteClips (dst, pasteTime));
                                        safe->requestTimelineRefresh (false);
                                    }
                                });
                            return;
                        }
                        break;
                    }
                }
            }
        }

        auto* clicked = getClipAt (e.getPosition());
        if (e.mods.isCommandDown() && clicked != nullptr)
        {
            toggleClipInSelection (clicked);
            dragMode = DragMode::none;
            repaint();
            return;
        }

        clickedInGroup = {};
        if (clicked == nullptr && activeTool == EditTool::select && ! e.mods.isPopupMenu())
        {
            // Empty space: draw a box over clips. Shift or Ctrl / Cmd adds to the selection.
            const bool add = e.mods.isShiftDown() || e.mods.isCommandDown();
            if (! add)
                setSelectedClip (nullptr, false);
            marqueeBase = add ? getSelectedClips() : juce::Array<tracktion::Clip*>();
            marqueeBox  = {};
            marqueeTime = xToTime ((float) e.x);
            marqueeY    = e.y - laneTop() + scrollY;
            dragMode    = DragMode::marquee;
            repaint();
            return;
        }

        if (clicked != nullptr && isClipSelected (clicked) && ! extraSelectedClipIDs.empty())
        {
            clickedInGroup = clicked->itemID;
            if (clicked != selectedClip)
            {
                if (selectedClip != nullptr)
                    extraSelectedClipIDs.insert (selectedClip->itemID);
                setSelectedClip (clicked, true);
            }
        }
        else
        {
            setSelectedClip (clicked, false);
        }

        if (selectedClip)
        {
            dragOffset = selectedClip->getPosition().getStart().inSeconds() - xToTime((float)e.x);

            // Use the same decision as hover so the UI feels "smart tool" consistent.
            dragMode = isClipTrackFrozenOrFreezing (audioEngine, selectedClip)
                ? DragMode::none
                : getSmartToolDragModeFor (*selectedClip, e.getPosition());

            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (selectedClip))
            {
                if (dragMode == DragMode::fadeLeft)
                    dragStartVal = wave->getFadeIn().inSeconds();
                else if (dragMode == DragMode::fadeRight)
                    dragStartVal = wave->getFadeOut().inSeconds();
            }

            // Where the clip was, so its automation can follow the move (mouseUp).
            clipMoveStartRange = selectedClip->getPosition().time;
            movingClips.clear();
            if (dragMode == DragMode::move)
            {
                beginMovingClips();
                copyOnMove = e.mods.isAltDown();
            }
            repaint();
        }
        else
        {
            if (! e.mods.isPopupMenu() && Aerion::Behaviour::is ("click.empty", "playhead"))
                audioEngine.setTransportPosition (snappedTimeAt ((float) e.x));
            dragMode = DragMode::none;
        }
    }

    /** The time under `x`, on the grid if clips snap to it. */
    double snappedTimeAt (float x)
    {
        const double t = juce::jmax (0.0, xToTime (x));
        if (! snapEnabled || snapInterval <= 0.0) return t;
        auto& ts = audioEngine.getEdit().tempoSequence;
        const double beats = ts.toBeats (tracktion::TimePosition::fromSeconds (t)).inBeats();
        return ts.toTime (tracktion::BeatPosition::fromBeats (std::round (beats / snapInterval) * snapInterval)).inSeconds();
    }

    // -- Draw, Erase and Mute tools -------------------------------------------

    /** Erase or Mute: applies to the clip under the mouse. */
    void applyClipTool (juce::Point<int> p)
    {
        auto* clip = getClipAt (p);
        if (clip == nullptr || isClipTrackFrozenOrFreezing (audioEngine, clip))
            return;

        if (activeTool == EditTool::mute)
        {
            if (clip->isMuted() != muteToolState)
                clip->setMuted (muteToolState);
        }
        else
        {
            if (isClipSelected (clip))
                clearSelectedClip();
            if (rippleEdit)
                audioEngine.rippleDelete ({ clip });
            else
                clip->removeFromParent();
        }
        repaint();
    }

    /** Draw, on an empty part of a MIDI track: a new clip, sized by dragging,
        or a bar long after a click. */
    void beginDrawingClip (juce::Point<int> p)
    {
        dragMode = DragMode::none;
        const int targetY = p.y - rulerH() + scrollY;
        for (auto& row : getVisibleRows())
        {
            auto* track = dynamic_cast<tracktion::AudioTrack*> (row.track);
            if (targetY < row.y || targetY >= row.y + getLaneHeight (row.track) || track == nullptr
                || ! (bool) track->state.getProperty (IDs::isMidiTrack, false)
                || audioEngine.isTrackFrozen (track) || audioEngine.isTrackFreezing (track))
                continue;

            auto& ts = audioEngine.getEdit().tempoSequence;
            const double step = drawStep();
            const double raw  = ts.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, xToTime ((float) p.x)))).inBeats();
            const auto start  = tracktion::BeatPosition::fromBeats (snapEnabled ? std::floor (raw / step + 1.0e-6) * step : raw);
            const tracktion::TimeRange range (ts.toTime (start), ts.toTime (start + tracktion::BeatDuration::fromBeats (step)));

            Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Draw MIDI Clip");
            if (auto clip = track->insertMIDIClip (range, nullptr))
            {
                setSelectedClip (clip.get(), false);
                clipMoveStartRange = range;
                drawingClip = true;
                drawLastX = p.x;
                dragMode = DragMode::trimRight;
            }
            repaint();
            return;
        }
    }

    double drawStep() const   { return snapEnabled && snapInterval > 0.0 ? snapInterval : 0.25; }

    /** A click with Draw makes a bar, up to the next clip. */
    void finishDrawingClip (int x)
    {
        if (selectedClip == nullptr || std::abs (x - drawLastX) >= 4)
            return;
        auto& ts = audioEngine.getEdit().tempoSequence;
        const auto start = selectedClip->getPosition().getStart();
        auto end = ts.toTime (ts.toBeats (start) + tracktion::BeatDuration::fromBeats (
                                  (double) juce::jmax (1, (int) ts.getTimeSigAt (start).numerator)));
        if (auto* track = selectedClip->getClipTrack())
            for (auto* other : track->getClips())
                if (other != selectedClip && other->getPosition().getStart() > start)
                    end = juce::jmin (end, other->getPosition().getStart());
        selectedClip->setLength (end - start, true);
    }

    /** Draw, in an automation lane: the curve follows the mouse, replacing the
        points it passes. */
    void drawAutomationTo (juce::Point<int> p)
    {
        if (std::abs (p.x - drawLastX) < 4)
            return;
        auto& curve = draggingParam->getCurve();
        const double from = juce::jmax (0.0, xToTime ((float) drawLastX));
        const double to   = juce::jmax (0.0, xToTime ((float) p.x));
        const double low  = to > from ? from + 1.0e-4 : to - 1.0e-4;
        const double high = to > from ? to + 1.0e-4   : from - 1.0e-4;
        for (int i = curve.getNumPoints(); --i >= 0;)
            if (const double t = curve.getPointTime (i).inSeconds(); t > low && t < high)
                curve.removePoint (i);
        curve.addPoint (tracktion::TimePosition::fromSeconds (to),
                        yToValue (draggingParam, (float) juce::jlimit (draggingCurveArea.getY(), draggingCurveArea.getBottom(), p.y),
                                  draggingCurveArea), 0.0f);
        drawLastX = p.x;
        repaint();
    }

    /** A clip's name, or how many clips the menu's commands apply to. */
    juce::String menuTitle (tracktion::Clip& clip) const
    {
        const int n = getCommandClips (clip.itemID).size();
        return n > 1 ? juce::String (n) + " clips" : clip.getName();
    }

    void showAudioClipContextMenu (tracktion::WaveAudioClip& clip, juce::Point<int> screenPos)
    {
        auto& km = audioEngine.getKeymap();
        const bool editable = ! isClipTrackFrozenOrFreezing (audioEngine, &clip);
        const float gainDb  = clip.getGainDB();

        juce::PopupMenu gainMenu;
        gainMenu.addItem (10, "+3 dB",  editable);
        gainMenu.addItem (11, "+1 dB",  editable);
        gainMenu.addItem (12, "-1 dB",  editable);
        gainMenu.addItem (13, "-3 dB",  editable);
        gainMenu.addSeparator();
        TargetCommands::addItem (gainMenu, km, "clip.setGain", "Set Gain...", editable);
        gainMenu.addItem (15, "Reset to 0 dB", editable && gainDb != 0.0f);

        const float pitchSt     = clip.getPitchChange();
        const double speedRatio = clip.getSpeedRatio();
        const bool followTempo  = clip.getAutoTempo();

        juce::PopupMenu pitchMenu;
        pitchMenu.addItem (40, "+12 st (+1 octave)", editable);
        pitchMenu.addItem (41, "+7 st",              editable);
        pitchMenu.addItem (42, "+1 st",              editable);
        pitchMenu.addItem (43, "-1 st",              editable);
        pitchMenu.addItem (44, "-7 st",              editable);
        pitchMenu.addItem (45, "-12 st (-1 octave)", editable);
        pitchMenu.addSeparator();
        TargetCommands::addItem (pitchMenu, km, "clip.setPitch", "Set Pitch...", editable);
        pitchMenu.addItem (47, "Reset to 0 st",      editable && std::abs (pitchSt) > 1.0e-4f);

        juce::PopupMenu speedMenu;
        const bool speedEditable = editable && ! followTempo;
        speedMenu.addItem (50, "0.50x (Half speed)",   speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 0.5));
        speedMenu.addItem (51, "0.75x",                speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 0.75));
        speedMenu.addItem (52, "1.00x (Normal)",       speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 1.0));
        speedMenu.addItem (53, "1.25x",                speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 1.25));
        speedMenu.addItem (54, "1.50x",                speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 1.5));
        speedMenu.addItem (55, "2.00x (Double speed)", speedEditable, ! followTempo && juce::approximatelyEqual (speedRatio, 2.0));
        speedMenu.addSeparator();
        TargetCommands::addItem (speedMenu, km, "clip.setSpeed", "Set Speed...", speedEditable);

        juce::PopupMenu m;
        m.addSectionHeader (menuTitle (clip));
        m.addItem (30, "Cut"       + km.menuHint ("clip.cut"),       editable);
        m.addItem (31, "Copy"      + km.menuHint ("clip.copy"),      true);
        m.addItem (32, "Paste"     + km.menuHint ("clip.paste"),     editable && audioEngine.hasCopiedClips());
        m.addItem (33, "Duplicate" + km.menuHint ("clip.duplicate"), editable);
        if (getCommandClips (clip.itemID).size() > 1)
            TargetCommands::addItem (m, km, "clip.join", "Join Clips", audioEngine.canJoinClips (getCommandClips (clip.itemID)));
        m.addItem (34, "Delete"    + km.menuHint ("clip.delete"),    editable);
        m.addSeparator();
        m.addSubMenu ("Clip Gain (" + juce::String (gainDb, 1) + " dB)", gainMenu, editable);
        auto command = [&] (const char* id, const juce::String& text)
        {
            TargetCommands::addItem (m, km, id, text, editable && TargetCommands::canRun (id, clip), TargetCommands::isOn (id, clip));
        };
        command ("clip.gainEnvelope",      "Show Gain Envelope");
        command ("clip.clearGainEnvelope", "Clear Gain Envelope");
        command ("clip.normalise",         "Normalise");
        command ("clip.reverse",           "Reverse");
        command ("clip.mute",              "Mute Clip");   // Separate Stems mutes the source clip
        m.addSeparator();
        command ("clip.followTempo", "Follow Tempo");
        command ("clip.warp",        "Warp Audio");
        command ("clip.resetWarp",   "Reset Warp Markers");
        m.addSubMenu (juce::String ("Pitch (") + (pitchSt > 0.0f ? "+" : "") + juce::String (pitchSt, 1) + " st)", pitchMenu, editable);
        command ("clip.editPitch",    "Edit Pitch...");
        command ("clip.correctPitch", "Correct Pitch...");
        command ("clip.pitchEdits",   "Pitch Edits");
        m.addSubMenu ("Speed (" + (followTempo ? juce::String ("Follow Tempo") : juce::String (speedRatio, 2) + "x") + ")", speedMenu, speedEditable);

        juce::PopupMenu analyseMenu;
        analyseMenu.addItem (60, "Detect Tempo" + km.menuHint ("clip.detectTempo"), onAnalyseClip != nullptr);
        analyseMenu.addItem (61, "Detect Key"   + km.menuHint ("clip.detectKey"),   onAnalyseClip != nullptr);
        analyseMenu.addItem (64, "Detect Chords" + km.menuHint ("clip.detectChords"), onAnalyseClip != nullptr);
        if (localAIInstalled)
        {
            analyseMenu.addSeparator();
            analyseMenu.addItem (62, "Convert to MIDI..." + km.menuHint ("clip.convertToMidi"), onAnalyseClip != nullptr);
            analyseMenu.addItem (63, "Separate Stems..." + km.menuHint ("clip.separateStems"), onAnalyseClip != nullptr);
        }
        m.addSeparator();
        m.addSubMenu ("Analyse", analyseMenu);

        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<Timeline> (this), id = clip.itemID] (int result)
            {
                if (safe == nullptr || result == 0)
                    return;

                if (result >= 30 && result <= 34)
                {
                    safe->handleClipEditMenuAction (result, id);
                    return;
                }

                if (result >= 60 && result <= 64)
                {
                    if (auto* c = tracktion::findClipForID (safe->audioEngine.getEdit(), id); c != nullptr && safe->onAnalyseClip)
                        safe->onAnalyseClip (*c, result == 60 ? "clip.detectTempo" : result == 61 ? "clip.detectKey"
                                                  : result == 62 ? "clip.convertToMidi" : result == 63 ? "clip.separateStems"
                                                  : "clip.detectChords");
                    return;
                }

                auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (safe->audioEngine.getEdit(), id));
                if (wave == nullptr || isClipTrackFrozenOrFreezing (safe->audioEngine, wave))
                    return;

                if (const auto command = Aerion::ActionRegistry::actionForMenuId (result); command.isNotEmpty())
                {
                    safe->runClipCommand (command, id);
                    return;
                }

                const std::map<int, float> gains   { { 10, 3.0f }, { 11, 1.0f }, { 12, -1.0f }, { 13, -3.0f } };
                const std::map<int, float> pitches { { 40, 12.0f }, { 41, 7.0f }, { 42, 1.0f }, { 43, -1.0f }, { 44, -7.0f }, { 45, -12.0f } };
                const std::map<int, double> speeds { { 50, 0.5 }, { 51, 0.75 }, { 52, 1.0 }, { 53, 1.25 }, { 54, 1.5 }, { 55, 2.0 } };
                auto& engine = safe->audioEngine;
                if (auto g = gains.find (result); g != gains.end() || result == 15)
                    safe->changeAudioClips (id, "Clip Gain", [&] (auto& w) { w.setGainDB (result == 15 ? 0.0f : w.getGainDB() + g->second); });
                else if (auto p = pitches.find (result); p != pitches.end() || result == 47)
                    safe->changeAudioClips (id, "Clip Pitch", [&] (auto& w) { engine.setClipPitchSemitones (w, result == 47 ? 0.0f : w.getPitchChange() + p->second); });
                else if (auto v = speeds.find (result); v != speeds.end())
                    safe->changeAudioClips (id, "Clip Speed", [&] (auto& w) { if (! w.getAutoTempo()) engine.setClipSpeedRatio (w, v->second); });

                safe->requestTimelineRefresh (false);
            });
    }

public:
    /** The audio clip that clip commands from keys and the Command Palette act
        on, or null when none is selected or its track is frozen. */
    tracktion::WaveAudioClip* getCommandClip() const
    {
        for (auto* c : getSelectedClips())   // the one clicked last comes first
            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (c); wave != nullptr && ! isClipTrackFrozenOrFreezing (audioEngine, wave))
                return wave;
        return nullptr;
    }

    bool canMuteSelectedClips() const
    {
        for (auto* c : getSelectedClips())
            if (! isClipTrackFrozenOrFreezing (audioEngine, c))
                return true;
        return false;
    }

    /** What a command on `clipId` applies to: every selected clip when it is one
        of them, otherwise that clip alone. Not those on frozen tracks. */
    juce::Array<tracktion::Clip*> getCommandClips (tracktion::EditItemID clipId) const
    {
        juce::Array<tracktion::Clip*> clips;
        auto* clip = tracktion::findClipForID (audioEngine.getEdit(), clipId);
        if (clip == nullptr)
            return clips;
        clips.add (clip);
        if (isClipSelected (clip))
            for (auto* c : getSelectedClips())
                clips.addIfNotAlreadyThere (c);
        clips.removeIf ([this] (auto* c) { return isClipTrackFrozenOrFreezing (audioEngine, c); });
        return clips;
    }

    /** Changes every audio clip a command on `clipId` applies to, as one undo step. */
    void changeAudioClips (tracktion::EditItemID clipId, const juce::String& step, const std::function<void (tracktion::WaveAudioClip&)>& change)
    {
        Aerion::UndoStep::begin (audioEngine.getUndoManager(), step);
        const Aerion::UndoStep::Hold oneStep;
        for (auto* c : getCommandClips (clipId))
            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (c))
                change (*wave);
        requestTimelineRefresh (false);
    }

    /** Runs one of TargetCommands::clipIds() on a clip, and on the others
        selected with it. False when the clip is gone, its track is frozen or
        the command does not apply to it. */
    bool runClipCommand (const juce::String& id, tracktion::EditItemID clipId)
    {
        if (id == "clip.mute")
        {
            const auto clips = getCommandClips (clipId);
            if (clips.isEmpty())
                return false;
            const bool mute = ! clips.getFirst()->isMuted();   // all go the way of the one chosen
            Aerion::UndoStep::begin (audioEngine.getUndoManager(), mute ? "Mute Clips" : "Unmute Clips");
            for (auto* c : clips)
                if (c->isMuted() != mute)
                    c->setMuted (mute);
            requestTimelineRefresh (false);
            return true;
        }

        if (id == "clip.join")
        {
            if (onJoinClips) onJoinClips (getCommandClips (clipId));
            return true;
        }

        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), clipId));
        if (wave == nullptr || isClipTrackFrozenOrFreezing (audioEngine, wave) || ! TargetCommands::canRun (id, *wave))
            return false;

        if      (id == "clip.setGain")    askForClipGain (clipId);
        else if (id == "clip.setPitch")   askForClipPitch (clipId);
        else if (id == "clip.setSpeed")   askForClipSpeed (clipId);
        else if (TargetCommands::isPitchCommand (id))   { if (onPitchCommand) onPitchCommand (*wave, id); }
        else if (id == "clip.normalise")
        {
            int failed = 0, all = 0;
            changeAudioClips (clipId, "Normalise", [&] (auto& w) { ++all; failed += audioEngine.normaliseClip (w) ? 0 : 1; });
            if (failed > 0)
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Normalise",
                                                        all == 1 ? juce::String ("This clip is silent, or its audio file can't be read.")
                                                                 : juce::String (failed) + " of " + juce::String (all) + " clips are silent, or their audio files can't be read.");
        }
        else
        {
            const bool was = TargetCommands::isOn (id, *wave);   // a switch goes the same way on all of them
            changeAudioClips (clipId, "Change Clips", [&] (auto& w)
            {
                if (TargetCommands::canRun (id, w) && TargetCommands::isOn (id, w) == was)
                    TargetCommands::run (id, w, audioEngine);
            });
        }

        requestTimelineRefresh (false);
        return true;
    }

public:
    void showClipContextMenu (tracktion::Clip& clip, juce::Point<int> screenPos)
    {
        const bool editable = ! isClipTrackFrozenOrFreezing (audioEngine, &clip);
        auto& km = audioEngine.getKeymap();

        juce::PopupMenu m;
        m.addSectionHeader (menuTitle (clip));
        m.addItem (30, "Cut"       + km.menuHint ("clip.cut"),       editable);
        m.addItem (31, "Copy"      + km.menuHint ("clip.copy"),      true);
        m.addItem (32, "Paste"     + km.menuHint ("clip.paste"),     editable && audioEngine.hasCopiedClips());
        m.addItem (33, "Duplicate" + km.menuHint ("clip.duplicate"), editable);
        if (getCommandClips (clip.itemID).size() > 1)
            TargetCommands::addItem (m, km, "clip.join", "Join Clips", audioEngine.canJoinClips (getCommandClips (clip.itemID)));
        m.addItem (34, "Delete"    + km.menuHint ("clip.delete"),    editable);

        m.addSeparator();
        TargetCommands::addItem (m, km, "clip.mute", "Mute Clip", editable, clip.isMuted());

        if (dynamic_cast<tracktion::MidiClip*> (&clip) != nullptr)
        {
            juce::PopupMenu analyseMenu;
            analyseMenu.addItem (61, "Detect Key" + km.menuHint ("clip.detectKey"), onAnalyseClip != nullptr);
            analyseMenu.addItem (64, "Detect Chords" + km.menuHint ("clip.detectChords"), onAnalyseClip != nullptr);
            m.addSeparator();
            m.addSubMenu ("Analyse", analyseMenu);
        }

        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
            [safe = juce::Component::SafePointer<Timeline> (this), id = clip.itemID] (int result)
            {
                if (safe == nullptr || result == 0)
                    return;
                if (const auto command = Aerion::ActionRegistry::actionForMenuId (result); command.isNotEmpty())
                {
                    safe->runClipCommand (command, id);
                    return;
                }
                if (result == 61 || result == 64)
                {
                    if (auto* c = tracktion::findClipForID (safe->audioEngine.getEdit(), id); c != nullptr && safe->onAnalyseClip)
                        safe->onAnalyseClip (*c, result == 61 ? "clip.detectKey" : "clip.detectChords");
                    return;
                }
                safe->handleClipEditMenuAction (result, id);
            });
    }

    void handleClipEditMenuAction (int result, tracktion::EditItemID contextClipId)
    {
        auto clips = getSelectedClips();
        if (clips.isEmpty())
            if (auto* c = tracktion::findClipForID (audioEngine.getEdit(), contextClipId))
                clips.add (c);

        if (result == 31)
        {
            audioEngine.copyClips (clips);
        }
        else if (result == 30)
        {
            if (audioEngine.cutClips (clips))
                clearSelectedClip();
        }
        else if (result == 32)
        {
            tracktion::Track* dst = nullptr;
            if (auto* c = tracktion::findClipForID (audioEngine.getEdit(), contextClipId))
                dst = c->getTrack();
            setSelectedClips (audioEngine.pasteClips (dst, audioEngine.getTransportPosition()));
        }
        else if (result == 33)
        {
            setSelectedClips (audioEngine.duplicateClips (clips));
        }
        else if (result == 34)
        {
            deleteSelectedClips();
        }

        requestTimelineRefresh (false);
    }

    void askForClipGain (tracktion::EditItemID id)
    {
        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id));
        if (wave == nullptr)
            return;

        auto* alert = new juce::AlertWindow ("Clip Gain", "Gain in dB (-100 to +24):", juce::AlertWindow::NoIcon);
        alert->addTextEditor ("db", juce::String (wave->getGainDB(), 1));
        alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        alert->enterModalState (true, juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<Timeline> (this), alert, id] (int r)
            {
                std::unique_ptr<juce::AlertWindow> owned (alert);
                if (safe == nullptr || r != 1)
                    return;
                const float db = owned->getTextEditorContents ("db").getFloatValue();
                safe->changeAudioClips (id, "Clip Gain", [db] (auto& w) { w.setGainDB (db); });
            }), false);
    }

    void askForClipPitch (tracktion::EditItemID id)
    {
        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id));
        if (wave == nullptr)
            return;

        auto* alert = new juce::AlertWindow ("Clip Pitch", "Pitch shift in semitones (-48 to +48):", juce::AlertWindow::NoIcon);
        alert->addTextEditor ("st", juce::String (wave->getPitchChange(), 1));
        alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        alert->enterModalState (true, juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<Timeline> (this), alert, id] (int r)
            {
                std::unique_ptr<juce::AlertWindow> owned (alert);
                if (safe == nullptr || r != 1)
                    return;
                const float st = owned->getTextEditorContents ("st").getFloatValue();
                safe->changeAudioClips (id, "Clip Pitch", [&] (auto& w) { safe->audioEngine.setClipPitchSemitones (w, st); });
            }), false);
    }

    void askForClipSpeed (tracktion::EditItemID id)
    {
        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id));
        if (wave == nullptr)
            return;

        auto* alert = new juce::AlertWindow ("Clip Speed", "Playback speed ratio (0.25 to 4.00):", juce::AlertWindow::NoIcon);
        alert->addTextEditor ("speed", juce::String (wave->getSpeedRatio(), 2));
        alert->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        alert->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        alert->enterModalState (true, juce::ModalCallbackFunction::create (
            [safe = juce::Component::SafePointer<Timeline> (this), alert, id] (int r)
            {
                std::unique_ptr<juce::AlertWindow> owned (alert);
                if (safe == nullptr || r != 1)
                    return;
                const double speed = owned->getTextEditorContents ("speed").getDoubleValue();
                safe->changeAudioClips (id, "Clip Speed", [&] (auto& w) { if (! w.getAutoTempo()) safe->audioEngine.setClipSpeedRatio (w, speed); });
            }), false);
    }

    void showTrackContextMenu (tracktion::Track* track, juce::Point<int> screenPos)
    {
        auto rows = getVisibleRows();

        // Find the row for this track to check its parent
        tracktion::FolderTrack* parentFolder = nullptr;
        for (auto& row : rows)
            if (row.track == track) { parentFolder = row.parent; break; }

        // Collect available folder targets (exclude the track itself if it is a folder)
        juce::Array<tracktion::FolderTrack*> folders;
        for (auto& row : rows)
            if (auto* f = dynamic_cast<tracktion::FolderTrack*>(row.track))
                if (f != track) folders.add (f);

        juce::PopupMenu m;
        m.addItem (1, "Add Plugin...");
        m.addSeparator();

        if (parentFolder != nullptr)
            m.addItem (3, "Detach from folder");

        if (!folders.isEmpty())
        {
            juce::PopupMenu folderSub;
            for (int i = 0; i < folders.size(); ++i)
                folderSub.addItem (100 + i, folders[i]->getName());
            m.addSubMenu ("Move into folder", folderSub);
        }

        m.addSeparator();
        TargetCommands::addItem (m, audioEngine.getKeymap(), "track.addSend", "Add Send to New Bus...");

        if (auto* at = dynamic_cast<tracktion::AudioTrack*> (track))
        {
            const bool freezing = audioEngine.isTrackFreezing (at);
            const bool frozen = audioEngine.isTrackFrozen (at);
            TargetCommands::addItem (m, audioEngine.getKeymap(), "track.freeze",
                                     freezing ? "Freeze in progress..." : (frozen ? "Unfreeze Track" : "Freeze Track"), ! freezing);
        }

        m.addSeparator();

        if (auto* f = dynamic_cast<tracktion::FolderTrack*> (track))
        {
            TargetCommands::addItem (m, audioEngine.getKeymap(), "track.submix",
                                     audioEngine.isFolderSubmix (f) ? "Convert to Folder (organizational)" : "Convert to Submix");
            m.addSeparator();
        }

        // Also reachable by dragging the lane's bottom edge in the header.
        {
            const int current = getStoredLaneHeight (track);
            juce::PopupMenu heightSub;
            for (int i = 0; i < kNumTrackHeightPresets; ++i)
                heightSub.addItem (30 + i, kTrackHeightPresets[i].name, true, current == kTrackHeightPresets[i].height);
            m.addSubMenu ("Track Height", heightSub);
        }

        {
            juce::PopupMenu automationSub;
            automationSub.addItem (40, "Show Automation Lanes", true, AutomationLanes::isShown (*track));
            automationSub.addItem (41, "Show Automated Parameters");
            automationSub.addSeparator();
            addAutomationModeItems (automationSub, *track, 50);
            m.addSubMenu ("Automation", automationSub);
            m.addSeparator();
        }

        TrackColourMenu::addTo (m, audioEngine, track);
        const int numToDelete = selectedIds.contains (track->itemID.toString()) ? getSelectedTracks().size() : 1;
        TargetCommands::addDuplicateItem (m, *track, audioEngine, numToDelete);
        m.addItem (12, "Save Track as Template...");
        m.addSeparator();
        m.addItem (2, numToDelete > 1 ? "Delete " + juce::String (numToDelete) + " Tracks" : juce::String ("Delete Track"));

        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
            [this, track, parentFolder, folders, screenPos] (int chosen) {
                // A selected track takes the whole selection with it.
                juce::Array<tracktion::Track*> targets { track };
                if (selectedIds.contains (track->itemID.toString()))
                    for (auto* t : getSelectedTracks())
                        targets.addIfNotAlreadyThere (t);
                if (TrackColourMenu::handle (chosen, audioEngine, track, targets, { screenPos.x, screenPos.y, 1, 1 }))
                    return;

                if (const auto command = Aerion::ActionRegistry::actionForMenuId (chosen); command.isNotEmpty())
                {
                    if (command == "track.duplicate") audioEngine.duplicateTracks (targets);
                    else                              TargetCommands::run (command, *track, audioEngine);
                    repaint();
                    return;
                }

                if (chosen == 12)
                {
                    if (onSaveTrackAsTemplate) onSaveTrackAsTemplate (track);
                    return;
                }

                if (chosen >= 30 && chosen < 30 + kNumTrackHeightPresets)
                {
                    commitLaneHeights (getResizeGroup (track), kTrackHeightPresets[chosen - 30].height);
                    return;
                }

                if (chosen == 40)
                {
                    if (AutomationLanes::isShown (*track)) hideAutomationLanes (*track);
                    else                                   showAutomationLane (*track);
                    return;
                }

                if (chosen == 41)
                {
                    showAutomatedParameters (*track);
                    return;
                }

                if (chosen >= 50 && chosen < 54)
                {
                    audioEngine.setTrackAutomationMode (track, automationModeForItem (chosen - 50));
                    repaint();
                    return;
                }

                if (chosen == 1)
                {
                    auto here = juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (8);
                    PluginPicker::show (audioEngine, here,
                        [this, track] (const juce::PluginDescription& d) {
                            audioEngine.addPluginToTrack (track, d);
                            repaint();
                        });
                }
                else if (chosen == 2)
                {
                    // A click inside the selection means all of it.
                    deleteTracks (targets);
                }
                else if (chosen == 3)
                {
                    // Detach: move to top level after the parent folder
                    audioEngine.moveTracksAfter (targets, parentFolder, nullptr);
                    repaint();
                }
                else if (chosen >= 100 && chosen < 100 + folders.size())
                {
                    auto* targetFolder = folders[chosen - 100];
                    tracktion::Track* lastChild = nullptr;
                    for (auto* child : targetFolder->getAllAudioSubTracks (false))
                        lastChild = child;
                    audioEngine.moveTracksAfter (targets, lastChild, targetFolder);
                    repaint();
                }
            });
    }

    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (resizeTrack != nullptr)
        {
            // The drag is on screen, at the vertical zoom; the saved height is not.
            const int height = resizeStartH + juce::roundToInt ((e.y - resizeStartY) / verticalZoom);
            if (resizeAutoLane >= 0)
            {
                AutomationLanes::setHeight (*resizeTrack, resizeAutoLane, height);
                updateScrollBar();
                repaint();
            }
            else
            {
                setLaneHeights (resizeGroup, height);
            }
            return;
        }

        lastMouseX = e.x;
        snapEnabled  = (bool)   projectData.getProjectTree().getProperty (IDs::snapEnabled,  true);
        snapInterval = (double) projectData.getProjectTree().getProperty (IDs::snapInterval, 1.0);
        if (toolGesture)
        {
            applyClipTool (e.getPosition());
            return;
        }

        if (drawingAutomation && draggingParam != nullptr)
        {
            drawAutomationTo (e.getPosition());
            return;
        }

        if (automationGestureActive && draggingParam != nullptr && draggingPointIdx >= 0)
        {
            auto& curve = draggingParam->getCurve();
            if (draggingPointIdx < curve.getNumPoints())
            {
                double t = juce::jmax (0.0, xToTime ((float) e.x));
                float v;

                // Delta-based drag: default 0.1 dB/pixel, Shift = 0.01 dB/pixel (fine);
                // other parameters 0.5 % of their range per pixel, Shift 0.05 %.
                const auto scale = autoScaleFor (draggingParam);
                int deltaY = e.y - automationDragStartY;

                if (scale == AutoScale::pan)
                {
                    float sens = e.mods.isShiftDown() ? 0.001f : 0.01f;
                    v = juce::jlimit (-1.0f, 1.0f, automationDragStartVal - (float) deltaY * sens);
                }
                else if (scale == AutoScale::normalised)
                {
                    const auto& range = draggingParam->valueRange;
                    const float sens = e.mods.isShiftDown() ? 0.0005f : 0.005f;
                    const float startNorm = range.convertTo0to1 (juce::jlimit (range.start, range.end, automationDragStartVal));
                    v = snapAutomationValue (draggingParam,
                                             range.convertFrom0to1 (juce::jlimit (0.0f, 1.0f, startNorm - (float) deltaY * sens)));
                }
                else
                {
                    float sens = e.mods.isShiftDown() ? 0.01f : 0.1f;
                    float startDb = (automationDragStartVal > 0.0f)
                                  ? (20.0f * std::log (automationDragStartVal)) + 6.0f
                                  : AudioEngineManager::kMinVolumeDb;
                    float newDb = juce::jlimit (AudioEngineManager::kMinVolumeDb,
                                               AudioEngineManager::kMaxVolumeDb,
                                               startDb - (float) deltaY * sens);
                    v = (newDb > AudioEngineManager::kMinVolumeDb)
                      ? std::exp ((newDb - 6.0f) / 20.0f) : 0.0f;
                }

                draggingPointIdx = curve.movePoint (draggingPointIdx,
                                                    tracktion::TimePosition::fromSeconds (t),
                                                    v, false);
                repaint();
            }
            return;
        }

        if (dragMode == DragMode::none
            && beatRulerArea().contains (e.getPosition()))
        {
            audioEngine.setTransportPosition (juce::jmax (0.0, xToTime ((float) e.x)));
            repaint();
            return;
        }
        if (dragging && dragSourceTrack != nullptr)
        {
            if (! e.mouseWasDraggedSinceMouseDown())
                return;
            selectOnMouseUp = false;
            const auto moving = getCommandTracks (dragSourceTrack);
            int virtualY = e.y - rulerH() + scrollY;
            auto rows = getVisibleRows();

            dropInsertBeforeRowIdx = rows.size();  // default: after all rows
            dropFolderTarget       = nullptr;
            dropFolderAsFirstChild = false;
            dropDetachToTopLevel   = false;

            int sourceIndent = 0;
            tracktion::FolderTrack* sourceParent = nullptr;
            for (auto& row : rows)
                if (row.track == dragSourceTrack)
                {
                    sourceParent = row.parent;
                    sourceIndent = row.indent;
                    break;
                }

            if (sourceParent != nullptr && e.x < sourceIndent - 16)
            {
                dropDetachToTopLevel = true;
                dropInsertBeforeRowIdx = -1;
                dropPreviewY         = -1;
                repaint();
                return;
            }

            for (int i = 0; i < rows.size(); ++i)
            {
                auto& row = rows.getReference (i);
                if (virtualY < row.y + row.height)
                {
                    // Hovering over the middle third of a folder -> drop inside it
                    if (auto* f = dynamic_cast<tracktion::FolderTrack*>(row.track))
                    {
                        int midTop = row.y + row.height / 4;
                        int midBot = row.y + row.height * 3 / 4;
                        if (virtualY >= midTop && virtualY < midBot && ! moving.contains (f))
                        {
                            dropFolderTarget       = f;
                            dropFolderAsFirstChild = (virtualY < midTop + (midBot - midTop) / 3);
                            dropInsertBeforeRowIdx = -1;
                            break;
                        }
                    }
                    // Top half -> insert before; bottom half -> insert after
                    dropInsertBeforeRowIdx = (virtualY < row.y + row.height / 2) ? i : i + 1;
                    break;
                }
            }

            // Compute the screen Y of the insert line
            if (dropInsertBeforeRowIdx >= 0)
            {
                if (rows.isEmpty())
                    dropPreviewY = laneTop();
                else if (dropInsertBeforeRowIdx == 0)
                    dropPreviewY = rulerH() + rows[0].y - scrollY;
                else if (dropInsertBeforeRowIdx >= rows.size())
                    dropPreviewY = rulerH() + rows.getLast().y + rows.getLast().height - scrollY;
                else
                    dropPreviewY = rulerH() + rows[dropInsertBeforeRowIdx].y - scrollY;
            }
            else
            {
                dropPreviewY = -1;
            }

            repaint();
            return;
        }
        if (dragMode == DragMode::loopMove)
        {
            if (! e.mouseWasDraggedSinceMouseDown())
                return;
            // As long in beats as it was, so it stays on the grid across tempo changes.
            auto& ts = audioEngine.getEdit().tempoSequence;
            auto& transport = audioEngine.getEdit().getTransport();
            const auto range = transport.getLoopRange();
            const auto beats = ts.toBeats (range.getEnd()) - ts.toBeats (range.getStart());
            const auto start = tracktion::TimePosition::fromSeconds (juce::jmax (0.0, snapTime (juce::jmax (0.0, xToTime ((float) e.x) - loopGrabOffset))));
            transport.setLoopRange ({ start, ts.toTime (ts.toBeats (start) + beats) });
            repaint();
            return;
        }

        if (dragMode == DragMode::loopStart || dragMode == DragMode::loopEnd)
        {
            auto& transport = audioEngine.getEdit().getTransport();
            double t = juce::jmax (0.0, xToTime ((float) e.x));
            if (snapEnabled) {
                auto& ts = audioEngine.getEdit().tempoSequence;
                auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (t));
                double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                t = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
            }
            auto range = transport.getLoopRange();
            if (dragMode == DragMode::loopStart)
                transport.setLoopRange ({ tracktion::TimePosition::fromSeconds (juce::jmin (t, range.getEnd().inSeconds() - 0.1)), range.getEnd() });
            else
                transport.setLoopRange ({ range.getStart(), tracktion::TimePosition::fromSeconds (juce::jmax (t, range.getStart().inSeconds() + 0.1)) });
            repaint();
            return;
        }

        if (dragMode == DragMode::chordLane)
        {
            chords.mouseDrag (e);
            return;
        }

        if (dragMode == DragMode::keyChange)
        {
            if (draggingKey > 0 && e.mouseWasDraggedSinceMouseDown())
            {
                if (! std::exchange (keyDragged, true))
                    Aerion::UndoStep::begin (audioEngine.getEdit().getUndoManager(), "Move Key Change");
                audioEngine.moveKeyChange (draggingKey, getBarStartBeatForX ((float) e.x));
                repaint();
            }
            return;
        }

        if (dragMode == DragMode::marker && draggingMarker != nullptr)
        {
            double t = xToTime ((float) e.x);
            if (snapEnabled) {
                auto& ts = audioEngine.getEdit().tempoSequence;
                auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (t));
                double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                t = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
            }
            draggingMarker->setStart (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, t)), false, true);
            repaint();
            return;
        }

        if (dragMode == DragMode::tempoNode && selectedTempoIndex >= 0)
        {
            auto& ts = audioEngine.getEdit().tempoSequence;
            const double beat = ts.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, xToTime ((float) e.x)))).inBeats();
            const double snappedBeat = snapEnabled && snapInterval > 0.0
                ? std::round (beat / snapInterval) * snapInterval
                : beat;

            const double bpmDelta = (double) (tempoDragStartY - e.y) * 0.75;
            const double newBpm = juce::jlimit (20.0, 300.0, tempoDragStartBpm + bpmDelta);
            if (selectedTempoIndex > 0)
            {
                // Clamp so a node can't be dragged across its neighbours (keeps ordering stable).
                const double minGap = 0.0625; // 1/16 beat
                double lo = audioEngine.getTempoStartBeat (selectedTempoIndex - 1) + minGap;
                double hi = (selectedTempoIndex + 1 < audioEngine.getNumTempos())
                                ? audioEngine.getTempoStartBeat (selectedTempoIndex + 1) - minGap
                                : juce::jmax (lo, snappedBeat);
                audioEngine.moveTempoAtIndexToBeat (selectedTempoIndex,
                                                    juce::jlimit (lo, juce::jmax (lo, hi), snappedBeat));
            }
            audioEngine.setTempoBpmAtIndex (selectedTempoIndex, newBpm);
            repaint();
            return;
        }

        if (dragMode == DragMode::timeSigNode && selectedTimeSigIndex >= 0)
        {
            if (selectedTimeSigIndex > 0)
                audioEngine.moveTimeSigAtIndexToBeat (selectedTimeSigIndex, getBarStartBeatForX ((float) e.x));
            repaint();
            return;
        }

        if (dragMode == DragMode::clipGainPoint && draggingGainEnvClipID.isValid() && draggingGainEnvPointIdx >= 0)
        {
            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), draggingGainEnvClipID)))
            {
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave))
                {
                    const auto oldClipArea    = getClipPaintBounds (*wave);
                    const auto oldTooltipArea = currentTooltip.isValid ? currentTooltip.bounds : juce::Rectangle<int>();
                    const auto envArea        = clipGainCurveArea (getWaveClipBodyBounds (*wave));
                    const double clipLen      = wave->getPosition().getLength().inSeconds();
                    const double newRelT      = clipGainXToTime ((float) e.x, clipLen, envArea);

                    float newDb = 0.0f;
                    if (e.mods.isShiftDown())
                    {
                        newDb = juce::jlimit (ClipGainEnvelope::kMinDb, ClipGainEnvelope::kMaxDb,
                                              gainEnvDragStartDb - (float) (e.y - gainEnvDragStartY) * 0.05f);
                    }
                    else
                    {
                        newDb = clipGainYToDb ((float) e.y, envArea);
                        gainEnvDragStartY  = e.y;
                        gainEnvDragStartDb = newDb;
                    }

                    draggingGainEnvPointIdx = ClipGainEnvelope::movePoint (*wave, draggingGainEnvPointIdx,
                                                                           newRelT, newDb, &audioEngine.getUndoManager());
                    repaint (oldClipArea.getUnion (getClipPaintBounds (*wave)));
                    if (! oldTooltipArea.isEmpty())
                        repaint (oldTooltipArea);
                    if (currentTooltip.isValid)
                        repaint (currentTooltip.bounds);
                }
            }
            return;
        }

        if (dragMode == DragMode::warpMarker && draggingWarpClipID.isValid() && draggingWarpMarkerIdx >= 0)
        {
            if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), draggingWarpClipID)))
            {
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave) && wave->getWarpTime())
                {
                    const auto oldClipArea    = getClipPaintBounds (*wave);
                    const auto oldTooltipArea = currentTooltip.isValid ? currentTooltip.bounds : juce::Rectangle<int>();
                    const auto cb             = getWaveClipBodyBounds (*wave);
                    const double effSpeed     = getEffectiveWaveSpeed (*wave);
                    double targetWarp         = screenXToWarpTime (*wave, effSpeed, (float) e.x, cb);

                    if (! e.mods.isShiftDown() && ! e.mods.isAltDown())
                    {
                        const auto& markers = wave->getWarpTimeManager().getMarkers();
                        if (draggingWarpMarkerIdx < markers.size())
                        {
                            const double unwarpedSrc = markers.getUnchecked (draggingWarpMarkerIdx)->sourceTime.inSeconds();
                            const float srcX = warpTimeToScreenX (*wave, effSpeed, unwarpedSrc, cb);
                            if (std::abs ((float) e.x - srcX) <= 4.0f)
                            {
                                targetWarp = unwarpedSrc;
                            }
                            else if (snapEnabled && snapInterval > 0.0)
                            {
                                auto& ts = audioEngine.getEdit().tempoSequence;
                                const double clipStart = wave->getPosition().getStart().inSeconds();
                                const double editT     = clipStart + warpTimeToClipRelTime (*wave, effSpeed, targetWarp);
                                const double beats     = ts.toBeats (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, editT))).inBeats();
                                const double snappedB  = std::round (beats / snapInterval) * snapInterval;
                                const double snappedT  = ts.toTime (tracktion::BeatPosition::fromBeats (snappedB)).inSeconds();
                                targetWarp = juce::jmax (0.0, clipRelTimeToWarpTime (*wave, effSpeed, snappedT - clipStart));
                            }
                        }
                    }

                    audioEngine.moveClipWarpMarker (*wave, draggingWarpMarkerIdx, targetWarp, false);
                    repaint (oldClipArea.getUnion (getClipPaintBounds (*wave)));
                    if (! oldTooltipArea.isEmpty())
                        repaint (oldTooltipArea);
                    if (currentTooltip.isValid)
                        repaint (currentTooltip.bounds);
                }
            }
            return;
        }

        if (dragMode == DragMode::marquee)
        {
            dragMarquee (e.getPosition());
            return;
        }

        if (selectedClip && dragMode != DragMode::none) {
            if (isClipTrackFrozenOrFreezing (audioEngine, selectedClip))
            {
                dragMode = DragMode::none;
                return;
            }

            double mouseTime = xToTime((float)e.x);

            // Only the clip's old and new footprint change while it is dragged,
            // so repaint those instead of the whole Timeline on every mouse move.
            // The final full repaint happens in mouseUp.
            const bool partialRepaint = isClipEditDrag (dragMode);
            auto clipArea = [&]
            {
                auto area = getClipPaintBounds (*selectedClip);
                if (dragMode == DragMode::move && movingClips.size() > 1)
                    for (auto& m : movingClips)
                        area = area.getUnion (getClipPaintBounds (*m.clip));
                if (dragMode == DragMode::move)
                    area = area.getUnion (previewPaintBounds());
                return area;
            };
            const auto oldClipArea    = partialRepaint ? clipArea() : juce::Rectangle<int>();
            const auto oldTooltipArea = currentTooltip.isValid ? currentTooltip.bounds
                                                               : juce::Rectangle<int>();

            if (dragMode == DragMode::move)
            {
                double newStart = mouseTime + dragOffset;
                if (snapEnabled)
                {
                    auto& ts = audioEngine.getEdit().tempoSequence;
                    auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (newStart));
                    double snappedBeats = std::floor (beats.inBeats() / snapInterval + 0.5) * snapInterval;
                    newStart = ts.toTime (tracktion::BeatPosition::fromBeats (snappedBeats)).inSeconds();
                }
                shiftMovingClips (beatsBetween (clipMoveStartRange.getStart(), tracktion::TimePosition::fromSeconds (newStart)));
                previewRows = rowsAllowed (movingClips, rowsTo (e.getPosition()));
            }
            else if (dragMode == DragMode::fadeLeft)
            {
                if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (selectedClip))
                {
                    double newFade = juce::jmax (0.0, mouseTime - wave->getPosition().getStart().inSeconds());
                    if (snapEnabled) {
                        auto& ts = audioEngine.getEdit().tempoSequence;
                        auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (newFade));
                        double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                        newFade = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
                    }
                    newFade = juce::jmin (newFade, wave->getPosition().getLength().inSeconds());
                    wave->setFadeIn (tracktion::TimeDuration::fromSeconds (newFade));
                    wave->state.setProperty ("aerionAutoFadeIn", false, nullptr);
                    
                    currentTooltip.text = juce::String (newFade, 2) + "s";
                    currentTooltip.bounds = juce::Rectangle<int> (e.x - 30, e.y - 30, 60, 20);
                    currentTooltip.isValid = true;
                }
            }
            else if (dragMode == DragMode::fadeRight)
            {
                if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (selectedClip))
                {
                    double newFade = juce::jmax (0.0, wave->getPosition().getEnd().inSeconds() - mouseTime);
                    if (snapEnabled) {
                        auto& ts = audioEngine.getEdit().tempoSequence;
                        auto b = ts.toBeats (tracktion::TimePosition::fromSeconds (newFade));
                        double sb = std::round (b.inBeats() / snapInterval) * snapInterval;
                        newFade = ts.toTime (tracktion::BeatPosition::fromBeats (sb)).inSeconds();
                    }
                    newFade = juce::jmin (newFade, wave->getPosition().getLength().inSeconds());
                    wave->setFadeOut (tracktion::TimeDuration::fromSeconds (newFade));
                    wave->state.setProperty ("aerionAutoFadeOut", false, nullptr);

                    currentTooltip.text = juce::String (newFade, 2) + "s";
                    currentTooltip.bounds = juce::Rectangle<int> (e.x - 30, e.y - 30, 60, 20);
                    currentTooltip.isValid = true;
                }
            }
            else if (dragMode == DragMode::trimLeft)
            {
                auto oldEnd = selectedClip->getPosition().getEnd();
                double newStart = mouseTime;
                if (snapEnabled)
                {
                    auto& ts = audioEngine.getEdit().tempoSequence;
                    auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (newStart));
                    double snappedBeats = std::floor (beats.inBeats() / snapInterval + 0.5) * snapInterval;
                    newStart = ts.toTime (tracktion::BeatPosition::fromBeats (snappedBeats)).inSeconds();
                }
                newStart = juce::jmin(newStart, oldEnd.inSeconds() - 0.01);
                selectedClip->setStart(tracktion::TimePosition::fromSeconds(juce::jmax(0.0, newStart)), true, false);
            }
            else if (dragMode == DragMode::trimRight)
            {
                auto start = selectedClip->getPosition().getStart();
                double newEnd = mouseTime;
                if (snapEnabled)
                {
                    auto& ts = audioEngine.getEdit().tempoSequence;
                    auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (newEnd));
                    double snappedBeats = std::floor (beats.inBeats() / snapInterval + 0.5) * snapInterval;
                    newEnd = ts.toTime (tracktion::BeatPosition::fromBeats (snappedBeats)).inSeconds();
                }
                double newLen = juce::jmax(0.01, newEnd - start.inSeconds());
                if (drawingClip)
                {
                    // Never shorter than the step it began with.
                    auto& ts = audioEngine.getEdit().tempoSequence;
                    newLen = juce::jmax (newLen, (ts.toTime (ts.toBeats (start) + tracktion::BeatDuration::fromBeats (drawStep())) - start).inSeconds());
                }
                selectedClip->setLength(tracktion::TimeDuration::fromSeconds(newLen), true);
            }

            // selectedClip can be dropped by valueTreeParentChanged during the
            // edit above; fall back to a full repaint rather than guess.
            if (partialRepaint && selectedClip != nullptr)
            {
                repaint (oldClipArea.getUnion (clipArea()));

                if (! oldTooltipArea.isEmpty())
                    repaint (oldTooltipArea);
                if (currentTooltip.isValid)
                    repaint (currentTooltip.bounds);
            }
            else
            {
                repaint();
            }
        }
    }

    bool snapEnabled = true;
    double snapInterval = 1.0;
    EditTool activeTool = EditTool::select;
    tracktion::Clip* selectedClip = nullptr;
    std::set<tracktion::EditItemID> extraSelectedClipIDs;
    juce::ValueTree selectedClipState;
    bool selectedClipRebindPending = false;
    tracktion::Track* trackBeingRenamed = nullptr;
    juce::TextEditor  trackNameEditor;
    juce::TextEditor  rulerValueEditor;

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (resizeTrack != nullptr)
        {
            if (resizeAutoLane >= 0)
            {
                const auto lanes = AutomationLanes::get (*resizeTrack);
                if (resizeAutoLane < (int) lanes.size() && lanes[(size_t) resizeAutoLane].height != resizeStartH)
                    audioEngine.getEdit().markAsChanged();
            }
            else
            {
                for (auto* t : resizeGroup)
                    if (getStoredLaneHeight (t) != resizeStartH)
                    {
                        audioEngine.getEdit().markAsChanged();
                        break;
                    }
            }
            resizeTrack = nullptr;
            resizeAutoLane = -1;
            resizeGroup.clear();
            int edgeLane = -1;
            hoverResizeTrack = getResizeEdgeAt (e.getPosition(), edgeLane);
            setMouseCursor (getMouseCursor());
            return;
        }

        toolGesture = false;

        if (dragMode == DragMode::chordLane)
        {
            dragMode = DragMode::none;
            chords.mouseUp (e);
            return;
        }

        if (dragMode == DragMode::keyChange)
        {
            dragMode = DragMode::none;
            if (! keyDragged)
                showKeyMenuAt (0.0, draggingKey);
            return;
        }

        if (automationGestureActive)
        {
            automationGestureActive = false;
            drawingAutomation = false;
            draggingParam    = nullptr;
            draggingPointIdx = -1;
            repaint();
            return;
        }

        if (dragging)
        {
            if (dragSourceTrack != nullptr)
            {
                if (std::exchange (selectOnMouseUp, false))
                    selectClickedTrack (*dragSourceTrack, {});

                auto rows = getVisibleRows();
                const auto moving = getCommandTracks (dragSourceTrack);

                if (dropDetachToTopLevel)
                {
                    tracktion::FolderTrack* parent = nullptr;
                    for (auto& row : rows)
                        if (row.track == dragSourceTrack) { parent = row.parent; break; }
                    if (parent != nullptr)
                        audioEngine.moveTracksAfter (moving, parent, nullptr);
                }
                else if (dropFolderTarget != nullptr)
                {
                    if (dropFolderAsFirstChild)
                        audioEngine.moveTracksAfter (moving, nullptr, dropFolderTarget);
                    else
                    {
                        tracktion::Track* lastChild = nullptr;
                        for (auto* child : dropFolderTarget->getAllAudioSubTracks (false))
                            lastChild = child;
                        audioEngine.moveTracksAfter (moving, lastChild, dropFolderTarget);
                    }
                }
                else if (dropInsertBeforeRowIdx >= 0)
                {
                    // Determine parent context at the insertion point
                    tracktion::FolderTrack* targetParent =
                        (dropInsertBeforeRowIdx < rows.size()) ? rows[dropInsertBeforeRowIdx].parent : nullptr;

                    // Walk backwards to find the nearest preceding track at the same level
                    tracktion::Track* preceding = nullptr;
                    for (int j = dropInsertBeforeRowIdx - 1; j >= 0; --j)
                    {
                        if (rows[j].parent == targetParent)
                        {
                            preceding = rows[j].track;
                            break;
                        }
                    }

                    audioEngine.moveTracksAfter (moving, preceding, targetParent);   // nothing, if they are there already
                }
            }

            dragging             = false;
            dragSourceTrack      = nullptr;
            dropInsertBeforeRowIdx = -1;
            dropFolderTarget     = nullptr;
            dropFolderAsFirstChild = false;
            dropDetachToTopLevel = false;
            dropPreviewY         = -1;
            repaint();
            return;
        }

        if (dragMode == DragMode::marquee)
        {
            const bool wasClick = marqueeBox.isEmpty();
            marqueeBox = {};
            marqueeBase.clear();
            dragMode = DragMode::none;
            if (wasClick && Aerion::Behaviour::is ("click.empty", "playhead"))
                audioEngine.setTransportPosition (snappedTimeAt ((float) e.x));
            repaint();
            return;
        }

        const auto inGroup = std::exchange (clickedInGroup, {});
        if (inGroup.isValid() && ! clipsMoved && ! e.mouseWasDraggedSinceMouseDown())
        {
            setSelectedClip (tracktion::findClipForID (audioEngine.getEdit(), inGroup), false);
        }
        else if (dragMode == DragMode::move)
        {
            // Dropped on another track: up or down by as many as the clip under the mouse.
            previewRows = 0;
            finishMovingClips (rowsTo (e.getPosition()));
            repaint();
        }
        else if (selectedClip && drawingClip)
        {
            finishDrawingClip (e.x);
        }
        else if (selectedClip && (dragMode == DragMode::trimLeft || dragMode == DragMode::trimRight))
        {
            rippleAfterTrim (*selectedClip, clipMoveStartRange);
        }
        drawingClip = false;

        // Auto-crossfade any overlaps created by move/trim operations.
        // Keep this simple and conservative: only wave clips on their current track.
        if ((bool) projectData.getProjectTree().getProperty (IDs::autoCrossfadeEnabled, true))
        {
            if (selectedClip != nullptr
                && (dragMode == DragMode::trimLeft || dragMode == DragMode::trimRight))
            {
                if (auto* t = selectedClip->getTrack())
                    applyAutoCrossfadesForTrack (*t);
            }
        }

        // Clip drags repaint only the clip while moving (see mouseDrag). A drop
        // can move the clip to another track or crossfade its neighbours, so
        // bring the whole view up to date once here.
        if (isClipEditDrag (dragMode))
        {
            currentTooltip.isValid  = false;
            draggingGainEnvClipID   = {};
            draggingGainEnvPointIdx = -1;
            draggingWarpClipID      = {};
            draggingWarpMarkerIdx   = -1;
            repaint();
        }

        movingClips.clear();
        clipsMoved = false;
        dragMode = DragMode::none;
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        // Double-click a lane's bottom edge: back to the default height.
        if (auto* edgeTrack = getLaneEdgeTrackAt (e.getPosition()))
        {
            commitLaneHeights (getResizeGroup (edgeTrack), kTrackH);
            return;
        }

        if (e.y < rulerH())
        {
            if (getLoopPartAt (e.getPosition()) != DragMode::none)
            {
                if (onToggleLoop) onToggleLoop();
                repaint (0, 0, getWidth(), rulerH());
                return;
            }

            if (chordLaneArea().contains (e.getPosition()))
            {
                chords.mouseDoubleClick (e);
                return;
            }

            if (tempoLaneArea().contains (e.getPosition()))
            {
                if (const int labelIndex = getTempoBpmLabelAt (e.getPosition()); labelIndex >= 0)
                {
                    beginTempoBpmEdit (labelIndex, getTempoBpmEditBounds (labelIndex));
                    return;
                }

                if (const int existingNode = getTempoNodeAt (e.getPosition()); existingNode >= 0)
                {
                    selectedTempoIndex = existingNode;
                    beginTempoBpmEdit (existingNode, getTempoBpmEditBounds (existingNode));
                    repaint();
                    return;
                }

                auto& ts = audioEngine.getEdit().tempoSequence;
                const double time = juce::jmax (0.0, xToTime ((float) e.x));
                double beat = ts.toBeats (tracktion::TimePosition::fromSeconds (time)).inBeats();
                if (snapEnabled && snapInterval > 0.0)
                    beat = std::round (beat / snapInterval) * snapInterval;

                const double bpm = audioEngine.getTempoAtPosition (time);
                audioEngine.insertTempoAtBeat (beat, bpm);
                selectedTempoIndex = audioEngine.getNumTempos() - 1;
                beginTempoBpmEdit (selectedTempoIndex, getTempoBpmEditBounds (selectedTempoIndex));
                repaint();
            }
            else if (timeSigLaneArea().contains (e.getPosition()))
            {
                if (getKeyFlagAt (e.getPosition()) >= 0)
                    return;   // the click opened its menu

                if (const int labelIndex = getTimeSigLabelAt (e.getPosition()); labelIndex >= 0)
                {
                    beginTimeSigEdit (labelIndex, getTimeSigLabelBounds (labelIndex));
                    return;
                }

                const int existingIndex = getTimeSigNodeAt (e.getPosition());
                const double beat = existingIndex >= 0
                    ? audioEngine.getTimeSigStartBeat (existingIndex)
                    : getBarStartBeatForX ((float) e.x);
                showTimeSigMenuAt (beat, existingIndex);
            }
            return;
        }

        if (e.x < kHeaderWidth)
        {
            const int targetY = e.y - rulerH() + scrollY;
            auto rows = getVisibleRows();
            for (auto& row : rows)
            {
                if (targetY >= row.y && targetY < row.y + row.height)
                {
                    const int top = rulerH() + row.y - scrollY;
                    const auto hl = getHeaderLayout (top, getLaneHeight (row.track), row.indent);
                    const auto p = e.getPosition();
                    for (auto b : { hl.chevron, hl.submixBadge, hl.m, hl.s, hl.r, hl.a, hl.fx, hl.mode })
                        if (b.contains (p))
                            return;   // a button: no rename, no overview

                    if (! hl.name.expanded (2, 4).contains (p) && onTrackHeaderDoubleClicked != nullptr)
                    {
                        onTrackHeaderDoubleClicked (row.track);
                        return;
                    }

                    trackBeingRenamed = row.track;
                    trackNameEditor.setText (trackBeingRenamed->getName(), false);
                    const int rowTop = rulerH() + row.y - scrollY;
                    const int laneH = getLaneHeight (row.track);
                    if (laneH < kMinTrackH)
                        trackNameEditor.setBounds (getHeaderLayout (rowTop, laneH, row.indent).name.withX (8).expanded (0, 2));
                    else
                        trackNameEditor.setBounds (8, rowTop + 8, kHeaderWidth - 80, 24);
                    trackNameEditor.setVisible (true);
                    trackNameEditor.grabKeyboardFocus();
                    trackNameEditor.selectAll();
                    return;
                }
            }
            return;
        }

        const int targetY = e.y - rulerH() + scrollY;
        auto rows = getVisibleRows();
        for (int rIdx = 0; rIdx < rows.size(); ++rIdx)
        {
            auto& row = rows.getReference (rIdx);
            if (targetY < row.y || targetY >= row.y + row.height) continue;

            // Don't add MIDI clips when double-clicking inside an automation lane.
            if (targetY >= row.y + getLaneHeight (row.track))
                return;

            if (auto* a = dynamic_cast<tracktion::AudioTrack*>(row.track))
            {
                if (audioEngine.isTrackFrozen (a) || audioEngine.isTrackFreezing (a))
                    return;

                // Check if this is a MIDI-only track
                bool isMidiTrack = (bool) a->state.getProperty(IDs::isMidiTrack, false);

                // If clicking an existing clip, handle it
                if (auto* existingClip = getClipAt (e.getPosition()))
                {
                    if (auto* midi = dynamic_cast<tracktion::MidiClip*>(existingClip))
                    {
                        openMidiClip (*midi);
                        return;
                    }
                    else if (isMidiTrack && dynamic_cast<tracktion::WaveAudioClip*>(existingClip))
                    {
                        // Delete unwanted wave clips on MIDI tracks
                        existingClip->removeFromParent();
                        repaint();
                        return;
                    }
                    else if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (existingClip);
                             wave != nullptr && (wave->getWarpTime() || ClipGainEnvelope::isShown (*wave)))
                    {
                        const auto cb = getWaveClipBodyBounds (*wave);
                        const bool gainShown = ClipGainEnvelope::isShown (*wave);
                        const bool addWarpHere = wave->getWarpTime()
                                              && (! gainShown || (float) e.y <= cb.getY() + 18.0f);

                        if (addWarpHere)
                        {
                            auto& wtm = wave->getWarpTimeManager();
                            const double effSpeed = getEffectiveWaveSpeed (*wave);
                            double warpT = screenXToWarpTime (*wave, effSpeed, (float) e.x, cb);

                            // Snap to the nearest detected transient within 7 px unless Shift is held.
                            if (! e.mods.isShiftDown())
                            {
                                const auto transients = wtm.getTransientTimes();
                                float bestDist = 7.5f;
                                for (const auto& tr : transients.second)
                                {
                                    const double tw = wtm.sourceTimeToWarpTime (tr).inSeconds();
                                    const float tx  = warpTimeToScreenX (*wave, effSpeed, tw, cb);
                                    const float d   = std::abs ((float) e.x - tx);
                                    if (d <= 7.0f && d < bestDist)
                                    {
                                        bestDist = d;
                                        warpT = tw;
                                    }
                                }
                            }

                            const double srcT = wtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (warpT)).inSeconds();
                            audioEngine.insertClipWarpMarker (*wave, srcT, warpT);
                        }
                        else if (gainShown)
                        {
                            const auto envArea = clipGainCurveArea (cb);
                            const int hitPt = hitTestClipGainPoint (*wave, envArea, e.getPosition());
                            if (hitPt >= 0)
                            {
                                const auto pts = ClipGainEnvelope::getPoints (*wave);
                                if (hitPt < (int) pts.size())
                                {
                                    Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Reset Clip Gain Point");
                                    ClipGainEnvelope::movePoint (*wave, hitPt, pts[(size_t) hitPt].timeSecs, 0.0f, &audioEngine.getUndoManager());
                                }
                            }
                            else
                            {
                                const double clipLen = wave->getPosition().getLength().inSeconds();
                                const double relT    = clipGainXToTime ((float) e.x, clipLen, envArea);
                                const float db       = clipGainYToDb ((float) e.y, envArea);
                                Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Add Clip Gain Point");
                                ClipGainEnvelope::addPoint (*wave, relT, db, &audioEngine.getUndoManager());
                            }
                        }

                        setSelectedClip (wave, false);
                        repaint();
                        return;
                    }
                    else if (auto* plain = dynamic_cast<tracktion::WaveAudioClip*> (existingClip))
                    {
                        if (Aerion::Behaviour::is ("double.audio", "gain"))
                            ClipGainEnvelope::setShown (*plain, true);
                        else if (Aerion::Behaviour::is ("double.audio", "pitch"))
                            runClipCommand ("clip.editPitch", plain->itemID);
                        else if (Aerion::Behaviour::is ("double.audio", "split"))
                            if (auto* ct = plain->getClipTrack())
                            {
                                Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Split Clip");
                                ct->splitClip (*plain, tracktion::TimePosition::fromSeconds (snappedTimeAt ((float) e.x)));
                            }
                        repaint();
                        return;
                    }
                }

                // Empty space  -  insert a new 2-bar MIDI clip (only on MIDI tracks)
                if (isMidiTrack)
                {
                    const double t0 = xToTime ((float) e.x);
                    tracktion::TimeRange range (tracktion::TimePosition::fromSeconds (juce::jmax (0.0, t0)),
                                                tracktion::TimeDuration::fromSeconds (2.0));
                    a->insertMIDIClip (range, nullptr);
                    repaint();
                }
            }
            return;
        }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override
    {
        // Over the ruler the wheel always zooms. Elsewhere the user decides, per
        // modifier key (Behaviour.h). A trackpad's sideways swipe scrolls sideways;
        // a swipe can carry both, and each moves the view separately, so both can
        // reuse cached pixels.
        const auto action = e.y < rulerH() && e.x >= kHeaderWidth ? juce::String ("zoomTime")
                          : Aerion::Behaviour::get (e.mods.isCommandDown() ? "wheel.command" : e.mods.isAltDown() ? "wheel.alt"
                                                  : e.mods.isShiftDown() ? "wheel.shift" : "wheel.plain");
        if (action == "zoomTime")
        {
            zoomAround ((float) e.x, 1.0 + wheel.deltaY * 0.1);
            return;
        }
        if (action == "zoomTracks" && wheel.deltaY != 0.0f)
        {
            zoomVerticallyBy (1.0 + juce::jlimit (-0.5f, 0.5f, wheel.deltaY) * 0.3);
            return;
        }

        const bool sidewaysWheel = action == "time";
        const float sideways = wheel.deltaX + (sidewaysWheel ? wheel.deltaY : 0.0f);
        const float vertical = sidewaysWheel ? 0.0f : wheel.deltaY;

        if (sideways != 0.0f)
            scrollTo (pixelsForStartTime (getStartTime() - sideways * (100.0 / pxPerSec)), scrollY);
        if (vertical != 0.0f)
            scrollTo (scrollPx, clampScrollY (scrollY - (int) (vertical * 60.0f)));
        updateScrollBar();
    }

    /** A trackpad pinch (macOS, Windows precision touchpads) zooms around the pointer. */
    void mouseMagnify (const juce::MouseEvent& e, float scaleFactor) override
    {
        zoomAround ((float) e.x, scaleFactor);
    }

    /** Zooms by `factor`, keeping the time under `x` where it is. */
    void zoomAround (float x, double factor)
    {
        const double timeAtX = xToTime (x);
        pxPerSec = juce::jlimit (kMinPxPerSec, kMaxPxPerSec, pxPerSec * factor);
        zoomSlider.setValue (pxPerSec, juce::dontSendNotification);
        scrollPx = pixelsForStartTime (timeAtX - (x - kHeaderWidth) / pxPerSec);

        // Now, not on the async refresh: a scroll arriving first must not
        // reuse pixels drawn at the old zoom.
        repaint();
        requestTimelineRefresh (true);
    }

    void valueTreePropertyChanged (juce::ValueTree& v, const juce::Identifier& i) override
    {
        // mouseDrag repaints just the dragged clip's area, and mouseUp repaints
        // everything; a full refresh here would undo that on every mouse move.
        if (isClipEditDrag (dragMode) && selectedClipState.isValid()
            && (v == selectedClipState || v.isAChildOf (selectedClipState)))
            return;
        if (dragMode == DragMode::move)
            for (auto& m : movingClips)
                if (v == m.clip->state)
                    return;

        if (i == IDs::snapEnabled)
            snapEnabled = v.getProperty (i);
        else if (i == IDs::snapInterval)
            snapInterval = v.getProperty (i);

        requestTimelineRefresh (i != IDs::snapEnabled && i != IDs::snapInterval);
    }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { requestTimelineRefresh (true); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { requestTimelineRefresh (true); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { requestTimelineRefresh (true); }
    void valueTreeParentChanged (juce::ValueTree& tree) override
    {
        if (tree != selectedClipState)
            return;

        // Tracktion clip moves briefly detach then re-parent the ValueTree. Drop the
        // raw pointer immediately (object may be destroyed when this returns), then
        // asynchronously recover selection if the node was reattached.
        if (! selectedClipState.getParent().isValid())
        {
            selectedClip = nullptr;
            dragMode = DragMode::none;
            selectedClipRebindPending = true;

            juce::Component::SafePointer<Timeline> safe (this);
            const auto state = selectedClipState;
            juce::MessageManager::callAsync ([safe, state]
            {
                if (safe == nullptr || safe->selectedClipState != state
                    || ! safe->selectedClipRebindPending)
                    return;

                safe->selectedClipRebindPending = false;

                if (state.getParent().isValid())
                {
                    safe->selectedClip = safe->findClipWithState (state);
                    return;
                }

                if (safe->selectedClipState.isValid())
                    safe->selectedClipState.removeListener (safe.getComponent());
                safe->selectedClipState = {};
            });
            return;
        }

        if (selectedClipRebindPending)
        {
            selectedClipRebindPending = false;
            selectedClip = findClipWithState (selectedClipState);
        }
    }

    void editStateChanged() override { requestTimelineRefresh (false); }

private:
    void requestTimelineRefresh (bool updateLayout)
    {
        pendingScrollUpdate = pendingScrollUpdate || updateLayout;
        triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        if (pendingScrollUpdate)
        {
            pendingScrollUpdate = false;
            updateScrollBar();
        }

        repaint();
    }

    tracktion::Clip* getClipAt(juce::Point<int> p)
    {
        if (p.x < kHeaderWidth || p.y < rulerH() || p.y >= laneBottom()) return nullptr;
        const int targetY = p.y - rulerH() + scrollY;
        auto rows = getVisibleRows();
        for (int rIdx = 0; rIdx < rows.size(); ++rIdx)
        {
            auto& row = rows.getReference (rIdx);
            if (targetY < row.y || targetY >= row.y + row.height) continue;
            // Ignore clicks inside the track's automation lanes.
            if (targetY >= row.y + getLaneHeight (row.track))
                return nullptr;
            if (auto* a = dynamic_cast<tracktion::AudioTrack*> (row.track)) {
                double time = xToTime ((float) p.x);
                // Clips drawn later lie on top: take the one that is seen.
                const auto clips = a->getClips();
                for (int i = clips.size(); --i >= 0;)
                    if (clips.getUnchecked (i)->getPosition().time.contains (tracktion::TimePosition::fromSeconds (time)))
                        return clips.getUnchecked (i);
            }
            return nullptr;
        }
        return nullptr;
    }

    // -- File-drag ghost state ------------------------------------------------
    bool              fileDragActive        = false;
    juce::StringArray fileDragFiles;
    double            fileDragSnappedTime   = 0.0;
    int               fileDragTargetRowIdx  = -1;   // -1 = drop creates new track
    double            fileDragPreviewLength = 0.0;  // sum of dragged file durations (seconds)

    // -- Plugin-drag state (DragAndDropTarget from Browser) ------------------
    bool pluginDragActive    = false;
    int  pluginDragTargetRow = -1;
    bool instrumentDragged = false, pluginDragBelowTracks = false;

    AudioEngineManager& audioEngine;
public:
    ChordLane chords { audioEngine, { this, [this] (double t) { return timeToX (t); }, [this] (float x) { return xToTime (x); },
                                      [this] (double t) { return snapTime (t); }, [this] { return getSelectedMidiTrack(); },
                                      [this] (tracktion::Track& made) { selectClickedTrack (made, {}); },
                                      [this] { if (hasSelectedClips()) clearSelectedClip(); } } };
private:
    ProjectData& projectData;
    int lastMouseX = -1;
    juce::StringArray selectedIds;
    juce::String selectionAnchorId;   // where a Shift-click range starts
    juce::StringArray collapsedFolders;
    tracktion::AutomatableParameter* draggingParam = nullptr;
    int draggingPointIdx = -1;
    juce::Rectangle<int> draggingCurveArea;
    float automationDragStartVal = 0.0f;
    int   automationDragStartY   = 0;
    bool automationGestureActive = false;
    bool toolGesture = false, muteToolState = false;   // Erase or Mute, dragging over clips
    bool drawingClip = false, drawingAutomation = false;
    int  drawLastX = 0;
    tracktion::EditItemID draggingGainEnvClipID;
    int   draggingGainEnvPointIdx = -1;
    float gainEnvDragStartDb      = 0.0f;
    int   gainEnvDragStartY       = 0;
    tracktion::EditItemID draggingWarpClipID;
    int   draggingWarpMarkerIdx   = -1;
    bool  transientPollScheduled  = false;
    bool dragging = false;
    tracktion::Track*      dragSourceTrack      = nullptr;
    bool                   selectOnMouseUp      = false;   // one of several selected tracks was pressed
    int                    dropInsertBeforeRowIdx = -1;
    tracktion::FolderTrack* dropFolderTarget    = nullptr;
    bool                    dropFolderAsFirstChild = false;
    bool                    dropDetachToTopLevel = false;
    int  dropPreviewY  = -1;
    juce::Rectangle<int> addTrackBtn, addMidiTrackBtn, addFolderBtn;
    bool pendingScrollUpdate = false;

    // Cache track button bounds keyed by track itemID string
    struct TrackButtonBounds {
        tracktion::Track* track = nullptr;
        juce::Rectangle<int> m, s, r, a;  // mute, solo, arm, automation
        juce::Rectangle<int> mode;        // automation mode; empty in a compact header

        struct LaneHeader { juce::String paramKey; juce::Rectangle<int> param, add, remove; };
        std::vector<LaneHeader> lanes;    // the shown automation lanes' headers
        juce::Rectangle<int> anchor;      // where the row is, for finding and sorting
    };
    std::map<juce::String, TrackButtonBounds> trackButtonCache;

    // Screen-reader / keyboard controls over the header buttons, rebuilt after
    // a paint that moved them (scrolling included), never from inside paint.
    Accessibility::ProxyPool headerProxies { *this };
    juce::int64 syncedHeaderLayout = 0;

    struct ProxySync final : juce::AsyncUpdater
    {
        std::function<void()> onUpdate;
        ~ProxySync() override { cancelPendingUpdate(); }
        void handleAsyncUpdate() override { if (onUpdate) onUpdate(); }
    };
    ProxySync headerProxySync;

    juce::int64 headerLayoutSignature() const
    {
        auto mixRect = [] (juce::int64 h, juce::Rectangle<int> r)
        {
            return Aerion::hashMix (h, r);
        };

        juce::int64 h = mixRect (mixRect (mixRect (7, addTrackBtn), addMidiTrackBtn), addFolderBtn);
        h = mixRect (h, getLocalBounds());

        for (auto& [id, b] : trackButtonCache)
        {
            h = Aerion::hashMix (h, (juce::int64) id.hashCode());
            h = Aerion::hashMix (h, (juce::int64) (b.track != nullptr ? b.track->getName().hashCode() : 0));
            h = mixRect (h, b.m);

            for (auto& lane : b.lanes)
                h = mixRect (Aerion::hashMix (h, (juce::int64) lane.paramKey.hashCode()), lane.param);
        }

        return h;
    }

    void syncHeaderProxies()
    {
        syncedHeaderLayout = headerLayoutSignature();
        std::vector<Accessibility::Control> controls;

        auto button = [this] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r,
                              std::function<bool()> isOn = nullptr)
        {
            Accessibility::Control c;
            c.id = id;
            c.title = title;
            c.role = isOn != nullptr ? Accessibility::Role::toggle : Accessibility::Role::button;
            c.bounds = r;
            c.isOn = std::move (isOn);
            c.press = [this, centre = r.getCentre()] { Accessibility::clickAt (*this, centre); };
            return c;
        };

        controls.push_back (button ("addAudio",  "Add audio track", addTrackBtn));
        controls.push_back (button ("addMidi",   "Add MIDI track",  addMidiTrackBtn));
        controls.push_back (button ("addFolder", "Add folder",      addFolderBtn));

        // In the order the rows are shown.
        std::vector<const TrackButtonBounds*> rows;
        for (auto& [id, b] : trackButtonCache)
            rows.push_back (&b);
        std::sort (rows.begin(), rows.end(), [] (auto* x, auto* y) { return x->anchor.getY() < y->anchor.getY(); });

        // Header column below the action bar: rows scrolled under it are left out.
        const auto visible = juce::Rectangle<int> (0, laneTop(), kHeaderWidth, laneBottom() - laneTop());

        for (auto* b : rows)
        {
            auto* t = b->track;
            if (t == nullptr || ! visible.contains (b->anchor))
                continue;

            const auto id = t->itemID.toString();
            const auto name = t->getName();
            controls.push_back (button (id + ":mute", "Mute " + name, b->m, [t] { return t->isMuted (false); }));
            controls.push_back (button (id + ":solo", "Solo " + name, b->s, [t] { return t->isSolo (false); }));
            controls.push_back (button (id + ":arm",  "Record arm " + name, b->r, [this, t] { return audioEngine.isTrackArmed (t); }));
            controls.push_back (button (id + ":automation", "Automation lanes, " + name, b->a,
                                        [t] { return AutomationLanes::isShown (*t); }));
            if (! b->mode.isEmpty())
                controls.push_back (button (id + ":automationMode", "Automation mode, " + name, b->mode));

            for (int i = 0; i < (int) b->lanes.size(); ++i)
            {
                const auto& lane = b->lanes[(size_t) i];
                if (! visible.contains (lane.param))
                    continue;

                auto paramName = audioEngine.getAutomationParamName (t, lane.paramKey);
                if (paramName.isEmpty())
                    paramName = "parameter removed";
                const auto laneId = id + ":lane" + juce::String (i);
                controls.push_back (button (laneId + ":param",  "Automation lane " + juce::String (i + 1) + ", "
                                                                  + name + ": " + paramName, lane.param));
                controls.push_back (button (laneId + ":add",    "Add automation lane below, " + name, lane.add));
                controls.push_back (button (laneId + ":remove", "Remove automation lane " + juce::String (i + 1)
                                                                  + ", " + name, lane.remove));
            }
        }

        std::erase_if (controls, [] (auto& control) { return control.bounds.isEmpty(); });   // taken away by the user
        headerProxies.sync (std::move (controls));
    }

    /** Opens a MIDI clip's notes, in the editor or a window of their own. */
    void openMidiClip (tracktion::MidiClip& midi)
    {
        if (onOpenMidiClipInWindow && Aerion::Behaviour::is ("double.midi", "window"))
            onOpenMidiClipInWindow (midi);
        // Notify MainComponent about MIDI clip double-click (for embedded editor)
        else if (onMidiClipDoubleClicked)
            onMidiClipDoubleClicked (midi);
        else
        {
            // Fallback: open floating window if no callback set
            auto* win = new PianoRollWindow (midi, audioEngine.getEdit(), projectData, audioEngine);
            (void) win;
        }
    }

    // The clips on screen, for the keyboard and screen readers, after the
    // header's controls in the Tab order. They follow a little behind a scroll
    // or zoom, which would otherwise move hundreds of components every frame.
    static constexpr int kClipProxyDelayMs = 100;
    static constexpr int kMaxClipProxies   = 300;
    static constexpr int kClipFocusOrder   = 100000;
    Accessibility::ProxyPool clipProxies { *this };

    struct ClipProxySync final : juce::Timer
    {
        std::function<void()> onTimer;
        void timerCallback() override { stopTimer(); if (onTimer) onTimer(); }
    };
    ClipProxySync clipProxySync;

    /** "1 bar 2 beats": how long a clip is in the song's bars. */
    juce::String describeLength (tracktion::TimeRange range) const
    {
        auto& ts = audioEngine.getEdit().tempoSequence;
        const auto from = ts.toBarsAndBeats (range.getStart());
        const auto to   = ts.toBarsAndBeats (range.getEnd());
        int bars = to.bars - from.bars;
        double beats = std::round ((to.beats.inBeats() - from.beats.inBeats()) * 100.0) / 100.0;
        if (beats < 0.0)
        {
            --bars;
            beats += from.numerator;
        }
        juce::StringArray parts;
        if (bars > 0)                     parts.add (juce::String (bars) + (bars == 1 ? " bar" : " bars"));
        if (beats > 0.0 || bars <= 0)     parts.add (Aerion::Grid::beatsText (beats) + (beats == 1.0 ? " beat" : " beats"));
        return parts.joinIntoString (" ");
    }

    juce::String describeClip (tracktion::Clip& clip) const
    {
        auto& ts = audioEngine.getEdit().tempoSequence;
        const auto range = clip.getPosition().time;
        const auto start = ts.toBarsAndBeats (range.getStart());
        const double beat = start.beats.inBeats() + 1.0;
        return (clip.getTrack() != nullptr ? clip.getTrack()->getName() + ", " : juce::String())
             + "clip " + clip.getName() + ", bar " + juce::String (start.bars + 1)
             + (beat > 1.005 ? " beat " + Aerion::Grid::beatsText (beat) : juce::String())
             + ", " + describeLength (range) + (clip.isMuted() ? ", muted" : "");
    }

    void syncClipProxies()
    {
        std::vector<Accessibility::Control> controls;
        const juce::Rectangle<int> lanes (kHeaderWidth, laneTop(), getWidth() - kHeaderWidth, laneBottom() - laneTop());

        for (auto& row : getVisibleRows())
        {
            auto* track = dynamic_cast<tracktion::AudioTrack*> (row.track);
            const int y = laneTop() + row.y - scrollY;
            if (track == nullptr || y >= lanes.getBottom() || y + getLaneHeight (track) <= lanes.getY())
                continue;

            std::vector<std::pair<double, Accessibility::Control>> inRow;
            for (auto* clip : track->getClips())
            {
                const auto pos = clip->getPosition();
                const auto bounds = clipBodyArea (y, getLaneHeight (track), timeToX (pos.getStart().inSeconds()),
                                                  (float) (pos.getLength().inSeconds() * pxPerSec))
                                        .getSmallestIntegerContainer().getIntersection (lanes);
                if (bounds.isEmpty())
                    continue;

                // Found again by its id each time: an undo can replace the clip.
                const auto itemID = clip->itemID;
                auto find = [this, itemID] { return tracktion::findClipForID (audioEngine.getEdit(), itemID); };
                Accessibility::Control c;
                c.id       = itemID.toString();
                c.title    = describeClip (*clip);
                c.role     = Accessibility::Role::item;
                c.bounds   = bounds;
                c.isOn     = [this, find] { return isClipSelected (find()); };
                c.select   = [this, find] { if (auto* found = find()) { setSelectedClip (found); repaint(); } };
                c.showMenu = [this, find, centre = bounds.getCentre()]
                {
                    auto* found = find();
                    if (found == nullptr)
                        return;
                    if (! isClipSelected (found))
                        setSelectedClip (found);
                    repaint();
                    if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (found))
                        showAudioClipContextMenu (*wave, localPointToGlobal (centre));
                    else
                        showClipContextMenu (*found, localPointToGlobal (centre));
                };
                c.press = [this, find, menu = c.showMenu]
                {
                    auto* midi = dynamic_cast<tracktion::MidiClip*> (find());
                    if (midi == nullptr)
                        menu();
                    else if (! isClipTrackFrozenOrFreezing (audioEngine, midi))
                        openMidiClip (*midi);
                };
                inRow.emplace_back (pos.getStart().inSeconds(), std::move (c));
            }

            std::stable_sort (inRow.begin(), inRow.end(), [] (auto& a, auto& b) { return a.first < b.first; });
            for (auto& [start, c] : inRow)
                if ((int) controls.size() < kMaxClipProxies)
                    controls.push_back (std::move (c));
        }

        clipProxies.sync (std::move (controls), kClipFocusOrder);
    }

    // Horizontal scroll position in whole pixels at the current zoom: the time
    // at the lane area's left edge is scrollPx / pxPerSec.
    double scrollPx  = 0.0;
    double pxPerSec  = 100.0;
    int    scrollY   = 0;
    double verticalZoom = 1.0;   // getLaneHeight: saved heights times this

    // Follow Playback (followPlayhead): the state seen on the previous frame.
    bool   followPlayback       = false;
    bool   rulerTimecode        = false;   // View > Ruler Time
    bool   followPlayheadInView = true;
    bool   followWasPlaying     = false;
    double followLastSeconds    = 0.0;
    double followScrollPx       = 0.0;
    juce::ScrollBar horizontalScrollBar { false };
    juce::ScrollBar verticalScrollBar   { true };
    juce::Slider    zoomSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::Slider    verticalZoomSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    static constexpr int kZoomGlyphW = 16;

    struct TooltipInfo
    {
        juce::String text;
        juce::Rectangle<int> bounds;
        bool isValid = false;
    };
    TooltipInfo currentTooltip;

    // Per-clip waveform images, keyed by Tracktion EditItemID raw value. A
    // clip's waveform is cut into tiles kWaveTileW pixels wide, counted from the
    // clip's left edge, and only tiles on screen are rendered. Because tiles are
    // anchored to the clip rather than to the visible area, scrolling moves a
    // waveform without changing a single pixel of it, and newly scrolled-in
    // tiles are the only ones rendered. Any change of zoom, clip size, trim or
    // loaded audio drops the clip's tiles.
    static constexpr int kWaveTileW = 256;

    struct WaveformCacheEntry {
        juce::int64 source = 0;   // pitch edits give a clip another file of the same length
        std::map<int, juce::Image> tiles;      // tile index -> image
        juce::int64   lastPaint     = 0;
        juce::Colour  colour;                  // the track's, baked into the tiles
        double        pxPerSec      = 0.0;
        double        offset        = 0.0;     // clip offset into the source, seconds
        double        clipLen       = 0.0;
        double        speed         = 1.0;
        int           width         = 0;       // whole waveform, pixels
        int           height        = 0;
        juce::int64   samplesLoaded = -1;
        bool          software      = false;   // image type matches the renderer
        float         scale         = 1.0f;    // tiles are in physical pixels at this scale
        float         gain          = 1.0f;    // clip gain, as a vertical zoom
        bool          reversed      = false;
        tracktion::HashCode warpHash = 0;      // non-zero when warped, tracks marker positions
    };
    std::map<uint64_t, WaveformCacheEntry> waveformCache;
    juce::int64 paintCount = 0;

    /** Thousands of clips scrolled past would keep hundreds of MB of pictures,
        and deleted clips theirs: past a limit, those not drawn for longest go. */
    void trimWaveformCache()
    {
        constexpr juce::int64 most = 96 << 20, enough = 64 << 20;
        if (++paintCount % 32 != 0)
            return;

        juce::int64 total = 0;
        std::vector<std::pair<juce::int64, uint64_t>> byAge;
        std::map<uint64_t, juce::int64> sizes;
        for (const auto& [id, entry] : waveformCache)
        {
            juce::int64 bytes = 0;
            for (const auto& [index, image] : entry.tiles)
                bytes += (juce::int64) image.getWidth() * image.getHeight() * 4;
            total += bytes;
            sizes[id] = bytes;
            byAge.push_back ({ entry.lastPaint, id });
        }
        if (total <= most)
            return;

        std::sort (byAge.begin(), byAge.end());
        for (const auto& [age, id] : byAge)
        {
            if (total <= enough || age >= paintCount - 32)
                break;
            total -= sizes[id];
            waveformCache.erase (id);
        }
    }
    // The bar and beat lines of the repaint that is running: x and how strong.
    std::vector<std::pair<int, float>> gridLines;
    void drawGridLines (juce::Graphics& g, int top, int height, float strength) const
    {
        for (const auto& [x, alpha] : gridLines)
        {
            g.setColour (Theme::border.withAlpha (alpha * strength));
            g.fillRect (x, top, 1, height);
        }
    }

    ClipFrameCache clipFrames;   // nine-slice clip bodies, see UI/ClipFrame.h

    // -- Private helpers ------------------------------------------------------

    static juce::Colour waveBackground (juce::Colour track)
    {
        return Theme::bgBase.interpolatedWith (track, 0.24f);
    }

    void updateFileDragState (int x, int y)
    {
        // Time position (snapped to beat grid if snap is on)
        double rawTime = xToTime ((float) x);
        if (snapEnabled)
        {
            auto& ts = audioEngine.getEdit().tempoSequence;
            auto beats = ts.toBeats (tracktion::TimePosition::fromSeconds (rawTime));
            double snapped = std::round (beats.inBeats() / snapInterval) * snapInterval;
            rawTime = ts.toTime (tracktion::BeatPosition::fromBeats (snapped)).inSeconds();
        }
        fileDragSnappedTime = juce::jmax (0.0, rawTime);

        // Which track row is under the cursor?
        const int virtualY = y - rulerH() + scrollY;
        auto rows = getVisibleRows();
        fileDragTargetRowIdx = -1;
        for (int i = 0; i < rows.size(); ++i)
        {
            if (virtualY >= rows[i].y && virtualY < rows[i].y + rows[i].height)
            {
                // Only land on audio tracks; folders and others -> create new track
                if (dynamic_cast<tracktion::AudioTrack*> (rows[i].track) != nullptr)
                    fileDragTargetRowIdx = i;
                break;
            }
        }

        // Ghost clip width = sum of dragged audio file durations
        fileDragPreviewLength = 0.0;
        for (auto& s : fileDragFiles)
        {
            juce::File f (s);
            if (f.existsAsFile())
            {
                tracktion::AudioFile af (audioEngine.getEngine(), f);
                double len = af.getLength();
                if (len > 0.0) fileDragPreviewLength += len;
            }
        }
        if (fileDragPreviewLength <= 0.0)
            fileDragPreviewLength = 2.0; // fallback width so ghost is visible
    }

    void updatePluginDragTarget (int x, int y)
    {
        // Anywhere on a track's row: its header or its clips.
        pluginDragBelowTracks = false;
        if (x < 0 || y < rulerH() || y >= laneBottom())
        {
            pluginDragTargetRow = -1;
            return;
        }
        const int virtualY = y - rulerH() + scrollY;
        auto rows = getVisibleRows();
        pluginDragTargetRow = -1;
        for (int i = 0; i < rows.size(); ++i)
            if (virtualY >= rows[i].y && virtualY < rows[i].y + rows[i].height)
                { pluginDragTargetRow = i; break; }
        pluginDragBelowTracks = instrumentDragged && pluginDragTargetRow < 0;
    }
};

//==============================================================================
// The playhead, on its own transparent layer above the Timeline and the same
// size. It is a sibling of the Timeline, not a child: moving it makes the
// parent redraw the old and new strips, which draws the Timeline from its
// cached layer instead of re-running Timeline::paint.
class TimelinePlayheadOverlay : public juce::Component
{
public:
    TimelinePlayheadOverlay (Timeline& t, AudioEngineManager& ae) : timeline (t), audioEngine (ae)
    {
        setInterceptsMouseClicks (false, false);
    }

    /** Call once per display frame: repaints only when the playhead moved to
        another pixel, whether from playback, a locate, a scroll or a zoom. */
    void update()
    {
        const int x = juce::roundToInt (timeline.timeToX (audioEngine.getTransportPosition()));
        if (x == lastX)
            return;

        repaintStrip (lastX);
        repaintStrip (x);
        lastX = x;
    }

    void paint (juce::Graphics& g) override
    {
        const float x = timeline.timeToX (audioEngine.getTransportPosition());
        if (x <= (float) Timeline::kHeaderWidth || x >= (float) (getWidth() - Timeline::kVScrollW))
            return;

        // Drawn over the lanes but not over the footer.
        g.setColour (Theme::playhead);
        g.drawLine (x, 0.0f, x, (float) (getHeight() - Timeline::kFooterH), 1.5f);
        juce::Path head;
        head.addTriangle (x - 6.0f, 0.0f, x + 6.0f, 0.0f, x, 10.0f);
        g.fillPath (head);
    }

private:
    // Wide enough for the 12 px head and anti-aliased line edges.
    void repaintStrip (int x)
    {
        if (x > -9000)
            repaint (x - 8, 0, 16, getHeight());
    }

    Timeline& timeline;
    AudioEngineManager& audioEngine;
    int lastX = -10000;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TimelinePlayheadOverlay)
};
