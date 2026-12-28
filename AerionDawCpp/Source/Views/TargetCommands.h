#pragma once

// Commands that act on one clip or one track. The context menus run them on what
// was clicked; keys and the Command Palette (MainComponentActions.cpp) on what is
// selected. The ids are the ones in AerionActionCatalog.

#include "ViewShared.h"
#include "../Actions/ActionRegistry.h"
#include "../Audio/ClipGainEnvelope.h"
#include "../AI/ClipPitch.h"

namespace TargetCommands
{
    /** Adds the menu item for an action, with its shortcut. The menu's result is
        turned back into the id by ActionRegistry::actionForMenuId. */
    inline void addItem (juce::PopupMenu& m, const AerionKeymap& keymap, const char* id, const juce::String& text,
                         bool enabled = true, bool ticked = false)
    {
        m.addItem (Aerion::ActionRegistry::menuIdFor (id), text + keymap.menuHint (id), enabled, ticked);
    }

    inline void addDuplicateItem (juce::PopupMenu& m, tracktion::Track& track, AudioEngineManager& engine, int numTracks = 1)
    {
        const bool can = engine.canDuplicateTrack (&track);
        addItem (m, engine.getKeymap(), "track.duplicate",
                 ! can ? "Duplicate Track (unfreeze first)" : numTracks > 1 ? "Duplicate " + juce::String (numTracks) + " Tracks" : juce::String ("Duplicate Track"), can);
    }

    //== audio clips ===========================================================
    inline const juce::StringArray& clipIds()
    {
        static const juce::StringArray ids { "clip.normalise", "clip.reverse", "clip.mute", "clip.gainEnvelope", "clip.clearGainEnvelope",
                                             "clip.followTempo", "clip.warp", "clip.resetWarp", "clip.setGain", "clip.setPitch", "clip.setSpeed",
                                             "clip.editPitch", "clip.correctPitch", "clip.pitchEdits" };
        return ids;
    }

    inline bool canRun (const juce::String& id, tracktion::WaveAudioClip& clip)
    {
        if (id == "clip.clearGainEnvelope")   return ClipGainEnvelope::hasPoints (clip);
        if (id == "clip.resetWarp")           return clip.getWarpTime() && clip.getWarpTimeManager().getMarkers().size() > 2;
        if (id == "clip.setSpeed")            return ! clip.getAutoTempo();
        if (id == "clip.pitchEdits")          return Aerion::AI::ClipPitch::hasEdits (clip);
        return true;
    }

    inline bool isOn (const juce::String& id, tracktion::WaveAudioClip& clip)
    {
        if (id == "clip.reverse")        return clip.getIsReversed();
        if (id == "clip.mute")           return clip.isMuted();
        if (id == "clip.gainEnvelope")   return ClipGainEnvelope::isShown (clip);
        if (id == "clip.followTempo")    return clip.getAutoTempo();
        if (id == "clip.warp")           return clip.getWarpTime();
        if (id == "clip.pitchEdits")     return Aerion::AI::ClipPitch::hasEdits (clip) && Aerion::AI::ClipPitch::isOn (clip);
        return false;
    }

    /** Edit Pitch, Correct Pitch and the switch for the edits: MainComponent runs these. */
    inline bool isPitchCommand (const juce::String& id)   { return id == "clip.editPitch" || id == "clip.correctPitch" || id == "clip.pitchEdits"; }

