#pragma once

// Insert rack: the selected track's plugins as a row of cards under the Mixer
// console. Each card has the plugin's bypass, name (opens its editor), preset
// and up to eight knobs for the parameters the user chose for it.

#include "ViewShared.h"

class InsertRack : public juce::Component,
                   private juce::Timer,
                   private juce::AsyncUpdater
{
public:
    static constexpr int kHeaderH   = 22;
    static constexpr int kCardW     = 212;
    static constexpr int kCardGap   = 6;
    static constexpr int kPad       = 6;
    static constexpr int kTitleH    = 22;
    static constexpr int kPresetH   = 16;
    static constexpr int kKnobCols  = 4;
    static constexpr int kKnobCellH = 50;
    static constexpr int kKnobSize  = 28;
    static constexpr int kCardInsetY = 4;    // card border to its contents, top and bottom
    static constexpr int kKnobsGap   = 4;    // preset line to the knobs
    static constexpr int kPreferredH = kHeaderH + 2 * kPad + 2 * kCardInsetY
                                     + kTitleH + kPresetH + kKnobsGap + 2 * kKnobCellH + 2;

    /** The plugins shown for a track. The app shows its third-party inserts;
        tests can show built-in plugins. */
    std::function<juce::Array<tracktion::Plugin*> (tracktion::Track*)> getPlugins =
        [] (tracktion::Track* t) { return AudioEngineManager::getInsertDevices (t); };

    explicit InsertRack (AudioEngineManager& ae) : audioEngine (ae)
    {
        setTitle ("Insert rack");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        setOpaque (true);
    }

    ~InsertRack() override
    {
        stopTimer();
        cancelPendingUpdate();
    }

    /** Shows `track`'s inserts (nullptr: none). Safe to call with the same track. */
    void setTrack (tracktion::Track* track)
    {
        const auto id = track != nullptr ? track->itemID : tracktion::EditItemID();
        if (id == trackID)
            return;

        trackID = id;
        scrollX = 0;
        repaint();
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

    const Accessibility::ProxyPool& getAccessibleControls() const noexcept { return proxies; }

    /** Brings the accessible controls up to date with the last paint (for tests). */
    void syncAccessibleControlsNow() { cancelPendingUpdate(); handleAsyncUpdate(); }

    /** Number of plugin cards drawn by the last paint. */
    int getNumCards() const noexcept { return cards.size(); }

    void visibilityChanged() override
    {
        if (isShowing()) startTimerHz (20);
        else             stopTimer();
    }

    void parentHierarchyChanged() override { visibilityChanged(); }

    //==========================================================================
    void paint (juce::Graphics& g) override
    {
        AERION_PROFILE_SCOPE ("InsertRack::paint");

        g.fillAll (Theme::bgBase);
        g.setColour (Theme::border);
        g.drawLine (0.0f, 0.5f, (float) getWidth(), 0.5f);

        auto* track = getTrack();
        auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();

        // Header: what the rack is showing.
        auto header = getLocalBounds().removeFromTop (kHeaderH).reduced (kPad + 4, 0);
        g.setColour (Theme::active);
        g.setFont (Theme::uiSize (10.0f).withStyle (juce::Font::bold));
        g.drawText ("INSERTS", header.removeFromLeft (64), juce::Justification::centredLeft, false);
        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (10.5f));
        const juce::String trackName = track == nullptr ? juce::String ("No track selected")
                                     : track == audioEngine.getMasterTrack() ? juce::String ("Master")
                                                                             : track->getName();
        g.drawText (trackName, header, juce::Justification::centredLeft, true);

        if (frozen (track))
        {
            g.setColour (Theme::meterYellow);
            g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
            g.drawText ("FROZEN", header, juce::Justification::centredRight, false);
        }

        cards.clearQuick();
        addCardBounds = {};
        paintedSignature = signatureFor (track, plugins);

        auto body = getLocalBounds().withTrimmedTop (kHeaderH);
        if (track == nullptr)
        {
            g.setColour (Theme::textMuted.withAlpha (0.7f));
            g.setFont (Theme::uiSize (11.0f));
            g.drawText ("Select a track to see its inserts here.", body, juce::Justification::centred, false);
            scheduleProxySync();
            return;
        }

        const int cardH = juce::jmax (0, body.getHeight() - 2 * kPad);
        int x = kPad - scrollX;

        for (auto* plugin : plugins)
        {
            const juce::Rectangle<int> r (x, body.getY() + kPad, kCardW, cardH);
            cards.add (paintCard (g, r, *plugin));
            x += kCardW + kCardGap;
        }

        addCardBounds = { x, body.getY() + kPad, plugins.isEmpty() ? 180 : 72, cardH };
        paintAddCard (g, addCardBounds, plugins.isEmpty());

        maxScroll = juce::jmax (0, x + addCardBounds.getWidth() + kPad + scrollX - getWidth());
        scheduleProxySync();
    }

    //==========================================================================
    void mouseDown (const juce::MouseEvent& e) override
    {
        auto* track = getTrack();
        if (track == nullptr)
            return;

        const auto pos = e.getPosition();

        if (addCardBounds.contains (pos))
        {
            showAddPlugin (track);
            return;
        }

        for (auto& card : cards)
        {
            if (! card.bounds.contains (pos) || ! isLivePlugin (track, card.plugin))
                continue;

            auto* plugin = card.plugin;

            for (int i = 0; i < card.knobs.size(); ++i)
            {
                auto& knob = card.knobs.getReference (i);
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

            if (e.mods.isPopupMenu())
            {
                showInsertContextMenu (audioEngine, track, plugin, e.getScreenPosition(), [this] { repaint(); });
                return;
            }

            if (card.bypassBtn.contains (pos))
            {
                if (frozen (track)) { showFrozenTrackInsertAlert(); return; }
                audioEngine.setPluginBypassed (plugin, plugin->isEnabled());
                repaint();
                return;
            }

            if (card.editBtn.contains (pos) || card.nameArea.contains (pos))
            {
                plugin->showWindowExplicitly();
                return;
            }

            if (card.presetArea.contains (pos))
            {
                showPresetMenu (*plugin, localAreaToGlobal (card.presetArea));
                return;
            }

            return;
        }
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (drag.param == nullptr || ! isLivePlugin (getTrack(), drag.plugin))
            return;

        const float pixelsForFullRange = e.mods.isShiftDown() ? 800.0f : 180.0f;
        const float v = juce::jlimit (0.0f, 1.0f, drag.startValue + (float) (drag.startY - e.y) / pixelsForFullRange);
        drag.param->setNormalisedParameter (v, juce::sendNotification);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (drag.param != nullptr && isLivePlugin (getTrack(), drag.plugin))
            drag.param->parameterChangeGestureEnd();

        drag = {};
    }

    void mouseDoubleClick (const juce::MouseEvent& e) override
    {
        auto* track = getTrack();
        if (track == nullptr || frozen (track))
            return;

        for (auto& card : cards)
            for (auto& knob : card.knobs)
                if (knob.bounds.contains (e.getPosition()) && isLivePlugin (track, card.plugin))
                {
                    resetToDefault (*knob.param);
                    return;
                }
    }

    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        auto* track = getTrack();

        // Over a knob the wheel turns it; anywhere else it scrolls the cards.
        if (track != nullptr && ! frozen (track))
            for (auto& card : cards)
                for (auto& knob : card.knobs)
                    if (knob.bounds.contains (e.getPosition()) && isLivePlugin (track, card.plugin))
                    {
                        const float step = (w.deltaY != 0.0f ? w.deltaY : w.deltaX) * (e.mods.isShiftDown() ? 0.05f : 0.2f);
                        knob.param->parameterChangeGestureBegin();
                        knob.param->setNormalisedParameter (juce::jlimit (0.0f, 1.0f, knob.param->getCurrentNormalisedValue() + step),
                                                            juce::sendNotification);
                        knob.param->parameterChangeGestureEnd();
                        repaint();
                        return;
                    }

        const float delta = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        const int newScroll = juce::jlimit (0, maxScroll, scrollX - juce::roundToInt (delta * 240.0f));
        if (newScroll != scrollX)
        {
            scrollX = newScroll;
            repaint();
        }
    }

private:
    struct KnobHit
    {
        juce::Rectangle<int> bounds;
        tracktion::AutomatableParameter* param = nullptr;
    };

    struct CardHit
    {
        tracktion::Plugin* plugin = nullptr;
        juce::Rectangle<int> bounds, bypassBtn, nameArea, editBtn, presetArea;
        juce::Array<KnobHit> knobs;
    };

    struct Drag
    {
        tracktion::AutomatableParameter* param = nullptr;
        tracktion::Plugin* plugin = nullptr;
        int startY = 0;
        float startValue = 0.0f;
    };

    AudioEngineManager& audioEngine;
    tracktion::EditItemID trackID;
    juce::Array<CardHit> cards;
    juce::Rectangle<int> addCardBounds;
    int scrollX = 0, maxScroll = 0;
    Drag drag;
    juce::int64 paintedSignature = 0;
    juce::int64 syncedLayout = -1;
    Accessibility::ProxyPool proxies { *this };

    bool frozen (tracktion::Track* track) const
    {
        return track != nullptr && isInsertTrackFrozen (audioEngine, track);
    }

    bool isLivePlugin (tracktion::Track* track, tracktion::Plugin* plugin) const
    {
        return track != nullptr && plugin != nullptr && getPlugins (track).contains (plugin);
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

    //==========================================================================
    CardHit paintCard (juce::Graphics& g, juce::Rectangle<int> r, tracktion::Plugin& plugin)
    {
        CardHit hit;
        hit.plugin = &plugin;
        hit.bounds = r;

        if (r.getRight() < 0 || r.getX() > getWidth())
            return hit;

        const bool bypassed = ! plugin.isEnabled();
        const bool faulted  = audioEngine.hasPluginFaulted (&plugin);
        const float alpha   = bypassed ? 0.5f : 1.0f;

        g.setColour (Theme::bgPanel);
        g.fillRoundedRectangle (r.toFloat(), 5.0f);
        g.setColour (faulted ? Theme::meterRed.withAlpha (0.8f) : Theme::border);
        g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f, 1.0f);

        auto inner = r.reduced (6, kCardInsetY);

        // Title: power (bypass), name, EDIT.
        auto title = inner.removeFromTop (kTitleH);
        hit.bypassBtn = title.removeFromLeft (18).withSizeKeepingCentre (14, 14);
        {
            auto b = hit.bypassBtn.toFloat();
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

        hit.editBtn = title.removeFromRight (34).withSizeKeepingCentre (34, 15);
        drawPill (g, hit.editBtn, "EDIT", false, Theme::active);

        title.removeFromLeft (4);
        hit.nameArea = title;
        g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
        g.setFont (Theme::uiSize (11.0f).withStyle (juce::Font::bold));
        g.drawText (plugin.getName(), title, juce::Justification::centredLeft, true);

        // Preset line, or why the plugin is not running.
        hit.presetArea = inner.removeFromTop (kPresetH);
        g.setFont (Theme::uiSize (9.5f));
        if (faulted)
        {
            g.setColour (Theme::meterRed);
            g.drawText ("Stopped after a crash", hit.presetArea, juce::Justification::centredLeft, true);
        }
        else
        {
            g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
            g.drawText (presetText (plugin), hit.presetArea, juce::Justification::centredLeft, true);
        }

        inner.removeFromTop (kKnobsGap);

        // Knobs, two rows of four.
        const auto params = audioEngine.getRackParameters (plugin);
        if (params.isEmpty())
        {
            g.setColour (Theme::textMuted.withAlpha (0.6f));
            g.setFont (Theme::uiSize (10.0f));
            g.drawText ("No parameters", inner, juce::Justification::centred, false);
            return hit;
        }

        const int cellW = inner.getWidth() / kKnobCols;
        for (int i = 0; i < params.size(); ++i)
        {
            const juce::Rectangle<int> cell (inner.getX() + (i % kKnobCols) * cellW,
                                             inner.getY() + (i / kKnobCols) * kKnobCellH,
                                             cellW, kKnobCellH);
            if (cell.getBottom() > r.getBottom())
                break;

            auto* param = params[i];
            const bool dragging = drag.param == param;
            paintKnob (g, cell, *param, alpha, dragging);
            hit.knobs.add ({ cell, param });
        }

        return hit;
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

        juce::Path groove;
        groove.addCentredArc (c.x, c.y, r, r, 0.0f, start, end, true);
        g.setColour (juce::Colours::black.withAlpha (0.5f));
        g.strokePath (groove, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        if (v > 0.001f)
        {
            juce::Path value;
            value.addCentredArc (c.x, c.y, r, r, 0.0f, start, angle, true);
            g.setColour (Theme::active.withMultipliedAlpha (alpha));
            g.strokePath (value, juce::PathStrokeType (3.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        const float br = r - 4.0f;
        g.setColour (Theme::surface.brighter (dragging ? 0.3f : 0.15f));
        g.fillEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
        g.setColour (Theme::border);
        g.drawEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f, 1.0f);
        g.setColour (Theme::textMain.withMultipliedAlpha (0.9f * alpha));
        g.drawLine (c.x, c.y, c.x + (br - 1.5f) * std::sin (angle), c.y - (br - 1.5f) * std::cos (angle), 1.5f);

        if (audioEngine.getMidiMappingText (&param).isNotEmpty())
            paintMidiMappedBadge (g, juce::Rectangle<float> (knob.getRight() - 8.0f, knob.getY() - 2.0f, 11.0f, 11.0f));

        g.setFont (Theme::uiSize (8.5f));
        g.setColour (Theme::textMain.withMultipliedAlpha (alpha));
        g.drawText (valueText (param, v), area.removeFromTop (11), juce::Justification::centred, true);
        g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
        g.drawText (param.getParameterName(), area.removeFromTop (11), juce::Justification::centred, true);
    }

    static void paintAddCard (juce::Graphics& g, juce::Rectangle<int> r, bool empty)
    {
        juce::Path outline;
        outline.addRoundedRectangle (r.toFloat().reduced (0.5f), 5.0f);
        juce::Path dashed;
        const float dashes[] = { 4.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (Theme::border.brighter (0.2f));
        g.fillPath (dashed);

        g.setColour (Theme::textMuted);
        g.setFont (Theme::uiSize (empty ? 11.0f : 16.0f).withStyle (juce::Font::bold));
        g.drawText (empty ? juce::String ("+  Add a plugin") : juce::String ("+"), r, juce::Justification::centred, false);
    }

    //==========================================================================
    void showAddPlugin (tracktion::Track* track)
    {
        if (frozen (track)) { showFrozenTrackInsertAlert(); return; }

        const auto id = trackID;
        PluginPicker::show (audioEngine, localAreaToGlobal (addCardBounds),
                            [this, id] (const juce::PluginDescription& d)
                            {
                                if (id != trackID)
                                    return;
                                if (auto* t = getTrack())
                                    if (auto p = audioEngine.addPluginToTrack (t, d))
                                        p->showWindowExplicitly();
                                repaint();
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
                             safe->repaint();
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

                             safe->repaint();
                         });
    }

    void resetToDefault (tracktion::AutomatableParameter& param)
    {
        if (auto def = param.getDefaultValue())
        {
            param.parameterChangeGestureBegin();
            param.setParameter (*def, juce::sendNotification);
            param.parameterChangeGestureEnd();
            repaint();
        }
    }

    //==========================================================================
    // Live values: plugin editors, automation and MIDI move the parameters, so
    // the rack repaints when anything it shows has changed.
    juce::int64 signatureFor (tracktion::Track* track, const juce::Array<tracktion::Plugin*>& plugins) const
    {
        juce::int64 h = (juce::int64) trackID.getRawID() * 31 + scrollX;
        auto mix = [&h] (juce::int64 v) { h = h * 1000003 + v; };

        if (track == nullptr)
            return h;

        mix (frozen (track) ? 1 : 0);
        mix (track->getName().hashCode64());

        for (auto* p : plugins)
        {
            mix ((juce::int64) (juce::pointer_sized_int) p);
            mix (p->isEnabled() ? 1 : 0);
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
        auto* track = getTrack();
        const auto plugins = track != nullptr ? getPlugins (track) : juce::Array<tracktion::Plugin*>();
        if (signatureFor (track, plugins) != paintedSignature)
            repaint();
    }

    //==========================================================================
    juce::int64 layoutSignature() const
    {
        juce::int64 h = (juce::int64) trackID.getRawID();
        auto mix = [&h] (juce::Rectangle<int> r) { h = (((h * 1000003 + r.getX()) * 1000003 + r.getY()) * 1000003 + r.getWidth()) * 1000003 + r.getHeight(); };
        mix (addCardBounds);
        for (auto& c : cards)
        {
            h = h * 31 + (juce::int64) (juce::pointer_sized_int) c.plugin;
            mix (c.bounds);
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

        auto pressAt = [this] (juce::Rectangle<int> r) { return [this, c = r.getCentre()] { Accessibility::clickAt (*this, c); }; };
        auto visible = [this] (juce::Rectangle<int> r) { return r.getRight() > 0 && r.getX() < getWidth(); };

        for (auto& card : cards)
        {
            if (! visible (card.bounds))
                continue;

            auto* plugin = card.plugin;
            const auto prefix = "rack:" + juce::String (plugin->itemID.getRawID()) + ":";
            const auto name = plugin->getName();

            Accessibility::Control bypass;
            bypass.id = prefix + "power";
            bypass.title = name + " on";
            bypass.role = Accessibility::Role::toggle;
            bypass.bounds = card.bypassBtn;
            bypass.isOn = [this, plugin] { return isLivePlugin (getTrack(), plugin) && plugin->isEnabled(); };
            bypass.press = pressAt (card.bypassBtn);
            controls.push_back (bypass);

            Accessibility::Control editor;
            editor.id = prefix + "editor";
            editor.title = "Open " + name;
            editor.role = Accessibility::Role::button;
            editor.bounds = card.editBtn;
            editor.press = pressAt (card.editBtn);
            controls.push_back (editor);

            for (int i = 0; i < card.knobs.size(); ++i)
            {
                auto* param = card.knobs[i].param;
                Accessibility::Control knob;
                knob.id = prefix + "knob" + juce::String (i);
                knob.title = name + ": " + param->getParameterName();
                knob.role = Accessibility::Role::slider;
                knob.bounds = card.knobs[i].bounds;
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
                    repaint();
                };
                knob.valueText = [this, plugin, param] (double v)
                {
                    return isLivePlugin (getTrack(), plugin) ? valueText (*param, (float) v) : juce::String();
                };
                controls.push_back (knob);
            }
        }

        if (! addCardBounds.isEmpty() && visible (addCardBounds))
        {
            Accessibility::Control add;
            add.id = "rack:add";
            add.title = "Add a plugin";
            add.role = Accessibility::Role::button;
            add.bounds = addCardBounds;
            add.press = pressAt (addCardBounds);
            controls.push_back (add);
        }

        proxies.sync (controls);
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        proxies.paintFocusRing (g);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (InsertRack)
};
