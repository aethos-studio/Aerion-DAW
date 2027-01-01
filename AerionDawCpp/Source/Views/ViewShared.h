#pragma once

// Includes, the edit tool enum, the plugin picker and the insert-row helpers
// shared by the views in this folder.

#include <JuceHeader.h>
#include "../ProjectData.h"
#include "../AudioEngine.h"
#include "../GoogleDriveClient.h"
#include "../UI/ThemeTokens.h"
#include "../UI/Primitives.h"
#include "../UI/Icons.h"
#include "../UI/GridSteps.h"
#include "../UI/CachedLayer.h"
#include "../UI/ClipFrame.h"
#include "../UI/LookAndFeel.h"
#include "../UI/Accessibility.h"
#include "../UI/ThemeTypefaces.h"
#include "../UI/Profiling.h"
#include <limits>

enum class EditTool { select, razor, comp, draw, erase, mute };

// User setting for Transport › Follow Playback, on unless the user turned it off.
inline constexpr const char* kFollowPlaybackSettingKey = "followPlayback";

inline bool isFollowPlaybackOn (AudioEngineManager& audioEngine)
{
    auto* s = audioEngine.getUserSettings();
    return s == nullptr || s->getBoolValue (kFollowPlaybackSettingKey, true);
}

// The project's settings for Quantize and Humanize (the toolbar's Quantize menu).
inline Aerion::Grid::Feel quantizeFeelOf (const ProjectData& project)
{
    const auto& tree = project.getProjectTree();
    return { juce::jlimit (0, 100, (int) tree.getProperty (IDs::quantizeStrength, 100)) / 100.0,
             juce::jlimit (50, 75, (int) tree.getProperty (IDs::quantizeSwing, 50)) / 100.0 };
}

inline Aerion::Grid::Looseness loosenessOf (const ProjectData& project)
{
    const int chosen = project.getProjectTree().getProperty (IDs::humanizeAmount, 1);
    return Aerion::Grid::looseness[juce::jlimit (0, (int) std::size (Aerion::Grid::looseness) - 1, chosen)];
}

//==============================================================================
// (Fader primitives + LookAndFeel extracted to UI/)

//==============================================================================
// Shared plugin picker  -  shows a manufacturer-grouped popup of every
// scanned plugin. Used by track FX buttons in Timeline + Mixer.
namespace PluginPicker
{
    inline void show (AudioEngineManager& ae,
                       juce::Rectangle<int> screenAnchor,
                       std::function<void (const juce::PluginDescription&)> onPicked)
    {
        auto& known = ae.getEngine().getPluginManager().knownPluginList;
        auto types  = known.getTypes();

        juce::PopupMenu menu;

        if (types.isEmpty())
        {
            menu.addItem (1, ae.isScanningPlugins() ? "Scanning plugins..." : "No plugins scanned",
                          /*enabled*/ false, /*ticked*/ false);
            menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenAnchor));
            return;
        }

        // Group by manufacturer.
        std::map<juce::String, juce::Array<juce::PluginDescription>> grouped;
        for (auto& d : types) grouped[d.manufacturerName.isEmpty() ? "Other" : d.manufacturerName].add (d);

        // Build a flat lookup by menu id.
        auto descs = std::make_shared<juce::Array<juce::PluginDescription>>();
        int id = 1;
        for (auto& [mfg, list] : grouped)
        {
            juce::PopupMenu sub;
            for (auto& d : list)
            {
                sub.addItem (id++, d.pluginFormatName == "Aerion" ? d.descriptiveName : d.name);   // "Thunderhide (Drums)"
                descs->add (d);
            }
            menu.addSubMenu (mfg, sub);
        }

        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (screenAnchor),
                            [descs, onPicked] (int chosen)
                            {
                                if (chosen <= 0) return;
                                int idx = chosen - 1;
                                if (idx >= 0 && idx < descs->size() && onPicked)
                                    onPicked (descs->getReference (idx));
                            });
    }
}