    /** The commands that need no dialog; Timeline::runClipCommand has the rest. */
    inline void run (const juce::String& id, tracktion::WaveAudioClip& clip, AudioEngineManager& engine)
    {
        if (id == "clip.normalise")
        {
            if (! engine.normaliseClip (clip))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Normalise",
                                                        "This clip is silent, or its audio file can't be read.");
        }
        else if (id == "clip.reverse")
        {
            if (! clip.getIsReversed() && clip.getWarpTime())
                engine.setClipWarpEnabled (clip, false);
            clip.setIsReversed (! clip.getIsReversed());
        }
        else if (id == "clip.mute")
        {
            Aerion::UndoStep::begin (engine.getUndoManager(), clip.isMuted() ? "Unmute Clip" : "Mute Clip");
            clip.setMuted (! clip.isMuted());
        }
        else if (id == "clip.gainEnvelope")       ClipGainEnvelope::setShown (clip, ! ClipGainEnvelope::isShown (clip));
        else if (id == "clip.clearGainEnvelope")
        {
            Aerion::UndoStep::begin (engine.getUndoManager(), "Clear Clip Gain Envelope");
            ClipGainEnvelope::clearPoints (clip, &engine.getUndoManager());
        }
        else if (id == "clip.followTempo")        engine.setClipAutoTempo (clip, ! clip.getAutoTempo());
        else if (id == "clip.warp")               engine.setClipWarpEnabled (clip, ! clip.getWarpTime());
        else if (id == "clip.resetWarp")          engine.resetClipWarpMarkers (clip);
    }

    //== tracks ================================================================
    inline const juce::StringArray& trackIds()
    {
        static const juce::StringArray ids { "track.duplicate", "track.freeze", "track.addSend", "track.submix", "track.phase", "track.mono",
                                             "track.resetPeak", "track.reenableAutomation" };
        return ids;
    }

    inline bool canRun (const juce::String& id, tracktion::Track& track, AudioEngineManager& engine)
    {
        const bool master = &track == engine.getMasterTrack();
        if (id == "track.freeze")
        {
            auto* audio = dynamic_cast<tracktion::AudioTrack*> (&track);
            return audio != nullptr && ! engine.isTrackFreezing (audio);
        }
        if (id == "track.duplicate")            return engine.canDuplicateTrack (&track);
        if (id == "track.addSend")              return ! master;
        if (id == "track.submix")               return dynamic_cast<tracktion::FolderTrack*> (&track) != nullptr;
        if (id == "track.reenableAutomation")   return engine.isTrackAutomationOverridden (&track);
        return true;
    }

    inline bool isOn (const juce::String& id, tracktion::Track& track, AudioEngineManager& engine)
    {
        if (id == "track.phase")   return engine.getTrackPhase (&track);
        if (id == "track.mono")    return engine.getTrackMono (&track);
        if (id == "track.freeze")
        {
            auto* audio = dynamic_cast<tracktion::AudioTrack*> (&track);
            return audio != nullptr && engine.isTrackFrozen (audio);
        }
        if (id == "track.submix")
        {
            auto* folder = dynamic_cast<tracktion::FolderTrack*> (&track);
            return folder != nullptr && engine.isFolderSubmix (folder);
        }
        return false;
    }

    /** False when `id` is not one of trackIds(), or cannot run on this track. */
    inline bool run (const juce::String& id, tracktion::Track& track, AudioEngineManager& engine)
    {
        if (! trackIds().contains (id) || ! canRun (id, track, engine))
            return false;

        if (id == "track.freeze")
        {
            auto* audio = dynamic_cast<tracktion::AudioTrack*> (&track);
            if (engine.isTrackFrozen (audio)) engine.unfreezeTrack (audio);
            else                              engine.freezeTrack (audio);
        }
        else if (id == "track.duplicate")            engine.duplicateTracks ({ &track });
        else if (id == "track.addSend")              engine.addSendToNewBus (&track);
        else if (id == "track.submix")
        {
            auto* folder = dynamic_cast<tracktion::FolderTrack*> (&track);
            engine.setFolderSubmix (folder, ! engine.isFolderSubmix (folder));
        }
        else if (id == "track.phase")                engine.setTrackPhase (&track, ! engine.getTrackPhase (&track));
        else if (id == "track.mono")                 engine.setTrackMono (&track, ! engine.getTrackMono (&track));
        else if (id == "track.resetPeak")            engine.clearTrackMaxPeak (&track);
        else if (id == "track.reenableAutomation")   engine.reenableTrackAutomation (&track);
        return true;
    }
}
