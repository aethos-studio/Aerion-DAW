#pragma once

// Insert bar (plugin overview): one track's plugin chain side by side, in
// signal order, each plugin working in its own slot: a slim header (power,
// number, name, preset with previous and next, pop out, menu) over the
// plugin's own window, or for Aerion's built-in plugins a card of knobs.
//
// The bar is as tall as the user makes it, and every plugin is fitted to that
// height: resized if the plugin allows it, else scaled if it supports scaling
// (AudioEngineManager::fitEmbeddedEditor). A plugin that does neither keeps
// its own size; the row scrolls sideways a plugin at a time, and one taller
// than the bar offers its own window. The bar sits at the bottom of the main
// window (with the Mixer, the Piano Roll, or on its own) and also opens in a
// window of its own (PluginOverviewWindow).
//
// A plugin has one editor at a time. The view that shows it claims it through
// AudioEngineManager; the others say where it is, with a button to show it
// there instead. A plugin window is a native window that cannot be partly
// shown, so a slot is either shown whole or not at all.

#include "ViewShared.h"
#include "../UI/PanelWindow.h"
#include <map>
#include <set>

class InsertRack : public juce::Component,
                   public AudioEngineManager::PluginWindowListener,
                   private juce::Timer,
                   private juce::AsyncUpdater,
                   public juce::DragAndDropTarget,
                   private juce::ScrollBar::Listener
{
public:
    static constexpr int kHeaderH     = 24;
    static constexpr int kPad         = 8;
    static constexpr int kSlotGap     = 8;
    static constexpr int kSlotHeaderH = 28;
    static constexpr int kEditorInset = 3;
    static constexpr int kMinSlotW    = 220;
    static constexpr int kAddSlotW    = 44;
    static constexpr int kKnobCols    = 4;
    static constexpr int kKnobCellH   = 56;
    static constexpr int kKnobSize    = 30;
    static constexpr int kKnobCellW   = 68;
    static constexpr int kCardInsetX  = 10;
    static constexpr int kCardInsetY  = 8;
    static constexpr int kCardW       = kKnobCols * kKnobCellW + 2 * kCardInsetX;
    static constexpr int kScrollH     = 12;   // the scroll bar under the row

    /** Everything above the plugin windows. */
    static constexpr int kChromeH    = kHeaderH + 2 * kPad + kSlotHeaderH;
    /** The least height that is useful: two rows of knobs. */
    static constexpr int kPreferredH = kChromeH + 2 * kCardInsetY + 2 * kKnobCellH + kScrollH;
    /** The compact bar's live strip under each plugin's name: its main
        values as small bars that move with the plugin, and can be dragged. */
    static constexpr int kStripH     = 26;
    /** The compact bar: names and the live strip, about a third of the old
        default. New projects open the bar at this height; drag it taller for
        knobs or the plugin's own window. */
    static constexpr int kCompactH   = kChromeH + kStripH + kScrollH;
    static constexpr int kMinW       = 560;

    /** The plugins shown for a track. The app shows its third-party inserts;
        tests can show built-in plugins. */
    std::function<juce::Array<tracktion::Plugin*> (tracktion::Track*)> getPlugins =
        [] (tracktion::Track* t) { return AudioEngineManager::getInsertDevices (t); };

    /** In the main window: opens the Plugin Overview window (unset: no button). */
    std::function<void()> onOpenOverviewWindow;
    /** In its own window: docks the bar back into the main window (unset: no button). */
    std::function<void()> onDock;

    explicit InsertRack (AudioEngineManager& ae, bool inOwnWindow = false)
        : audioEngine (ae), ownWindow (inOwnWindow)
    {
        setTitle (ownWindow ? "Plugin overview" : "Insert bar");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        setWantsKeyboardFocus (true);   // or a click gives it to the first button, and Space presses that
        setOpaque (true);

        clip.addAndMakeVisible (row);
        addAndMakeVisible (clip);

        scrollBar.setAutoHide (true);
        scrollBar.setColour (juce::ScrollBar::thumbColourId, Theme::textMuted.withAlpha (0.55f));
        scrollBar.setColour (juce::ScrollBar::trackColourId, Theme::bgPanel);
        scrollBar.addListener (this);
        addAndMakeVisible (scrollBar);

        audioEngine.addPluginWindowListener (this);
        watcher = std::make_unique<PlacementWatcher> (*this);
    }

    ~InsertRack() override
    {
        watcher.reset();
        stopTimer();
        cancelPendingUpdate();
        dropAllEditors();
        if (clip.isOnDesktop())
            clip.removeFromDesktop();
        scrollBar.removeListener (this);
        audioEngine.removePluginWindowListener (this);
    }

    /** Shows `track`'s inserts (nullptr: none). Safe to call with the same track. */
    void setTrack (tracktion::Track* track)
    {
        const auto id = track != nullptr ? track->itemID : tracktion::EditItemID();
        if (id == trackID)
            return;

        trackID = id;
        scrollX = 0;
        dropAllEditors();
        layoutView();
    }

    tracktion::Track* getTrack() const
    {
        if (! trackID.isValid())
            return nullptr;

        auto& edit = audioEngine.getEdit();
        if (auto* master = edit.getMasterTrack(); master != nullptr && master->itemID == trackID)
            return master;

        return tracktion::findTrackForID (edit, trackID);
    }

    /** Scrolls the row so that `plugin` starts at its left edge. */
    void selectPlugin (tracktion::Plugin* plugin)
    {
        layoutView();
        for (auto& sl : slots)
            if (sl.plugin == plugin)
                setScrollX (sl.bounds.getX() - kPad);
    }

    /** How far the row is scrolled, in pixels. */
    int getScrollX() const noexcept   { return scrollX; }

    /** The least height that is useful. */
    static constexpr int getPreferredHeight() noexcept   { return kPreferredH; }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    /** Brings the accessible controls up to date with the last paint (for tests). */
    void syncAccessibleControlsNow() { cancelPendingUpdate(); handleAsyncUpdate(); }

    /** Number of plugin slots drawn by the last paint. */
    int getNumCards() const noexcept { return (int) slots.size(); }

    /** Number of plugin windows working inside the view (for tests). */
    int getNumEmbeddedEditors() const
    {
        int n = 0;
        for (auto& [id, e] : editors)
            n += e != nullptr && e->isVisible() ? 1 : 0;
        return n;
    }

    void visibilityChanged() override
    {
        if (isShowing())
        {
            startTimerHz (20);
            needsLayout = true;
        }
        else
        {
            // Hidden plugin windows still cost CPU: they go, and come back on show.
            stopTimer();
            dropAllEditors();
        }
        placeClip();
    }

    void parentHierarchyChanged() override { visibilityChanged(); }
    void resized() override                 { layoutView(); }

    // A plugin's own window is about to open: it takes the plugin's editor.
    void pluginWindowOpening (tracktion::Plugin& plugin) override
    {
        if (editors.count (plugin.itemID) > 0)
        {
            dropEditor (plugin.itemID, false);
            needsLayout = true;
        }
    }

    void embeddedEditorClaimed (tracktion::EditItemID id, PluginWindowListener*) override
    {
        lentAway.insert (id);
        dropEditor (id, false);
        needsLayout = true;
    }

    void embeddedEditorReleased (tracktion::EditItemID id, PluginWindowListener*) override
    {
        if (lentAway.erase (id) > 0)
            needsLayout = true;
    }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("InsertRack::paint");

        g.fillAll (Theme::bgBase);
        g.setColour (Theme::border);
        g.drawLine (0.0f, 0.5f, (float) getWidth(), 0.5f);

        auto* track = getTrack();
        const auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();
        overviewBtn = {};
        updateTrackColour (track);
        paintHeader (g, track, plugins);
        scheduleProxySync();
    }

    /** The row of plugins, in the row's own (scrolling) coordinates. */
    void paintRow (juce::Graphics& g)
    {
        AERION_PROFILE_SCOPE ("InsertRack::paintRow");

        g.fillAll (Theme::bgBase);

        auto* track = getTrack();
        const auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();
        paintedSignature = signatureFor (track, plugins);
        hits.clearQuick();
        updateTrackColour (track);

        if (track == nullptr)
        {
            g.setColour (Theme::textMuted.withAlpha (0.7f));
            g.setFont (Theme::uiSize (11.0f));
            g.drawText ("Select a track to see its inserts here.",
                        juce::Rectangle<int> (scrollX, 0, juce::jmax (1, clip.getWidth()), row.getHeight()),
                        juce::Justification::centred, false);
            scheduleProxySync();
            return;
        }

        // While something is dragged over the bar, the visible part of the row is a drop zone.
        if (dropIndex >= 0)
        {
            const auto zone = juce::Rectangle<int> (scrollX, 0, juce::jmax (1, clip.getWidth()), row.getHeight())
                                  .toFloat().reduced (3.0f);
            g.setColour (Theme::accent.withAlpha (0.05f));
            g.fillRoundedRectangle (zone, 8.0f);
            juce::Path outline, dashed;
            outline.addRoundedRectangle (zone, 8.0f);
            const float dashes[] = { 6.0f, 4.0f };
            juce::PathStrokeType (1.2f).createDashedStroke (dashed, outline, dashes, 2);
            g.setColour (Theme::accent.withAlpha (0.45f));
            g.fillPath (dashed);
        }

        for (int i = 0; i < (int) slots.size(); ++i)
        {
            const auto& s = slots[(size_t) i];

            // The chain may have changed since the last layout: wait for the next one.
            if (! plugins.contains (s.plugin))
            {
                needsLayout = true;
                continue;
            }

            hits.add (paintSlot (g, s, plugins.indexOf (s.plugin)));
        }

        if (! addSlotBounds.isEmpty())
            paintAddSlot (g, addSlotBounds, plugins.isEmpty());

        // The plugin being moved stays in place, dimmed, until it is dropped.
        if (reorder.started && reorder.plugin != nullptr)
            for (auto& sl : slots)
                if (sl.plugin == reorder.plugin)
                {
                    g.setColour (Theme::bgBase.withAlpha (0.6f));
                    g.fillRoundedRectangle (sl.bounds.withHeight (kSlotHeaderH).toFloat(), 7.0f);
                    g.setColour (Theme::accent.withAlpha (0.8f));
                    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                    g.drawText ("MOVING", sl.bounds.withHeight (kSlotHeaderH), juce::Justification::centred, false);
                }

        // Where a dragged plugin would land: a glowing line with round caps.
        if (dropIndex >= 0)
        {
            const int x = dropIndex < (int) slots.size() ? slots[(size_t) dropIndex].bounds.getX() - kSlotGap / 2
                                                         : addSlotBounds.getX() - kSlotGap / 2;
            const float top = (float) kPad + 2.0f, bottom = (float) (row.getHeight() - kPad) - 2.0f;
            const auto bar = juce::Rectangle<float> ((float) x - 1.5f, top, 3.0f, juce::jmax (0.0f, bottom - top));
            g.setColour (Theme::accent.withAlpha (0.12f));
            g.fillRoundedRectangle (bar.expanded (7.0f, 0.0f), 7.0f);
            g.setColour (Theme::accent.withAlpha (0.28f));
            g.fillRoundedRectangle (bar.expanded (3.0f, 0.0f), 4.0f);
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (bar, 1.5f);
            for (float y : { top, bottom })
            {
                g.setColour (Theme::accent);
                g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre ({ (float) x, y }));
                g.setColour (Theme::bgBase);
                g.fillEllipse (juce::Rectangle<float> (3.5f, 3.5f).withCentre ({ (float) x, y }));
            }
        }

        // A plugin that just landed glows for a moment.
        if (const float t = landedGlow(); t > 0.0f)
            for (auto& sl : slots)
                if (sl.plugin->itemID == landedID)
                {
                    g.setColour (Theme::accent.withAlpha (0.25f * t));
                    g.drawRoundedRectangle (sl.bounds.toFloat().expanded (2.5f), 9.0f, 4.0f);
                    g.setColour (Theme::accent.withAlpha (0.9f * t));
                    g.drawRoundedRectangle (sl.bounds.toFloat().expanded (0.5f), 7.5f, 1.5f);
                }

        scheduleProxySync();
    }

    //==========================================================================
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! overviewBtn.contains (e.getPosition()))
            return;
        if (ownWindow)
        {
            if (onDock) onDock();
        }
        else if (getTrack() != nullptr && onOpenOverviewWindow)
        {
            onOpenOverviewWindow();
        }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
    {
        scrollByWheel (w);
    }

    // Drops reach the bar itself as well as its row: while the row is a
    // separate window, JUCE may find the main window first at the same spot.
    // The row starts at the bar's left edge, scrolled by scrollX.
    bool isInterestedInDragSource (const SourceDetails& d) override  { return isInterestedInDrop (d.description.toString()); }
    void itemDragEnter (const SourceDetails& d) override             { dragOver (d.localPosition.x + scrollX); }
    void itemDragMove (const SourceDetails& d) override              { dragOver (d.localPosition.x + scrollX); }
    void itemDragExit (const SourceDetails&) override                { dragEnded(); }
    void itemDropped (const SourceDetails& d) override               { dropped (d.description.toString(), d.localPosition.x + scrollX); }

    // The row's mouse, in the row's coordinates.
    void rowMouseDown (const juce::MouseEvent& e)
    {
        auto* track = getTrack();
        if (track == nullptr)
            return;

        const auto pos = e.getPosition();

        if (addSlotBounds.contains (pos))
        {
            showAddPlugin (track, addSlotBounds);
            return;
        }

        for (auto& hit : hits)
        {
            if (! hit.bounds.contains (pos) || ! isLivePlugin (track, hit.plugin))
                continue;

            auto* plugin = hit.plugin;

            for (int i = 0; i < hit.knobs.size(); ++i)
            {
                auto& knob = hit.knobs.getReference (i);
                if (! knob.bounds.contains (pos))
                    continue;

                if (e.mods.isPopupMenu())
                {
                    showKnobMenu (*plugin, i, knob.param, e.getScreenPosition());
                    return;
                }

                if (frozen (track)) { showFrozenTrackInsertAlert(); return; }

                drag.param      = knob.param;
                drag.plugin     = plugin;
                drag.startY     = e.y;
                drag.startValue = knob.param->getCurrentNormalisedValue();
                knob.param->parameterChangeGestureBegin();
                return;
            }

            if (e.mods.isPopupMenu() || hit.menuBtn.contains (pos))
            {
                showInsertContextMenu (audioEngine, track, plugin, e.getScreenPosition(),
                                       [this, id = plugin->itemID, was = track != nullptr ? getPlugins (track).indexOf (plugin) : -1]
                                       {
                                           const auto now = getTrack() != nullptr ? getPlugins (getTrack()) : juce::Array<tracktion::Plugin*>();
                                           if (auto* p = now[was]; now.size() > was && p != nullptr && p->itemID != id)
                                               for (auto* other : now)
                                                   if (other->itemID == id)
                                                       markLanded (id);
                                           layoutView();
                                       }, true);
                return;
            }

            if (hit.powerBtn.contains (pos))
            {
                if (frozen (track)) { showFrozenTrackInsertAlert(); return; }
                audioEngine.setPluginBypassed (plugin, plugin->isEnabled());
                repaintAll();
                return;
            }

            if (hit.prevBtn.contains (pos))   { stepPreset (*plugin, -1); return; }
            if (hit.nextBtn.contains (pos))   { stepPreset (*plugin, 1); return; }

            if (hit.popOutBtn.contains (pos))
            {
                if (isWindowOpen (*plugin))
                {
                    plugin->windowState->closeWindowExplicitly();   // back into the bar
                    needsLayout = true;
                }
                else
                {
                    plugin->showWindowExplicitly();                 // its own window takes the editor
                }
                return;
            }

            if (hit.actionBtn.contains (pos))
            {
                switch (hit.kind)
                {
                    case SlotKind::poppedOut:
                        if (plugin->windowState != nullptr)
                            plugin->windowState->closeWindowExplicitly();
                        needsLayout = true;
                        break;
                    case SlotKind::elsewhere:
                        lentAway.erase (plugin->itemID);   // show it here: the other view lets go
                        layoutView();
                        break;
                    case SlotKind::tooBig:
                        plugin->showWindowExplicitly();
                        break;
                    case SlotKind::knobs:
                    case SlotKind::editor:
                    case SlotKind::strip:
                        break;
                }
                return;
            }

            // Anywhere else: drag it to move the plugin in the chain. A click on
            // a name or a preset does its work on release, once it is no drag.
            reorder.plugin = plugin;
            reorder.openOnClick = hit.kind == SlotKind::knobs && hit.nameArea.contains (pos);
            if (hit.presetArea.contains (pos))
                reorder.presetArea = hit.presetArea;
            return;
        }
    }

    void rowMouseDrag (const juce::MouseEvent& e)
    {
        if (reorder.plugin != nullptr && ! reorder.started && e.getDistanceFromDragStart() > 5
             && isLivePlugin (getTrack(), reorder.plugin))
        {
            if (frozen (getTrack()))
            {
                reorder = {};
                showFrozenTrackInsertAlert();
                return;
            }

            if (auto* container = juce::DragAndDropContainer::findParentDragContainerFor (this))
            {
                reorder.started = true;
                container->startDragging ("INSERT:" + juce::String (reorder.plugin->itemID.getRawID()), &row,
                                          makeDragChip (reorder.plugin->getName()), true);
                row.repaint();
            }
            return;
        }

        if (drag.param == nullptr || ! isLivePlugin (getTrack(), drag.plugin))
            return;

        const float pixelsForFullRange = e.mods.isShiftDown() ? 800.0f : 180.0f;
        const float v = juce::jlimit (0.0f, 1.0f, drag.startValue + (float) (drag.startY - e.y) / pixelsForFullRange);
        drag.param->setNormalisedParameter (v, juce::sendNotification);
        repaintAll();
    }

    void rowMouseUp (const juce::MouseEvent&)
    {
        if (drag.param != nullptr && isLivePlugin (getTrack(), drag.plugin))
            drag.param->parameterChangeGestureEnd();

        const auto pressed = reorder;
        drag = {};
        reorder = {};

        if (pressed.plugin != nullptr && ! pressed.started && isLivePlugin (getTrack(), pressed.plugin))
        {
            if (pressed.openOnClick)
                pressed.plugin->showWindowExplicitly();
            else if (! pressed.presetArea.isEmpty())
                showPresetMenu (*pressed.plugin, row.localAreaToGlobal (pressed.presetArea));
        }
        repaintAll();
    }

    //==========================================================================
    /** A hand where a plugin can be picked up. */
    void rowMouseMove (const juce::MouseEvent& e)
    {
        row.setMouseCursor (canPickUpAt (e.getPosition()) ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    /** True where a drag moves a plugin: its whole slot, apart from the controls. */
    bool canPickUpAt (juce::Point<int> pos) const
    {
        auto* track = getTrack();
        if (track == nullptr || frozen (track))
            return false;

        for (auto& hit : hits)
            if (hit.bounds.contains (pos))
            {
                for (auto& r : { hit.powerBtn, hit.menuBtn, hit.prevBtn, hit.nextBtn, hit.popOutBtn, hit.actionBtn })
                    if (r.contains (pos))
                        return false;
                for (auto& knob : hit.knobs)
                    if (knob.bounds.contains (pos))
                        return false;
                return true;
            }
        return false;
    }

    // Drops: a plugin from the Browser goes in where it is dropped; a plugin
    // dragged within the bar moves there.
    bool isInterestedInDrop (const juce::String& description) const
    {
        auto* track = getTrack();
        return track != nullptr && ! frozen (track)
            && (description.startsWith ("PLUGIN:") || description.startsWith ("INSERT:"));
    }

    /** Where a drop at `x` (row coordinates) goes in the chain. */
    int dropIndexAt (int x) const
    {
        for (int i = 0; i < (int) slots.size(); ++i)
            if (x < slots[(size_t) i].bounds.getCentreX())
                return i;
        return (int) slots.size();
    }

    void dragOver (int x)
    {
        const int index = dropIndexAt (x);
        if (index != dropIndex)
        {
            dropIndex = index;
            row.repaint();
        }

        dragViewX = x - scrollX;
    }

    /** Near an edge the row scrolls for as long as a dragged plugin is held
        there, so any place in a long chain is reachable. */
    void scrollWhileDragging()
    {
        if (dropIndex < 0)
            return;

        const int before = scrollX;
        if (dragViewX < 40)                        setScrollX (scrollX - 24);
        else if (dragViewX > clip.getWidth() - 40) setScrollX (scrollX + 24);
        if (scrollX != before)
            dragOver (dragViewX + scrollX);
    }

    void dragEnded()
    {
        dropIndex = -1;
        row.repaint();
    }

    void dropped (const juce::String& description, int x)
    {
        const int index = dropIndexAt (x);
        dragEnded();

        auto* track = getTrack();
        if (track == nullptr || frozen (track))
            return;

        if (description.startsWith ("PLUGIN:"))
        {
            Aerion::UndoStep::begin (audioEngine.getUndoManager(), "Add Plugin");
            const Aerion::UndoStep::Hold oneStep;   // adding it and moving it into place
            if (auto desc = audioEngine.findDevice (description))
                if (auto p = audioEngine.addPluginToTrack (track, *desc))
                {
                    if (getPlugins (track).contains (p.get()))
                    {
                        audioEngine.moveInsertDevice (track, p.get(), index);
                        markLanded (p->itemID);
                    }
                    else
                    {
                        p->showWindowExplicitly();   // not shown in the bar
                    }
                }
        }
        else if (description.startsWith ("INSERT:"))
        {
            const auto raw = description.fromFirstOccurrenceOf ("INSERT:", false, false).getLargeIntValue();
            const auto plugins = getPlugins (track);
            for (int i = 0; i < plugins.size(); ++i)
                if ((juce::int64) plugins[i]->itemID.getRawID() == raw)
                {
                    // Its own place is taken out first: later places move one to the left.
                    audioEngine.moveInsertDevice (track, plugins[i], index > i ? index - 1 : index);
                    markLanded (plugins[i]->itemID);
                    break;
                }
        }

        layoutView();
    }

    void rowMouseDoubleClick (const juce::MouseEvent& e)
    {
        auto* track = getTrack();
        if (track == nullptr || frozen (track))
            return;

        for (auto& hit : hits)
            for (auto& knob : hit.knobs)
                if (knob.bounds.contains (e.getPosition()) && isLivePlugin (track, hit.plugin))
                {
                    resetToDefault (*knob.param);
                    return;
                }
    }

    void rowMouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        auto* track = getTrack();
        if (track == nullptr)
            return;

        // Over a knob the wheel turns it; anywhere else it scrolls the row.
        if (! frozen (track))
            for (auto& hit : hits)
                for (auto& knob : hit.knobs)
                    if (knob.bounds.contains (e.getPosition()) && isLivePlugin (track, hit.plugin))
                    {
                        const float step = (w.deltaY != 0.0f ? w.deltaY : w.deltaX) * (e.mods.isShiftDown() ? 0.05f : 0.2f);
                        knob.param->parameterChangeGestureBegin();
                        knob.param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, knob.param->getCurrentNormalisedValue() + step),
                                                            juce::sendNotification);
                        knob.param->parameterChangeGestureEnd();
                        repaintAll();
                        return;
                    }

        scrollByWheel (w);
    }

    void scrollByWheel (const juce::MouseWheelDetails& w)
    {
        const float delta = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        setScrollX (scrollX - juce::roundToInt (delta * 600.0f));
    }

    void setScrollX (int x)
    {
        x = juce::jlimit (0, juce::jmax (0, contentW - clip.getWidth()), x);
        if (x == scrollX)
            return;

        scrollX = x;
        row.setTopLeftPosition (-scrollX, 0);
        scrollBar.setCurrentRangeStart (scrollX, juce::dontSendNotification);
    }