//==============================================================================
// Shared pill button drawing helper (used by Inspector, PianoRollEditor, etc.)
inline void drawPill (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& label,
                     bool on, juce::Colour activeColour)
{
    g.setColour (on ? activeColour.withAlpha (0.8f) : Theme::surface);
    g.fillRoundedRectangle (r.toFloat(), 3.0f);
    g.setColour (on ? activeColour : Theme::border);
    g.drawRoundedRectangle (r.toFloat(), 3.0f, 1.0f);
    g.setColour (on ? juce::Colours::black : Theme::textMuted);
    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
    g.drawText (label, r, juce::Justification::centred);
}

//==============================================================================
/** The "Track Colour" submenu, shared by the Timeline and the Mixer. A colour
    is one undo step; views repaint when the track's state changes. */
namespace TrackColourMenu
{
    inline constexpr int kBaseId = 3000;   // clear of every other item in those menus

    inline std::unique_ptr<juce::Drawable> swatch (juce::Colour colour, bool chosen)
    {
        auto group = std::make_unique<juce::DrawableComposite>();
        juce::Path dot;
        dot.addRoundedRectangle (0.0f, 0.0f, 14.0f, 14.0f, 4.0f);
        auto* fill = new juce::DrawablePath();
        fill->setPath (dot);
        fill->setFill (colour);
        if (chosen)
        {
            fill->setStrokeFill (Theme::textMain);
            fill->setStrokeType (juce::PathStrokeType (2.0f));
        }
        group->addAndMakeVisible (fill);   // the composite deletes its children
        return group;
    }

    inline juce::PopupMenu build (AudioEngineManager& engine, tracktion::Track* track)
    {
        const auto current = engine.getTrackColour (track);
        juce::PopupMenu sub;

        for (int i = 0; i < Theme::numTrackColours; ++i)
        {
            const auto& c = Theme::trackPalette[i];
            juce::PopupMenu::Item item (c.name);
            item.itemID = kBaseId + i;
            item.isTicked = c.colour == current;
            item.image = swatch (c.colour, item.isTicked);
            sub.addItem (std::move (item));
        }

        sub.addSeparator();
        sub.addItem (kBaseId + 50, "Custom Colour...");
        if (auto* folder = dynamic_cast<tracktion::FolderTrack*> (track))
            sub.addItem (kBaseId + 51, "Use for All Tracks Inside", ! folder->getAllAudioSubTracks (false).isEmpty());

        return sub;
    }

    inline void addTo (juce::PopupMenu& menu, AudioEngineManager& engine, tracktion::Track* track)
    {
        menu.addSubMenu ("Track Colour", build (engine, track));
    }

    /** Colours tracks as its sliders move, all as one undo step. */
    class CustomPicker : public juce::ColourSelector,
                         private juce::ChangeListener
    {
    public:
        CustomPicker (AudioEngineManager& ae, const juce::Array<tracktion::Track*>& tracks)
            : ColourSelector (showColourAtTop | editableColour | showSliders | showColourspace), engine (ae)
        {
            for (auto* t : tracks)
                ids.add (t->itemID.toString());
            setCurrentColour (engine.getTrackColour (tracks.getFirst()), juce::dontSendNotification);
            setSize (260, 300);
            addChangeListener (this);
        }

        ~CustomPicker() override   { removeChangeListener (this); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            // By ID: a track can be deleted while the picker is open.
            juce::Array<tracktion::Track*> tracks;
            for (auto& id : ids)
                if (auto* t = engine.findTrackById (id))
                    tracks.add (t);

            engine.setTrackColour (tracks, getCurrentColour(), ! started);
            started = true;
        }

        AudioEngineManager& engine;
        juce::StringArray ids;
        bool started = false;
    };

    /** True if `result` was one of the submenu's items. `tracks` are coloured
        together (the clicked track first); `anchor` is where a picker opens. */
    inline bool handle (int result, AudioEngineManager& engine, tracktion::Track* clicked,
                        const juce::Array<tracktion::Track*>& tracks, juce::Rectangle<int> anchor)
    {
        if (result < kBaseId || result > kBaseId + 51)
            return false;

        if (result == kBaseId + 50)
        {
            juce::CallOutBox::launchAsynchronously (std::make_unique<CustomPicker> (engine, tracks), anchor, nullptr);
        }
        else if (result == kBaseId + 51)
        {
            if (auto* folder = dynamic_cast<tracktion::FolderTrack*> (clicked))
            {
                juce::Array<tracktion::Track*> inside;
                for (auto* t : folder->getAllAudioSubTracks (true))
                    inside.add (t);
                engine.setTrackColour (inside, engine.getTrackColour (folder));
            }
        }
        else if (const int i = result - kBaseId; i < Theme::numTrackColours)
        {
            engine.setTrackColour (tracks, Theme::trackPalette[i].colour);
        }
        return true;
    }
}

