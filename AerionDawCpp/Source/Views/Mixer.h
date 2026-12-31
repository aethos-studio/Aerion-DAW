#pragma once

// Mixer console.

#include "../UI/HashMix.h"
#include "../Workspace/Arrangement.h"
#include "ViewShared.h"
#include "TargetCommands.h"
#include "InsertRack.h"

//==============================================================================
// The console: each strip has a name plate in its track's colour, pan, M / S /
// MONO, a fader between two meters, and its inserts. Strips that do not fit
// scroll sideways while the master stays in place on the right. Detachable to
// its own window via the header's POP OUT button.
class Mixer : public juce::Component,
              public juce::DragAndDropTarget,
              public juce::ValueTree::Listener,
              private juce::ScrollBar::Listener,
              private juce::AsyncUpdater
{
    // Per-strip hit areas recorded while painting, reused by mouse handling
    // and by the playback repaint. Declared first because paintStrip() takes one.
    struct StripHit
    {
        tracktion::Track* track = nullptr;
        bool isMaster = false;
        juce::Rectangle<int> stripBounds;
        juce::Rectangle<int> muteBtn, soloBtn, panArea, faderArea, peakReadoutArea;
        juce::Rectangle<int> monoBtn, fxBtn;
        juce::Rectangle<int> loudnessArea;   // master only: short-term LUFS
        juce::Array<InsertRowHitAreas> insertRowHits;

        // Fader and pan values currently on screen, so the playback tick can
        // tell when automation has moved them and the whole strip needs a repaint.
        float paintedVolumeDb = 0.0f;
        float paintedPan      = 0.0f;

        /** Moves every area sideways with the strip, when the console scrolls. */
        void translate (int dx)
        {
            for (auto* a : { &stripBounds, &muteBtn, &soloBtn, &panArea, &faderArea, &peakReadoutArea,
                             &monoBtn, &fxBtn, &loudnessArea })
                a->translate (dx, 0);
            for (auto& i : insertRowHits)
                for (auto* a : { &i.row, &i.dragHandle, &i.bypassBtn, &i.labelArea })
                    a->translate (dx, 0);
        }
    };

public:
    static constexpr int kStripW        = 146;
    static constexpr int kFolderSubmixExtraW = 8;
    static constexpr int kHeaderH       = 30;
    static constexpr int kNameH         = 24;   // the coloured name plate
    static constexpr int kPanAreaH      = 42;   // rotary knob row
    static constexpr int kPanKnobSize   = 34;   // knob diameter
    static constexpr int kButtonH       = 20;   // M / S / MONO
    static constexpr int kInsertColW    = 50;
    static constexpr int kInsertSlotH   = 17;
    static constexpr int kMargin        = 12;   // around the row of strips
    static constexpr int kStripGap      = 6;
    static constexpr int kMasterGap     = 18;
    // How far a strip's drawing reaches past its bounds (submix outline).
    static constexpr int kStripPaintMargin = 2;

    std::function<void()> onDetachRequested;
    std::function<void(tracktion::Track*, const AudioEngineManager::PluginChoice&)> onPluginDroppedOnStrip;
    std::function<void(tracktion::Track*)> onStripSelected;
    std::function<void(tracktion::Track*)> onSaveTrackAsTemplate;
    bool detached = false;

    std::unique_ptr<juce::Drawable> faderKnobDrawable;

    Mixer(AudioEngineManager& ae, ProjectData& pd) : audioEngine(ae), projectData(pd)
    {
        projectData.getProjectTree().addListener (this);
        // Meter animation while playing: MainComponent timer calls repaintStripMetersArea().

        if (auto svgXml = juce::XmlDocument::parse (juce::String::fromUTF8 (BinaryData::aerion_fader_svg, BinaryData::aerion_fader_svgSize)))
            faderKnobDrawable = juce::Drawable::createFromSVG (*svgXml);

        setTitle ("Mixer");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        setWantsKeyboardFocus (true);
        setOpaque (true);   // meters repaint often; nothing underneath needs to

        scrollBar.setAutoHide (true);
        scrollBar.addListener (this);
        addChildComponent (scrollBar);
    }

    /** The strip outlined as the selected track. Compared, never used. */
    void setSelectedTrack (const tracktion::Track* t)
    {
        if (t != selectedTrack)
        {
            selectedTrack = t;
            repaint();
        }
    }

    void resized() override                  { updateScrollRange(); centreIfWaiting(); }
    void visibilityChanged() override        { centreIfWaiting(); }
    void parentHierarchyChanged() override   { centreIfWaiting(); }

    /** Scrolls so that `track`'s strip is in the middle, as far as the row allows.
        A Mixer that cannot be seen does it when it is opened. */
    void centreTrack (const tracktion::Track* track)
    {
        waitingToCentre = track;
        centreIfWaiting();
    }

    /** How far the track strips are scrolled, in pixels. */
    int getScrollX() const noexcept   { return scrollX; }

    /** Scrolls just enough to bring `track`'s strip into view. */
    void ensureTrackVisible (const tracktion::Track* track)
    {
        const auto view = stripsViewport();
        for (auto& strip : layoutStrips())
            if (strip.track == track && ! strip.isMaster)
            {
                if (strip.bounds.getX() < view.getX())
                    setScrollX (scrollX - (view.getX() - strip.bounds.getX()));
                else if (strip.bounds.getRight() > view.getRight())
                    setScrollX (scrollX + strip.bounds.getRight() - view.getRight());
                return;
            }
    }

    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel) override
    {
        const float delta = std::abs (wheel.deltaX) > std::abs (wheel.deltaY) ? wheel.deltaX : wheel.deltaY;
        setScrollX (scrollX - juce::roundToInt (delta * 240.0f));
    }

    //==========================================================================
    // The insert bar is MainComponent's; the INSERTS button here shows or hides it.
    std::function<void (bool)> onRackShownChanged;

    bool isRackShown() const noexcept   { return rackShown; }

    void setRackShown (bool shown)
    {
        if (shown == rackShown)
            return;

        rackShown = shown;
        repaint();

        if (onRackShownChanged)
            onRackShownChanged (shown);
    }

    /** Bottom of the strip area. */
    int stripsBottom() const   { return getHeight(); }

    ~Mixer() override
    {
        cancelPendingUpdate();
        scrollBar.removeListener (this);
        projectData.getProjectTree().removeListener (this);
    }

    /** The track whose strip has keyboard focus, or nullptr. */
    tracktion::Track* getKeyboardTrack() const
    {
        if (auto* p = proxies.getFocused())
            return trackForControlId (p->getControl().id);

        return nullptr;
    }

    /** Puts keyboard focus on the first strip's fader (F6 / View > Focus Mixer). */
    void focusFirstStrip()
    {
        if (! stripHits.isEmpty())
            if (auto* p = proxies.find (controlId (stripHits.getFirst().track, "fader")))
            {
                p->grabKeyboardFocus();
                return;
            }

        grabKeyboardFocus();
    }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    /** Brings the accessible controls up to date with the last paint now
        instead of on the next message loop pass (for tests). */
    void syncAccessibleControlsNow() { cancelPendingUpdate(); handleAsyncUpdate(); }

    /** Left / Right move to the same control on the neighbouring strip,
        Ctrl + Left / Right (Cmd on macOS) pans the focused strip. Up / Down, Page Up / Down
        and Home are handled by the focused control itself. */
    bool keyPressed (const juce::KeyPress& key) override
    {
        const bool left  = key.isKeyCode (juce::KeyPress::leftKey);
        const bool right = key.isKeyCode (juce::KeyPress::rightKey);

        if (! (left || right) || stripHits.isEmpty())
            return false;

        auto* focused = proxies.getFocused();

        if (focused == nullptr)
        {
            focusFirstStrip();
            return true;
        }

        const auto id   = focused->getControl().id;
        const auto kind = id.fromLastOccurrenceOf (":", false, false);
        auto* track     = trackForControlId (id);

        if (key.getModifiers().isCommandDown())
        {
            if (track != nullptr)
            {
                audioEngine.setTrackPan (track, juce::jlimit (-1.0f, 1.0f, audioEngine.getTrackPan (track) + (left ? -0.05f : 0.05f)));
                repaint();
            }
            return true;
        }

        int index = 0;
        for (int i = 0; i < stripHits.size(); ++i)
            if (stripHits.getReference (i).track == track)
                index = i;

        index = juce::jlimit (0, stripHits.size() - 1, index + (left ? -1 : 1));
        auto* next = stripHits.getReference (index).track;
        ensureTrackVisible (next);

        if (auto* p = proxies.find (controlId (next, kind)))
            p->grabKeyboardFocus();
        else if (auto* fader = proxies.find (controlId (next, "fader")))
            fader->grabKeyboardFocus();

        return true;
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        proxies.paintFocusRing (g);
    }

    /** What playback changes in the console: each strip's meters, fader cap and
        peak readout, or the whole strip if automation has moved its fader or
        pan since it was last drawn. Falls back to the whole strip body when
        there is no up-to-date layout to go on. */
    juce::RectangleList<int> getPlaybackRepaintRegion()
    {
        const auto body = getLocalBounds().withTrimmedTop (kHeaderH + 8).withBottom (stripsBottom());

        if (stripHits.isEmpty())
            return body;

        juce::RectangleList<int> region;
        const auto view = stripsViewport();
        auto tracks  = audioEngine.getMixerTracks();
        auto* master = audioEngine.getMasterTrack();

        for (auto& hit : stripHits)
        {
            // A track deleted since the last paint: that repaint is already
            // queued, so don't touch the stale pointer.
            if (hit.track != master && ! tracks.contains (hit.track))
                return body;

            const bool automationMoved =
                   ! juce::exactlyEqual (audioEngine.getTrackVolumeDb (hit.track), hit.paintedVolumeDb)
                || ! juce::exactlyEqual (audioEngine.getTrackPan (hit.track), hit.paintedPan);

            // Strips scrolled out of sight cost nothing.
            const auto visible = hit.isMaster ? getLocalBounds() : view;
            if (! visible.intersects (hit.stripBounds))
                continue;

            juce::RectangleList<int> live;
            if (automationMoved)
                live.add (hit.stripBounds.expanded (kStripPaintMargin));
            else
                live = faderLiveAreas (hit.faderArea);

            if (! hit.loudnessArea.isEmpty())
                live.add (hit.loudnessArea);

            live.clipTo (visible);
            region.add (live);
        }

        return region;
    }

    /** Called by MainComponent's timer while playing or recording. */
    void repaintStripMetersArea()
    {
        if (! isShowing())
            return;

        for (auto& r : getPlaybackRepaintRegion())
            repaint (r);
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { repaint(); }

    void paint(juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("Mixer::paint");

        g.fillAll (Theme::bgBase);

        // Header strip. The detach button's bounds are needed for hit-testing
        // even when the header is outside the repainted area.
        const auto header = getLocalBounds().removeFromTop (kHeaderH);
        detachBtn = header.withLeft (header.getRight() - 84).reduced (6, 6);

        if (g.clipRegionIntersects (header))
        {
            Theme::fillVerticalGradient (g, header, Theme::surface, Theme::bgPanel);
            g.setColour (Theme::border.withAlpha (0.7f));
            g.fillRect (header.withTop (header.getBottom() - 1));
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold).withExtraKerningFactor (0.12f));
            g.drawText ("MIXER", 16, 0, 100, kHeaderH, juce::Justification::centredLeft);

            const int numTracks = audioEngine.getMixerTracks().size();
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (juce::String (numTracks) + (numTracks == 1 ? " track" : " tracks"),
                        88, 0, 120, kHeaderH, juce::Justification::centredLeft);

            // Detach / dock button.
            const auto pill = detachBtn.toFloat();
            g.setColour (Theme::bgBase.withAlpha (0.6f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (Theme::accent.withAlpha (0.7f));
            g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
            g.setColour (Theme::accent);
            g.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold));
            g.drawText (detached ? "DOCK" : "POP OUT", detachBtn, juce::Justification::centred);
        }

        auto tracks = audioEngine.getMixerTracks();
        if (tracks.isEmpty())
        {
            g.setColour(Theme::textMuted);
            g.setFont (Theme::uiSize (12.0f));
            g.drawText("Add a track to see the console.",
                       0, kHeaderH, getWidth(), stripsBottom() - kHeaderH, juce::Justification::centred);
            stripHits.clearQuick();
            scheduleProxySyncIfLayoutChanged();
            return;
        }

        // Last paint's hit areas: strips whose layout has not changed can reuse
        // them and skip drawing when they are outside the repainted area.
        juce::Array<StripHit> previousHits;
        previousHits.swapWith (stripHits);

        const auto view = stripsViewport();

        for (auto& strip : layoutStrips())
        {
            const StripHit* previous = nullptr;
            for (auto& p : previousHits)
                if (p.track == strip.track && p.stripBounds == strip.bounds)
                    previous = &p;

            const auto paintBounds = strip.bounds.expanded (kStripPaintMargin)
                                                 .getIntersection (strip.isMaster ? getLocalBounds() : view.expanded (kStripPaintMargin, 0));

            // Off-screen strips are laid out all the same, for keyboard and screen readers.
            if (previous != nullptr && (paintBounds.isEmpty() || ! g.clipRegionIntersects (paintBounds)))
            {
                stripHits.add (*previous);
            }
            else
            {
                // During playback the clip is two small rectangles per strip.
                // Narrowing it to this strip keeps each fill from walking the
                // whole list, which the software renderer pays for per shape.
                juce::Graphics::ScopedSaveState state (g);
                g.reduceClipRegion (paintBounds);
                paintStrip (g, strip.bounds, strip.track, audioEngine.getTrackColour (strip.track), strip.isMaster, previous);
            }
        }

        // The strips slide under the master: a soft edge where they do.
        if (maxScrollX() > 0)
        {
            const auto edge = juce::Rectangle<int> (view.getRight() + kStripPaintMargin, view.getY(), 1, view.getHeight());
            g.setColour (Theme::border);
            g.fillRect (edge);
        }

        scheduleProxySyncIfLayoutChanged();
    }

    /** `previous` is this strip's hit areas from the last paint if its layout
        is unchanged, or nullptr. With it, sections outside the repainted area
        are skipped and their hit areas carried over; during playback that
        leaves only the meters to draw. Without it everything is drawn. */
    void paintStrip(juce::Graphics& g, juce::Rectangle<int> cb,
                    tracktion::Track* track, juce::Colour tColor, bool isMaster,
                    const StripHit* previous)
    {
        StripHit hit;
        hit.track       = track;
        hit.isMaster    = isMaster;
        hit.stripBounds = cb;

        auto needsPaint = [&g, previous] (juce::Rectangle<int> area)
        {
            return previous == nullptr || g.clipRegionIntersects (area);
        };

        auto* folder = dynamic_cast<tracktion::FolderTrack*>(track);

        // The card: dark, with a glow of the track's colour under the name plate.
        const bool selected = track == selectedTrack;
        const auto card = cb.toFloat();
        const auto base = folder != nullptr ? Theme::bgPanel.darker (0.15f) : Theme::bgPanel;
        g.setColour (base.interpolatedWith (tColor, selected ? 0.10f : 0.035f));
        g.fillRoundedRectangle (card, 6.0f);

        if (! Theme::lightweightUi())
            if (const auto glow = cb.withTrimmedTop (kNameH).withHeight (70).reduced (1, 0); needsPaint (glow))
            {
                g.setGradientFill (juce::ColourGradient (tColor.withAlpha (0.20f), 0.0f, (float) glow.getY(),
                                                         tColor.withAlpha (0.0f),  0.0f, (float) glow.getBottom(), false));
                g.fillRect (glow);
            }

        g.setColour (selected ? tColor.brighter (0.25f) : Theme::border.withAlpha (0.8f));
        g.drawRoundedRectangle (card.reduced (0.5f), 6.0f, selected ? 1.6f : 1.0f);
        if (folder != nullptr && audioEngine.isFolderSubmix (folder))
        {
            g.setColour (tColor.withAlpha (0.95f));
            g.drawRoundedRectangle (card.expanded (0.75f), 6.5f, 1.5f);
        }

        auto inner = cb;
        auto nameArea = inner.removeFromTop (kNameH);

        if (needsPaint (nameArea))
        {
            // The name plate, in the track's colour: rounded above, square below.
            juce::Path plate;
            const auto pr = nameArea.toFloat().reduced (0.5f, 0.0f).withTrimmedTop (0.5f);
            plate.addRoundedRectangle (pr.getX(), pr.getY(), pr.getWidth(), pr.getHeight(), 6.0f, 6.0f, true, true, false, false);
            g.setGradientFill (juce::ColourGradient (tColor.brighter (0.10f), 0.0f, pr.getY(),
                                                     tColor.darker (0.14f), 0.0f, pr.getBottom(), false));
            g.fillPath (plate);

            const auto ink = Theme::textOn (tColor);
            auto text = nameArea.reduced (8, 0);
            g.setColour (ink);
            if (folder != nullptr)
            {
                const auto icon = text.removeFromLeft (16).withSizeKeepingCentre (12, 10).withX (nameArea.getX() + 8).toFloat();
                juce::Path p;
                p.addRoundedRectangle (icon.getX(), icon.getY() + 2.0f, icon.getWidth(), icon.getHeight() - 2.0f, 1.5f);
                p.addRoundedRectangle (icon.getX(), icon.getY(), 6.0f, 4.0f, 1.0f);
                g.fillPath (p);
            }
            g.setFont (Theme::uiSize (10.5f).withStyle (juce::Font::bold));
            g.drawText (isMaster ? juce::String ("MASTER") : track->getName(), text,
                        folder != nullptr ? juce::Justification::centredLeft : juce::Justification::centred, true);
        }

        inner = inner.reduced (7, 0).withTrimmedBottom (6);
        inner.removeFromTop (6);
        juce::Rectangle<int> panArea, buttonRow, insertCol;
        auto stripBody = layoutStripParts (inner, panArea, buttonRow, insertCol);

        // The master's short-term loudness, under its inserts (Window > Loudness Meter has the rest).
        if (isMaster && ! insertCol.isEmpty())
        {
            hit.loudnessArea = insertCol.removeFromBottom (32);
            insertCol.removeFromBottom (4);
            if (needsPaint (hit.loudnessArea))
                paintMasterLoudness (g, hit.loudnessArea);
        }

        const float pan      = audioEngine.getTrackPan (track);
        const float volumeDb = audioEngine.getTrackVolumeDb (track);

        // Pan knob row
        hit.panArea = panArea;
        const bool panPainted = panArea.isEmpty() || needsPaint (panArea);

        if (panPainted && ! panArea.isEmpty())
        {
            drawPanKnob (g, panArea, pan, tColor);

            // Level, under the pan position.
            const auto readouts = panArea.withTrimmedLeft (kPanKnobSize + 10);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (juce::String::formatted ("%+.1f dB", volumeDb), readouts.withTop (readouts.getCentreY() + 1).withHeight (16),
                        juce::Justification::centredLeft, false);
        }

        // M / S / MONO
        if (! buttonRow.isEmpty())
        {
            auto row = buttonRow;
            const int w = (row.getWidth() - 8) / 7;
            hit.muteBtn = row.removeFromLeft (w * 2);
            row.removeFromLeft (4);
            hit.soloBtn = row.removeFromLeft (w * 2);
            row.removeFromLeft (4);
            hit.monoBtn = row;

            if (needsPaint (buttonRow))
            {
                paintLetterButton (g, hit.muteBtn, "M", track->isMuted (false), Theme::meterYellow);
                paintLetterButton (g, hit.soloBtn, "S", track->isSolo (false), Theme::accent);
                paintLetterButton (g, hit.monoBtn, "MONO", audioEngine.getTrackMono (track), Theme::active.brighter (0.2f));
            }
        }

        // Fader + dual meters (fills remaining inner zone)
        auto faderZone = stripBody;
        hit.faderArea = faderZone;
        // The fader cap overhangs the top of the zone by up to 14 px near +6 dB,
        // into the button row, so a repaint there must redraw the cap too.
        const bool faderPainted = needsPaint (faderZone.withTop (faderZone.getY() - 16));

        if (faderPainted)
        {
            const bool k14 = isMaster && (bool) projectData.getProjectTree().getProperty (IDs::masterKMeter, false);
            ::paintFader (g, faderZone, audioEngine, track, tColor, isMaster,
                          faderKnobDrawable.get(), &hit.peakReadoutArea, k14);

            // The fader or pan was moved by hand, so the track's automation no
            // longer drives them (context menu: Re-enable Automation).
            if (audioEngine.getMidiMappingText (audioEngine.getAutomationParam (track, AudioEngineManager::AutomationParamKind::Volume)).isNotEmpty())
                paintMidiMappedBadge (g, juce::Rectangle<int> (faderZone.getX() + 2, faderZone.getY() + 18, 14, 14).toFloat());

            if (audioEngine.isTrackAutomationOverridden (track))
            {
                auto badge = juce::Rectangle<int> (faderZone.getX() + 2, faderZone.getY() + 2, 14, 14).toFloat();
                g.setColour (Theme::meterYellow.withAlpha (0.2f));
                g.fillRoundedRectangle (badge, 3.0f);
                g.setColour (Theme::meterYellow);
                g.drawRoundedRectangle (badge.reduced (0.5f), 3.0f, 1.0f);
                g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
                g.drawText ("A", badge, juce::Justification::centred, false);
            }
        }
        else
        {
            hit.peakReadoutArea = previous->peakReadoutArea;
        }

        // Record what is on screen now. A value only counts as shown once every
        // place that displays it has been drawn; otherwise keep the old value
        // so the next playback tick notices and repaints the whole strip.
        hit.paintedPan      = panPainted ? pan : previous->paintedPan;
        hit.paintedVolumeDb = (panPainted && faderPainted) ? volumeDb : previous->paintedVolumeDb;

        if (insertCol.getWidth() > 0 && ! needsPaint (insertCol))
        {
            hit.insertRowHits = previous->insertRowHits;
            hit.fxBtn = previous->fxBtn;
        }
        else if (insertCol.getWidth() > 0)
        {
            auto externals = AudioEngineManager::getInsertDevices (track);

            int slotY = insertCol.getY();
            const int slotH = kInsertSlotH;
            const int slotGap = 3;

            for (auto* ep : externals)
            {
                // The last slot that fits is kept for "+ FX".
                if (slotY + 2 * slotH + slotGap > insertCol.getBottom())
                    break;

                juce::Rectangle<int> slot (insertCol.getX(), slotY, insertCol.getWidth(), slotH);
                hit.insertRowHits.add (paintCompactInsertSlot (g, slot, *ep, audioEngine));
                slotY += slotH + slotGap;
            }

            if (slotY + slotH <= insertCol.getBottom())
            {
                hit.fxBtn = { insertCol.getX(), slotY, insertCol.getWidth(), slotH };
                const auto slot = hit.fxBtn.toFloat().reduced (0.5f);
                g.setColour (Theme::surface.withAlpha (0.55f));
                g.fillRoundedRectangle (slot, 4.0f);
                g.setColour (Theme::border);
                g.drawRoundedRectangle (slot, 4.0f, 1.0f);
                g.setColour (Theme::textMuted);
                g.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold));
                g.drawText ("+ FX", hit.fxBtn, juce::Justification::centred, false);
            }

            if (insertDragTrack == track && insertDragState.dropPreviewY >= 0 && ! hit.insertRowHits.isEmpty())
                paintInsertDropLine (g, insertDragState.dropPreviewY,
                                     hit.insertRowHits.getFirst().row.getX(),
                                     hit.insertRowHits.getFirst().row.getWidth());
        }

        // Plugin-drag hover highlight
        if (pluginDragHoverTrack == track)
        {
            const auto r = cb.toFloat();
            g.setColour (Theme::accent.withAlpha (0.08f));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (Theme::accent.withAlpha (0.22f));
            g.drawRoundedRectangle (r.reduced (1.0f), 6.0f, 4.0f);
            g.setColour (Theme::accent.withAlpha (0.95f));
            g.drawRoundedRectangle (r.reduced (0.5f), 6.0f, 1.5f);

            // A badge at the top: where the plugin goes.
            const auto badge = juce::Rectangle<float> (juce::jmin (r.getWidth() - 12.0f, 96.0f), 18.0f)
                                   .withCentre ({ r.getCentreX(), r.getY() + 16.0f });
            g.setColour (Theme::accent);
            g.fillRoundedRectangle (badge, 9.0f);
            g.setColour (Theme::bgBase);
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText ("+ ADD INSERT", badge, juce::Justification::centred, false);
        }

        stripHits.add (hit);
    }

        /** Splits a strip below its name plate as the user wants it: what comes
            before the fader is above it, the rest below; the inserts are beside
            it on the side they are listed. Returns the fader's part. */
        static juce::Rectangle<int> layoutStripParts (juce::Rectangle<int> inner, juce::Rectangle<int>& panArea,
                                                      juce::Rectangle<int>& buttonRow, juce::Rectangle<int>& insertCol)
        {
            using namespace Aerion::Arrangement;
            auto shown = get (Place::mixer);
            const int fader = shown.indexOf ("fader"), inserts = shown.indexOf ("inserts");
            auto isRow   = [] (const juce::String& id)   { return id == "pan" || id == "buttons"; };
            auto areaOf  = [&] (const juce::String& id) -> juce::Rectangle<int>&   { return id == "pan" ? panArea : buttonRow; };
            auto heightOf = [] (const juce::String& id)   { return id == "pan" ? kPanAreaH : kButtonH; };

            bool above = false;
            for (int i = 0; i < fader; ++i)
                if (isRow (shown[i]))
                {
                    if (above) inner.removeFromTop (4);
                    areaOf (shown[i]) = inner.removeFromTop (heightOf (shown[i]));
                    above = true;
                }
            inner.removeFromTop (above ? 8 : 12);   // the cap reaches above its zone

            bool below = false;
            for (int i = shown.size(); --i > fader;)
                if (isRow (shown[i]))
                {
                    if (below) inner.removeFromBottom (4);
                    areaOf (shown[i]) = inner.removeFromBottom (heightOf (shown[i]));
                    below = true;
                }
            if (below) inner.removeFromBottom (8);

            if (inserts > fader)     { insertCol = inner.removeFromRight (kInsertColW); inner.removeFromRight (4); }
            else if (inserts >= 0)   { insertCol = inner.removeFromLeft (kInsertColW);  inner.removeFromLeft (4); }
            return inner;
        }

        void paintMasterLoudness (juce::Graphics& g, juce::Rectangle<int> area)
        {
            const float st = audioEngine.getLoudness().shortTerm;
            g.setColour (Theme::bgPanel.darker (0.2f));
            g.fillRoundedRectangle (area.toFloat().reduced (0.5f), 3.0f);

            auto rows = area.reduced (2, 1);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (6.5f).withStyle (juce::Font::bold));
            g.drawText ("LUFS", rows.removeFromTop (rows.getHeight() / 2), juce::Justification::centred, false);
            g.setColour (std::isinf (st) ? Theme::textMuted : Theme::textMain);
            g.setFont (Theme::uiSize (7.5f));
            g.drawText (std::isinf (st) || st < -99.0f ? juce::String (juce::CharPointer_UTF8 ("\xe2\x80\x94"))
                                                        : juce::String (st, 1),
                        rows, juce::Justification::centred, false);
        }

        static void drawPanKnob (juce::Graphics& g, juce::Rectangle<int> b, float pan, juce::Colour colour)
        {
            const float p = juce::jlimit (-1.0f, 1.0f, pan);
            const juce::Rectangle<float> knob ((float) b.getX() + 1.0f, (float) b.getY() + (float) (b.getHeight() - kPanKnobSize) * 0.5f,
                                               (float) kPanKnobSize, (float) kPanKnobSize);
            const auto c = knob.getCentre();
            const float r = (float) kPanKnobSize * 0.5f - 2.0f;

            // JUCE arcs: 0 = 12 o'clock, clockwise positive. 150 degrees each way.
            const float sweep = juce::MathConstants<float>::pi * 0.8333f;
            const float angle = p * sweep;
            const juce::PathStrokeType stroke (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

            juce::Path groove;
            groove.addCentredArc (c.x, c.y, r, r, 0.0f, -sweep, sweep, true);
            g.setColour (juce::Colours::black.withAlpha (0.55f));
            g.strokePath (groove, stroke);

            // From the centre to the pan position, in the track's colour.
            if (std::abs (angle) > 0.01f)
            {
                juce::Path value;
                value.addCentredArc (c.x, c.y, r, r, 0.0f, juce::jmin (0.0f, angle), juce::jmax (0.0f, angle), true);
                g.setColour (colour.brighter (0.25f));
                g.strokePath (value, stroke);
            }

            const auto face = juce::Rectangle<float> (2.0f * (r - 4.0f), 2.0f * (r - 4.0f)).withCentre (c);
            g.setGradientFill (juce::ColourGradient (Theme::surface.brighter (0.35f), 0.0f, face.getY(),
                                                     Theme::surface.darker (0.25f), 0.0f, face.getBottom(), false));
            g.fillEllipse (face);
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.drawEllipse (face, 1.0f);

            const float tip = r - 5.5f;
            g.setColour (Theme::textMain);
            g.drawLine ({ c.getPointOnCircumference (tip * 0.35f, angle), c.getPointOnCircumference (tip, angle) }, 2.0f);

            const auto label = juce::approximatelyEqual (p, 0.0f)
                ? juce::String ("Centre")
                : (p < 0 ? "L " : "R ") + juce::String (juce::roundToInt (std::abs (p) * 100.0f));
            const auto readouts = b.withTrimmedLeft (kPanKnobSize + 10);
            g.setColour (Theme::textMain);
            g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
            g.drawText (label, readouts.withBottom (readouts.getCentreY() + 1).withTrimmedTop (4), juce::Justification::centredLeft, false);
        }

        static constexpr int kMidiLearnMenuId = 40;   // 40..43

        void showTrackContextMenu (tracktion::Track* t, juce::Point<int> screenPos)
        {
            juce::PopupMenu m;

            auto command = [&] (const char* id, const juce::String& text)
            {
                TargetCommands::addItem (m, audioEngine.getKeymap(), id, text, true, TargetCommands::isOn (id, *t, audioEngine));
            };
            command ("track.phase", "Phase Invert");
            command ("track.mono",  "Mono Sum");
            m.addSeparator();

            if (audioEngine.isTrackAutomationOverridden (t))
            {
                command ("track.reenableAutomation", "Re-enable Automation");
                m.addSeparator();
            }

            addMidiLearnMenuItems (m, audioEngine, t, kMidiLearnMenuId);
            m.addSeparator();

            if (auto* f = dynamic_cast<tracktion::FolderTrack*> (t))
            {
                TargetCommands::addItem (m, audioEngine.getKeymap(), "track.submix",
                                         audioEngine.isFolderSubmix (f) ? "Convert to Folder (organizational)" : "Convert to Submix");
                m.addSeparator();
            }

            if (t == audioEngine.getMasterTrack())
            {
                const bool km = (bool) projectData.getProjectTree().getProperty (IDs::masterKMeter, false);
                m.addItem (22, "K-14 Reference Scale", true, km);
                m.addItem (23, "Bypass All Master Plugins", ! AudioEngineManager::getInsertDevices (t).isEmpty());
                m.addSeparator();
            }

            // Snapshots Submenu
            juce::PopupMenu snaps;
            auto names = audioEngine.getMixSnapshotNames();
            if (names.isEmpty())
            {
                snaps.addItem (0, "No snapshots saved", false);
            }
            else
            {
                for (int i = 0; i < names.size(); ++i)
                    snaps.addItem (100 + i, names[i]);
            }
            snaps.addSeparator();
            snaps.addItem (200, "Save New Snapshot...");

            m.addSubMenu ("Snapshots", snaps);
            if (t != audioEngine.getMasterTrack())
                TrackColourMenu::addTo (m, audioEngine, t);

            m.addSeparator();
            if (t != audioEngine.getMasterTrack())
            {
                TargetCommands::addDuplicateItem (m, *t, audioEngine);
                m.addItem (24, "Save Track as Template...");
            }
            command ("track.resetPeak", "Reset Peak");

            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
                [this, t, screenPos] (int result)
                {
                    if (TrackColourMenu::handle (result, audioEngine, t, { t }, { screenPos.x, screenPos.y, 1, 1 }))
                        return;

                    if (handleMidiLearnMenuResult (result, audioEngine, t, kMidiLearnMenuId))
                        return;

                    if (const auto id = Aerion::ActionRegistry::actionForMenuId (result); id.isNotEmpty())
                    {
                        TargetCommands::run (id, *t, audioEngine);
                    }
                    else if (result == 22 && t == audioEngine.getMasterTrack())
                    {
                        auto tree = projectData.getProjectTree();
                        const bool cur = (bool) tree.getProperty (IDs::masterKMeter, false);
                        tree.setProperty (IDs::masterKMeter, ! cur, nullptr);
                    }
                    else if (result == 23 && t == audioEngine.getMasterTrack())
                    {
                        for (auto* p : AudioEngineManager::getInsertDevices (t))
                            audioEngine.setPluginBypassed (p, true);
                        repaint();
                    }
                    else if (result == 24)
                    {
                        if (onSaveTrackAsTemplate) onSaveTrackAsTemplate (t);
                        return;
                    }
                    else if (result == 200)
                    {
                        // Show a quick dialog or just auto-name it
                        juce::String name = "Mix " + juce::String (audioEngine.getMixSnapshotNames().size() + 1);
                        audioEngine.saveMixSnapshot (name);
                    }
                    else if (result >= 100)
                    {
                        auto names = audioEngine.getMixSnapshotNames();
                        int idx = result - 100;
                        if (idx < names.size())
                            audioEngine.recallMixSnapshot (names[idx]);
                    }
                    repaint();
                });
        }

        void mouseDown(const juce::MouseEvent& e) override
        {
            if (detachBtn.contains (e.getPosition())) {
                if (onDetachRequested) onDetachRequested();
                return;
            }

            // One strip at most: strips scrolled under the master are not hit.
            auto* under = hitAt (e.getPosition());
            if (under == nullptr)
                return;

            if (e.mods.isPopupMenu())
            {
                if (! handleInsertRowMouseDown (e, under->insertRowHits, audioEngine, under->track,
                                                insertDragState, [this] { repaint(); }))
                    showTrackContextMenu (under->track, e.getScreenPosition());
                return;
            }

            if (onStripSelected)
                onStripSelected (under->track);

            {
                auto& hit = *under;
                if (hit.muteBtn.contains (e.getPosition()))  { audioEngine.toggleTrackMute (hit.track); repaint(); return; }
                if (hit.soloBtn.contains (e.getPosition()))  { audioEngine.toggleTrackSolo (hit.track); repaint(); return; }

                if (hit.monoBtn.contains (e.getPosition()))
                {
                    audioEngine.setTrackMono (hit.track, ! audioEngine.getTrackMono (hit.track));
                    repaint(); return;
                }

                if (hit.fxBtn.contains (e.getPosition()))
                {
                    auto* trk    = hit.track;
                    auto  screen = localAreaToGlobal (hit.fxBtn);
                    PluginPicker::show (audioEngine, screen, [this, trk] (const juce::PluginDescription& d) {
                        if (auto p = audioEngine.addPluginToTrack (trk, d))
                            p->showWindowExplicitly();
                        repaint();
                    });
                    return;
                }

                if (hit.peakReadoutArea.contains (e.getPosition()))
                {
                    audioEngine.clearTrackMaxPeak (hit.track);
                    repaint(); return;
                }

                if (hit.panArea.contains (e.getPosition()))
                {
                    activePanTrack  = hit.track;
                    activePanArea   = hit.panArea;
                    dragStartY      = e.y;
                    panAtDragStart  = audioEngine.getTrackPan (hit.track);
                    audioEngine.beginTrackParamGesture (hit.track, AudioEngineManager::AutomationParamKind::Pan);
                    return;
                }

                if (handleInsertRowMouseDown (e, hit.insertRowHits, audioEngine, hit.track, insertDragState,
                                              [this] { repaint(); }))
                {
                    if (insertDragState.draggingExternalIndex >= 0)
                        insertDragTrack = hit.track;
                    return;
                }

                if (hit.faderArea.contains (e.getPosition()))
                {
                    if (e.mods.isPopupMenu())
                    {
                        showTrackContextMenu (hit.track, e.getScreenPosition());
                        return;
                    }
                    // Only the cap moves the fader; a press beside it does nothing.
                    if (faderDrag.begin (audioEngine, hit.track, hit.faderArea, e.getPosition()))
                    {
                        activeFaderTrack = hit.track;
                        audioEngine.beginTrackParamGesture (hit.track, AudioEngineManager::AutomationParamKind::Volume);
                    }
                    return;
                }
            }
        }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (insertDragTrack != nullptr && insertDragState.draggingExternalIndex >= 0)
        {
            for (auto& hit : stripHits)
            {
                if (hit.track == insertDragTrack)
                {
                    handleInsertRowMouseDrag (e, hit.insertRowHits, insertDragState, [this] { repaint(); });
                    return;
                }
            }
        }

        if (activePanTrack)
        {
            float delta = (dragStartY - e.y) / 100.0f; // up = right, down = left
            audioEngine.setTrackPan(activePanTrack, juce::jlimit(-1.0f, 1.0f, panAtDragStart + delta));
            for (auto& hit : stripHits)
                if (hit.track == activePanTrack)
                    repaint (hit.stripBounds.expanded (kStripPaintMargin));
            return;
        }

        if (activeFaderTrack)
        {
            for (auto& hit : stripHits)
                if (hit.track == activeFaderTrack)
                {
                    faderDrag.drag (audioEngine, hit.faderArea, e.y);
                    repaint (hit.stripBounds.expanded (kStripPaintMargin));
                    break;
                }
        }
    }

    /** Where `track`'s fader cap is now, as laid out at the last paint (for tests). */
    juce::Rectangle<int> getFaderCapArea (tracktion::Track* track) const
    {
        for (auto& hit : stripHits)
            if (hit.track == track)
                return faderCapBounds (hit.faderArea, audioEngine.getTrackVolumeDb (track));
        return {};
    }

    /** Where `track`'s fader took mouse input at the last paint (for tests). */
    juce::Rectangle<int> getFaderArea (const tracktion::Track* track) const
    {
        for (auto& hit : stripHits)
            if (hit.track == track)
                return hit.faderArea;
        return {};
    }

    void mouseUp(const juce::MouseEvent& e) override
    {
        if (insertDragTrack != nullptr)
        {
            for (auto& hit : stripHits)
            {
                if (hit.track == insertDragTrack)
                {
                    handleInsertRowMouseUp (audioEngine, hit.track, hit.insertRowHits, insertDragState,
                                            [this] { repaint(); });
                    break;
                }
            }
            insertDragTrack = nullptr;
        }

        juce::ignoreUnused (e);
        if (activePanTrack != nullptr)
            audioEngine.endTrackParamGesture (activePanTrack, AudioEngineManager::AutomationParamKind::Pan);
        if (activeFaderTrack != nullptr)
            audioEngine.endTrackParamGesture (activeFaderTrack, AudioEngineManager::AutomationParamKind::Volume);
        activePanTrack   = nullptr;
        activeFaderTrack = nullptr;
        faderDrag = {};
    }

    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (auto* under = hitAt (e.getPosition()))
        {
            auto& hit = *under;
            if (hit.faderArea.contains (e.getPosition()))
            {
                audioEngine.setTrackVolumeDb (hit.track, 0.0f);
                repaint();
                return;
            }

            if (hit.panArea.contains (e.getPosition()))
            {
                audioEngine.setTrackPan (hit.track, 0.0f);
                repaint();
                return;
            }
        }
    }

