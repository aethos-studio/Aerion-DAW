#pragma once

// Left-hand Inspector panel.

#include "../Workspace/Arrangement.h"
#include "ViewShared.h"
#include "DAWPanel.h"
#include "../Audio/ClipGainEnvelope.h"

//==============================================================================
class Inspector : public DAWPanel,
                  public juce::ValueTree::Listener,
                  public AudioEngineManager::Listener,
                  private juce::AsyncUpdater
{
public:
    Inspector (AudioEngineManager& ae, ProjectData& pd)
        : DAWPanel ("Inspector"), audioEngine (ae), projectData (pd)
    {
        projectData.getProjectTree().addListener (this);
        audioEngine.addListener (this);

        if (auto svgXml = juce::XmlDocument::parse (juce::String::fromUTF8 (BinaryData::aerion_fader_svg, BinaryData::aerion_fader_svgSize)))
            faderKnobDrawable = juce::Drawable::createFromSVG (*svgXml);

        setTitle ("Inspector");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        // Like the Mixer: a click takes focus here. Otherwise JUCE hands it to
        // the first focusable child, the fader's accessibility proxy, and its
        // focus ring framed the fader after any click (BYP, for example).
        setWantsKeyboardFocus (true);
    }

    ~Inspector() override
    {
        if (clipState.isValid())
            clipState.removeListener (this);
        cancelPendingUpdate();
        projectData.getProjectTree().removeListener (this);
        audioEngine.removeListener (this);
    }

    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override { repaint(); }
    void valueTreeChildAdded (juce::ValueTree&, juce::ValueTree&) override { repaint(); }
    void valueTreeChildRemoved (juce::ValueTree&, juce::ValueTree&, int) override { repaint(); }
    void valueTreeChildOrderChanged (juce::ValueTree&, int, int) override { repaint(); }

    void editStateChanged() override { repaint(); }

    /** Called by MainComponent's display clock while audio is moving: repaints
        the meters, fader cap and peak readout of the selected track only. */
    void repaintMeters()
    {
        if (selectedTrack != nullptr && isShowing())
            for (auto& r : faderLiveAreas (faderArea))
                repaint (r);
    }

    juce::String trackName  { "(no selection)" };
    int          trackIndex { -1 };
    bool         armed      { false };
    bool         muted      { false };
    bool         solo       { false };
    tracktion::Track* selectedTrack = nullptr;

    /** Analyse row in the CLIP section. `clipAnalysisSummary` gives what is
        already known for the clip, e.g. { "120 BPM", "Am" } (empty = not yet);
        `onAnalyseClip` runs "clip.detectTempo" or "clip.detectKey". */
    std::function<std::pair<juce::String, juce::String> (tracktion::WaveAudioClip&)> clipAnalysisSummary;
    std::function<void (tracktion::Clip&, const juce::String& action)> onAnalyseClip;

    /** The Timeline's selected clip; audio clips get a CLIP section. */
    void setSelectedClip (tracktion::Clip* clip)
    {
        if (clipState.isValid())
            clipState.removeListener (this);

        auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (clip);
        selectedClipID = wave != nullptr ? wave->itemID : tracktion::EditItemID();
        clipState      = wave != nullptr ? wave->state  : juce::ValueTree();

        if (clipState.isValid())
            clipState.addListener (this);
        repaint();
    }

    std::unique_ptr<juce::Drawable> faderKnobDrawable;

    void paint (juce::Graphics& g) override
    {
        DAWPanel::paint (g);
        if (! audioEngine.isLiveTrack (selectedTrack))
            selectedTrack = nullptr;   // deleted since
        auto b = getLocalBounds().withTrimmedTop (28).reduced (12);

        // Fader & Meter area on the right.
        if (selectedTrack != nullptr)
        {
            auto faderMeterArea = b.removeFromRight (45);
            faderArea = faderMeterArea.withTrimmedBottom (12);
            ::paintFader (g, faderArea, audioEngine, selectedTrack, audioEngine.getTrackColour (selectedTrack), false, faderKnobDrawable.get());
            if (audioEngine.getMidiMappingText (audioEngine.getAutomationParam (selectedTrack, AudioEngineManager::AutomationParamKind::Volume)).isNotEmpty())
                paintMidiMappedBadge (g, juce::Rectangle<int> (faderArea.getX(), faderArea.getY(), 14, 14).toFloat());
            b.removeFromRight (10); // Gap
        }
        else
        {
            faderArea = juce::Rectangle<int>();
        }

        insertRowHits.clearQuick();
        sendRows.clearQuick();

        // The master has no input, arm, monitoring, freeze, quick filters or sends.
        const bool master = isMasterSelected();
        if (master)
            armBounds = inputRoutingBounds = monBounds = freezeBounds
                      = hpfBounds = lpfBounds = filterAddBtn = {};

        // Track header
        auto headerB = b.removeFromTop (master ? 26 : 70);
        const juce::Rectangle<int> dot (headerB.getX(), headerB.getY() + 4, 12, 12);
        colourDotBounds = selectedTrack != nullptr && ! master ? dot.expanded (4) : juce::Rectangle<int>();
        g.setColour (audioEngine.getTrackColour (selectedTrack));
        g.fillEllipse (dot.toFloat());
        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (15.0f).withStyle (juce::Font::bold));
        g.drawText (master ? juce::String ("Master") : trackName,
                    headerB.withTrimmedLeft (20).removeFromTop (22), juce::Justification::topLeft);

        if (! master)
            paintRoutingHeader (g, headerB);

        // State buttons  -  compact single-letter controls
        b.removeFromTop (8);
        auto pills = b.removeFromTop (24);
        // Same order and colours as the Timeline track header: M, S, R.
        muteBounds = pills.removeFromLeft (24); paintLetterButton (g, muteBounds, "M", muted, Theme::meterYellow);
        pills.removeFromLeft (4);
        soloBounds = pills.removeFromLeft (24); paintLetterButton (g, soloBounds, "S", solo,  Theme::accent);
        if (! master)
        {
            pills.removeFromLeft (4);
            armBounds = pills.removeFromLeft (24); paintLetterButton (g, armBounds, "R", armed, Theme::recordRed);
        }

        // Phase and Mono  -  keep text pills (no icons for these)
        if (selectedTrack != nullptr)
        {
            pills.removeFromLeft (8);
            phaseBounds = pills.removeFromLeft (24);
            bool phaseOn = audioEngine.getTrackPhase (selectedTrack);
            drawPill (g, phaseBounds, "*", phaseOn, Theme::active);

            pills.removeFromLeft (4);
            monoBounds = pills.removeFromLeft (24);
            bool monoOn = audioEngine.getTrackMono (selectedTrack);
            drawPill (g, monoBounds, "M", monoOn, Theme::active);
        }

        if (selectedTrack != nullptr && ! master)
        {
            // Input-monitoring override: cycles Auto -> On -> Off. The label
            // mirrors the current state so the user sees what's active without
            // hovering for a tooltip.
            pills.removeFromLeft (8);
            monBounds = pills.removeFromLeft (32);
            const auto monMode = audioEngine.getTrackMonitorMode (selectedTrack);
            const bool monActive = monMode != AudioEngineManager::MonitorMode::Off;
            const juce::Colour monColour = (monMode == AudioEngineManager::MonitorMode::On)
                ? Theme::recordRed
                : Theme::active;
            const char* monLabel = (monMode == AudioEngineManager::MonitorMode::On)  ? "ON"
                                 : (monMode == AudioEngineManager::MonitorMode::Off) ? "OFF"
                                                                                     : "AUT";
            drawPill (g, monBounds, monLabel, monActive, monColour);

            // Freeze button
            pills.removeFromLeft (4);
            freezeBounds = pills.removeFromLeft (42);
            if (auto* at = dynamic_cast<tracktion::AudioTrack*>(selectedTrack))
            {
                bool isFrozen = audioEngine.isTrackFrozen(at);
                bool isFreezing = audioEngine.isTrackFreezing(at);
                drawPill (g, freezeBounds,
                          isFreezing ? "..." : (isFrozen ? "UNFRZ" : "FREEZE"),
                          isFrozen || isFreezing,
                          isFreezing ? Theme::meterYellow : Theme::accent);
            }
        }

        b.removeFromTop (16);

        // The track's devices (third-party and stock) and sends.
        auto externals = AudioEngineManager::getInsertDevices (selectedTrack);
        juce::Array<tracktion::AuxSendPlugin*>  sends;
        if (selectedTrack != nullptr)
            for (auto* p : selectedTrack->pluginList)
                if (auto* a = dynamic_cast<tracktion::AuxSendPlugin*> (p))
                    sends.add (a);

        // The sections below, in the order the user wants them (Workspace/Arrangement.h).
        hpfBounds = lpfBounds = filterAddBtn = insertAddBtn = {};
        clipGainBounds = clipPitchBounds = clipSpeedBounds
                       = clipReverseBounds = clipNormaliseBounds = clipFollowBounds
                       = clipGainEnvBounds = clipWarpBounds
                       = clipDetectTempoBounds = clipDetectKeyBounds = {};
        for (auto& section : Aerion::Arrangement::get (Aerion::Arrangement::Place::inspector))
        {
            if (section == "filters" && selectedTrack != nullptr && ! master)
            {
                paintFilters (g, b);
            }
            else if (section == "clip")
            {
                if (auto* wave = getSelectedWaveClip())
                {
                    drawClipSection (g, b.removeFromTop (172), *wave);
                    b.removeFromTop (10);
                }
            }
            else if (section == "inserts")
            {
                const int insertsH = juce::jmax (60, 40 + externals.size() * 38);
                drawInsertSection (g, b.removeFromTop (insertsH), externals);
                b.removeFromTop (10);
            }
            else if (section == "sends" && ! master)
            {
                const int sendsH = juce::jmax (60, 40 + sends.size() * 36);
                drawSendSection (g, b.removeFromTop (sendsH), sends, 0.4f);
                b.removeFromTop (20);
            }
        }

        if (layoutSignature() != syncedLayout)
            triggerAsyncUpdate();
    }

    void paintFilters (juce::Graphics& g, juce::Rectangle<int>& b)
    {
        auto filterSection = b.removeFromTop (filtersExpanded ? 80 : 20);
        juce::Rectangle<int> dummy;
        drawSectionHeader (g, filterSection.removeFromTop (18), "QUICK FILTERS", dummy);
        filterAddBtn = dummy; // reuse dummy but it won't be used
        
        if (filtersExpanded)
        {
            filterSection.removeFromTop (4);
            auto hpfRow = filterSection.removeFromTop (24);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("HPF", hpfRow.removeFromLeft (30), juce::Justification::centredLeft);
            hpfBounds = hpfRow.reduced (0, 4);
            drawFilterSlider (g, hpfBounds, audioEngine.getTrackHPF (selectedTrack), 20.0f, 20000.0f);
            
            filterSection.removeFromTop (4);
            auto lpfRow = filterSection.removeFromTop (24);
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("LPF", lpfRow.removeFromLeft (30), juce::Justification::centredLeft);
            lpfBounds = lpfRow.reduced (0, 4);
            drawFilterSlider (g, lpfBounds, audioEngine.getTrackLPF (selectedTrack), 20.0f, 20000.0f);
        }
        b.removeFromTop (10);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        proxies.paintFocusRing (g);
    }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    /** The clips or tracks a change to the one shown applies to: those selected
        with it. Without these, the one shown alone. */
    std::function<juce::Array<tracktion::Clip*> (tracktion::EditItemID)> getCommandClips;
    std::function<juce::Array<tracktion::Track*> (tracktion::Track*)> getCommandTracks;

    /** Brings the accessible controls up to date with the last paint now (for tests). */
    void syncAccessibleControlsNow() { cancelPendingUpdate(); handleAsyncUpdate(); }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (auto* wave = getSelectedWaveClip())
        {
            const auto pos = e.getPosition();
            const bool onClipControl = clipGainBounds.contains (pos) || clipPitchBounds.contains (pos)
                                    || clipSpeedBounds.contains (pos) || clipReverseBounds.contains (pos)
                                    || clipNormaliseBounds.contains (pos) || clipFollowBounds.contains (pos)
                                    || clipGainEnvBounds.contains (pos) || clipWarpBounds.contains (pos);

            if (onClipControl && isClipTrackFrozenOrFreezing (audioEngine, wave))
            {
                showFrozenTrackInsertAlert();
                return;
            }
            // Analysis reads the clip's file and changes nothing, so it works on frozen tracks too.
            if (clipDetectTempoBounds.contains (pos) || clipDetectKeyBounds.contains (pos))
            {
                if (onAnalyseClip)
                    onAnalyseClip (*wave, clipDetectTempoBounds.contains (pos) ? "clip.detectTempo" : "clip.detectKey");
                return;
            }
            if (clipGainBounds.contains (pos))    { beginClipChange (ClipValue::gain);  setClipGainFromX (e.x); return; }
            if (clipPitchBounds.contains (pos))   { beginClipChange (ClipValue::pitch); setClipPitchFromX (e.x, e.mods.isShiftDown()); return; }
            if (clipSpeedBounds.contains (pos))   { if (! wave->getAutoTempo()) setClipSpeedFromX (e.x); return; }
            if (clipReverseBounds.contains (pos))
            {
                if (! wave->getIsReversed() && wave->getWarpTime())
                    audioEngine.setClipWarpEnabled (*wave, false);
                wave->setIsReversed (! wave->getIsReversed());
                return;
            }
            if (clipFollowBounds.contains (pos))  { audioEngine.setClipAutoTempo (*wave, ! wave->getAutoTempo()); return; }
            if (clipWarpBounds.contains (pos))    { audioEngine.setClipWarpEnabled (*wave, ! wave->getWarpTime()); return; }
            if (clipGainEnvBounds.contains (pos))
            {
                ClipGainEnvelope::setShown (*wave, ! ClipGainEnvelope::isShown (*wave));
                repaint();
                return;
            }
            if (clipNormaliseBounds.contains (pos))
            {
                if (! audioEngine.normaliseClip (*wave))
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Normalise",
                                                            "This clip is silent, or its audio file can't be read.");
                return;
            }
        }

        if (colourDotBounds.contains (e.getPosition()) && selectedTrack != nullptr)
        {
            showColourMenu();
            return;
        }

        // ARM / MUTE / SOLO pills
        if (armBounds.contains (e.getPosition()) && selectedTrack != nullptr)
        {
            toggleSwitch (AudioEngineManager::TrackSwitch::arm);
            armed = audioEngine.isTrackArmed (selectedTrack); repaint(); return;
        }
        if (muteBounds.contains (e.getPosition()) && selectedTrack != nullptr)
        {
            toggleSwitch (AudioEngineManager::TrackSwitch::mute);
            muted = selectedTrack->isMuted (false); repaint(); return;
        }
        if (soloBounds.contains (e.getPosition()) && selectedTrack != nullptr)
        {
            toggleSwitch (AudioEngineManager::TrackSwitch::solo);
            solo = selectedTrack->isSolo (false); repaint(); return;
        }

        // Input routing dropdown - split into "Audio Input" and "MIDI Controller"
        // submenus so audio + MIDI tracks share one entry point on the Inspector.
        if (inputRoutingBounds.contains (e.getPosition()) && selectedTrack != nullptr)
        {
            constexpr int kAudioAll  = 1000;
            constexpr int kMidiAll   = 2000;
            constexpr int kAudioBase = 1;
            constexpr int kMidiBase  = 2001;

            const auto audioNames = audioEngine.getInputDeviceNames();
            const auto midiNames  = audioEngine.getMidiInputDeviceNames();
            const int curAudio    = audioEngine.getTrackInputDeviceIdx (selectedTrack);
            const int curMidi     = audioEngine.getTrackMidiInputDeviceIdx (selectedTrack);

            juce::PopupMenu audioMenu;
            audioMenu.addItem (kAudioAll, "All audio inputs", true, curAudio < 0);
            audioMenu.addSeparator();
            for (int i = 0; i < audioNames.size(); ++i)
                audioMenu.addItem (kAudioBase + i, audioNames[i], true, i == curAudio);

            juce::PopupMenu midiMenu;
            midiMenu.addItem (kMidiAll, "All MIDI controllers", true, curMidi < 0);
            midiMenu.addSeparator();
            if (midiNames.isEmpty())
                midiMenu.addItem (-1, "(no MIDI inputs - enable in Audio Settings)", false, false);
            else
                for (int i = 0; i < midiNames.size(); ++i)
                    midiMenu.addItem (kMidiBase + i, midiNames[i], true, i == curMidi);

            juce::PopupMenu m;
            m.addSubMenu ("Audio Input",     audioMenu);
            m.addSubMenu ("MIDI Controller", midiMenu);

            m.showMenuAsync (juce::PopupMenu::Options()
                                 .withTargetScreenArea (localAreaToGlobal (inputRoutingBounds))
                                 .withMinimumWidth (inputRoutingBounds.getWidth()),
                [this](int r) {
                    if (selectedTrack == nullptr) { repaint(); return; }
                    if (r == kAudioAll)
                        audioEngine.setTrackInputDevice (selectedTrack, -1);
                    else if (r >= kAudioBase && r < kAudioAll)
                        audioEngine.setTrackInputDevice (selectedTrack, r - kAudioBase);
                    else if (r == kMidiAll)
                        audioEngine.setTrackMidiInputDevice (selectedTrack, -1);
                    else if (r >= kMidiBase && r < kMidiBase + 200)
                        audioEngine.setTrackMidiInputDevice (selectedTrack, r - kMidiBase);
                    repaint();
                });
            return;
        }

        // Fader interaction
        if (faderArea.contains (e.getPosition()) && e.mods.isPopupMenu() && selectedTrack != nullptr)
        {
            juce::PopupMenu m;
            addMidiLearnMenuItems (m, audioEngine, selectedTrack, 1);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ e.getScreenX(), e.getScreenY(), 1, 1 }),
                [safe = juce::Component::SafePointer<Inspector> (this), track = selectedTrack] (int r)
                {
                    if (safe != nullptr && safe->selectedTrack == track)
                    {
                        handleMidiLearnMenuResult (r, safe->audioEngine, track, 1);
                        safe->repaint();
                    }
                });
            return;
        }

        if (faderArea.contains (e.getPosition()))
        {
            if (dynamic_cast<tracktion::AudioTrack*> (selectedTrack) != nullptr || isMasterSelected())
            {
                // Only the cap moves the fader; a press beside it does nothing.
                if (faderDrag.begin (audioEngine, selectedTrack, faderArea, e.getPosition()))
                {
                    faderGestureTrack = selectedTrack;
                    audioEngine.beginTrackParamGesture (selectedTrack, AudioEngineManager::AutomationParamKind::Volume);
                }
            }
            return;
        }

        // Phase and Mono (Phase 1)
        if (selectedTrack != nullptr)
        {
            if (phaseBounds.contains (e.getPosition()))
            {
                audioEngine.setTrackPhase (selectedTrack, ! audioEngine.getTrackPhase (selectedTrack));
                repaint();
                return;
            }
            if (monoBounds.contains (e.getPosition()))
            {
                audioEngine.setTrackMono (selectedTrack, ! audioEngine.getTrackMono (selectedTrack));
                repaint();
                return;
            }
            if (monBounds.contains (e.getPosition()))
            {
                using MM = AudioEngineManager::MonitorMode;
                const auto cur = audioEngine.getTrackMonitorMode (selectedTrack);
                const auto next = (cur == MM::Auto) ? MM::On
                                : (cur == MM::On)   ? MM::Off
                                                    : MM::Auto;
                audioEngine.setTrackMonitorMode (selectedTrack, next);
                repaint();
                return;
            }

            // Freeze button
            if (freezeBounds.contains (e.getPosition()))
            {
                if (auto* at = dynamic_cast<tracktion::AudioTrack*>(selectedTrack))
                {
                    if (audioEngine.isTrackFreezing(at))
                        return;

                    if (audioEngine.isTrackFrozen(at))
                        audioEngine.unfreezeTrack(at);
                    else
                        audioEngine.freezeTrack(at);
                    repaint();
                }
                return;
            }
        }

        // Quick Filters Section Header (collapse/expand)
        if (selectedTrack != nullptr && ! isMasterSelected() && Aerion::Arrangement::shows (Aerion::Arrangement::Place::inspector, "filters"))
        {
            auto headerRect = juce::Rectangle<int> (12, filterAddBtn.getY(), getWidth() - 24, 18);
            if (headerRect.contains (e.getPosition()))
            {
                filtersExpanded = ! filtersExpanded;
                repaint();
                return;
            }
        }

        // "+" buttons add a plugin / send.
        if (insertAddBtn.contains (e.getPosition()))
        {
            if (selectedTrack == nullptr) return;
            if (isInsertTrackFrozen (audioEngine, selectedTrack))
            {
                showFrozenTrackInsertAlert();
                return;
            }
            auto track = selectedTrack;
            auto sp = e.getScreenPosition();
            juce::Rectangle<int> anchor (sp.x, sp.y, 1, 1);
            PluginPicker::show (audioEngine, anchor,
                [this, track] (const juce::PluginDescription& d)
                {
                    if (auto p = audioEngine.addPluginToTrack (track, d))
                        p->showWindowExplicitly();
                    repaint();
                });
            return;
        }

        // Click an insert row -> open its editor; right-click -> context menu.
        if (handleInsertRowMouseDown (e, insertRowHits, audioEngine, selectedTrack, insertDragState,
                                      [this] { repaint(); }))
            return;
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        if (clipGainBounds.contains (e.getPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave))
                    resetClips (ClipValue::gain);
            return;
        }
        if (clipPitchBounds.contains (e.getPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave))
                    resetClips (ClipValue::pitch);
            return;
        }
        if (clipSpeedBounds.contains (e.getPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave) && ! wave->getAutoTempo())
                    audioEngine.setClipSpeedRatio (*wave, 1.0);
            return;
        }

        if (faderArea.contains (e.getPosition()))
        {
            audioEngine.setTrackVolumeDb (selectedTrack, 0.0f);
            repaint (faderArea);
            return;
        }
        
        if (selectedTrack != nullptr)
        {
            if (hpfBounds.contains (e.getPosition())) { audioEngine.setTrackHPF (selectedTrack, 20.0f); repaint(); return; }
            if (lpfBounds.contains (e.getPosition())) { audioEngine.setTrackLPF (selectedTrack, 20000.0f); repaint(); return; }
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (handleInsertRowMouseDrag (e, insertRowHits, insertDragState, [this] { repaint(); }))
            return;

        // A fader drag started on its cap; nothing else moves the fader.
        if (faderDrag.track != nullptr)
        {
            if (faderDrag.track == selectedTrack)
                faderDrag.drag (audioEngine, faderArea, e.y);
            return;
        }

        if (clipGainBounds.contains (e.getMouseDownPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave))
                    setClipGainFromX (e.x);
            return;
        }
        if (clipPitchBounds.contains (e.getMouseDownPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave))
                    setClipPitchFromX (e.x, e.mods.isShiftDown());
            return;
        }
        if (clipSpeedBounds.contains (e.getMouseDownPosition()))
        {
            if (auto* wave = getSelectedWaveClip())
                if (! isClipTrackFrozenOrFreezing (audioEngine, wave) && ! wave->getAutoTempo())
                    setClipSpeedFromX (e.x);
            return;
        }

        
        if (selectedTrack != nullptr)
        {
            if (hpfBounds.contains (e.getMouseDownPosition()))
            {
                float freq = getValueFromX (hpfBounds, e.x, 20.0f, 20000.0f, true);
                audioEngine.setTrackHPF (selectedTrack, freq);
                repaint();
                return;
            }
            if (lpfBounds.contains (e.getMouseDownPosition()))
            {
                float freq = getValueFromX (lpfBounds, e.x, 20.0f, 20000.0f, true);
                audioEngine.setTrackLPF (selectedTrack, freq);
                repaint();
                return;
            }
        }
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        juce::ignoreUnused (e);
        if (faderGestureTrack != nullptr)
        {
            audioEngine.endTrackParamGesture (faderGestureTrack, AudioEngineManager::AutomationParamKind::Volume);
            faderGestureTrack = nullptr;
        }
        faderDrag = {};
        handleInsertRowMouseUp (audioEngine, selectedTrack, insertRowHits, insertDragState, [this] { repaint(); });
    }