struct InsertRowHitAreas
{
    juce::Rectangle<int> row, dragHandle, bypassBtn, labelArea;
    tracktion::Plugin* plugin = nullptr;
};

struct InsertRowDragState
{
    int draggingExternalIndex = -1;
    int dropBeforeExternalIndex = -1;
    int dropPreviewY = -1;
};

// MIDI learn items for a track's fader and pan, shared by the Mixer strip and
// Inspector menus. Uses item IDs firstId .. firstId + 3.
inline void addMidiLearnMenuItems (juce::PopupMenu& m, AudioEngineManager& audioEngine,
                                   tracktion::Track* track, int firstId)
{
    using Kind = AudioEngineManager::AutomationParamKind;
    const std::pair<Kind, const char*> controls[] = { { Kind::Volume, "Volume" }, { Kind::Pan, "Pan" } };

    juce::PopupMenu sub;
    for (int i = 0; i < 2; ++i)
    {
        auto* param = audioEngine.getAutomationParam (track, controls[i].first);
        const auto mapping = audioEngine.getMidiMappingText (param);
        sub.addItem (firstId + 2 * i, juce::String ("Learn ") + controls[i].second, param != nullptr);
        if (mapping.isNotEmpty())
            sub.addItem (firstId + 2 * i + 1, juce::String ("Clear ") + controls[i].second + " (" + mapping + ")");
    }
    m.addSubMenu ("MIDI Learn", sub);
}

/** True if result was one of addMidiLearnMenuItems' items (and handled). */
inline bool handleMidiLearnMenuResult (int result, AudioEngineManager& audioEngine,
                                       tracktion::Track* track, int firstId)
{
    if (result < firstId || result > firstId + 3)
        return false;

    using Kind = AudioEngineManager::AutomationParamKind;
    auto* param = audioEngine.getAutomationParam (track, result < firstId + 2 ? Kind::Volume : Kind::Pan);
    if (param == nullptr)
        return true;

    if ((result - firstId) % 2 == 0)
        audioEngine.learnParameter (*param);
    else
        audioEngine.clearMidiMapping (param);
    return true;
}

/** "M" badge on a control whose parameter is mapped to a MIDI controller. */
inline void paintMidiMappedBadge (juce::Graphics& g, juce::Rectangle<float> badge)
{
    g.setColour (Theme::accent.withAlpha (0.2f));
    g.fillRoundedRectangle (badge, 3.0f);
    g.setColour (Theme::accent);
    g.drawRoundedRectangle (badge.reduced (0.5f), 3.0f, 1.0f);
    g.setFont (Theme::uiSize (9.0f).withStyle (juce::Font::bold));
    g.drawText ("M", badge, juce::Justification::centred, false);
}

inline bool isInsertTrackFrozen (AudioEngineManager& audioEngine, tracktion::Track* track)
{
    if (auto* at = dynamic_cast<tracktion::AudioTrack*> (track))
        return audioEngine.isTrackFrozen (at) || audioEngine.isTrackFreezing (at);
    return false;
}

inline bool isClipTrackFrozenOrFreezing (AudioEngineManager& audioEngine, tracktion::Clip* clip)
{
    if (clip == nullptr)
        return false;

    if (auto* at = dynamic_cast<tracktion::AudioTrack*> (clip->getTrack()))
        return audioEngine.isTrackFrozen (at) || audioEngine.isTrackFreezing (at);

    return false;
}

inline void showFrozenTrackInsertAlert()
{
    juce::AlertWindow::showMessageBoxAsync (juce::AlertWindow::WarningIcon,
                                            "Track Unavailable",
                                            "Cannot modify plugins on frozen tracks or tracks that are currently freezing.");
}

inline bool hasSidechainSource (tracktion::Plugin& plug)
{
    return plug.getSidechainSourceID().isValid();
}

