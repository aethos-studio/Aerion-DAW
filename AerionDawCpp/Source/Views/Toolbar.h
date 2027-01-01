#pragma once

// Top toolbar.

#include "ViewShared.h"
#include "../Actions/ActionRegistry.h"
#include "../Workspace/Arrangement.h"
#include <deque>

//==============================================================================
// Top toolbar. Controls sit in groups by what they are for (tools, recording,
// grid, playback), each with its name under its icon; settings with more than
// two values are drop-downs that show the current one. Whatever is on is
// filled. The panel buttons are at the two ends.
class DAWToolbar : public juce::Component,
                   public juce::TooltipClient
{
public:
    juce::String getTooltip() override
    {
        switch (computeToolbarHoverZone (hoverPos))
        {
            case 1:  return inspectorVisible ? "Hide Inspector" : "Show Inspector";
            case 2:  return "Select tool: select, move and trim clips";
            case 3:  return "Split tool: click a clip to cut it there";
            case 4:  return "Comp tool: choose between overlapping takes";
            case 5:  return punchEnabled ? "Punch in/out (on)" : "Punch in/out (off)";
            case 6:  return pdcEnabled   ? "Plugin delay compensation (on)"
                                         : "Plugin delay compensation (off)";
            case 7:  return browserVisible ? "Hide Browser" : "Show Browser";
            case 8:  return metronomeEnabled ? "Metronome (on)" : "Metronome (off)";
            case 15: return "Metronome settings";
            case 17: return canUndo ? "Undo" + (undoName.isNotEmpty() ? " " + undoName : juce::String()) : juce::String ("Nothing to undo");
            case 18: return canRedo ? "Redo" + (redoName.isNotEmpty() ? " " + redoName : juce::String()) : juce::String ("Nothing to redo");
            case 19: return "Draw tool: drag on a MIDI track for a clip, or in an automation lane for a curve";
            case 20: return "Erase tool: click or drag over clips to delete them";
            case 21: return "Mute tool: click or drag over clips to mute them";
            case 22: return "Quantize: move the selected notes, or the notes of the selected MIDI clips, onto the step";
            case 23: return "The step Quantize uses: " + (quantizeInterval > 0.0 ? Aerion::Grid::nameOf (quantizeInterval)
                                                                                 : juce::String ("the grid"));
            case 24: return rippleEdit ? "Ripple edit (on): later clips on the track follow when you move, trim or delete one"
                                       : "Ripple edit (off)";
            case 25: return automationShown ? "Hide all automation lanes" : "Show all automation lanes";
            case 26: return "Zoom to the whole project";
            case 27: return "Zoom to the loop range";
            case 9:  return countInBars > 0
                         ? juce::String::formatted ("Count-in: %d bar%s", countInBars, countInBars == 1 ? "" : "s")
                         : juce::String ("Count-in: off");
            case 10: return snapEnabled ? "Snap to grid (on)" : "Snap to grid (off)";
            case 16: return snapAdaptive ? "Grid: adaptive, now " + getSnapIntervalText (snapInterval) + " in the Timeline"
                                         : juce::String ("Grid: the step clips and notes snap to");
            case 11: return autoCrossfadeEnabled ? "Auto-crossfade (on)" : "Auto-crossfade (off)";
            case 12: return followPlayback ? "Follow playback (on): the view keeps the playhead in sight"
                                           : "Follow playback (off)";
            case 13: return updateNoticeTooltip;
            case 14: return hintTooltip;
            default: break;
        }
        if (auto* extra = extraAt (hoverPos)) return extra->tooltip;
        return {};
    }

    static constexpr int kHeight = 42;

    /** What buttons other than Aerion's own do. */
    const Aerion::ActionRegistry* actions = nullptr;
    std::function<void()> onCustomise, onArrangementChanged;

    /** Repaints if an action shown as a button was switched on or off elsewhere. */
    void refreshExtras()
    {
        juce::int64 now = 0;
        if (actions != nullptr)
            for (auto& e : extras) now = now * 4 + (actions->isEnabled (e.id) ? 1 : 0) + (actions->isTicked (e.id) ? 2 : 0);
        if (std::exchange (extrasState, now) != now) repaint();
    }

    std::function<void()> onToggleSnap;
    std::function<void()> onStopMidiLearn;
    std::function<void(double)> onSnapIntervalChanged;
    std::function<void()> onToggleInspector;
    std::function<void()> onToggleBrowser;
    std::function<void(EditTool)> onToolChanged;
    std::function<void()> onToggleMetronome;
    std::function<void()> onShowMetronomeSettings;
    std::function<void(bool)> onPunchChanged;
    std::function<void(bool)> onPdcChanged;
    std::function<void(int)>  onCountInChanged;
    std::function<void()> onToggleAutoCrossfade;
    std::function<void()> onToggleFollowPlayback;
    std::function<void()> onUpdateNoticeClicked;
    std::function<void()> onUndo, onRedo, onQuantize, onToggleRipple, onToggleAutomation, onZoomToProject, onZoomToLoop;
    std::function<void()> onAdaptiveGridChosen;
    std::function<void(double)> onQuantizeIntervalChanged;   // 0: the grid
    std::function<void (const juce::Identifier&, int)> onQuantizeSettingChanged;   // strength, swing, humanizeAmount
    std::function<void()> onHumanize;

    /** What Undo and Redo would do now; repaints only on a change. */
    void setUndoState (bool undo, bool redo, const juce::String& undoText, const juce::String& redoText)
    {
        if (undo == canUndo && redo == canRedo && undoText == undoName && redoText == redoName)
            return;
        canUndo = undo;       canRedo = redo;
        undoName = undoText;  redoName = redoText;
        repaint();
    }

    void setAutomationShown (bool shown)
    {
        if (std::exchange (automationShown, shown) != shown)
            repaint();
    }

    void setRippleEdit (bool on)
    {
        if (std::exchange (rippleEdit, on) != on)
            repaint();
    }

    /** The update notice ("UPDATE READY", "UPDATED TO 0.5.5"); empty hides it. */
    void setUpdateNotice (const juce::String& text, const juce::String& tooltip)
    {
        updateNotice = text;
        updateNoticeTooltip = tooltip;
        resized();
        repaint();
    }

    juce::String getUpdateNotice() const   { return updateNotice; }

    /** A short suggestion that does not block, e.g. "LOOP 96 BPM: FOLLOW TEMPO".
        Clicking it runs `onClick` and hides it; empty text hides it. */
    void setHint (const juce::String& text, const juce::String& tooltip, std::function<void()> onClick)
    {
        hint = text;
        hintTooltip = tooltip;
        onHintClicked = std::move (onClick);
        resized();
        repaint();
    }

    juce::String getHint() const   { return hint; }
    juce::Rectangle<int> getUpdateNoticeBounds() const   { return updatePill; }

    bool followPlayback = false;
    bool snapEnabled = true;
    double snapInterval = 1.0;
    bool   snapAdaptive = false;
    double quantizeInterval = 0.0;   // 0: the grid
    int quantizeStrength = 100, quantizeSwing = 50, humanizeAmount = 1;
    bool   rippleEdit = false, automationShown = false;
    bool   canUndo = false, canRedo = false;
    juce::String undoName, redoName;
    bool inspectorVisible = true;
    bool browserVisible = true;
    bool metronomeEnabled = false;
    bool punchEnabled  = false;
    bool pdcEnabled    = true;
    bool midiLearnOn   = false;   // shows the LEARN pill; clicking it stops learn
    int  countInBars   = 0;
    EditTool activeTool = EditTool::select;
    bool autoCrossfadeEnabled = true;

    DAWToolbar()
    {
        auto load = &Icons::load;
        iconInspector = load (BinaryData::aerion_inspector_svg, BinaryData::aerion_inspector_svgSize);
        iconSelect    = load (BinaryData::aerion_select_svg,    BinaryData::aerion_select_svgSize);
        iconCut       = load (BinaryData::aerion_cut_svg,       BinaryData::aerion_cut_svgSize);
        iconComp      = load (BinaryData::aerion_comp_svg,      BinaryData::aerion_comp_svgSize);
        iconPunch     = load (BinaryData::aerion_punch_svg,     BinaryData::aerion_punch_svgSize);
        iconPdc       = load (BinaryData::aerion_pdc_svg,       BinaryData::aerion_pdc_svgSize);
        iconMagnet    = load (BinaryData::aerion_magnet_svg,    BinaryData::aerion_magnet_svgSize);
        iconMetronome = load (BinaryData::aerion_metronome_svg, BinaryData::aerion_metronome_svgSize);
        iconCountIn   = load (BinaryData::aerion_countin_svg,   BinaryData::aerion_countin_svgSize);
        iconBrowser   = load (BinaryData::aerion_browser_svg,   BinaryData::aerion_browser_svgSize);
        iconXfade     = load (BinaryData::aerion_xfade_svg,     BinaryData::aerion_xfade_svgSize);
        iconFollow    = load (BinaryData::aerion_follow_svg,    BinaryData::aerion_follow_svgSize);
        iconUndo       = load (BinaryData::aerion_undo_svg,      BinaryData::aerion_undo_svgSize);
        iconRedo       = load (BinaryData::aerion_redo_svg,      BinaryData::aerion_redo_svgSize);
        iconDraw       = load (BinaryData::aerion_draw_svg,      BinaryData::aerion_draw_svgSize);
        iconErase      = load (BinaryData::aerion_erase_svg,     BinaryData::aerion_erase_svgSize);
        iconMute       = load (BinaryData::aerion_mute_tool_svg, BinaryData::aerion_mute_tool_svgSize);
        iconQuantize   = load (BinaryData::aerion_quantize_svg,  BinaryData::aerion_quantize_svgSize);
        iconRipple     = load (BinaryData::aerion_ripple_svg,    BinaryData::aerion_ripple_svgSize);
        iconAutomation = load (BinaryData::aerion_auto_svg,      BinaryData::aerion_auto_svgSize);
        iconZoomSong   = load (BinaryData::aerion_zoom_song_svg, BinaryData::aerion_zoom_song_svgSize);
        iconZoomLoop   = load (BinaryData::aerion_zoom_loop_svg, BinaryData::aerion_zoom_loop_svgSize);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);

        setTitle ("Toolbar");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        // Like the Inspector: a click takes focus here. Otherwise JUCE hands it to
        // the first focusable child, the Inspector button, and Space pressed that
        // instead of starting playback.
        setWantsKeyboardFocus (true);
    }

    void resized() override
    {
        const int W = getWidth();
        groups.clearQuick();

        // Three sections: the Inspector and undo on the left, tools and what you
        // set while working in the centre of the window, the rest on the right.
        // In each, groups of square icon buttons at an even pitch, with the
        // drop-down lists beside the buttons they belong to.
        // Which buttons, and in which order, is up to the user (Workspace/Arrangement.h).
        struct Item { juce::Rectangle<int>* bounds; int listWidth = 0; int width = 0; };   // both 0: an icon
        struct Group { std::vector<Item> items; int hideOrder = 0; };                      // 1 goes first; 0 never
        using Section = std::vector<Group>;
        Section sections[3];
        {
            extras.clear();
            int part = 0;
            bool fresh = true, atSide = false;
            for (auto& b : ownButtons()) *b.bounds = {};
            for (auto& id : Aerion::Arrangement::get (Aerion::Arrangement::Place::toolbar))
            {
                if (id == "|") { part = juce::jmin (part + 1, 2); fresh = true; continue; }
                if (id == "-") { fresh = true; continue; }
                if (std::exchange (fresh, false)) { sections[part].push_back ({}); atSide = false; }
                auto& group = sections[part].back();
                atSide = atSide || id == "view.inspector" || id == "view.browser";
                if (atSide) group.hideOrder = -1;   // never
                bool own = false;
                for (auto& b : ownButtons())
                    if (id == b.id) { group.items.push_back ({ b.bounds, b.listWidth }); own = true; break; }
                if (! own)
                {
                    auto* item = Aerion::Arrangement::findItem (Aerion::Arrangement::Place::toolbar, id);
                    const auto name = item != nullptr ? item->name : id;
                    extras.push_back ({ id, Aerion::Arrangement::shortName (name), name, {} });
                    group.items.push_back ({ &extras.back().bounds, 0,
                                             juce::jmax (kButton, juce::roundToInt (juce::TextLayout::getStringWidth (extraFont(), extras.back().label)) + 14) });
                }
            }
        }
        const Section &left = sections[0], &centre = sections[1], &right = sections[2];

        // In a narrow window whole groups go, those in the right-hand part first.
        int numHideable = 0;
        for (auto* section : { &sections[2], &sections[0] })
            for (auto& group : *section)
                group.hideOrder = group.hideOrder < 0 ? 0 : ++numHideable;
        for (int i = (int) sections[1].size(); --i >= 1;)
            sections[1][(size_t) i].hideOrder = ++numHideable;
        if (! sections[1].empty()) sections[1].front().hideOrder = 0;

        // Narrow windows close everything up in steps, then drop the groups
        // that are also in the menus.
        struct Metrics { int button, buttonGap, groupGap, edge; float lists; int hidden; };
        std::vector<Metrics> sizes { { 28, 3, 14, 12, 1.0f, 0 }, { 26, 2, 9, 8, 0.92f, 0 }, { 24, 1, 5, 5, 0.84f, 0 } };
        for (int i = 1; i <= numHideable; ++i) sizes.push_back ({ 24, 1, 5, 5, 0.84f, i });
        Metrics m = sizes[0];
        auto isHidden   = [&] (const Group& group) { return group.hideOrder > 0 && group.hideOrder <= m.hidden; };
        auto itemWidth  = [&] (const Item& item) { return item.width > 0 ? item.width : item.listWidth > 0 ? juce::roundToInt ((float) item.listWidth * m.lists) : m.button; };
        auto groupWidth = [&] (const Group& group)
        {
            int w = 2 * kWellPad - m.buttonGap;
            for (auto& item : group.items)
                w += itemWidth (item) + m.buttonGap;
            return w;
        };
        auto sectionWidth = [&] (const Section& section)
        {
            int w = -m.groupGap;
            for (auto& group : section)
                if (! isHidden (group))
                    w += groupWidth (group) + m.groupGap;
            return w;
        };
        auto place = [&] (const Section& section, int x)
        {
            for (auto& group : section)
            {
                if (isHidden (group))
                {
                    for (auto& item : group.items)
                        *item.bounds = {};
                    continue;
                }
                groups.add ({ x, kWellY, groupWidth (group), kWellH });
                int bx = x + kWellPad;
                for (auto& item : group.items)
                {
                    *item.bounds = { bx, kWellY + kWellPad, itemWidth (item), kButton };
                    bx += itemWidth (item) + m.buttonGap;
                }
                x += groupWidth (group) + m.groupGap;
            }
        };

        // Room for the notices between the centre and the right-hand section.
        auto pillWidth = [] (const juce::String& text)
        {
            return text.isEmpty() ? 0 : juce::roundToInt (juce::TextLayout::getStringWidth (noticeFont(), text)) + 24;
        };
        const int notices = (midiLearnOn ? 64 : 0) + (updateNotice.isEmpty() ? 0 : pillWidth (updateNotice) + 8)
                              + (hint.isEmpty() ? 0 : pillWidth (hint) + 8);
        const int noticeSpace = juce::jmin (notices, 260);
        for (auto& size : sizes)
        {
            m = size;
            if (2 * m.edge + sectionWidth (left) + sectionWidth (centre) + sectionWidth (right) + 2 * m.groupGap + noticeSpace <= W)
                break;
        }

        // Centred in the window, giving way to the sides and to the notices.
        const int leftEnd    = m.edge + sectionWidth (left);
        const int centreW    = sectionWidth (centre);
        const int rightStart = juce::jmax (leftEnd + centreW + 2 * m.groupGap, W - m.edge - sectionWidth (right));
        const int lowest     = leftEnd + m.groupGap;
        const int highest    = rightStart - m.groupGap - centreW;
        const int centreX    = juce::jlimit (lowest, highest,
                                             juce::jmin ((W - centreW) / 2, highest - (notices > 0 ? notices + 8 : 0)));
        place (left, m.edge);
        place (centre, centreX);
        place (right, rightStart);
        const int noticeGap = juce::jmin (kGroupGap, m.groupGap);

        // The corner of the metronome button opens its settings.
        clickMenuBtn = clickBtn.isEmpty() ? juce::Rectangle<int>() : clickBtn.withTrimmedLeft (clickBtn.getWidth() - 12).withTrimmedTop (kButton - 12);
        // Notices go between the centre and the right-hand section.
        const int noticeLeft = centreX + centreW + noticeGap;
        learnPill = { noticeLeft, (kHeight - 20) / 2, 56, 20 };

        // The update notice sits left of the right-hand section, sized to its
        // text, and only where it clears the centre buttons.
        updatePill = {};
        if (updateNotice.isNotEmpty())
        {
            const int pillW = juce::roundToInt (juce::TextLayout::getStringWidth (noticeFont(), updateNotice)) + 24;
            const juce::Rectangle<int> pill { rightStart - noticeGap - pillW, (kHeight - 22) / 2, pillW, 22 };
            const int hintW = hint.isEmpty() ? 0 : pillWidth (hint) + 8;   // a running job's Cancel goes first
            if (pill.getX() - hintW > (midiLearnOn ? learnPill.getRight() : learnPill.getX()) - 2)
                updatePill = pill;
        }

        // A hint sits left of the update notice (or of the right-hand section).
        hintPill = {};
        if (hint.isNotEmpty())
        {
            const int right = updatePill.isEmpty() ? rightStart - noticeGap : updatePill.getX() - 8;
            const int pillW = juce::roundToInt (juce::TextLayout::getStringWidth (noticeFont(), hint)) + 24;
            const juce::Rectangle<int> pill { right - pillW, (kHeight - 22) / 2, pillW, 22 };
            if (pill.getX() > (midiLearnOn ? learnPill.getRight() : learnPill.getX()) - 2)
                hintPill = pill;
        }

        auto toggle = [this] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r,
                              std::function<bool()> isOn)
        {
            Accessibility::Control c;
            c.id = id;
            c.title = title;
            c.role = Accessibility::Role::toggle;
            c.bounds = r;
            c.isOn = std::move (isOn);
            c.press = [this, centre = r.getCentre()] { Accessibility::clickAt (*this, centre); };
            return c;
        };

        // A drop-down says its setting's current value in its name.
        auto dropDown = [this] (const juce::String& id, const juce::String& title, juce::Rectangle<int> r)
        {
            Accessibility::Control c;
            c.id = id;
            c.title = title;
            c.role = Accessibility::Role::button;
            c.bounds = r;
            c.press = [this, centre = r.getCentre()] { Accessibility::clickAt (*this, centre); };
            return c;
        };

        std::vector<Accessibility::Control> controls {
                        toggle ("inspector", "Inspector",                   inspectorBtn, [this] { return inspectorVisible; }),
                        dropDown ("undo",    "Undo", undoBtn),
                        dropDown ("redo",    "Redo", redoBtn),
                        toggle ("select",    "Select tool",                 selectBounds, [this] { return activeTool == EditTool::select; }),
                        toggle ("razor",     "Razor tool",                  razorBounds,  [this] { return activeTool == EditTool::razor; }),
                        toggle ("comp",      "Comp tool",                   compBounds,   [this] { return activeTool == EditTool::comp; }),
                        toggle ("draw",      "Draw tool",                   drawBtn,      [this] { return activeTool == EditTool::draw; }),
                        toggle ("erase",     "Erase tool",                  eraseBtn,     [this] { return activeTool == EditTool::erase; }),
                        toggle ("muteTool",  "Mute tool",                   muteBtn,      [this] { return activeTool == EditTool::mute; }),
                        dropDown ("quantizeStep", "Quantize step", quantizeListBtn),
                        dropDown ("quantize", "Quantize", quantizeBtn),
                        dropDown ("grid",    "Grid", gridBtn),
                        toggle ("snap",      "Snap to grid",                snapBounds,   [this] { return snapEnabled; }),
                        toggle ("follow",    "Follow playback",             followBtn,    [this] { return followPlayback; }),
                        toggle ("xfade",     "Auto-crossfade",              xfadeBounds,  [this] { return autoCrossfadeEnabled; }),
                        toggle ("ripple",    "Ripple edit",                 rippleBtn,     [this] { return rippleEdit; }),
                        toggle ("automation", "Show all automation",        automationBtn, [this] { return automationShown; }),
                        toggle ("punch",     "Punch in and out",            punchBtn,     [this] { return punchEnabled; }),
                        toggle ("metronome", "Metronome",                   clickBtn,     [this] { return metronomeEnabled; }),
                        dropDown ("metronomeSettings", "Metronome settings", clickMenuBtn),
                        dropDown ("countin", "Count-in", countInBtn) };

        if (! updatePill.isEmpty())
        {
            Accessibility::Control c;
            c.id = "update";
            c.title = updateNoticeTooltip.isNotEmpty() ? updateNoticeTooltip : updateNotice;
            c.role = Accessibility::Role::button;
            c.bounds = updatePill;
            c.press = [this] { if (onUpdateNoticeClicked) onUpdateNoticeClicked(); };
            controls.push_back (c);
        }

        if (! hintPill.isEmpty())
        {
            Accessibility::Control c;
            c.id = "hint";
            c.title = hintTooltip.isNotEmpty() ? hintTooltip : hint;
            c.role = Accessibility::Role::button;
            c.bounds = hintPill;
            c.press = [this] { clickHint(); };
            controls.push_back (c);
        }

        controls.push_back (dropDown ("zoomProject", "Zoom to project", zoomSongBtn));
        controls.push_back (dropDown ("zoomLoop", "Zoom to loop range", zoomLoopBtn));
        controls.push_back (toggle ("pdc",       "Plugin delay compensation",   pdcBtn,       [this] { return pdcEnabled; }));
        controls.push_back (toggle ("browser", "Browser", browserBtn, [this] { return browserVisible; }));

        for (auto& e : extras)
        {
            auto c = actions != nullptr && actions->canBeTicked (e.id)
                         ? toggle (e.id, e.tooltip, e.bounds, [this, id = e.id] { return actions->isTicked (id); })
                         : dropDown (e.id, e.tooltip, e.bounds);
            controls.push_back (c);
        }

        // Groups a narrow window leaves out, and buttons the user took away.
        std::erase_if (controls, [] (auto& control) { return control.bounds.isEmpty(); });
        proxies.sync (controls);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        proxies.paintFocusRing (g);
    }

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (Theme::surface);   // flat and lighter than the groups, so each stands apart
        g.setColour (Theme::border.withAlpha (0.6f));
        g.fillRect (0, getHeight() - 1, getWidth(), 1);

        for (auto& well : groups)
        {
            g.setColour (Theme::bgPanel);
            g.fillRoundedRectangle (well.toFloat(), 6.0f);
            g.setColour (Theme::textMuted.withAlpha (0.28f));
            g.drawRoundedRectangle (well.toFloat().reduced (0.5f), 6.0f, 1.0f);
        }

        drawButton (g, undoBtn, iconUndo.get(), false, Theme::active, canUndo);
        drawButton (g, redoBtn, iconRedo.get(), false, Theme::active, canRedo);

        drawButton (g, selectBounds, iconSelect.get(), activeTool == EditTool::select);
        drawButton (g, razorBounds,  iconCut.get(),    activeTool == EditTool::razor);
        drawButton (g, compBounds,   iconComp.get(),   activeTool == EditTool::comp);

        drawButton (g, drawBtn,      iconDraw.get(),   activeTool == EditTool::draw);
        drawButton (g, eraseBtn,     iconErase.get(),  activeTool == EditTool::erase);
        drawButton (g, muteBtn,      iconMute.get(),   activeTool == EditTool::mute);

        drawDropDown (g, quantizeListBtn, "Quantize", quantizeInterval > 0.0 ? Aerion::Grid::nameOf (quantizeInterval) : "Grid", true);
        drawButton (g, quantizeBtn, iconQuantize.get(), false);
        drawDropDown (g, gridBtn, "Grid", snapAdaptive ? juce::String ("Adaptive") : getSnapIntervalText (snapInterval), snapEnabled);
        drawButton (g, snapBounds, iconMagnet.get(), snapEnabled);

        drawButton (g, followBtn,   iconFollow.get(), followPlayback);
        drawButton (g, xfadeBounds, iconXfade.get(),  autoCrossfadeEnabled);
        drawButton (g, rippleBtn,     iconRipple.get(),     rippleEdit, Theme::trackPalette[9].colour);
        drawButton (g, automationBtn, iconAutomation.get(), automationShown);

        drawButton (g, punchBtn, iconPunch.get(),     punchEnabled, Theme::recordRed);
        drawButton (g, clickBtn, iconMetronome.get(), metronomeEnabled);
        drawMenuCorner (g);
        drawDropDown (g, countInBtn, "Count-in", countInText (countInBars), countInBars > 0);

        drawButton (g, zoomSongBtn, iconZoomSong.get(), false);
        drawButton (g, zoomLoopBtn, iconZoomLoop.get(), false);
        drawButton (g, pdcBtn, iconPdc.get(), pdcEnabled);

        for (auto& e : extras) drawExtra (g, e);

        drawButton (g, inspectorBtn, iconInspector.get(), inspectorVisible);
        drawButton (g, browserBtn,   iconBrowser.get(),   browserVisible);

        // MIDI learn waiting for a controller.
        if (midiLearnOn)
        {
            auto pill = learnPill.toFloat();
            g.setColour (Theme::accent.withAlpha (0.25f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
            g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
            g.drawText ("LEARN", learnPill, juce::Justification::centred, false);
        }

        // An update is ready, or Aerion was just updated.
        if (! updatePill.isEmpty())
        {
            auto pill = updatePill.toFloat();
            const bool hov = updatePill.contains (hoverPos);
            g.setColour (Theme::accent.withAlpha (hov ? 0.4f : 0.25f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (Theme::accent);
            g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
            g.setFont (noticeFont());
            g.drawText (updateNotice, updatePill, juce::Justification::centred, false);
        }

        // A suggestion, e.g. to match an imported loop to the project tempo.
        if (! hintPill.isEmpty())
        {
            auto pill = hintPill.toFloat();
            const bool hov = hintPill.contains (hoverPos);
            g.setColour (Theme::active.withAlpha (hov ? 0.4f : 0.22f));
            g.fillRoundedRectangle (pill, pill.getHeight() * 0.5f);
            g.setColour (Theme::active);
            g.drawRoundedRectangle (pill.reduced (0.5f), pill.getHeight() * 0.5f, 1.0f);
            g.setColour (Theme::textMain);
            g.setFont (noticeFont());
            g.drawText (hint, hintPill, juce::Justification::centred, false);
        }

    }

    static juce::String countInText (int bars)
    {
        return bars <= 0 ? "Off" : bars == 1 ? "1 bar" : juce::String (bars) + " bars";
    }

    static juce::String getSnapIntervalText (double interval)
    {
        return Aerion::Grid::nameOf (interval);
    }

    void mouseMove (const juce::MouseEvent& e) override
    {
        hoverPos = e.getPosition();
        const int z = computeToolbarHoverZone (hoverPos);
        if (z != hoverZoneId) { hoverZoneId = z; repaint(); }
    }

    void mouseExit (const juce::MouseEvent& e) override
    {
        juce::ignoreUnused (e);
        hoverPos = { -1, -1 };
        if (hoverZoneId != -1) { hoverZoneId = -1; repaint(); }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (midiLearnOn && learnPill.contains (e.getPosition()))
        {
            if (onStopMidiLearn) onStopMidiLearn();
            return;
        }

        if (updatePill.contains (e.getPosition()))
        {
            if (onUpdateNoticeClicked) onUpdateNoticeClicked();
            return;
        }

        if (hintPill.contains (e.getPosition()))
        {
            clickHint();
            return;
        }

        // The metronome and the grid have menus of their own.
        if (e.mods.isPopupMenu() && ! clickBtn.contains (e.getPosition()) && ! snapBounds.contains (e.getPosition()))
        {
            showArrangeMenu (e.getPosition());
            return;
        }

        if (auto* extra = extraAt (e.getPosition()))
        {
            if (actions != nullptr) actions->perform (juce::String (extra->id));   // may rebuild the buttons
            refreshExtras();
            return;
        }

        const std::pair<const juce::Rectangle<int>&, const std::function<void()>&> actions[] = {
            { undoBtn, onUndo }, { redoBtn, onRedo }, { quantizeBtn, onQuantize }, { rippleBtn, onToggleRipple },
            { automationBtn, onToggleAutomation }, { zoomSongBtn, onZoomToProject }, { zoomLoopBtn, onZoomToLoop } };
        for (auto& [bounds, action] : actions)
            if (bounds.contains (e.getPosition()))
            {
                if (action) action();
                return;
            }

        const std::pair<const juce::Rectangle<int>&, EditTool> newTools[] = {
            { drawBtn, EditTool::draw }, { eraseBtn, EditTool::erase }, { muteBtn, EditTool::mute } };
        for (auto& [bounds, tool] : newTools)
            if (bounds.contains (e.getPosition()))
            {
                activeTool = tool;
                repaint();
                if (onToolChanged) onToolChanged (activeTool);
                return;
            }

        if (quantizeListBtn.contains (e.getPosition()))
        {
            showQuantizeMenu();
            return;
        }

        if (followBtn.contains (e.getPosition()))
        {
            followPlayback = ! followPlayback;
            repaint();
            if (onToggleFollowPlayback) onToggleFollowPlayback();
            return;
        }

        if (xfadeBounds.contains (e.getPosition()))
        {
            autoCrossfadeEnabled = ! autoCrossfadeEnabled;
            repaint();
            if (onToggleAutoCrossfade) onToggleAutoCrossfade();
            return;
        }

        if (inspectorBtn.contains (e.getPosition())) {
            inspectorVisible = !inspectorVisible;
            repaint();
            if (onToggleInspector) onToggleInspector();
            return;
        }
        if (browserBtn.contains (e.getPosition())) {
            browserVisible = !browserVisible;
            repaint();
            if (onToggleBrowser) onToggleBrowser();
            return;
        }
        if (selectBounds.contains (e.getPosition())) {
            activeTool = EditTool::select;
            repaint();
            if (onToolChanged) onToolChanged (activeTool);
            return;
        }
        if (razorBounds.contains (e.getPosition())) {
            activeTool = EditTool::razor;
            repaint();
            if (onToolChanged) onToolChanged (activeTool);
            return;
        }
        if (compBounds.contains (e.getPosition())) {
            activeTool = EditTool::comp;
            repaint();
            if (onToolChanged) onToolChanged (activeTool);
            return;
        }
        if (clickMenuBtn.contains (e.getPosition()))
        {
            if (onShowMetronomeSettings) onShowMetronomeSettings();
            return;
        }
        if (clickBtn.contains (e.getPosition())) {
            if (e.mods.isRightButtonDown())
            {
                if (onShowMetronomeSettings) onShowMetronomeSettings();
            }
            else
            {
                metronomeEnabled = !metronomeEnabled;
                repaint();
                if (onToggleMetronome) onToggleMetronome();
            }
            return;
        }
        if (punchBtn.contains (e.getPosition())) {
            punchEnabled = !punchEnabled;
            repaint();
            if (onPunchChanged) onPunchChanged (punchEnabled);
            return;
        }
        if (pdcBtn.contains (e.getPosition())) {
            pdcEnabled = !pdcEnabled;
            repaint();
            if (onPdcChanged) onPdcChanged (pdcEnabled);
            return;
        }
        if (countInBtn.contains (e.getPosition()))
        {
            juce::PopupMenu m;
            for (int bars = 0; bars <= 2; ++bars)
                m.addItem (1 + bars, countInText (bars), true, countInBars == bars);
            m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (countInBtn)),
                [safe = juce::Component::SafePointer<DAWToolbar> (this)] (int result)
                {
                    if (result == 0 || safe == nullptr) return;
                    safe->countInBars = result - 1;
                    safe->repaint();
                    if (safe->onCountInChanged) safe->onCountInChanged (safe->countInBars);
                });
            return;
        }
        if (gridBtn.contains (e.getPosition()) || (snapBounds.contains (e.getPosition()) && e.mods.isPopupMenu()))
        {
            showGridMenu();
            return;
        }
        if (snapBounds.contains (e.getPosition()))
        {
            snapEnabled = ! snapEnabled;
            repaint();
            if (onToggleSnap) onToggleSnap();
        }
    }

    void showGridMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Adaptive (follows the zoom)", true, snapAdaptive);
        m.addSeparator();
        Aerion::Grid::addTo (m, 10, snapAdaptive ? -1.0 : snapInterval);

        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (gridBtn)),
            [safe = juce::Component::SafePointer<DAWToolbar> (this)] (int result)
            {
                if (result == 0 || safe == nullptr) return;
                if (result == 1)
                {
                    if (safe->onAdaptiveGridChosen) safe->onAdaptiveGridChosen();
                }
                else if (const double step = Aerion::Grid::stepForId (result, 10); step > 0.0)
                {
                    safe->snapInterval = step;
                    if (safe->onSnapIntervalChanged) safe->onSnapIntervalChanged (step);
                }
                safe->repaint();
            });
    }

    void showQuantizeMenu()
    {
        juce::PopupMenu m;
        m.addItem (1, "Same as the Grid", true, quantizeInterval <= 0.0);
        m.addSeparator();
        Aerion::Grid::addTo (m, 10, quantizeInterval, false);

        namespace Grid = Aerion::Grid;
        juce::PopupMenu strength, swing, amount;
        for (int i = 0; i < (int) std::size (Grid::strengths); ++i)
            strength.addItem (40 + i, juce::String (Grid::strengths[i]) + " %", true, Grid::strengths[i] == quantizeStrength);
        for (int i = 0; i < (int) std::size (Grid::swings); ++i)
            swing.addItem (50 + i, Grid::swings[i] == 50 ? juce::String ("Off") : juce::String (Grid::swings[i]) + " %" + (Grid::swings[i] == 67 ? " (Triplets)" : ""),
                           true, Grid::swings[i] == quantizeSwing);
        for (int i = 0; i < (int) std::size (Grid::looseness); ++i)
            amount.addItem (60 + i, Grid::looseness[i].name, true, i == humanizeAmount);
        m.addSectionHeader ("Feel");
        m.addSubMenu ("Strength: " + juce::String (quantizeStrength) + " %", strength);
        m.addSubMenu ("Swing: " + (quantizeSwing > 50 ? juce::String (quantizeSwing) + " %" : juce::String ("Off")), swing);
        m.addSeparator();
        m.addItem (70, "Humanize Notes");
        m.addSubMenu ("Humanize Amount", amount);

        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (quantizeListBtn)),
            [safe = juce::Component::SafePointer<DAWToolbar> (this)] (int result)
            {
                if (result == 0 || safe == nullptr) return;
                if (result == 70)
                {
                    if (safe->onHumanize) safe->onHumanize();
                    return;
                }
                if (result >= 40)
                {
                    const auto& id  = result < 50 ? IDs::quantizeStrength : result < 60 ? IDs::quantizeSwing : IDs::humanizeAmount;
                    const int value = result < 50 ? Aerion::Grid::strengths[result - 40] : result < 60 ? Aerion::Grid::swings[result - 50] : result - 60;
                    if (safe->onQuantizeSettingChanged) safe->onQuantizeSettingChanged (id, value);
                    return;
                }
                safe->quantizeInterval = Aerion::Grid::stepForId (result, 10);
                if (safe->onQuantizeIntervalChanged) safe->onQuantizeIntervalChanged (safe->quantizeInterval);
                safe->repaint();
            });
    }

    juce::Rectangle<int> getClickBtnBounds() const { return clickBtn; }