private:
    /** What a slot shows under its header. */
    enum class SlotKind
    {
        knobs,       // a built-in plugin, or one whose window cannot be shown here
        editor,      // the plugin's own window, working
        tooBig,      // its window cannot get small enough for the bar: open it on its own
        poppedOut,   // its window is open on its own
        elsewhere,   // another view shows it
        strip        // the bar is too low for knobs or its window: its main values, live
    };

    struct Slot
    {
        tracktion::Plugin* plugin = nullptr;
        SlotKind kind = SlotKind::knobs;
        juce::Rectangle<int> bounds;
        bool hasEditor = false;   // a window of its own can be shown
    };

    struct KnobHit
    {
        juce::Rectangle<int> bounds;
        tracktion::AutomatableParameter* param = nullptr;
    };

    /** Where the last paint put a slot's controls. */
    struct SlotHit
    {
        tracktion::Plugin* plugin = nullptr;
        SlotKind kind = SlotKind::knobs;
        juce::Rectangle<int> bounds, powerBtn, nameArea, presetArea, prevBtn, nextBtn, popOutBtn, menuBtn, actionBtn, delayArea;
        juce::Array<KnobHit> knobs;
    };

    struct Drag
    {
        tracktion::AutomatableParameter* param = nullptr;
        tracktion::Plugin* plugin = nullptr;
        int startY = 0;
        float startValue = 0.0f;
    };

    /** The row of plugins, as wide as the whole chain; it scrolls inside the clip. */
    struct Row : public juce::Component,
                 public juce::DragAndDropTarget
    {
        explicit Row (InsertRack& r) : rack (r)
        {
            setOpaque (true);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paint (juce::Graphics& g) override                 { rack.paintRow (g); }
        void paintOverChildren (juce::Graphics& g) override     { rack.proxies.paintFocusRing (g); }
        void mouseDown (const juce::MouseEvent& e) override     { rack.rowMouseDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override     { rack.rowMouseDrag (e); }
        void mouseUp (const juce::MouseEvent& e) override       { rack.rowMouseUp (e); }
        void mouseMove (const juce::MouseEvent& e) override     { rack.rowMouseMove (e); }
        void mouseDoubleClick (const juce::MouseEvent& e) override { rack.rowMouseDoubleClick (e); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
        {
            rack.rowMouseWheelMove (e, w);
        }
        // A plugin window changed its own size: lay out again.
        void childBoundsChanged (juce::Component*) override     { rack.needsLayout = true; }

        bool isInterestedInDragSource (const SourceDetails& d) override { return rack.isInterestedInDrop (d.description.toString()); }
        void itemDragEnter (const SourceDetails& d) override            { rack.dragOver (d.localPosition.x); }
        void itemDragMove (const SourceDetails& d) override             { rack.dragOver (d.localPosition.x); }
        void itemDragExit (const SourceDetails&) override               { rack.dragEnded(); }
        void itemDropped (const SourceDetails& d) override              { rack.dropped (d.description.toString(), d.localPosition.x); }

        InsertRack& rack;
    };

    /** The visible part of the row. On Windows, while the bar shows, it is a
        native child window of the main window: plugin windows are native too,
        and only a native parent clips them at the bar's edges as they scroll. */
    struct Clip : public juce::Component
    {
        explicit Clip (InsertRack& r) : rack (r)
        {
            setOpaque (true);
            setMouseClickGrabsKeyboardFocus (false);
        }

        void paint (juce::Graphics& g) override   { g.fillAll (Theme::bgBase); }
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& w) override
        {
            rack.scrollByWheel (w);
        }

        InsertRack& rack;
    };

    /** Keeps the clip over the bar when anything above the bar moves, shows or hides. */
    struct PlacementWatcher : public juce::ComponentMovementWatcher
    {
        explicit PlacementWatcher (InsertRack& r) : juce::ComponentMovementWatcher (&r), rack (r) {}

        using juce::ComponentMovementWatcher::componentMovedOrResized;
        using juce::ComponentMovementWatcher::componentVisibilityChanged;

        void componentMovedOrResized (bool, bool) override   { rack.placeClip(); }
        void componentPeerChanged() override                 { rack.placeClip(); }
        void componentVisibilityChanged() override           { rack.visibilityChanged(); }

        InsertRack& rack;
    };

    AudioEngineManager& audioEngine;
    const bool ownWindow;
    tracktion::EditItemID trackID;
    std::vector<Slot> slots;
    juce::Array<SlotHit> hits;
    juce::Rectangle<int> addSlotBounds, overviewBtn;
    int scrollX = 0;    // how far the row is scrolled
    int dropIndex = -1; // where a dragged plugin would land, or -1
    int dragViewX = 0;  // where it is held over the visible part
    tracktion::EditItemID landedID;      // the plugin last dropped, glowing for a moment
    juce::uint32 landedAt = 0;
    static constexpr juce::uint32 kLandedGlowMs = 700;

    struct Reorder
    {
        tracktion::Plugin* plugin = nullptr;
        juce::Rectangle<int> presetArea;   // pressed on it: a click opens the preset list
        bool openOnClick = false;   // a knob card's name: a click opens its window
        bool started = false;
    };
    Reorder reorder;
    int contentW = 0;   // the whole chain's width
    Drag drag;
    juce::int64 paintedSignature = 0;
    juce::int64 laidOutStructure = 0;
    juce::int64 syncedLayout = -1;
    bool needsLayout = false;
    juce::Colour trackColour { Theme::active };

    std::map<tracktion::EditItemID, std::unique_ptr<juce::Component>> editors;   // plugin windows in the bar
    std::map<tracktion::EditItemID, juce::int64> fitRequests;   // what each was last fitted for
    // While the bar is being resized, plugin windows are not fitted, made or
    // dropped: heavy plugin windows take long to redraw at a new size and to
    // open, and a drag would do that many times a second. They catch up once
    // the height has stayed put for kSettleMs.
    static constexpr double kSettleMs = 250.0;
    int lastRoomH = -1;
    double roomChangedAt = 0.0;
    std::set<tracktion::EditItemID> failedEditors;              // no window to show: knobs
    std::set<tracktion::EditItemID> lentAway;                   // shown by another view

    Row row { *this };
    Clip clip { *this };
    juce::ScrollBar scrollBar { false };
    void* clipParent = nullptr;   // the native window the clip is a child of
    std::unique_ptr<PlacementWatcher> watcher;

    Accessibility::ProxyPool proxies { row };            // the row's controls
    Accessibility::ProxyPool headerProxies { *this };    // the header's

    //==========================================================================
    void markLanded (tracktion::EditItemID id)
    {
        landedID = id;
        landedAt = juce::Time::getMillisecondCounter();
    }

    /** 1 just after a drop, fading to 0. */
    float landedGlow() const
    {
        if (! landedID.isValid())
            return 0.0f;
        const auto elapsed = juce::Time::getMillisecondCounter() - landedAt;
        return elapsed >= kLandedGlowMs ? 0.0f : 1.0f - (float) elapsed / (float) kLandedGlowMs;
    }

    /** What follows the mouse while a plugin is dragged: its name on a chip. */
    juce::ScaledImage makeDragChip (const juce::String& label) const
    {
        const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForPoint (getScreenBounds().getCentre());
        const float scale = display != nullptr ? juce::jmax (1.0f, (float) display->scale) : 1.0f;
        const auto font = Theme::uiSize (11.0f).withStyle (juce::Font::bold);
        const int textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, label));
        const int w = juce::jlimit (110, 280, textW + 44), h = 30;

        juce::Image img (juce::Image::ARGB, juce::roundToInt ((float) w * scale), juce::roundToInt ((float) h * scale), true);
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

            // A grip, then the name.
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

    void repaintAll()
    {
        Component::repaint();
        row.repaint();
    }

    void updateTrackColour (tracktion::Track* track)
    {
        if (track != nullptr)
            trackColour = audioEngine.getTrackColour (track);
    }

    void scrollBarMoved (juce::ScrollBar*, double start) override
    {
        setScrollX (juce::roundToInt (start));
    }

    juce::Rectangle<int> clipArea() const
    {
        return { 0, kHeaderH, getWidth(), juce::jmax (0, getHeight() - kHeaderH - kScrollH) };
    }

    /** Puts the clip over the bar: a native child window while it shows
        (Windows), a plain child otherwise. Plugin windows belong to the
        clip's window, so they go before it changes windows. */
    void placeClip()
    {
        auto* top = getTopLevelComponent();
        auto* topPeer = top != nullptr && top != this ? top->getPeer() : nullptr;
       #if JUCE_WINDOWS
        const bool native = topPeer != nullptr && isShowing();
       #else
        const bool native = false;
       #endif

        if (native)
        {
            auto* handle = topPeer->getNativeHandle();
            if (! clip.isOnDesktop() || clipParent != handle)
            {
                dropAllEditors();
                if (clip.isOnDesktop())
                    clip.removeFromDesktop();
                if (clip.getParentComponent() != nullptr)
                    clip.getParentComponent()->removeChildComponent (&clip);

                clip.addToDesktop (0, handle);
                clipParent = handle;
                needsLayout = true;
            }
            clip.setBounds (top->getLocalArea (this, clipArea()));
            clip.setVisible (true);
        }
        else
        {
            if (clip.isOnDesktop())
            {
                dropAllEditors();
                clip.removeFromDesktop();
                clipParent = nullptr;
            }
            if (clip.getParentComponent() != this)
                addAndMakeVisible (clip, 0);
            clip.setBounds (clipArea());
        }
    }

    bool frozen (tracktion::Track* track) const
    {
        return track != nullptr && isInsertTrackFrozen (audioEngine, track);
    }

    bool isLivePlugin (tracktion::Track* track, tracktion::Plugin* plugin) const
    {
        return track != nullptr && plugin != nullptr && getPlugins (track).contains (plugin);
    }

    static bool isWindowOpen (tracktion::Plugin& p)
    {
        return p.windowState != nullptr && p.windowState->isWindowShowing();
    }

    void stepPreset (tracktion::Plugin& plugin, int delta)
    {
        const int count = audioEngine.getPluginNumPrograms (&plugin);
        auto* ext = dynamic_cast<tracktion::ExternalPlugin*> (&plugin);
        if (count <= 1 || ext == nullptr)
            return;

        const int next = ((ext->getCurrentProgram() + delta) % count + count) % count;
        audioEngine.setPluginProgram (&plugin, next);
        repaintAll();
    }

    static juce::String presetText (tracktion::Plugin& plugin)
    {
        if (auto* ext = dynamic_cast<tracktion::ExternalPlugin*> (&plugin))
        {
            const auto name = ext->getCurrentProgramName();
            if (name.isNotEmpty())
                return name;
            return ext->getNumPrograms() > 1 ? juce::String ("Program ") + juce::String (ext->getCurrentProgram() + 1)
                                             : juce::String ("Default");
        }
        return "Default";
    }

    static juce::String valueText (tracktion::AutomatableParameter& p, float normalised)
    {
        auto text = p.valueToString (p.valueRange.convertFrom0to1 (normalised));
        const auto label = p.getLabel();
        if (label.isNotEmpty() && ! text.endsWithIgnoreCase (label))
            text << " " << label;
        return text;
    }

    /** A knob's name without the group a plugin puts in front ("GAIN: Input" -> "Input"). */
    static juce::String shortName (tracktion::AutomatableParameter& p)
    {
        auto name = p.getParameterName().trim();
        if (name.containsChar (':'))
            if (auto rest = name.fromLastOccurrenceOf (":", false, false).trim(); rest.isNotEmpty())
                return rest;
        return name;
    }

    //==========================================================================
    void dropEditor (tracktion::EditItemID id, bool tellOthers = true)
    {
        auto it = editors.find (id);
        if (it == editors.end())
            return;

        editors.erase (it);
        fitRequests.erase (id);

        if (tellOthers)
            audioEngine.notifyEmbeddedEditorReleased (id, this);
    }

    void dropAllEditors()
    {
        std::vector<tracktion::EditItemID> ids;
        for (auto& [id, e] : editors)
            ids.push_back (id);
        for (auto id : ids)
            dropEditor (id);
    }

    juce::Component* getOrCreateEditor (tracktion::Plugin& p)
    {
        if (auto it = editors.find (p.itemID); it != editors.end())
            return it->second.get();

        // Others let go first: a plugin hands out one editor at a time.
        audioEngine.notifyEmbeddedEditorClaimed (p.itemID, this);
        auto e = audioEngine.createEmbeddedEditor (p);

        if (e == nullptr)
        {
            failedEditors.insert (p.itemID);   // shows knobs from now on
            audioEngine.notifyEmbeddedEditorReleased (p.itemID, this);
            return nullptr;
        }

        row.addChildComponent (*e);
        return (editors[p.itemID] = std::move (e)).get();
    }

    //==========================================================================
    // Layout: which plugins show, how, and where their windows go. Runs on
    // resize, scroll, and when the chain or a window changes (see timerCallback).
    void layoutView()
    {
        needsLayout = false;
        auto* track = getTrack();
        const auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();
        laidOutStructure = structureSignature (track, plugins);

        slots.clear();
        addSlotBounds = {};

        // Windows of plugins that left the chain go with them.
        {
            std::vector<tracktion::EditItemID> gone;
            for (auto& [id, e] : editors)
                if (std::none_of (plugins.begin(), plugins.end(), [id = id] (auto* p) { return p->itemID == id; }))
                    gone.push_back (id);
            for (auto id : gone)
                dropEditor (id);
        }

        placeClip();

        const int clipW = getWidth();
        const int clipH = juce::jmax (0, getHeight() - kHeaderH - kScrollH);
        const int slotH = juce::jmax (0, clipH - 2 * kPad);
        const int editorRoomH = juce::jmax (0, slotH - kSlotHeaderH - 2 * kEditorInset);
        const bool live = isShowing();       // no plugin windows while hidden, or in tests
        const bool isFrozen = frozen (track);
        const int addW = plugins.isEmpty() ? 200 : kAddSlotW;

        const double now = juce::Time::getMillisecondCounterHiRes();
        if (editorRoomH != lastRoomH)
        {
            // The first layout of a bar is not a resize.
            roomChangedAt = lastRoomH < 0 ? 0.0 : now;
            lastRoomH = editorRoomH;
        }
        const bool settling = live && now - roomChangedAt < kSettleMs;

        // Every plugin, side by side; the row scrolls when the chain is wider than the bar.
        int x = kPad;

        for (int i = 0; i < plugins.size(); ++i)
        {
            auto* p = plugins[i];
            const auto id = p->itemID;

            if (track == nullptr)
            {
                dropEditor (id);
                continue;
            }

            Slot s;
            s.plugin = p;
            int w = kCardW;
            const bool canEdit = live && ! isFrozen && AudioEngineManager::hasOwnEditor (*p) && failedEditors.count (id) == 0;
            s.hasEditor = canEdit;

            if (editorRoomH < kKnobCellH)
            {
                // Too low for a row of knobs or any window: the live strip.
                // An embedded window is let go (another view may hold it).
                s.kind = SlotKind::strip;
                if (canEdit)
                {
                    w = kMinSlotW;
                    if (lentAway.count (id) == 0 && ! settling)
                        dropEditor (id);   // while resizing it only hides
                }
            }
            else if (canEdit)
            {
                w = kMinSlotW;

                if (isWindowOpen (*p))
                {
                    dropEditor (id);
                    s.kind = SlotKind::poppedOut;
                }
                else if (lentAway.count (id) > 0)
                {
                    dropEditor (id, false);
                    s.kind = SlotKind::elsewhere;
                }
                else if (settling)
                {
                    // Mid-resize: a window that already fits stays as it is;
                    // otherwise the live strip until the height settles.
                    const auto it = editors.find (id);
                    if (it != editors.end() && it->second->getHeight() <= editorRoomH)
                    {
                        s.kind = SlotKind::editor;
                        w = juce::jmax (kMinSlotW, it->second->getWidth() + 2 * kEditorInset);
                    }
                    else
                    {
                        s.kind = SlotKind::strip;
                    }
                }
                else if (auto* e = getOrCreateEditor (*p))
                {
                    // Fitted to the bar's height again whenever the bar or the
                    // window changes size, until the two settle.
                    const auto request = (juce::int64) editorRoomH * 100000 + e->getHeight();
                    if (fitRequests[id] != request)
                    {
                        AudioEngineManager::fitEmbeddedEditor (*e, editorRoomH);
                        fitRequests[id] = (juce::int64) editorRoomH * 100000 + e->getHeight();
                    }

                    const int editorW = e->getWidth() + 2 * kEditorInset;
                    if (e->getHeight() > editorRoomH)
                        s.kind = SlotKind::tooBig;
                    else
                    {
                        s.kind = SlotKind::editor;
                        w = juce::jmax (kMinSlotW, editorW);
                    }
                }
            }

            s.bounds = { x, kPad, w, slotH };
            slots.push_back (s);
            x += w + kSlotGap;
        }

        if (track != nullptr)
        {
            addSlotBounds = { x, kPad, addW, slotH };
            x += addW;
        }

        contentW = x + kPad;
        scrollX = juce::jlimit (0, juce::jmax (0, contentW - clipW), scrollX);
        row.setBounds (-scrollX, 0, juce::jmax (contentW, clipW), clipH);

        scrollBar.setBounds (kPad, getHeight() - kScrollH + 1, juce::jmax (0, getWidth() - 2 * kPad), kScrollH - 3);
        scrollBar.setRangeLimits (0.0, (double) juce::jmax (contentW, clipW), juce::dontSendNotification);
        scrollBar.setCurrentRange ((double) scrollX, (double) clipW, juce::dontSendNotification);

        // Windows go where their slots are; the others hide until they fit again.
        for (auto& [id, e] : editors)
        {
            const auto it = std::find_if (slots.begin(), slots.end(),
                                          [id = id] (const Slot& s) { return s.plugin->itemID == id && s.kind == SlotKind::editor; });
            if (it != slots.end())
            {
                const auto area = it->bounds.withTrimmedTop (kSlotHeaderH).reduced (kEditorInset);
                e->setTopLeftPosition (area.getX() + (area.getWidth() - e->getWidth()) / 2, area.getY());
                e->setVisible (true);
            }
            else
            {
                e->setVisible (false);
            }
        }

        if (settling)
            needsLayout = true;   // the timer lays out again until the height settles

        repaintAll();
        scheduleProxySync();
    }

    /** What decides the layout: the chain and how each plugin shows. */
    juce::int64 structureSignature (tracktion::Track* track, const juce::Array<tracktion::Plugin*>& plugins) const
    {
        juce::int64 h = (juce::int64) trackID.getRawID() * 31;
        auto mix = [&h] (juce::int64 v) { h = h * 1000003 + v; };
        mix (frozen (track) ? 1 : 0);
        mix (isShowing() ? 1 : 0);

        for (auto* p : plugins)
        {
            mix ((juce::int64) (juce::pointer_sized_int) p);
            mix (isWindowOpen (*p) ? 1 : 0);
            mix (audioEngine.hasPluginFaulted (p) ? 1 : 0);
        }
        return h;
    }

    //==========================================================================
    void paintHeader (juce::Graphics& g, tracktion::Track* track, const juce::Array<tracktion::Plugin*>& plugins)
    {
        auto header = getLocalBounds().removeFromTop (kHeaderH).reduced (kPad + 4, 0);
        g.setColour (Theme::active);
        g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        g.drawText (ownWindow ? "CHANNEL" : "INSERTS", header.removeFromLeft (ownWindow ? 70 : 60),
                    juce::Justification::centredLeft, false);

        if ((! ownWindow && onOpenOverviewWindow && track != nullptr) || (ownWindow && onDock))
        {
            overviewBtn = header.removeFromRight (70).withSizeKeepingCentre (70, 17);
            drawPill (g, overviewBtn, ownWindow ? "DOCK" : "DETACH", false, Theme::active);
            header.removeFromRight (8);
        }

        if (frozen (track))
        {
            g.setColour (Theme::meterYellow);
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText ("FROZEN", header.removeFromRight (60), juce::Justification::centredRight, false);
        }

        if (track != nullptr && ! plugins.isEmpty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (juce::String (plugins.size()) + (plugins.size() == 1 ? " plugin" : " plugins"),
                        header.removeFromRight (120), juce::Justification::centredRight, false);
        }

        if (track != nullptr)
        {
            auto dot = header.removeFromLeft (14).withSizeKeepingCentre (8, 8).toFloat();
            g.setColour (trackColour);
            g.fillEllipse (dot);
        }

        g.setColour (track != nullptr ? Theme::textMain : Theme::textMuted);
        g.setFont (Theme::uiSize (10.5f).withStyle (track != nullptr ? juce::Font::bold : juce::Font::plain));
        const juce::String trackName = track == nullptr ? juce::String ("No track selected")
                                     : track == audioEngine.getMasterTrack() ? juce::String ("Master")
                                                                             : track->getName();
        g.drawText (trackName, header, juce::Justification::centredLeft, true);
    }

public:
    /** "5.3 ms", or nothing for a plugin that adds no delay. */
    static juce::String delayText (double seconds)
    {
        const double ms = 1000.0 * seconds;
        return ms < 0.05 ? juce::String() : (ms < 9.95 ? juce::String (ms, 1) : juce::String (juce::roundToInt (ms))) + " ms";
    }
private:

    /** A slot's shadow, face, track-colour stripe and border. */
    void paintSlotFace (juce::Graphics& g, juce::Rectangle<int> r, tracktion::Plugin& plugin)
    {
        const bool bypassed = ! plugin.isEnabled();
        const bool faulted  = audioEngine.hasPluginFaulted (&plugin);
        const auto rf = r.toFloat();
        constexpr float radius = 7.0f;

        g.setColour (juce::Colours::black.withAlpha (0.35f));
        g.fillRoundedRectangle (rf.translated (0.0f, 2.0f), radius);
        g.setGradientFill (juce::ColourGradient (bypassed ? Theme::bgPanel : Theme::surface, rf.getX(), rf.getY(),
                                                 Theme::bgPanel.darker (0.15f), rf.getX(), rf.getY() + (float) kSlotHeaderH * 2.0f, false));
        g.fillRoundedRectangle (rf, radius);

        {
            juce::Path face;
            face.addRoundedRectangle (rf, radius);
            juce::Graphics::ScopedSaveState clip (g);
            g.reduceClipRegion (face);
            g.setColour (trackColour.withAlpha (bypassed ? 0.35f : 0.9f));
            g.fillRect (rf.withHeight (2.5f));
        }

        g.setColour (faulted ? Theme::meterRed.withAlpha (0.8f) : Theme::border.withAlpha (0.85f));
        g.drawRoundedRectangle (rf.reduced (0.5f), radius, 1.0f);
    }

    SlotHit paintSlot (juce::Graphics& g, const Slot& s, int index)
    {
        auto& plugin = *s.plugin;
        SlotHit hit;
        hit.plugin = &plugin;
        hit.kind = s.kind;
        hit.bounds = s.bounds;

        paintSlotFace (g, s.bounds, plugin);

        const bool bypassed = ! plugin.isEnabled();
        const bool faulted = audioEngine.hasPluginFaulted (&plugin);

        // Header: grip, power, number and name, preset with previous and next, pop out, menu.
        auto head = s.bounds.withHeight (kSlotHeaderH).reduced (8, 0).withTrimmedTop (2);
        if (! frozen (getTrack()))
        {
            const auto grip = head.removeFromLeft (10).toFloat();
            g.setColour (Theme::textMuted.withAlpha (0.8f));
            for (int column = 0; column < 2; ++column)
                for (int dot = -1; dot <= 1; ++dot)
                    g.fillEllipse (juce::Rectangle<float> (2.0f, 2.0f).withCentre ({ grip.getX() + 1.0f + 4.0f * (float) column, grip.getCentreY() + 4.0f * (float) dot }));
        }
        hit.powerBtn = head.removeFromLeft (16).withSizeKeepingCentre (14, 14);
        paintPower (g, hit.powerBtn, bypassed);
        head.removeFromLeft (6);

        hit.menuBtn = head.removeFromRight (16).withSizeKeepingCentre (16, 16);
        {
            const auto c = hit.menuBtn.toFloat().getCentre();
            juce::Path chevron;
            chevron.startNewSubPath (c.x - 3.5f, c.y - 1.5f);
            chevron.lineTo (c.x, c.y + 2.0f);
            chevron.lineTo (c.x + 3.5f, c.y - 1.5f);
            g.setColour (Theme::textMuted);
            g.strokePath (chevron, juce::PathStrokeType (1.3f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const bool stripWithWindow = s.kind == SlotKind::strip && s.hasEditor;
        if (s.kind == SlotKind::editor || s.kind == SlotKind::tooBig || s.kind == SlotKind::poppedOut || stripWithWindow)
        {
            head.removeFromRight (4);
            const bool open = s.kind == SlotKind::poppedOut || (stripWithWindow && isWindowOpen (plugin));
            const juce::String label = stripWithWindow ? (open ? "CLOSE" : "WINDOW") : (open ? "BRING BACK" : "POP OUT");
            const int pillW = label == "BRING BACK" ? 74 : 58;
            hit.popOutBtn = head.removeFromRight (pillW).withSizeKeepingCentre (pillW, 16);
            drawPill (g, hit.popOutBtn, label, open, Theme::active);
        }

        // How much later the sound leaves the plugin. Aerion makes up for it on the other tracks.
        if (const auto delay = delayText (plugin.getLatencySeconds()); delay.isNotEmpty() && head.getWidth() > 130)
        {
            head.removeFromRight (6);
            const auto font = Theme::uiSize (9.0f);
            hit.delayArea = head.removeFromRight (juce::roundToInt (juce::GlyphArrangement::getStringWidth (font, delay)) + 2);
            g.setFont (font);
            g.setColour (Theme::textMuted);
            g.drawText (delay, hit.delayArea, juce::Justification::centredRight, false);
        }

        const bool canStep = audioEngine.getPluginNumPrograms (&plugin) > 1;
        if (canStep && head.getWidth() > 150)
        {
            head.removeFromRight (6);
            hit.nextBtn = head.removeFromRight (16).withSizeKeepingCentre (16, 16);
            hit.prevBtn = head.removeFromRight (16).withSizeKeepingCentre (16, 16);
            auto arrow = [&g] (juce::Rectangle<int> r, bool left)
            {
                const auto c = r.toFloat().getCentre();
                const float d = left ? 1.0f : -1.0f;
                juce::Path a;
                a.startNewSubPath (c.x + 2.0f * d, c.y - 3.5f);
                a.lineTo (c.x - 2.0f * d, c.y);
                a.lineTo (c.x + 2.0f * d, c.y + 3.5f);
                g.setColour (Theme::textMain.withAlpha (0.8f));
                g.strokePath (a, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            };
            arrow (hit.prevBtn, true);
            arrow (hit.nextBtn, false);
        }

        head.removeFromRight (6);
        const auto nameFont = Theme::uiSize (10.5f).withStyle (juce::Font::bold);
        const auto name = juce::String (index + 1) + "  " + plugin.getName();
        const int nameW = juce::jmin (head.getWidth() * 3 / 5,
                                      juce::roundToInt (juce::GlyphArrangement::getStringWidth (nameFont, name)) + 2);
        hit.nameArea = head.removeFromLeft (nameW);
        g.setColour (Theme::textMain.withMultipliedAlpha (bypassed ? 0.5f : 1.0f));
        g.setFont (nameFont);
        g.drawText (name, hit.nameArea, juce::Justification::centredLeft, true);

        head.removeFromLeft (8);
        hit.presetArea = head;
        g.setFont (Theme::uiSize (9.5f));
        g.setColour (faulted ? Theme::meterRed : Theme::textMuted);
        g.drawText (faulted ? juce::String ("Stopped after a crash") : presetText (plugin),
                    hit.presetArea, juce::Justification::centredLeft, true);

        // Body.
        const auto body = s.bounds.withTrimmedTop (kSlotHeaderH).reduced (kEditorInset);
        auto message = [&] (const juce::String& text, const juce::String& button)
        {
            auto area = body.reduced (10, 0).withSizeKeepingCentre (body.getWidth() - 20, juce::jmin (body.getHeight(), 70));
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            g.drawFittedText (text, area.removeFromTop (40), juce::Justification::centred, 3);
            hit.actionBtn = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), 116), 20);
            drawPill (g, hit.actionBtn, button, false, Theme::active);
        };

        switch (s.kind)
        {
            case SlotKind::editor:
                // Behind the window, seen only while it opens.
                g.setColour (juce::Colours::black);
                g.fillRect (body);
                break;

            case SlotKind::tooBig:
                message ("Too big for the bar at this height, and it cannot shrink further.", "OPEN ITS WINDOW");
                break;

            case SlotKind::poppedOut:
                message ("Open in its own window.", "BRING BACK");
                break;

            case SlotKind::elsewhere:
                message (ownWindow ? "Shown in the insert bar." : "Shown in the Plugin Overview window.", "SHOW HERE");
                break;

            case SlotKind::knobs:
                paintKnobs (g, body.reduced (kCardInsetX - kEditorInset, kCardInsetY - kEditorInset), plugin, hit);
                break;

            case SlotKind::strip:
                paintStrip (g, body.reduced (kCardInsetX - kEditorInset, 1), plugin, hit);
                break;
        }

        return hit;
    }

    /** The compact bar's live strip: the plugin's first parameters side by
        side, each a name, its value and a thin bar, repainted as they move. */
    void paintStrip (juce::Graphics& g, juce::Rectangle<int> inner, tracktion::Plugin& plugin, SlotHit& hit)
    {
        if (inner.getHeight() < 8)
            return;
        const float alpha = plugin.isEnabled() ? 1.0f : 0.5f;
        const auto params = audioEngine.getRackParameters (plugin);
        if (params.isEmpty())
        {
            g.setColour (Theme::textMuted.withAlpha (0.6f));
            g.setFont (Theme::uiSize (9.5f));
            g.drawText ("No parameters", inner, juce::Justification::centredLeft, false);
            return;
        }

        constexpr int minCellW = 64, gap = 8;
        const int count = juce::jlimit (1, params.size(), (inner.getWidth() + gap) / (minCellW + gap));
        const int cellW = (inner.getWidth() - gap * (count - 1)) / count;
        for (int i = 0; i < count; ++i)
        {
            auto* param = params[i];
            const juce::Rectangle<int> cell (inner.getX() + i * (cellW + gap), inner.getY(), cellW, inner.getHeight());
            const float v = juce::jlimit (0.0f, 1.0f, param->getCurrentNormalisedValue());
            const bool active = drag.param == param;

            auto text = cell.withTrimmedBottom (5);
            g.setFont (Theme::uiSize (9.0f));
            const auto value = valueText (*param, v);
            const int valueW = juce::jmin (text.getWidth() / 2,
                                           juce::roundToInt (juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), value)) + 2);
            g.setColour (Theme::textMain.withAlpha (0.9f * alpha));
            g.drawText (value, text.removeFromRight (valueW), juce::Justification::centredRight, false);
            g.setColour (Theme::textMuted.withAlpha (alpha));
            g.drawText (shortName (*param), text.withTrimmedRight (4), juce::Justification::centredLeft, true);

            const auto bar = cell.withTop (cell.getBottom() - 3).toFloat();
            g.setColour (Theme::border.withAlpha (0.9f));
            g.fillRoundedRectangle (bar, 1.5f);
            g.setColour ((active ? Theme::accent : trackColour).withAlpha ((active ? 1.0f : 0.85f) * alpha));
            g.fillRoundedRectangle (bar.withWidth (juce::jmax (3.0f, bar.getWidth() * v)), 1.5f);

            hit.knobs.add ({ cell, param });
        }
    }

    void paintKnobs (juce::Graphics& g, juce::Rectangle<int> inner, tracktion::Plugin& plugin, SlotHit& hit)
    {
        const float alpha = plugin.isEnabled() ? 1.0f : 0.5f;
        const auto params = audioEngine.getRackParameters (plugin);
        if (params.isEmpty())
        {
            g.setColour (Theme::textMuted.withAlpha (0.6f));
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("No parameters", inner, juce::Justification::centred, false);
            return;
        }

        for (int i = 0; i < params.size(); ++i)
        {
            const juce::Rectangle<int> cell (inner.getX() + (i % kKnobCols) * kKnobCellW,
                                             inner.getY() + (i / kKnobCols) * kKnobCellH,
                                             kKnobCellW, kKnobCellH);
            if (cell.getBottom() > inner.getBottom() + kCardInsetY)
                break;

            auto* param = params[i];
            paintKnob (g, cell, *param, alpha, drag.param == param);
            hit.knobs.add ({ cell, param });
        }
    }

    static void paintAddSlot (juce::Graphics& g, juce::Rectangle<int> r, bool empty)
    {
        juce::Path outline;
        outline.addRoundedRectangle (r.toFloat().reduced (0.5f), 7.0f);
        g.setColour (juce::Colours::white.withAlpha (0.015f));
        g.fillPath (outline);
        juce::Path dashed;
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (Theme::border.brighter (0.2f));
        g.fillPath (dashed);

        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        const juce::String label ("Add a plugin");
        const float textW = empty ? juce::GlyphArrangement::getStringWidth (g.getCurrentFont(), label) + 8.0f : 0.0f;
        const float d = 22.0f;
        const auto centre = r.toFloat().getCentre();
        const auto circle = juce::Rectangle<float> (centre.x - (d + textW) * 0.5f, centre.y - d * 0.5f, d, d);

        g.setColour (Theme::active.withAlpha (0.18f));
        g.fillEllipse (circle);
        g.setColour (Theme::accent.withAlpha (0.7f));
        g.drawEllipse (circle.reduced (0.5f), 1.0f);
        const auto cc = circle.getCentre();
        g.drawLine (cc.x - 5.0f, cc.y, cc.x + 5.0f, cc.y, 1.6f);
        g.drawLine (cc.x, cc.y - 5.0f, cc.x, cc.y + 5.0f, 1.6f);

        if (empty)
        {
            g.setColour (Theme::textMuted);
            g.drawText (label, juce::Rectangle<float> (circle.getRight() + 8.0f, circle.getY(), textW, d),
                        juce::Justification::centredLeft, false);
        }
    }

    void paintKnob (juce::Graphics& g, juce::Rectangle<int> cell, tracktion::AutomatableParameter& param,
                    float alpha, bool dragging) const
    {
        auto area = cell;
        const auto knob = area.removeFromTop (kKnobSize + 2).withSizeKeepingCentre (kKnobSize, kKnobSize).toFloat();

        const float v = juce::jlimit (0.0f, 1.0f, param.getCurrentNormalisedValue());
        const float start = juce::MathConstants<float>::pi * 1.25f;
        const float end   = juce::MathConstants<float>::pi * 2.75f;
        const float angle = start + v * (end - start);
        const auto c = knob.getCentre();
        const float r = knob.getWidth() * 0.5f - 2.0f;

        const juce::PathStrokeType arcStroke (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

        juce::Path groove;
        groove.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.strokePath (groove, arcStroke);

        if (v > 0.001f)
        {
            juce::Path value;
            value.addCentredArc (c.x, c.y, r, r, 0.0f, start, angle, true);

            // A soft glow under the arc, then the arc from deep to light blue.
            g.setColour (Theme::accent.withAlpha ((dragging ? 0.30f : 0.16f) * alpha));
            g.strokePath (value, juce::PathStrokeType (6.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
            g.setGradientFill (juce::ColourGradient (Theme::active.withMultipliedAlpha (alpha), c.x - r, c.y + r,
                                                     Theme::accent.withMultipliedAlpha (alpha), c.x + r, c.y - r, false));
            g.strokePath (value, arcStroke);
        }

        // Body: a small shadow, then a dome lit from above.
        const float br = r - 4.5f;
        const auto body = juce::Rectangle<float> (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.fillEllipse (body.translated (0.0f, 1.0f));
        g.setGradientFill (juce::ColourGradient (Theme::surface.brighter (dragging ? 0.55f : 0.38f), c.x, body.getY(),
                                                 Theme::surface.darker (0.25f), c.x, body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (juce::Colours::white.withAlpha (0.07f));
        g.drawEllipse (body.reduced (0.5f), 1.0f);

        // Pointer: from part-way out to the rim.
        const float sx = std::sin (angle), sy = -std::cos (angle);
        g.setColour (Theme::textMain.withMultipliedAlpha (0.95f * alpha));
        g.drawLine ({ c.x + br * 0.25f * sx, c.y + br * 0.25f * sy, c.x + (br - 1.5f) * sx, c.y + (br - 1.5f) * sy }, 1.8f);

        if (audioEngine.getMidiMappingText (&param).isNotEmpty())
            paintMidiMappedBadge (g, juce::Rectangle<float> (knob.getRight() - 8.0f, knob.getY() - 2.0f, 11.0f, 11.0f));

        area = area.reduced (2, 0);
        area.removeFromTop (2);
        g.setFont (Theme::uiSize (8.5f));
        g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
        g.drawFittedText (valueText (param, v), area.removeFromTop (11), juce::Justification::centred, 1, 0.8f);
        g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
        g.drawFittedText (shortName (param), area.removeFromTop (11), juce::Justification::centred, 1, 0.8f);
    }

    static void paintPower (juce::Graphics& g, juce::Rectangle<int> r, bool bypassed)
    {
        auto b = r.toFloat();
        g.setColour (bypassed ? Theme::surface : Theme::active.withAlpha (0.25f));
        g.fillEllipse (b);
        g.setColour (bypassed ? Theme::textMuted : Theme::active);
        g.drawEllipse (b.reduced (0.5f), 1.0f);
        juce::Path power;
        const auto c = b.getCentre();
        power.addCentredArc (c.x, c.y, 3.5f, 3.5f, 0.0f, 0.7f, juce::MathConstants<float>::twoPi - 0.7f, true);
        power.startNewSubPath (c.x, c.y - 4.5f);
        power.lineTo (c.x, c.y - 0.5f);
        g.strokePath (power, juce::PathStrokeType (1.2f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    //==========================================================================
    void showAddPlugin (tracktion::Track* track, juce::Rectangle<int> anchor)
    {
        if (frozen (track)) { showFrozenTrackInsertAlert(); return; }

        const auto id = trackID;
        PluginPicker::show (audioEngine, row.localAreaToGlobal (anchor),
                            [this, id] (const juce::PluginDescription& d)
                            {
                                if (id != trackID)
                                    return;
                                // A plugin not shown in the bar opens its window.
                                if (auto* t = getTrack())
                                    if (auto p = audioEngine.addPluginToTrack (t, d))
                                    {
                                        if (! getPlugins (t).contains (p.get()))
                                            p->showWindowExplicitly();
                                    }
                                layoutView();
                            });
    }

    void showPresetMenu (tracktion::Plugin& plugin, juce::Rectangle<int> screenArea)
    {
        const int count = audioEngine.getPluginNumPrograms (&plugin);
        if (count <= 1)
            return;

        juce::PopupMenu m;
        const int current = dynamic_cast<tracktion::ExternalPlugin*> (&plugin) != nullptr
                              ? static_cast<tracktion::ExternalPlugin&> (plugin).getCurrentProgram() : -1;
        for (int i = 0; i < juce::jmin (count, 512); ++i)
        {
            auto name = audioEngine.getPluginProgramName (&plugin, i);
            m.addItem (i + 1, name.isNotEmpty() ? name : "Program " + juce::String (i + 1), true, i == current);
        }

        juce::Component::SafePointer<InsertRack> safe (this);
        auto* p = &plugin;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenArea),
                         [safe, p] (int chosen)
                         {
                             if (chosen <= 0 || safe == nullptr || ! safe->isLivePlugin (safe->getTrack(), p))
                                 return;
                             safe->audioEngine.setPluginProgram (p, chosen - 1);
                             safe->repaintAll();
                         });
    }

    void showKnobMenu (tracktion::Plugin& plugin, int slot, tracktion::AutomatableParameter* param,
                       juce::Point<int> screenPos)
    {
        constexpr int kReset = 1, kLearn = 2, kClearMapping = 3, kDefaultParam = 4, kResetAll = 5, kParamBase = 1000;

        const auto candidates = AudioEngineManager::getRackCandidateParameters (plugin);
        const auto mapping = audioEngine.getMidiMappingText (param);

        juce::PopupMenu choose;
        for (int i = 0; i < juce::jmin (candidates.size(), 1000); ++i)
            choose.addItem (kParamBase + i, candidates[i]->getParameterName(), true, candidates[i] == param);

        juce::PopupMenu m;
        m.addItem (kReset, "Reset to Default");
        m.addSeparator();
        m.addItem (kLearn, "MIDI Learn");
        if (mapping.isNotEmpty())
            m.addItem (kClearMapping, "Clear MIDI Mapping (" + mapping + ")");
        m.addSeparator();
        m.addSubMenu ("Show Parameter", choose);
        m.addItem (kDefaultParam, "Show Default Parameter");
        m.addItem (kResetAll, "Reset All Knobs");

        juce::Component::SafePointer<InsertRack> safe (this);
        auto* p = &plugin;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
                         [safe, p, slot, param, candidates] (int chosen)
                         {
                             if (chosen <= 0 || safe == nullptr || ! safe->isLivePlugin (safe->getTrack(), p))
                                 return;

                             auto& ae = safe->audioEngine;
                             const bool paramStillShown = ae.getRackParameters (*p).contains (param);

                             if (chosen == kReset && paramStillShown && ! safe->frozen (safe->getTrack()))
                                 safe->resetToDefault (*param);
                             else if (chosen == kLearn && paramStillShown)
                                 ae.learnParameter (*param);
                             else if (chosen == kClearMapping && paramStillShown)
                                 ae.clearMidiMapping (param);
                             else if (chosen == kDefaultParam)
                                 ae.setRackParameter (*p, slot, nullptr);
                             else if (chosen == kResetAll)
                                 ae.resetRackParameters (*p);
                             else if (chosen >= kParamBase && chosen - kParamBase < candidates.size())
                                 ae.setRackParameter (*p, slot, candidates[chosen - kParamBase]);

                             safe->repaintAll();
                         });
    }

    void resetToDefault (tracktion::AutomatableParameter& param)
    {
        if (auto def = param.getDefaultValue())
        {
            param.parameterChangeGestureBegin();
            param.setParameter (*def, juce::sendNotification);
            param.parameterChangeGestureEnd();
            repaintAll();
        }
    }

    //==========================================================================
    // Live values: plugin editors, automation and MIDI move the parameters, so
    // the bar repaints when anything it shows has changed.
    juce::int64 signatureFor (tracktion::Track* track, const juce::Array<tracktion::Plugin*>& plugins) const
    {
        juce::int64 h = (juce::int64) trackID.getRawID() * 31;
        auto mix = [&h] (juce::int64 v) { h = h * 1000003 + v; };

        if (track == nullptr)
            return h;

        mix (frozen (track) ? 1 : 0);
        mix (track->getName().hashCode64());

        for (auto* p : plugins)
        {
            mix ((juce::int64) (juce::pointer_sized_int) p);
            mix (p->isEnabled() ? 1 : 0);
            mix (isWindowOpen (*p) ? 1 : 0);   // the strip's WINDOW / CLOSE pill
            mix (audioEngine.hasPluginFaulted (p) ? 1 : 0);
            mix (presetText (*p).hashCode64());
            for (auto* param : audioEngine.getRackParameters (*p))
            {
                mix ((juce::int64) (juce::pointer_sized_int) param);
                mix ((juce::int64) std::round (param->getCurrentNormalisedValue() * 100000.0f));
            }
        }
        return h;
    }

    void timerCallback() override
    {
        scrollWhileDragging();

        auto* track = getTrack();
        const auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();

        if (needsLayout || structureSignature (track, plugins) != laidOutStructure)
            layoutView();
        else if (signatureFor (track, plugins) != paintedSignature || landedGlow() > 0.0f || landedFading)
            row.repaint();

        landedFading = landedGlow() > 0.0f;   // one more repaint once it has faded out
    }

    bool landedFading = false;

    //==========================================================================
    juce::int64 layoutSignature() const
    {
        juce::int64 h = (juce::int64) trackID.getRawID();
        auto mix = [&h] (juce::Rectangle<int> r) { h = (((h * 1000003 + r.getX()) * 1000003 + r.getY()) * 1000003 + r.getWidth()) * 1000003 + r.getHeight(); };
        mix (addSlotBounds);
        mix (overviewBtn);
        for (auto& c : hits)
        {
            h = h * 31 + (juce::int64) (juce::pointer_sized_int) c.plugin;
            h = h * 31 + (int) c.kind;
            for (auto r : { c.bounds, c.powerBtn, c.presetArea, c.prevBtn, c.nextBtn, c.popOutBtn, c.menuBtn, c.actionBtn })
                mix (r);
            for (auto& k : c.knobs)
            {
                h = h * 31 + (juce::int64) (juce::pointer_sized_int) k.param;
                mix (k.bounds);
            }
        }
        return h;
    }

    void scheduleProxySync()
    {
        if (layoutSignature() != syncedLayout)
            triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        syncedLayout = layoutSignature();
        std::vector<Accessibility::Control> controls;

        auto pressAt = [this] (juce::Rectangle<int> r) { return [this, c = r.getCentre()] { Accessibility::clickAt (row, c); }; };

        auto button = [&] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r)
        {
            if (r.isEmpty())
                return;
            Accessibility::Control c;
            c.id = id;
            c.title = title;
            c.role = Accessibility::Role::button;
            c.bounds = r;
            c.press = pressAt (r);
            controls.push_back (c);
        };

        {
            std::vector<Accessibility::Control> header;
            if (! overviewBtn.isEmpty())
            {
                Accessibility::Control c;
                c.id = "rack:window";
                c.title = ownWindow ? "Dock the insert bar back into the main window"
                                    : "Detach the insert bar into its own window";
                c.role = Accessibility::Role::button;
                c.bounds = overviewBtn;
                c.press = [this, at = overviewBtn.getCentre()] { Accessibility::clickAt (*this, at); };
                header.push_back (c);
            }
            headerProxies.sync (header);
        }

        // The last paint is a moment ago: a plugin may have been removed since, or the project closed.
        auto* const track = getTrack();
        const auto live = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();

        for (auto& hit : hits)
        {
            auto* plugin = hit.plugin;
            if (! live.contains (plugin))
                continue;
            const auto params = plugin->getAutomatableParameters();
            const auto prefix = "rack:" + juce::String (plugin->itemID.getRawID()) + ":";
            const auto name = plugin->getName();

            Accessibility::Control power;
            power.id = prefix + "power";
            power.title = name + " on";
            power.role = Accessibility::Role::toggle;
            power.bounds = hit.powerBtn;
            power.isOn = [this, plugin] { return isLivePlugin (getTrack(), plugin) && plugin->isEnabled(); };
            power.press = pressAt (hit.powerBtn);
            controls.push_back (power);

            button (prefix + "preset", name + " presets", hit.presetArea);
            button (prefix + "previous", name + ": previous preset", hit.prevBtn);
            button (prefix + "next", name + ": next preset", hit.nextBtn);
            button (prefix + "popout", hit.kind == SlotKind::poppedOut ? "Bring " + name + " back"
                                                                       : "Open " + name + " in its own window", hit.popOutBtn);
            button (prefix + "menu", name + " options", hit.menuBtn);
            button (prefix + "action", hit.kind == SlotKind::elsewhere ? "Show " + name + " here"
                                     : hit.kind == SlotKind::poppedOut ? "Bring " + name + " back"
                                                                       : "Open " + name + " in its own window", hit.actionBtn);
            if (hit.kind == SlotKind::knobs)
                button (prefix + "editor", "Open " + name, hit.nameArea);

            for (int i = 0; i < hit.knobs.size(); ++i)
            {
                auto* param = hit.knobs[i].param;
                if (! params.contains (param))
                    continue;
                Accessibility::Control knob;
                knob.id = prefix + "knob" + juce::String (i);
                knob.title = name + ": " + param->getParameterName();
                knob.role = Accessibility::Role::slider;
                knob.bounds = hit.knobs[i].bounds;
                knob.range = { 0.0, 1.0 };
                knob.step = 0.01; knob.fineStep = 0.001; knob.bigStep = 0.1;
                knob.resetValue = param->getDefaultValue().has_value()
                                    ? (double) param->valueRange.convertTo0to1 (*param->getDefaultValue()) : 0.0;
                knob.getValue = [this, plugin, param]
                {
                    return isLivePlugin (getTrack(), plugin) ? (double) param->getCurrentNormalisedValue() : 0.0;
                };
                knob.setValue = [this, plugin, param] (double v)
                {
                    auto* t = getTrack();
                    if (! isLivePlugin (t, plugin) || frozen (t))
                        return;
                    param->parameterChangeGestureBegin();
                    param->setNormalisedParameter ((float) juce::jlimit (0.0, 1.0, v), juce::sendNotification);
                    param->parameterChangeGestureEnd();
                    repaintAll();
                };
                knob.valueText = [this, plugin, param] (double v)
                {
                    return isLivePlugin (getTrack(), plugin) ? valueText (*param, (float) v) : juce::String();
                };
                controls.push_back (knob);
            }
        }

        button ("rack:add", "Add a plugin", addSlotBounds);
        proxies.sync (controls);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        headerProxies.paintFocusRing (g);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InsertRack)
};

//==============================================================================
/** The plugin overview on its own: the chosen track's inserts in a window
    the user sizes; resizable plugins follow the window's size. */
class PluginOverviewWindow : public Aerion::PanelWindow,
                             public juce::DragAndDropContainer   // or its plugins cannot be dragged
{
public:
    explicit PluginOverviewWindow (AudioEngineManager& ae)
        : PanelWindow ("Plugin Overview", ae.getUserSettings(), "pluginOverview.bounds"),
          rack (std::make_unique<InsertRack> (ae, true))
    {
        setContentNonOwned (rack.get(), false);
        setResizeLimits (InsertRack::kMinW, InsertRack::kPreferredH + kTitleBarH, 8000, 6000);
        place (900, 560);
    }

    ~PluginOverviewWindow() override   { clearContentComponent(); }

    InsertRack& getRack() noexcept   { return *rack; }

private:
    std::unique_ptr<InsertRack> rack;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginOverviewWindow)
};