inline InsertRowHitAreas paintInsertRow (juce::Graphics& g, juce::Rectangle<int> row,
                                         tracktion::Plugin& plug, AudioEngineManager& audioEngine,
                                         float alpha = 1.0f)
{
    InsertRowHitAreas hit;
    hit.row    = row;
    hit.plugin = &plug;

    const bool bypassed = audioEngine.isExternalPluginBypassed (&plug);
    Theme::drawRoundedPanel (g, row.toFloat(), Theme::bgBase, alpha * (bypassed ? 0.45f : 1.0f));

    hit.dragHandle = row.removeFromLeft (16).reduced (2, 6);
    g.setColour (Theme::textMuted.withMultipliedAlpha (alpha));
    for (int i = 0; i < 3; ++i)
    {
        const float dotY = (float) hit.dragHandle.getY() + 4.0f + (float) i * 5.0f;
        g.fillEllipse ((float) hit.dragHandle.getX() + 4.0f, dotY, 2.0f, 2.0f);
        g.fillEllipse ((float) hit.dragHandle.getRight() - 6.0f, dotY, 2.0f, 2.0f);
    }

    hit.bypassBtn = row.removeFromRight (34).reduced (4, 5);
    drawPill (g, hit.bypassBtn, "BYP", bypassed, Theme::meterYellow);

    if (hasSidechainSource (plug))
    {
        auto sc = row.removeFromRight (26).reduced (2, 7);
        g.setColour (Theme::accent.withMultipliedAlpha (alpha));
        g.drawRoundedRectangle (sc.toFloat(), 3.0f, 1.0f);
        g.setFont (Theme::uiSize (8.5f).withStyle (juce::Font::bold));
        g.drawText ("SC", sc, juce::Justification::centred, false);
    }

    hit.labelArea = row.reduced (4, 0);
    g.setColour ((bypassed ? Theme::textMuted : Theme::textMain).withMultipliedAlpha (alpha));
    g.setFont (Theme::uiSize (11.0f));
    g.drawText (plug.getName(), hit.labelArea, juce::Justification::centredLeft, true);

    return hit;
}

inline InsertRowHitAreas paintCompactInsertSlot (juce::Graphics& g, juce::Rectangle<int> row,
                                                 tracktion::Plugin& plug,
                                                 AudioEngineManager& audioEngine)
{
    InsertRowHitAreas hit;
    hit.row    = row;
    hit.plugin = &plug;

    const bool bypassed = audioEngine.isExternalPluginBypassed (&plug);
    Theme::drawRoundedPanel (g, row.toFloat(), Theme::bgBase, bypassed ? 0.45f : 1.0f);

    hit.bypassBtn = row.removeFromLeft (8).reduced (1, 3);
    g.setColour (bypassed ? Theme::meterYellow : Theme::textMuted.withAlpha (0.55f));
    g.fillEllipse (hit.bypassBtn.toFloat().reduced (1.5f));

    hit.dragHandle = row.removeFromLeft (6).reduced (0, 3);
    g.setColour (Theme::textMuted.withAlpha (0.7f));
    for (int i = 0; i < 3; ++i)
    {
        const float dotY = (float) hit.dragHandle.getY() + 2.0f + (float) i * 3.5f;
        g.fillEllipse ((float) hit.dragHandle.getCentreX() - 1.0f, dotY, 2.0f, 2.0f);
    }

    hit.labelArea = row.reduced (2, 1);

    // Too narrow for an "SC" tag: a sidechained plugin's name is drawn in the accent colour.
    g.setColour (bypassed ? Theme::textMuted : hasSidechainSource (plug) ? Theme::accent : Theme::textMain);
    g.setFont (Theme::uiSize (7.5f).withStyle (juce::Font::bold));
    g.drawText (plug.getName(), hit.labelArea, juce::Justification::centredLeft, false);

    return hit;
}

inline void paintInsertDropLine (juce::Graphics& g, int y, int x, int width)
{
    g.setColour (Theme::accent.withAlpha (0.95f));
    g.fillRect ((float) x, (float) y, (float) width, 2.0f);
}

inline int insertDropBeforeIndexFromY (const juce::Array<InsertRowHitAreas>& hits, int y)
{
    for (int i = 0; i < hits.size(); ++i)
    {
        if (y < hits[i].row.getCentreY())
            return i;
    }
    return hits.size();
}