private:
    /** Any action without a picture of its own: its name on a button. */
    struct Extra { juce::String id, label, tooltip; juce::Rectangle<int> bounds; };
    std::deque<Extra> extras;
    juce::int64 extrasState = 0;
    static juce::Font extraFont()   { return Theme::uiSize (10.0f); }

    const Extra* extraAt (juce::Point<int> p) const
    {
        for (auto& e : extras) if (e.bounds.contains (p)) return &e;
        return nullptr;
    }

    void drawExtra (juce::Graphics& g, const Extra& e) const
    {
        if (e.bounds.isEmpty()) return;
        const bool on = actions != nullptr && actions->isTicked (e.id), enabled = actions == nullptr || actions->isEnabled (e.id);
        const bool over = enabled && e.bounds.contains (hoverPos);
        drawBackdrop (g, e.bounds.toFloat(), on, over, Theme::active);
        g.setColour (on ? juce::Colours::white : Theme::textMain.withAlpha (! enabled ? 0.35f : over ? 1.0f : 0.85f));
        g.setFont (extraFont());
        g.drawText (e.label, e.bounds, juce::Justification::centred, false);
    }

    struct Own { const char* id; juce::Rectangle<int>* bounds; int listWidth; };
    std::array<Own, 25> ownButtons()
    {
        return { { { "view.inspector", &inspectorBtn, 0 }, { "edit.undo", &undoBtn, 0 }, { "edit.redo", &redoBtn, 0 },
                   { "tool.select", &selectBounds, 0 }, { "tool.razor", &razorBounds, 0 }, { "tool.comp", &compBounds, 0 },
                   { "tool.draw", &drawBtn, 0 }, { "tool.erase", &eraseBtn, 0 }, { "tool.mute", &muteBtn, 0 },
                   { "quantizeStep", &quantizeListBtn, 76 }, { "clip.quantize", &quantizeBtn, 0 }, { "grid", &gridBtn, 78 },
                   { "edit.snap", &snapBounds, 0 }, { "transport.follow", &followBtn, 0 }, { "audio.autoCrossfade", &xfadeBounds, 0 },
                   { "edit.ripple", &rippleBtn, 0 }, { "view.automation", &automationBtn, 0 }, { "transport.punch", &punchBtn, 0 },
                   { "transport.metronome", &clickBtn, 0 }, { "countIn", &countInBtn, 74 }, { "view.fitProject", &zoomSongBtn, 0 },
                   { "view.zoomToLoop", &zoomLoopBtn, 0 }, { "audio.delayCompensation", &pdcBtn, 0 }, { "view.browser", &browserBtn, 0 },
                   { "", &clickMenuBtn, 0 } } };
    }

    juce::String idAt (juce::Point<int> p)
    {
        if (auto* e = extraAt (p)) return e->id;
        for (auto& b : ownButtons()) if (b.bounds->contains (p) && juce::String (b.id).isNotEmpty()) return b.id;
        return {};
    }

    void showArrangeMenu (juce::Point<int> p)
    {
        using namespace Aerion::Arrangement;
        juce::PopupMenu m;
        if (const auto id = idAt (p); id.isNotEmpty())
            m.addItem ("Remove " + findItem (Place::toolbar, id)->name, [safe = juce::Component::SafePointer<DAWToolbar> (this), id]
            {
                if (safe == nullptr) return;
                auto tokens = get (Place::toolbar);
                tokens.removeString (id);
                set (Place::toolbar, tokens.joinIntoString (" "));
                if (safe->onArrangementChanged) safe->onArrangementChanged();
            });
        m.addItem ("Customise Toolbar...", [safe = juce::Component::SafePointer<DAWToolbar> (this)]
        {
            if (safe != nullptr && safe->onCustomise) safe->onCustomise();
        });
        m.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
    }

    // Icon drawables
    std::unique_ptr<juce::Drawable> iconInspector, iconSelect, iconCut, iconComp;
    std::unique_ptr<juce::Drawable> iconPunch, iconPdc;
    std::unique_ptr<juce::Drawable> iconUndo, iconRedo, iconDraw, iconErase, iconMute, iconQuantize;
    std::unique_ptr<juce::Drawable> iconRipple, iconAutomation, iconZoomSong, iconZoomLoop;
    std::unique_ptr<juce::Drawable> iconMagnet, iconMetronome, iconCountIn, iconBrowser, iconXfade, iconFollow;

    // Hit-test rectangles (laid out in resized, read in mouseDown)
    juce::Rectangle<int> snapBounds, selectBounds, razorBounds, compBounds;
    juce::Rectangle<int> inspectorBtn, browserBtn, clickBtn, punchBtn, pdcBtn, countInBtn;
    juce::Rectangle<int> clickMenuBtn, gridBtn;
    juce::Rectangle<int> undoBtn, redoBtn, drawBtn, eraseBtn, muteBtn, quantizeListBtn, quantizeBtn;
    juce::Rectangle<int> rippleBtn, automationBtn, zoomSongBtn, zoomLoopBtn;
    juce::Array<juce::Rectangle<int>> groups;   // the wells behind the controls
    juce::Rectangle<int> xfadeBounds, followBtn, learnPill, updatePill, hintPill;

    juce::String updateNotice, updateNoticeTooltip;
    juce::String hint, hintTooltip;
    std::function<void()> onHintClicked;

    void clickHint()
    {
        auto action = std::move (onHintClicked);
        setHint ({}, {}, nullptr);
        if (action)
            action();
    }

    static juce::Font noticeFont()   { return Theme::uiSize (10.0f).withStyle (juce::Font::bold); }

    Accessibility::ProxyPool proxies { *this };

    // Hover tracking (repaint only when the hovered control changes)
    juce::Point<int> hoverPos { -1, -1 };
    int hoverZoneId = -1;

    /** Which toolbar control is under p. 0 = none. */
    int computeToolbarHoverZone (juce::Point<int> p) const
    {
        const std::pair<const juce::Rectangle<int>&, int> zones[] = {
            { clickMenuBtn, 15 }, { updatePill, 13 }, { hintPill, 14 }, { inspectorBtn, 1 }, { selectBounds, 2 }, { razorBounds, 3 },
            { compBounds, 4 }, { punchBtn, 5 }, { pdcBtn, 6 }, { browserBtn, 7 }, { clickBtn, 8 }, { countInBtn, 9 },
            { snapBounds, 10 }, { xfadeBounds, 11 }, { followBtn, 12 }, { gridBtn, 16 },
            { undoBtn, 17 }, { redoBtn, 18 }, { drawBtn, 19 }, { eraseBtn, 20 }, { muteBtn, 21 }, { quantizeBtn, 22 },
            { quantizeListBtn, 23 }, { rippleBtn, 24 }, { automationBtn, 25 }, { zoomSongBtn, 26 }, { zoomLoopBtn, 27 } };

        for (auto& [bounds, zone] : zones)
            if (bounds.contains (p))
                return zone;
        if (auto* e = extraAt (p)) return 100 + (int) (std::find_if (extras.begin(), extras.end(), [e] (auto& x) { return &x == e; }) - extras.begin());
        return 0;
    }

    static constexpr int kButton = 28, kGroupGap = 14;
    static constexpr int kWellPad = 3, kWellH = kButton + 2 * kWellPad, kWellY = (kHeight - 1 - kWellH) / 2;

    void drawBackdrop (juce::Graphics& g, juce::Rectangle<float> r, bool on, bool over, juce::Colour onColour) const
    {
        if (on)
        {
            g.setColour (over ? onColour.brighter (0.12f) : onColour);
            g.fillRoundedRectangle (r, 5.0f);
        }
        else if (over)
        {
            g.setColour (Theme::surface.brighter (0.12f));
            g.fillRoundedRectangle (r, 5.0f);
        }
    }

    /** An icon over its name; filled when on. */
    void drawButton (juce::Graphics& g, juce::Rectangle<int> b, juce::Drawable* icon, bool on,
                     juce::Colour onColour = Theme::active, bool enabled = true) const
    {
        if (b.isEmpty())
            return;
        const bool over = enabled && b.contains (hoverPos);
        drawBackdrop (g, b.toFloat(), on, over, onColour);
        if (icon != nullptr)
            Icons::draw (g, *icon, b.withSizeKeepingCentre (20, 20).toFloat(),
                         on ? juce::Colours::white : Theme::textMain.withAlpha (! enabled ? 0.3f : over ? 1.0f : 0.8f));
    }

    /** The small triangle in the metronome button's corner: settings behind it. */
    void drawMenuCorner (juce::Graphics& g) const
    {
        if (clickBtn.isEmpty()) return;
        const auto corner = clickBtn.toFloat().getBottomRight().translated (-3.0f, -3.0f);
        juce::Path p;
        p.addTriangle (corner, corner.translated (-6.0f, 0.0f), corner.translated (0.0f, -6.0f));
        g.setColour (Theme::textMain.withAlpha (clickMenuBtn.contains (hoverPos) ? 1.0f : 0.6f));
        g.fillPath (p);
    }

    /** A setting: its name over its value, with a triangle; bright while it applies. */
    void drawDropDown (juce::Graphics& g, juce::Rectangle<int> b, const char* name, const juce::String& value, bool on) const
    {
        if (b.isEmpty())
            return;
        const bool over = b.contains (hoverPos);
        drawBackdrop (g, b.toFloat(), false, over, Theme::active);

        auto area = b.withTrimmedLeft (4).withTrimmedRight (16);
        const auto top = area.removeFromTop (area.getHeight() / 2);
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (9.0f));
        g.drawText (name, top.translated (0, 1), juce::Justification::centred, false);
        g.setColour (on ? Theme::textMain : Theme::textMuted);
        g.setFont (Theme::uiSize (10.0f));
        g.drawText (value, area.translated (0, -1), juce::Justification::centred, false);

        const juce::Point<float> c ((float) b.getRight() - 10.0f, (float) area.getCentreY() - 1.0f);
        juce::Path p;
        p.addTriangle (c.translated (-3.5f, -2.0f), c.translated (3.5f, -2.0f), c.translated (0.0f, 2.5f));
        g.setColour (over ? Theme::textMain : Theme::textMuted);
        g.fillPath (p);
    }
};