private:
    AudioEngineManager& audioEngine;
    ProjectData& projectData;

    //==========================================================================
    // Layout. The master follows the last strip while everything fits, and is
    // pinned to the right edge, with the strips scrolling beside it, otherwise.
    struct Strip { tracktion::Track* track = nullptr; juce::Rectangle<int> bounds; bool isMaster = false; };

    int stripWidth (tracktion::Track* track)
    {
        auto* f = dynamic_cast<tracktion::FolderTrack*> (track);
        return kStripW + (f != nullptr && audioEngine.isFolderSubmix (f) ? kFolderSubmixExtraW : 0);
    }

    int stripsWidth()
    {
        int w = 0;
        for (auto* t : audioEngine.getMixerTracks())
            w += (w > 0 ? kStripGap : 0) + stripWidth (t);
        return w;
    }

    int maxScrollX()   { return juce::jmax (0, stripsWidth() - stripsViewport().getWidth()); }

    /** Where track strips can be seen: everything left of the master's place. */
    juce::Rectangle<int> stripsViewport() const
    {
        return { kMargin, kHeaderH + 8 - kStripPaintMargin,
                 juce::jmax (0, getWidth() - 2 * kMargin - kStripW - kMasterGap),
                 juce::jmax (0, stripsBottom() - kHeaderH - 8 - kMargin + 2 * kStripPaintMargin) };
    }

    juce::Array<Strip> layoutStrips()
    {
        juce::Array<Strip> strips;
        const int y = kHeaderH + 8;
        const int h = stripsBottom() - y - kMargin;
        int x = kMargin - scrollX;

        for (auto* t : audioEngine.getMixerTracks())
        {
            const int w = stripWidth (t);
            strips.add ({ t, { x, y, w, h }, false });
            x += w + kStripGap;
        }

        const int pinned = getWidth() - kMargin - kStripW;
        strips.add ({ audioEngine.getMasterTrack(), { juce::jmax (kMargin, juce::jmin (x - kStripGap + kMasterGap, pinned)), y, kStripW, h }, true });
        return strips;
    }

    StripHit* hitAt (juce::Point<int> pos)
    {
        const auto view = stripsViewport();
        for (auto& hit : stripHits)
            if (hit.stripBounds.contains (pos) && (hit.isMaster || view.contains (pos)))
                return &hit;
        return nullptr;
    }

    void centreIfWaiting()
    {
        if (waitingToCentre == nullptr || ! isShowing() || stripsViewport().isEmpty()) return;
        const auto* track = std::exchange (waitingToCentre, nullptr);   // compared, never used: it may be gone
        for (auto& strip : layoutStrips())
            if (strip.track == track && ! strip.isMaster)
                setScrollX (scrollX + strip.bounds.getCentreX() - stripsViewport().getCentreX());
    }

    void setScrollX (int x)
    {
        x = juce::jlimit (0, maxScrollX(), x);
        if (x == scrollX)
            return;

        // Move last paint's areas along, so they are right before the next one.
        for (auto& hit : stripHits)
            if (! hit.isMaster)
                hit.translate (scrollX - x);

        scrollX = x;
        scrollBar.setCurrentRangeStart ((double) x, juce::dontSendNotification);
        repaint();
    }

    /** After a resize, or when tracks came or went. */
    void updateScrollRange()
    {
        const auto view = stripsViewport();
        const int most = maxScrollX();
        scrollBar.setBounds (view.getX(), getHeight() - 10, view.getWidth(), 7);
        scrollBar.setRangeLimits (0.0, (double) (view.getWidth() + most), juce::dontSendNotification);
        scrollBar.setCurrentRange ((double) juce::jmin (scrollX, most), (double) view.getWidth(), juce::dontSendNotification);
        scrollBar.setVisible (most > 0);
        setScrollX (scrollX);
    }

    void scrollBarMoved (juce::ScrollBar*, double start) override   { setScrollX (juce::roundToInt (start)); }

    juce::ScrollBar          scrollBar { false };
    int                      scrollX = 0;
    const tracktion::Track*  selectedTrack = nullptr;
    const tracktion::Track*  waitingToCentre = nullptr;

    juce::Rectangle<int>     detachBtn, rackBtn;
    bool                     rackShown = false;
    juce::Array<StripHit>    stripHits;

    // Screen-reader / keyboard controls over the painted ones, rebuilt after a
    // paint that changed the layout (never from inside paint itself).
    Accessibility::ProxyPool proxies { *this };
    juce::int64 syncedLayout = 0;

    static juce::String controlId (const tracktion::Track* t, const juce::String& kind)
    {
        return t->itemID.toString() + ":" + kind;
    }

    tracktion::Track* trackForControlId (const juce::String& id) const
    {
        const auto trackId = id.upToLastOccurrenceOf (":", false, false);

        for (auto& hit : stripHits)
            if (hit.track->itemID.toString() == trackId)
                return hit.track;

        return nullptr;
    }

    juce::int64 layoutSignature() const
    {
        auto mix = [] (juce::int64 h, juce::int64 v) { return Aerion::hashMix (h, v); };
        auto mixRect = [&] (juce::int64 h, juce::Rectangle<int> r)
        {
            return mix (mix (mix (mix (h, r.getX()), r.getY()), r.getWidth()), r.getHeight());
        };

        juce::int64 h = mix (mixRect (mixRect (17, detachBtn), rackBtn), detached ? 1 : 0);

        for (auto& hit : stripHits)
        {
            h = mix (h, (juce::int64) (juce::pointer_sized_int) hit.track);
            h = mix (h, hit.track->getName().hashCode());

            for (auto r : { hit.faderArea, hit.panArea, hit.muteBtn, hit.soloBtn, hit.monoBtn, hit.fxBtn, hit.peakReadoutArea })
                h = mixRect (h, r);
        }

        return h;
    }

    void scheduleProxySyncIfLayoutChanged()
    {
        if (layoutSignature() != syncedLayout)
            triggerAsyncUpdate();
    }

    void handleAsyncUpdate() override
    {
        syncedLayout = layoutSignature();
        updateScrollRange();
        std::vector<Accessibility::Control> controls;

        Accessibility::Control detach;
        detach.id = "detach";
        detach.title = detached ? "Dock mixer" : "Pop out mixer";
        detach.bounds = detachBtn;
        detach.press = [this] { if (onDetachRequested) onDetachRequested(); };
        controls.push_back (detach);

        for (auto& hit : stripHits)
        {
            auto* t = hit.track;
            if (! audioEngine.isLiveTrack (t))
                continue;   // deleted since the last paint
            const juce::String name = hit.isMaster ? juce::String ("Master") : t->getName();

            auto button = [&] (const juce::String& kind, const juce::String& title,
                               juce::Rectangle<int> StripHit::* area, std::function<bool()> isOn)
            {
                Accessibility::Control c;
                c.id = controlId (t, kind);
                c.title = title;
                c.role = isOn != nullptr ? Accessibility::Role::toggle : Accessibility::Role::button;
                c.bounds = hit.*area;
                c.isOn = std::move (isOn);
                c.press = [this, t, area]
                {
                    ensureTrackVisible (t);   // which moves the areas
                    for (auto& h : stripHits)
                        if (h.track == t)
                        {
                            Accessibility::clickAt (*this, (h.*area).getCentre());
                            return;
                        }
                };
                return c;
            };

            Accessibility::Control fader;
            fader.id = controlId (t, "fader");
            fader.title = "Volume, " + name;
            fader.role = Accessibility::Role::slider;
            fader.bounds = hit.faderArea;
            fader.range = { AudioEngineManager::kMinVolumeDb, AudioEngineManager::kMaxVolumeDb };
            fader.step = 0.5; fader.fineStep = 0.1; fader.bigStep = 3.0; fader.resetValue = 0.0;
            fader.getValue = [this, t] { return audioEngine.isLiveTrack (t) ? (double) audioEngine.getTrackVolumeDb (t) : 0.0; };
            fader.setValue = [this, t] (double db) { if (audioEngine.isLiveTrack (t)) audioEngine.setTrackVolumeDb (t, (float) db); repaint(); };
            fader.valueText = [] (double db) { return juce::String (db, 1) + " dB"; };

            Accessibility::Control pan;
            pan.id = controlId (t, "pan");
            pan.title = "Pan, " + name;
            pan.role = Accessibility::Role::slider;
            pan.bounds = hit.panArea;
            pan.range = { -1.0, 1.0 };
            pan.step = 0.05; pan.fineStep = 0.01; pan.bigStep = 0.25; pan.resetValue = 0.0;
            pan.getValue = [this, t] { return audioEngine.isLiveTrack (t) ? (double) audioEngine.getTrackPan (t) : 0.0; };
            pan.setValue = [this, t] (double v) { if (audioEngine.isLiveTrack (t)) audioEngine.setTrackPan (t, (float) v); repaint(); };
            pan.valueText = [] (double v)
            {
                const int percent = juce::roundToInt (std::abs (v) * 100.0);
                return percent == 0 ? juce::String ("Centre")
                                    : (v < 0 ? "Left " : "Right ") + juce::String (percent) + " %";
            };

            controls.push_back (fader);
            controls.push_back (pan);
            controls.push_back (button ("mute", "Mute " + name, &StripHit::muteBtn, [this, t] { return audioEngine.isLiveTrack (t) && t->isMuted (false); }));
            controls.push_back (button ("solo", "Solo " + name, &StripHit::soloBtn, [this, t] { return audioEngine.isLiveTrack (t) && t->isSolo (false); }));
            controls.push_back (button ("mono", "Mono " + name, &StripHit::monoBtn, [this, t] { return audioEngine.isLiveTrack (t) && audioEngine.getTrackMono (t); }));
            controls.push_back (button ("fx", "Add plugin to " + name, &StripHit::fxBtn, nullptr));
            controls.push_back (button ("peak", "Reset peak, " + name, &StripHit::peakReadoutArea, nullptr));
        }

        // Controls whose button column was not laid out yet have no area.
        controls.erase (std::remove_if (controls.begin(), controls.end(),
                                        [] (const Accessibility::Control& c) { return c.bounds.isEmpty(); }),
                        controls.end());
        proxies.sync (std::move (controls));
    }

    tracktion::Track*       activePanTrack   = nullptr;
    juce::Rectangle<int>    activePanArea;
    tracktion::Track*       activeFaderTrack = nullptr;
    FaderDrag               faderDrag;
    float panAtDragStart = 0.0f;
    int   dragStartY     = 0;

    tracktion::Track* insertDragTrack = nullptr;
    InsertRowDragState insertDragState;

    // Plugin drag hover state
    tracktion::Track* pluginDragHoverTrack = nullptr;

    // -- DragAndDropTarget (plugin drag from Browser) -------------------------
    bool isInterestedInDragSource (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        return d.description.toString().startsWith ("PLUGIN:");
    }
    void itemDragEnter (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        pluginDragHoverTrack = getStripTrackAt (d.localPosition);
        repaint();
    }
    void itemDragMove (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        pluginDragHoverTrack = getStripTrackAt (d.localPosition);
        repaint();
    }
    void itemDragExit (const juce::DragAndDropTarget::SourceDetails&) override
    {
        pluginDragHoverTrack = nullptr;
        repaint();
    }
    void itemDropped (const juce::DragAndDropTarget::SourceDetails& d) override
    {
        auto* track = getStripTrackAt (d.localPosition);
        pluginDragHoverTrack = nullptr;

        if (track != nullptr && onPluginDroppedOnStrip)
        {
            if (auto device = audioEngine.findDevice (d.description.toString()))
                onPluginDroppedOnStrip (track, *device);
        }
        repaint();
    }

    tracktion::Track* getStripTrackAt (juce::Point<int> pos)
    {
        for (auto& strip : layoutStrips())
            if (strip.bounds.contains (pos) && (strip.isMaster || stripsViewport().contains (pos)))
                return strip.track;
        return nullptr;
    }
};