inline int insertDropPreviewYFromIndex (const juce::Array<InsertRowHitAreas>& hits, int dropBeforeIndex)
{
    if (hits.isEmpty())
        return -1;

    if (dropBeforeIndex <= 0)
        return hits.getFirst().row.getY() - 1;

    if (dropBeforeIndex >= hits.size())
        return hits.getLast().row.getBottom() + 1;

    return hits[dropBeforeIndex].row.getY() - 1;
}

inline void showInsertContextMenu (AudioEngineManager& audioEngine, tracktion::Track* track,
                                   tracktion::Plugin* plugin, juce::Point<int> screenPos,
                                   std::function<void()> onChanged, bool sideBySide = false)
{
    if (plugin == nullptr || track == nullptr)
        return;

    constexpr int kSidechainNone = 50, kSidechainBase = 100;
    constexpr int kCopyBase = 1000000;
    const auto sidechainSources = audioEngine.getSidechainSourceCandidates (*plugin);

    // This track first, then the others as they are in the song, and the master.
    juce::Array<tracktion::Track*> copyTargets { track };
    for (auto* t : tracktion::getAllTracks (plugin->edit))
        if (dynamic_cast<tracktion::AudioTrack*> (t) != nullptr || t->isFolderTrack())
            copyTargets.addIfNotAlreadyThere (t);
    if (auto* master = plugin->edit.getMasterTrack())
        copyTargets.addIfNotAlreadyThere (master);
    juce::Array<tracktion::EditItemID> copyIDs;
    for (auto* t : copyTargets)
        copyIDs.add (t->itemID);

    juce::PopupMenu m;
    m.addItem (1, "Open Editor");
    m.addItem (2, "Bypass", true, ! plugin->isEnabled());

    if (plugin->canSidechain())
    {
        const auto current = plugin->getSidechainSourceID();
        juce::PopupMenu sc;
        sc.addItem (kSidechainNone, "None", true, ! current.isValid());
        sc.addSeparator();
        for (int i = 0; i < sidechainSources.size(); ++i)
            sc.addItem (kSidechainBase + i, sidechainSources[i]->getName(), true,
                        sidechainSources[i]->itemID == current);
        m.addSubMenu ("Sidechain Source", sc);
    }
    m.addSeparator();
    const auto chain = AudioEngineManager::getInsertDevices (track);
    const int place = chain.indexOf (plugin);
    m.addItem (4, sideBySide ? "Move Left" : "Move Up", place > 0);
    m.addItem (5, sideBySide ? "Move Right" : "Move Down", place >= 0 && place < chain.size() - 1);
    {
        juce::PopupMenu copies;
        for (int i = 0; i < copyTargets.size(); ++i)
        {
            auto* t = copyTargets[i];
            copies.addItem (kCopyBase + i, t == track ? juce::String ("This Track") : t->isMasterTrack() ? juce::String ("Master") : t->getName(),
                            audioEngine.canCopyPluginTo (*plugin, *t));
        }
        m.addSubMenu ("Copy to Track", copies, ! copyTargets.isEmpty());
    }
    m.addSeparator();
    m.addItem (3, "Remove Plugin");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea ({ screenPos.x, screenPos.y, 1, 1 }),
                     [&audioEngine, track, plugin, onChanged, sidechainSources, copyIDs] (int chosen)
                     {
                         if (chosen <= 0 || plugin == nullptr)
                             return;

                         if (chosen >= kCopyBase)
                         {
                             auto& ed = plugin->edit;
                             const auto id = copyIDs[chosen - kCopyBase];
                             auto* master = ed.getMasterTrack();
                             auto* to = master != nullptr && master->itemID == id ? static_cast<tracktion::Track*> (master) : tracktion::findTrackForID (ed, id);
                             if (to != nullptr)
                                 audioEngine.copyPluginTo (*plugin, *to);
                             if (onChanged)
                                 onChanged();
                             return;
                         }

                         if (chosen == kSidechainNone || chosen >= kSidechainBase)
                         {
                             const int idx = chosen - kSidechainBase;
                             audioEngine.setPluginSidechainSource (*plugin, juce::isPositiveAndBelow (idx, sidechainSources.size())
                                                                                ? sidechainSources[idx] : nullptr);
                             if (onChanged)
                                 onChanged();
                             return;
                         }

                         if (isInsertTrackFrozen (audioEngine, track))
                         {
                             showFrozenTrackInsertAlert();
                             return;
                         }

                         auto externals = AudioEngineManager::getInsertDevices (track);

                         const int idx = externals.indexOf (plugin);

                         if (chosen == 1)
                             plugin->showWindowExplicitly();
                         else if (chosen == 2)
                             audioEngine.setPluginBypassed (plugin, plugin->isEnabled());
                         else if (chosen == 3)
                             audioEngine.removePlugin (plugin);
                         else if (chosen == 4 && idx > 0)
                             audioEngine.moveInsertDevice (track, plugin, idx - 1);
                         else if (chosen == 5 && idx >= 0 && idx < externals.size() - 1)
                             audioEngine.moveInsertDevice (track, plugin, idx + 1);

                         if (onChanged)
                             onChanged();
                     });
}