private:
    AudioEngineManager& audioEngine;
    tracktion::Track* faderGestureTrack = nullptr;
    FaderDrag faderDrag;   // a drag that started on the fader's cap   // a fader drag in progress (Touch automation)
    ProjectData& projectData;
    juce::Array<InsertRowHitAreas> insertRowHits;
    InsertRowDragState insertDragState;
    juce::Array<juce::Rectangle<int>> sendRows;
    juce::Array<tracktion::AuxSendPlugin*> sendPlugins;
    juce::Array<juce::Rectangle<int>> sendLevelBounds;
    juce::Rectangle<int> insertAddBtn;
    juce::Rectangle<int> faderArea;
    
    // Phase 1 Members
    juce::Rectangle<int> hpfBounds, lpfBounds, phaseBounds, monoBounds, filterAddBtn;
    juce::Rectangle<int> colourDotBounds;   // the circle by the name, with a margin
    juce::Rectangle<int> armBounds, muteBounds, soloBounds, inputRoutingBounds;
    juce::Rectangle<int> monBounds, freezeBounds;
    bool filtersExpanded = true;

    tracktion::EditItemID selectedClipID;
    juce::ValueTree clipState;
    juce::Rectangle<int> clipGainBounds, clipPitchBounds, clipSpeedBounds;
    juce::Rectangle<int> clipReverseBounds, clipNormaliseBounds, clipFollowBounds, clipGainEnvBounds, clipWarpBounds;
    juce::Rectangle<int> clipDetectTempoBounds, clipDetectKeyBounds;
    static constexpr float kClipGainMinDb = -24.0f, kClipGainMaxDb = 24.0f;

    tracktion::WaveAudioClip* getSelectedWaveClip() const
    {
        if (! selectedClipID.isValid())
            return nullptr;
        return dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), selectedClipID));
    }

    void setClipGainFromX (int x)
    {
        const float norm = juce::jlimit (0.0f, 1.0f, (float) (x - clipGainBounds.getX()) / (float) juce::jmax (1, clipGainBounds.getWidth()));
        changeClips (ClipValue::gain, juce::jmap (norm, kClipGainMinDb, kClipGainMaxDb));
    }

    void setClipPitchFromX (int x, bool fine)
    {
        const float norm = juce::jlimit (0.0f, 1.0f, (float) (x - clipPitchBounds.getX()) / (float) juce::jmax (1, clipPitchBounds.getWidth()));
        float st = juce::jmap (norm, AudioEngineManager::kMinClipPitchSemitones, AudioEngineManager::kMaxClipPitchSemitones);
        if (! fine)
            st = std::round (st);
        changeClips (ClipValue::pitch, st);
    }

    //== Gain and pitch of the clip shown and those selected with it ===========
    enum class ClipValue { gain, pitch };
    std::vector<std::pair<tracktion::EditItemID, float>> clipsAtStart;   // each clip's value when the change began; the one shown is first

    static float valueOf (tracktion::WaveAudioClip& w, ClipValue v)   { return v == ClipValue::gain ? w.getGainDB() : w.getPitchChange(); }
    void setValue (tracktion::WaveAudioClip& w, ClipValue v, float to)
    {
        if (v == ClipValue::gain) w.setGainDB (to);
        else                      audioEngine.setClipPitchSemitones (w, to);
    }

    void beginClipChange (ClipValue v)
    {
        clipsAtStart.clear();
        auto* shown = getSelectedWaveClip();
        if (shown == nullptr)
            return;
        Aerion::UndoStep::begin (audioEngine.getUndoManager(), v == ClipValue::gain ? "Clip Gain" : "Clip Pitch");
        clipsAtStart.push_back ({ shown->itemID, valueOf (*shown, v) });
        if (getCommandClips != nullptr)
            for (auto* c : getCommandClips (shown->itemID))
                if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (c); w != nullptr && w != shown)
                    clipsAtStart.push_back ({ w->itemID, valueOf (*w, v) });
    }

    /** Sets the clip shown to `value`; the others move by as much, so the
        differences between them stay. */
    void changeClips (ClipValue v, float value)
    {
        if (clipsAtStart.empty())
            return;
        const Aerion::UndoStep::Hold oneStep;
        const float by = value - clipsAtStart.front().second;
        for (auto& [id, start] : clipsAtStart)
            if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id)))
                setValue (*w, v, start + by);
    }

    void resetClips (ClipValue v)
    {
        beginClipChange (v);
        const Aerion::UndoStep::Hold oneStep;
        for (auto& [id, start] : clipsAtStart)
            if (auto* w = dynamic_cast<tracktion::WaveAudioClip*> (tracktion::findClipForID (audioEngine.getEdit(), id)))
                setValue (*w, v, 0.0f);
    }

    void toggleSwitch (AudioEngineManager::TrackSwitch s)
    {
        audioEngine.toggleTracks (s, selectedTrack, getCommandTracks != nullptr ? getCommandTracks (selectedTrack)
                                                                               : juce::Array<tracktion::Track*> { selectedTrack });
    }

    void setClipSpeedFromX (int x)
    {
        if (auto* wave = getSelectedWaveClip())
        {
            // Log2 mapping over [0.25x .. 4.0x] so 1.00x sits at the midpoint.
            const double norm = juce::jlimit (0.0, 1.0, (double) (x - clipSpeedBounds.getX()) / (double) juce::jmax (1, clipSpeedBounds.getWidth()));
            const double speed = std::pow (2.0, norm * 4.0 - 2.0);
            audioEngine.setClipSpeedRatio (*wave, speed);
        }
    }

    static void drawBipolarClipBar (juce::Graphics& g, juce::Rectangle<int> bar,
                                    float norm, float alpha = 1.0f)
    {
        g.setColour (juce::Colours::black.withAlpha (0.3f * alpha));
        g.fillRoundedRectangle (bar.toFloat(), 2.0f);
        g.setColour (Theme::border.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (bar.toFloat(), 2.0f, 1.0f);
        const float clamped = juce::jlimit (0.0f, 1.0f, norm);
        const float zeroX   = (float) bar.getX() + 0.5f * (float) bar.getWidth();
        const float valX    = (float) bar.getX() + clamped * (float) bar.getWidth();
        g.setColour (Theme::active.withAlpha (0.5f * alpha));
        g.fillRect (juce::jmin (zeroX, valX), (float) bar.getY(), std::abs (valX - zeroX), (float) bar.getHeight());
    }

    void drawClipSection (juce::Graphics& g, juce::Rectangle<int> b, tracktion::WaveAudioClip& wave)
    {
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        g.drawText ("CLIP", b.removeFromTop (18), juce::Justification::left);

        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (11.0f));
        g.drawText (wave.getName(), b.removeFromTop (18), juce::Justification::centredLeft, true);
        b.removeFromTop (4);

        auto gainRow = b.removeFromTop (18);
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f));
        g.drawText ("Gain", gainRow.removeFromLeft (36), juce::Justification::centredLeft);
        auto gainValueArea = gainRow.removeFromRight (56);
        clipGainBounds = gainRow.reduced (0, 3);
        const float gainDb = wave.getGainDB();
        drawBipolarClipBar (g, clipGainBounds, juce::jmap (gainDb, kClipGainMinDb, kClipGainMaxDb, 0.0f, 1.0f));
        g.setColour (Theme::textMain);
        g.drawText (juce::String (gainDb, 1) + " dB", gainValueArea, juce::Justification::centredRight);

        b.removeFromTop (4);
        auto pitchRow = b.removeFromTop (18);
        g.setColour (Theme::textMuted);
        g.drawText ("Pitch", pitchRow.removeFromLeft (36), juce::Justification::centredLeft);
        auto pitchValueArea = pitchRow.removeFromRight (56);
        clipPitchBounds = pitchRow.reduced (0, 3);
        const float pitchSt = wave.getPitchChange();
        drawBipolarClipBar (g, clipPitchBounds,
                            juce::jmap (pitchSt, AudioEngineManager::kMinClipPitchSemitones, AudioEngineManager::kMaxClipPitchSemitones, 0.0f, 1.0f));
        g.setColour (Theme::textMain);
        g.drawText ((pitchSt > 0.0f ? "+" : "") + juce::String (pitchSt, 1) + " st", pitchValueArea, juce::Justification::centredRight);

        b.removeFromTop (4);
        auto speedRow = b.removeFromTop (18);
        const bool followTempo = wave.getAutoTempo();
        const float speedAlpha = followTempo ? 0.45f : 1.0f;
        g.setColour (Theme::textMuted.withMultipliedAlpha (speedAlpha));
        g.drawText ("Speed", speedRow.removeFromLeft (36), juce::Justification::centredLeft);
        auto speedValueArea = speedRow.removeFromRight (56);
        clipSpeedBounds = speedRow.reduced (0, 3);
        const double speed = juce::jlimit (AudioEngineManager::kMinClipSpeedRatio, AudioEngineManager::kMaxClipSpeedRatio, wave.getSpeedRatio());
        const float speedNorm = followTempo ? 0.5f : (float) ((std::log2 (speed) + 2.0) / 4.0);
        drawBipolarClipBar (g, clipSpeedBounds, speedNorm, speedAlpha);
        g.setColour (Theme::textMain.withMultipliedAlpha (speedAlpha));
        g.drawText (followTempo ? juce::String ("Tempo") : juce::String (speed, 2) + "x",
                    speedValueArea, juce::Justification::centredRight);

        b.removeFromTop (6);
        auto buttons = b.removeFromTop (20);
        clipReverseBounds = buttons.removeFromLeft (56);
        drawPill (g, clipReverseBounds, "REVERSE", wave.getIsReversed(), Theme::active);
        buttons.removeFromLeft (4);
        clipNormaliseBounds = buttons.removeFromLeft (64);
        drawPill (g, clipNormaliseBounds, "NORMALISE", false, Theme::active);
        buttons.removeFromLeft (4);
        clipFollowBounds = buttons.removeFromLeft (54);
        drawPill (g, clipFollowBounds, "FOLLOW", followTempo, Theme::accent);

        b.removeFromTop (4);
        auto buttons2 = b.removeFromTop (20);
        clipGainEnvBounds = buttons2.removeFromLeft (68);
        drawPill (g, clipGainEnvBounds, "GAIN ENV", ClipGainEnvelope::isShown (wave),
                  ClipGainEnvelope::hasPoints (wave) ? Theme::accent : Theme::active);
        buttons2.removeFromLeft (4);
        clipWarpBounds = buttons2.removeFromLeft (52);
        drawPill (g, clipWarpBounds, "WARP", wave.getWarpTime(), Theme::meterYellow);

        // Analyse: what is known for this clip's file, and the buttons that find out.
        b.removeFromTop (4);
        auto analyseRow = b.removeFromTop (20);
        const auto known = clipAnalysisSummary ? clipAnalysisSummary (wave) : std::pair<juce::String, juce::String>();
        g.setFont (Theme::uiSize (10.0f));
        auto valueText = [&g] (juce::Rectangle<int> r, const juce::String& text)
        {
            g.setColour (text.isEmpty() ? Theme::textMuted : Theme::textMain);
            g.drawText (text.isEmpty() ? juce::String ("--") : text, r, juce::Justification::centredLeft, true);
        };
        clipDetectTempoBounds = analyseRow.removeFromLeft (46);
        drawPill (g, clipDetectTempoBounds, "TEMPO", false, Theme::active);
        analyseRow.removeFromLeft (4);
        valueText (analyseRow.removeFromLeft (46), known.first);
        clipDetectKeyBounds = analyseRow.removeFromLeft (32);
        drawPill (g, clipDetectKeyBounds, "KEY", false, Theme::active);
        analyseRow.removeFromLeft (4);
        valueText (analyseRow, known.second);
    }

    // Screen-reader / keyboard controls over the painted ones, rebuilt after a
    // paint that changed the layout or the selected track.
    Accessibility::ProxyPool proxies { *this };
    juce::int64 syncedLayout = 0;

    juce::int64 layoutSignature() const
    {
        juce::int64 h = (juce::int64) (juce::pointer_sized_int) selectedTrack;
        h = h * 1000003 + trackName.hashCode();

        for (auto r : { faderArea, muteBounds, soloBounds, armBounds, phaseBounds, monoBounds,
                        monBounds, freezeBounds, inputRoutingBounds, hpfBounds, lpfBounds,
                        clipGainBounds, clipPitchBounds, clipSpeedBounds,
                        clipReverseBounds, clipNormaliseBounds, clipFollowBounds,
                        clipGainEnvBounds, clipWarpBounds, clipDetectTempoBounds, clipDetectKeyBounds })
            h = ((((h * 1000003 + r.getX()) * 1000003 + r.getY()) * 1000003 + r.getWidth()) * 1000003) + r.getHeight();

        return h;
    }

    void handleAsyncUpdate() override
    {
        syncedLayout = layoutSignature();
        std::vector<Accessibility::Control> controls;
        if (! audioEngine.isLiveTrack (selectedTrack))
            selectedTrack = nullptr;   // deleted since the last paint
        auto* t = selectedTrack;

        if (t != nullptr)
        {
            auto button = [&] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r,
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

            auto slider = [&] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r,
                               juce::Range<double> range, double step, double bigStep, double reset,
                               std::function<double()> get, std::function<void (double)> set,
                               std::function<juce::String (double)> text)
            {
                Accessibility::Control c;
                c.id = id;
                c.title = title;
                c.role = Accessibility::Role::slider;
                c.bounds = r;
                c.range = range;
                c.step = step; c.fineStep = step / 5.0; c.bigStep = bigStep; c.resetValue = reset;
                c.getValue = std::move (get);
                c.setValue = std::move (set);
                c.valueText = std::move (text);
                return c;
            };

            auto hz = [] (double v) { return v >= 1000.0 ? juce::String (v / 1000.0, 2) + " kHz" : juce::String (juce::roundToInt (v)) + " Hz"; };

            controls.push_back (slider ("volume", "Volume, " + trackName, faderArea,
                                        { AudioEngineManager::kMinVolumeDb, AudioEngineManager::kMaxVolumeDb }, 0.5, 3.0, 0.0,
                                        [this, t] { return audioEngine.isLiveTrack (t) ? (double) audioEngine.getTrackVolumeDb (t) : 0.0; },
                                        [this, t] (double v) { if (audioEngine.isLiveTrack (t)) audioEngine.setTrackVolumeDb (t, (float) v); repaint(); },
                                        [] (double v) { return juce::String (v, 1) + " dB"; }));
            controls.push_back (button ("mute",  "Mute "  + trackName, muteBounds, [this, t] { return audioEngine.isLiveTrack (t) && t->isMuted (false); }));
            controls.push_back (button ("solo",  "Solo "  + trackName, soloBounds, [this, t] { return audioEngine.isLiveTrack (t) && t->isSolo (false); }));
            controls.push_back (button ("arm",   "Record arm " + trackName, armBounds, [this, t] { return audioEngine.isLiveTrack (t) && audioEngine.isTrackArmed (t); }));
            controls.push_back (button ("phase", "Phase invert", phaseBounds, [this, t] { return audioEngine.isLiveTrack (t) && audioEngine.getTrackPhase (t); }));
            controls.push_back (button ("mono",  "Mono", monoBounds, [this, t] { return audioEngine.isLiveTrack (t) && audioEngine.getTrackMono (t); }));
            controls.push_back (button ("monitor", "Input monitoring mode", monBounds));
            controls.push_back (button ("freeze",  "Freeze or unfreeze track", freezeBounds));
            controls.push_back (button ("input",   "Track input", inputRoutingBounds));
            controls.push_back (slider ("hpf", "High-pass filter", hpfBounds, { 20.0, 20000.0 }, 10.0, 500.0, 20.0,
                                        [this, t] { return audioEngine.isLiveTrack (t) ? (double) audioEngine.getTrackHPF (t) : 0.0; },
                                        [this, t] (double v) { if (audioEngine.isLiveTrack (t)) audioEngine.setTrackHPF (t, (float) v); repaint(); }, hz));
            controls.push_back (slider ("lpf", "Low-pass filter", lpfBounds, { 20.0, 20000.0 }, 100.0, 2000.0, 20000.0,
                                        [this, t] { return audioEngine.isLiveTrack (t) ? (double) audioEngine.getTrackLPF (t) : 0.0; },
                                        [this, t] (double v) { if (audioEngine.isLiveTrack (t)) audioEngine.setTrackLPF (t, (float) v); repaint(); }, hz));
        }

        if (getSelectedWaveClip() != nullptr)
        {
            Accessibility::Control gain;
            gain.id = "clipGain";
            gain.title = "Clip gain";
            gain.role = Accessibility::Role::slider;
            gain.bounds = clipGainBounds;
            gain.range = { kClipGainMinDb, kClipGainMaxDb };
            gain.step = 0.5; gain.fineStep = 0.1; gain.bigStep = 3.0; gain.resetValue = 0.0;
            gain.getValue = [this] { auto* w = getSelectedWaveClip(); return w != nullptr ? (double) w->getGainDB() : 0.0; };
            gain.setValue = [this] (double v) { beginClipChange (ClipValue::gain); changeClips (ClipValue::gain, (float) v); };
            gain.valueText = [] (double v) { return juce::String (v, 1) + " dB"; };
            controls.push_back (gain);

            Accessibility::Control pitch;
            pitch.id = "clipPitch";
            pitch.title = "Clip pitch";
            pitch.role = Accessibility::Role::slider;
            pitch.bounds = clipPitchBounds;
            pitch.range = { AudioEngineManager::kMinClipPitchSemitones, AudioEngineManager::kMaxClipPitchSemitones };
            pitch.step = 1.0; pitch.fineStep = 0.1; pitch.bigStep = 12.0; pitch.resetValue = 0.0;
            pitch.getValue = [this] { auto* w = getSelectedWaveClip(); return w != nullptr ? (double) w->getPitchChange() : 0.0; };
            pitch.setValue = [this] (double v) { beginClipChange (ClipValue::pitch); changeClips (ClipValue::pitch, (float) v); };
            pitch.valueText = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1) + " st"; };
            controls.push_back (pitch);

            Accessibility::Control speed;
            speed.id = "clipSpeed";
            speed.title = "Clip speed";
            speed.role = Accessibility::Role::slider;
            speed.bounds = clipSpeedBounds;
            speed.range = { AudioEngineManager::kMinClipSpeedRatio, AudioEngineManager::kMaxClipSpeedRatio };
            speed.step = 0.05; speed.fineStep = 0.01; speed.bigStep = 0.25; speed.resetValue = 1.0;
            speed.getValue = [this] { auto* w = getSelectedWaveClip(); return w != nullptr ? w->getSpeedRatio() : 1.0; };
            speed.setValue = [this] (double v) { if (auto* w = getSelectedWaveClip(); w != nullptr && ! w->getAutoTempo()) audioEngine.setClipSpeedRatio (*w, v); };
            speed.valueText = [] (double v) { return juce::String (v, 2) + "x"; };
            controls.push_back (speed);

            for (auto [id, title, r] : { std::tuple { "clipReverse", "Reverse clip", clipReverseBounds },
                                         std::tuple { "clipNormalise", "Normalise clip", clipNormaliseBounds },
                                         std::tuple { "clipFollowTempo", "Follow tempo", clipFollowBounds },
                                         std::tuple { "clipDetectTempo", "Detect tempo", clipDetectTempoBounds },
                                         std::tuple { "clipDetectKey", "Detect key", clipDetectKeyBounds } })
            {
                Accessibility::Control c;
                c.id = id;
                c.title = title;
                c.role = Accessibility::Role::button;
                c.bounds = r;
                c.press = [this, centre = r.getCentre()] { Accessibility::clickAt (*this, centre); };
                controls.push_back (c);
            }

            {
                Accessibility::Control gainEnv;
                gainEnv.id = "clipGainEnvelope";
                gainEnv.title = "Clip gain envelope";
                gainEnv.role = Accessibility::Role::toggle;
                gainEnv.bounds = clipGainEnvBounds;
                gainEnv.isOn = [this] { auto* w = getSelectedWaveClip(); return w != nullptr && ClipGainEnvelope::isShown (*w); };
                gainEnv.press = [this, centre = clipGainEnvBounds.getCentre()] { Accessibility::clickAt (*this, centre); };
                controls.push_back (gainEnv);

                Accessibility::Control warp;
                warp.id = "clipWarp";
                warp.title = "Warp audio";
                warp.role = Accessibility::Role::toggle;
                warp.bounds = clipWarpBounds;
                warp.isOn = [this] { auto* w = getSelectedWaveClip(); return w != nullptr && w->getWarpTime(); };
                warp.press = [this, centre = clipWarpBounds.getCentre()] { Accessibility::clickAt (*this, centre); };
                controls.push_back (warp);
            }
        }

        controls.erase (std::remove_if (controls.begin(), controls.end(),
                                        [] (const Accessibility::Control& c) { return c.bounds.isEmpty(); }),
                        controls.end());
        proxies.sync (std::move (controls));
    }

    bool isMasterSelected() const
    {
        return selectedTrack != nullptr && selectedTrack->isMasterTrack();
    }

    /** The colours of the Track Colour menu, opened from the circle by the name. */
    void showColourMenu()
    {
        const auto anchor = localAreaToGlobal (colourDotBounds);
        TrackColourMenu::build (audioEngine, selectedTrack)
            .showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (anchor),
                            [safe = juce::Component::SafePointer<Inspector> (this),
                             id = selectedTrack->itemID.toString(), anchor] (int result)
                            {
                                // By ID: the track can be deleted while the menu is open.
                                if (safe != nullptr)
                                    if (auto* t = safe->audioEngine.findTrackById (id))
                                        TrackColourMenu::handle (result, safe->audioEngine, t, { t }, anchor);
                            });
    }

    void paintRoutingHeader (juce::Graphics& g, juce::Rectangle<int> headerB)
    {
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (11.0f));
        g.drawText ("In",  headerB.getX(), headerB.getY() + 32, 40, 18, juce::Justification::left);
        g.drawText ("Out", headerB.getX(), headerB.getY() + 50, 40, 18, juce::Justification::left);

        // Input routing  -  clickable panel showing current device name. If a
        // specific MIDI controller has been pinned to the track, append a
        // " | MIDI: <name>" tag so users see both routings at a glance.
        juce::String inputName = "Input L+R";
        if (selectedTrack != nullptr)
        {
            int devIdx = audioEngine.getTrackInputDeviceIdx (selectedTrack);
            auto names = audioEngine.getInputDeviceNames();
            if (devIdx >= 0 && devIdx < names.size()) inputName = names[devIdx];
            else if (!names.isEmpty())                 inputName = names[0];

            int midiIdx = audioEngine.getTrackMidiInputDeviceIdx (selectedTrack);
            if (midiIdx >= 0)
            {
                auto midis = audioEngine.getMidiInputDeviceNames();
                if (midiIdx < midis.size())
                    inputName += " | MIDI: " + midis[midiIdx];
            }
        }
        inputRoutingBounds = juce::Rectangle<int> (headerB.getRight() - 100, headerB.getY() + 28, 100, 20);
        Theme::drawRoundedPanel (g, inputRoutingBounds.toFloat(), Theme::surface);
        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (10.5f));
        g.drawText (inputName, inputRoutingBounds.reduced (4, 0), juce::Justification::centredRight);

        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (11.0f));
        g.drawText ("Main", headerB.getRight() - 100, headerB.getY() + 50, 100, 18, juce::Justification::right);
    }

    void drawFilterSlider (juce::Graphics& g, juce::Rectangle<int> r, float value, float min, float max)
    {
        g.setColour (juce::Colours::black.withAlpha (0.3f));
        g.fillRoundedRectangle (r.toFloat(), 2.0f);
        g.setColour (Theme::border);
        g.drawRoundedRectangle (r.toFloat(), 2.0f, 1.0f);
        
        // Logarithmic scale for frequency
        float norm = (std::log10 (value) - std::log10 (min)) / (std::log10 (max) - std::log10 (min));
        int fillW = (int) (norm * (float) r.getWidth());
        
        g.setColour (Theme::active.withAlpha (0.4f));
        g.fillRoundedRectangle (r.getX(), r.getY(), fillW, r.getHeight(), 2.0f);
        
        g.setColour (Theme::textMain);
        g.setFont (Theme::uiSize (10.0f));
        juce::String txt = (value >= 1000.0f) ? juce::String (value / 1000.0f, 1) + "k" : juce::String ((int) value);
        g.drawText (txt + " Hz", r.reduced (4, 0), juce::Justification::centredRight);
    }

    float getValueFromX (juce::Rectangle<int> r, int x, float min, float max, bool log)
    {
        float norm = juce::jlimit (0.0f, 1.0f, (float) (x - r.getX()) / (float) r.getWidth());
        if (log)
            return std::pow (10.0f, std::log10 (min) + norm * (std::log10 (max) - std::log10 (min)));
        return min + norm * (max - min);
    }

    void drawSectionHeader (juce::Graphics& g, juce::Rectangle<int> headerArea,
                            const juce::String& title, juce::Rectangle<int>& addBtnOut,
                            float alpha = 1.0f)
    {
        g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
        g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        g.drawText (title, headerArea.getX(), headerArea.getY(), headerArea.getWidth() - 20, 18, juce::Justification::left);

        addBtnOut = juce::Rectangle<int> (headerArea.getRight() - 18, headerArea.getY(), 16, 18);
        g.setColour (Theme::active.withMultipliedAlpha (0.18f * alpha));
        g.fillRoundedRectangle (addBtnOut.toFloat(), 3.0f);
        g.setColour (Theme::active.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (addBtnOut.toFloat(), 3.0f, 1.0f);
        g.setFont (Theme::uiSize (12.0f).withStyle (juce::Font::bold));
        g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
        g.drawText ("+", addBtnOut, juce::Justification::centred);
    }

    void drawInsertSection (juce::Graphics& g, juce::Rectangle<int> b,
                            const juce::Array<tracktion::Plugin*>& plugins)
    {
        drawSectionHeader (g, b.withHeight (18), "INSERTS", insertAddBtn);

        int y = b.getY() + 22;
        if (plugins.isEmpty())
        {
            g.setColour (Theme::textMuted);
            g.setFont (Theme::uiSize (10.5f));
            g.drawText (selectedTrack == nullptr ? "Select a track."
                                                 : "No plugins. Click + to add.",
                        b.getX(), y, b.getWidth(), 24, juce::Justification::centredLeft);
            return;
        }

        for (auto* plug : plugins)
        {
            juce::Rectangle<int> row ((int) b.getX(), y, b.getWidth(), 34);
            insertRowHits.add (paintInsertRow (g, row, *plug, audioEngine));
            y += 38;
        }

        if (insertDragState.dropPreviewY >= 0 && ! insertRowHits.isEmpty())
            paintInsertDropLine (g, insertDragState.dropPreviewY,
                                 insertRowHits.getFirst().row.getX(),
                                 insertRowHits.getFirst().row.getWidth());
    }

    void drawSendSection (juce::Graphics& g, juce::Rectangle<int> b,
                          const juce::Array<tracktion::AuxSendPlugin*>& sends,
                          float alpha = 1.0f)
    {
        juce::Rectangle<int> dummy;
        drawSectionHeader (g, b.withHeight (18), "SENDS", dummy, alpha);

        int y = b.getY() + 22;
        if (sends.isEmpty())
        {
            g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (10.5f));
            g.drawText ("No sends.",
                        b.getX(), y, b.getWidth(), 24, juce::Justification::centredLeft);
            return;
        }

        for (auto* s : sends)
        {
            juce::Rectangle<int> row ((int) b.getX(), y, b.getWidth(), 30);
            Theme::drawRoundedPanel (g, row.toFloat(), Theme::bgBase, alpha);
            g.setColour (Theme::active.withMultipliedAlpha (alpha));
            g.fillEllipse ((float) row.getX() + 8.0f, (float) y + 11.0f, 6.0f, 6.0f);
            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (11.0f));
            g.drawText (s->getBusName(), row.getX() + 20, y, row.getWidth() - 70, 30, juce::Justification::centredLeft);

            float gainDb = s->getGainDb();
            auto gainR = row.removeFromRight (60).reduced (0, 4);
            g.setColour (juce::Colours::black.withAlpha (0.3f));
            g.fillRoundedRectangle (gainR.toFloat(), 2.0f);
            g.setColour (Theme::border);
            g.drawRoundedRectangle (gainR.toFloat(), 2.0f, 1.0f);
            
            float norm = juce::jlimit (0.0f, 1.0f, (gainDb - AudioEngineManager::kMinVolumeDb) / AudioEngineManager::kFaderRangeDb);
            g.setColour (Theme::active.withAlpha (0.4f));
            g.fillRoundedRectangle (gainR.getX(), gainR.getY(), (int)(norm * gainR.getWidth()), gainR.getHeight(), 2.0f);

            g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
            g.setFont (Theme::uiSize (9.0f));
            g.drawText (juce::String::formatted ("%.1f", gainDb), gainR, juce::Justification::centred);

            sendRows.add (row);
            sendPlugins.add (s);
            sendLevelBounds.add (gainR);
            y += 36;
        }
    }
};