inline bool handleInsertRowMouseDown (const juce::MouseEvent& e,
                                      const juce::Array<InsertRowHitAreas>& hits,
                                      AudioEngineManager& audioEngine,
                                      tracktion::Track* track,
                                      InsertRowDragState& dragState,
                                      std::function<void()> onChanged)
{
    if (track == nullptr)
        return false;

    if (e.mods.isPopupMenu())
    {
        for (auto& hit : hits)
        {
            if (hit.row.contains (e.getPosition()))
            {
                showInsertContextMenu (audioEngine, track, hit.plugin, e.getScreenPosition(), onChanged);
                return true;
            }
        }
        return false;
    }

    for (int i = 0; i < hits.size(); ++i)
    {
        auto& hit = hits.getReference (i);
        if (! hit.row.contains (e.getPosition()))
            continue;

        if (hit.bypassBtn.contains (e.getPosition()))
        {
            if (isInsertTrackFrozen (audioEngine, track))
            {
                showFrozenTrackInsertAlert();
                return true;
            }

            audioEngine.setPluginBypassed (hit.plugin, hit.plugin->isEnabled());
            if (onChanged) onChanged();
            return true;
        }

        if (hit.dragHandle.contains (e.getPosition()))
        {
            if (isInsertTrackFrozen (audioEngine, track))
            {
                showFrozenTrackInsertAlert();
                return true;
            }

            dragState.draggingExternalIndex = i;
            dragState.dropBeforeExternalIndex = i;
            dragState.dropPreviewY = insertDropPreviewYFromIndex (hits, i);
            return true;
        }

        if (hit.labelArea.contains (e.getPosition()) && hit.plugin != nullptr)
        {
            hit.plugin->showWindowExplicitly();
            return true;
        }

        return true;
    }

    return false;
}

inline bool handleInsertRowMouseDrag (const juce::MouseEvent& e,
                                      const juce::Array<InsertRowHitAreas>& hits,
                                      InsertRowDragState& dragState,
                                      std::function<void()> onChanged)
{
    if (dragState.draggingExternalIndex < 0)
        return false;

    dragState.dropBeforeExternalIndex = insertDropBeforeIndexFromY (hits, e.y);
    dragState.dropPreviewY = insertDropPreviewYFromIndex (hits, dragState.dropBeforeExternalIndex);

    if (onChanged)
        onChanged();

    return true;
}

inline bool handleInsertRowMouseUp (AudioEngineManager& audioEngine,
                                    tracktion::Track* track,
                                    const juce::Array<InsertRowHitAreas>& hits,
                                    InsertRowDragState& dragState,
                                    std::function<void()> onChanged)
{
    if (dragState.draggingExternalIndex < 0 || track == nullptr)
        return false;

    const int from = dragState.draggingExternalIndex;
    int to = dragState.dropBeforeExternalIndex;
    if (to > from) --to;

    dragState.draggingExternalIndex = -1;
    dragState.dropBeforeExternalIndex = -1;
    dragState.dropPreviewY = -1;

    if (to != from && to >= 0 && to < hits.size() && hits[from].plugin != nullptr)
        audioEngine.moveInsertDevice (track, hits[from].plugin, to);

    if (onChanged)
        onChanged();

    return true;
}
