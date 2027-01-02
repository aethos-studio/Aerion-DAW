#include <JuceHeader.h>
#include "HostedAudio.h"
#include "../AudioEngine.h"
#include "../PluginListCleanup.h"
#include "../Audio/ClipGainEnvelope.h"
#include "../AutomationLanes.h"
#include "../ProjectData.h"
#include "../ScannerProcesses.h"
#include "../UI/ThemeTokens.h"
#include "../UI/GridSteps.h"

//==============================================================================
// AudioEngineManager smoke tests (Milestone 5).
//
// These exist to give the Milestone 5 performance work a safety net: the paint
// and listener refactors ahead touch track lookup, mute/solo cascading, and the
// tempo/time-signature maps, and until now nothing in CI would notice if any of
// that broke.
//
// Headless constraints:
//   - AudioEngineManager defers opening audio devices to a MessageManager
//     callback. The console runner never pumps the message loop, so no device
//     is ever opened here and these tests stay silent and deterministic.
//   - Constructing tracktion::Engine is expensive, so the whole suite shares a
//     single AudioEngineManager and cleans up the tracks it creates.
//
// Freeze render itself stays out of this suite (it is async and needs a device).
// Unfreeze placement is covered: a frozen snapshot must restore trim, offset
// and fades, not the whole source file.
//
// Expected noise: tearing the suite down logs two Debug-only JUCE assertions
// (juce_WeakReference.h and tracktion_SelectionManager.cpp). They fire inside
// tracktion::Edit::~Edit -> Selectable::notifyListenersOfDeletion, i.e. entirely
// within Tracktion Engine v3.2, and happen whenever an Edit is destroyed - the
// app hits them on shutdown too. They do not fail the run.
//==============================================================================

class AudioEngineTests final : public juce::UnitTest
{
public:
    AudioEngineTests() : juce::UnitTest ("AudioEngineManager", "Aerion") {}

    void runTest() override
    {
        AudioEngineManager engine;

        beginTest ("fresh session is empty and stopped");
        {
            expect (engine.getAudioTracks().isEmpty());
            expect (engine.getTopLevelTracks().isEmpty());
            expect (! engine.isPlaying());
            expect (! engine.isRecording());
            expect (engine.getEdit().getMasterTrack() != nullptr);
        }

        beginTest ("tracks can be added, listed and deleted");
        {
            auto* audio = engine.addAudioTrack();
            expect (audio != nullptr);
            expectEquals (engine.getAudioTracks().size(), 1);
            expectEquals (engine.getTopLevelTracks().size(), 1);

            auto* midi = engine.addMidiTrack();
            expect (midi != nullptr);
            expectEquals (engine.getTopLevelTracks().size(), 2);

            auto* folder = engine.addFolderTrack();
            expect (folder != nullptr);
            expectEquals (engine.getTopLevelTracks().size(), 3);

            engine.deleteTrack (folder);
            engine.deleteTrack (midi);
            engine.deleteTrack (audio);
            expect (engine.getTopLevelTracks().isEmpty());
            expect (engine.getAudioTracks().isEmpty());
        }

        beginTest ("volume and pan round-trip through the engine");
        {
            auto* track = engine.addAudioTrack();

            engine.setTrackVolumeDb (track, -6.0f);
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -6.0f, 0.1f);

            engine.setTrackVolumeDb (track, 0.0f);
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), 0.0f, 0.1f);

            engine.setTrackPan (track, -1.0f);
            expectWithinAbsoluteError (engine.getTrackPan (track), -1.0f, 0.01f);

            engine.setTrackPan (track, 0.5f);
            expectWithinAbsoluteError (engine.getTrackPan (track), 0.5f, 0.01f);

            engine.deleteTrack (track);
        }

        beginTest ("mute, solo and record-arm toggle per track");
        {
            auto* track = engine.addAudioTrack();

            expect (! track->isMuted (false));
            engine.toggleTrackMute (track);
            expect (track->isMuted (false));
            engine.toggleTrackMute (track);
            expect (! track->isMuted (false));

            expect (! track->isSolo (false));
            engine.toggleTrackSolo (track);
            expect (track->isSolo (false));
            engine.toggleTrackSolo (track);
            expect (! track->isSolo (false));

            expect (! engine.isTrackArmed (track));
            engine.setTrackArmed (track, true);
            expect (engine.isTrackArmed (track));
            engine.setTrackArmed (track, false);
            expect (! engine.isTrackArmed (track));

            engine.deleteTrack (track);
        }

        beginTest ("monitor mode round-trips and defaults to Auto");
        {
            auto* track = engine.addAudioTrack();

            expect (engine.getTrackMonitorMode (track) == AudioEngineManager::MonitorMode::Auto);

            engine.setTrackMonitorMode (track, AudioEngineManager::MonitorMode::On);
            expect (engine.getTrackMonitorMode (track) == AudioEngineManager::MonitorMode::On);

            engine.setTrackMonitorMode (track, AudioEngineManager::MonitorMode::Off);
            expect (engine.getTrackMonitorMode (track) == AudioEngineManager::MonitorMode::Off);

            engine.deleteTrack (track);
        }

        beginTest ("several tracks move together, in the order they had");
        {
            juce::Array<tracktion::Track*> t;
            for (auto* name : { "A", "B", "C", "D", "E" })
            {
                t.add (engine.addAudioTrack());
                t.getLast()->setName (name);
            }
            const auto order = [&]
            {
                juce::String s;
                for (auto* track : engine.getMixerTracks())
                    if (t.contains (track) || track->isFolderTrack())
                        s << (track->getParentFolderTrack() != nullptr ? "-" : "") << track->getName();
                return s;
            };
            auto& undo = engine.getUndoManager();
            engine.moveTracksAfter ({ t[3], t[0] }, t[4], nullptr);   // selected in another order
            expectEquals (order(), juce::String ("BCEAD"));
            undo.undo();
            expectEquals (order(), juce::String ("ABCDE"), "one undo step");
            undo.redo();
            undo.undo();
            engine.moveTracksAfter ({ t[1], t[2] }, t[2], nullptr);
            expectEquals (order(), juce::String ("ABCDE"), "dropped where they are");
            engine.moveTracksAfter ({ t[0], t[2] }, t[2], nullptr);
            expectEquals (order(), juce::String ("BACDE"), "dropped after one of themselves");
            undo.undo();

            auto* folder = engine.addFolderTrack();
            folder->setName ("F");
            engine.moveTracksAfter ({ t[1], t[3] }, nullptr, folder);
            expectEquals (order(), juce::String ("ACEF-B-D"));
            engine.moveTracksAfter ({ t[0], t[4] }, nullptr, folder);
            expectEquals (order(), juce::String ("CF-A-E-B-D"), "in front of those inside");
            engine.moveTracksAfter ({ folder, t[1] }, nullptr, folder);
            expectEquals (order(), juce::String ("CF-A-E-B-D"), "a folder does not go into itself");
            engine.moveTracksAfter ({ t[1], t[4] }, folder, nullptr);
            expectEquals (order(), juce::String ("CF-A-DEB"), "out of the folder");
            engine.moveTracksAfter ({ folder, t[0] }, t[1], nullptr);
            expectEquals (order(), juce::String ("CEBF-A-D"), "a folder brings its tracks");
            engine.deleteTracks ({ folder, t[1], t[2], t[4] });
        }

        beginTest ("folder mute cascades to child tracks");
        {
            auto* child = engine.addAudioTrack();

            juce::Array<tracktion::Track*> toGroup;
            toGroup.add (child);
            auto* folder = engine.groupTracks (toGroup);
            expect (folder != nullptr);

            // Aerion cascades by writing each child's own mute flag rather than
            // relying on Tracktion's mute-by-destination, so the child reads as
            // muted through isMuted(false) - which is what the Mixer and Timeline
            // actually draw. Pinning this keeps a refactor from silently
            // switching to destination semantics and changing what the UI shows.
            engine.toggleTrackMute (folder);
            expect (folder->isMuted (false));
            expect (child->isMuted (false));

            engine.toggleTrackMute (folder);
            expect (! folder->isMuted (false));
            expect (! child->isMuted (false));

            engine.deleteTrack (folder);
            engine.deleteTrack (child);
        }

        beginTest ("submix conversion toggles folder routing");
        {
            auto* folder = engine.addFolderTrack();
            expect (folder != nullptr);

            const bool wasSubmix = engine.isFolderSubmix (folder);

            engine.setFolderSubmix (folder, ! wasSubmix);
            expect (engine.isFolderSubmix (folder) == ! wasSubmix);

            engine.setFolderSubmix (folder, wasSubmix);
            expect (engine.isFolderSubmix (folder) == wasSubmix);

            engine.deleteTrack (folder);
        }

        beginTest ("tempo map inserts, edits and removes nodes");
        {
            const int initialTempos = engine.getNumTempos();
            expect (initialTempos >= 1); // the root tempo node always exists

            engine.insertTempoAtBeat (8.0, 140.0);
            expectEquals (engine.getNumTempos(), initialTempos + 1);

            const int inserted = engine.getNumTempos() - 1;
            expectWithinAbsoluteError (engine.getTempoBpm (inserted), 140.0, 0.01);
            expectWithinAbsoluteError (engine.getTempoStartBeat (inserted), 8.0, 0.01);

            engine.setTempoBpmAtIndex (inserted, 90.0);
            expectWithinAbsoluteError (engine.getTempoBpm (inserted), 90.0, 0.01);

            engine.moveTempoAtIndexToBeat (inserted, 16.0);
            expectWithinAbsoluteError (engine.getTempoStartBeat (inserted), 16.0, 0.01);

            engine.removeTempoAtIndex (inserted);
            expectEquals (engine.getNumTempos(), initialTempos);
        }

        beginTest ("time signature map inserts and removes changes");
        {
            const int initialSigs = engine.getNumTimeSigs();
            expect (initialSigs >= 1); // the root time signature always exists

            engine.setTimeSigAtBeat (8.0, 3, 4);
            expectEquals (engine.getNumTimeSigs(), initialSigs + 1);

            const int inserted = engine.getNumTimeSigs() - 1;
            expectEquals (engine.getTimeSigAtIndex (inserted), juce::String ("3/4"));

            engine.removeTimeSigAtIndex (inserted);
            expectEquals (engine.getNumTimeSigs(), initialSigs);
        }

        beginTest ("a fresh track is neither frozen nor freezing");
        {
            auto* track = engine.addAudioTrack();

            expect (! engine.isTrackFrozen (track));
            expect (! engine.isTrackFreezing (track));

            engine.deleteTrack (track);
        }

        beginTest ("faders above +6 dB keep their level in a saved project");
        {
            const juce::TemporaryFile project (".aerion");
            AudioEngineManager engine;
            auto* track = engine.addAudioTrack();
            engine.setTrackVolumeDb (track, 12.0f);
            engine.setTrackVolumeDb (engine.getMasterTrack(), 9.0f);
            const auto id = track->itemID.toString();
            engine.saveProject (project.getFile());
            engine.loadProject (project.getFile());
            auto* again = engine.findTrackById (id);
            expect (again != nullptr);
            for (auto [t, db] : { std::pair (again, 12.0f), std::pair (static_cast<tracktion::Track*> (engine.getMasterTrack()), 9.0f) })
            {
                expectWithinAbsoluteError (engine.getTrackVolumeDb (t), db, 0.05f);
                // As playback does, which cuts a value outside the range.
                auto* p = engine.getAutomationParam (t, AudioEngineManager::AutomationParamKind::Volume);
                expect (p->getValueRange().contains (p->getCurrentValue()));
            }
        }

        beginTest ("mix snapshots capture and restore fader state");
        {
            auto* track = engine.addAudioTrack();
            engine.setTrackVolumeDb (track, -3.0f);

            engine.saveMixSnapshot ("smoke");
            expect (engine.getMixSnapshotNames().contains ("smoke"));

            engine.setTrackVolumeDb (track, -18.0f);
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -18.0f, 0.1f);

            engine.recallMixSnapshot ("smoke");
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -3.0f, 0.1f);

            engine.deleteTrack (track);
        }

        beginTest ("transport option flags round-trip");
        {
            const bool loopWas = engine.isLooping();
            engine.toggleLoop();
            expect (engine.isLooping() == ! loopWas);
            engine.toggleLoop();
            expect (engine.isLooping() == loopWas);

            engine.setPunchEnabled (true);
            expect (engine.isPunchEnabled());
            engine.setPunchEnabled (false);
            expect (! engine.isPunchEnabled());

            engine.setLatencyCompensationEnabled (false);
            expect (! engine.isLatencyCompensationEnabled());
            engine.setLatencyCompensationEnabled (true);
            expect (engine.isLatencyCompensationEnabled());

            engine.setCountInMode (2);
            expectEquals (engine.getCountInBars(), 2);
            engine.setCountInMode (0);
            expectEquals (engine.getCountInBars(), 0);
        }

        beginTest ("the metronome click is not measured on the master bus (with an audio device)");
        if (! engine.areAudioDevicesConnected())
        {
            logMessage ("No audio device is open; skipped.");
        }
        else
        {
            // An empty project with the click at full level: the master meter
            // (and loudness, spectrum, correlation, fed from the same tap) stays silent.
            engine.setMetronomeVolumeDb (0.0f);
            engine.setMetronomeEnabled (true);
            engine.setTransportPosition (0.0);
            engine.play();
            juce::Thread::sleep (1500);   // three clicks at 120 BPM
            const float masterDb = engine.getTrackPeak (engine.getMasterTrack());
            engine.stop();
            engine.setMetronomeEnabled (false);
            expectLessThan (masterDb, -60.0f, "the click reached the master meter");
        }

        beginTest ("metronome settings round-trip");
        {
            engine.setMetronomeEnabled (true);
            expect (engine.isMetronomeEnabled());
            engine.setMetronomeEnabled (false);
            expect (! engine.isMetronomeEnabled());

            engine.setMetronomeVolumeDb (-12.0f);
            expectWithinAbsoluteError (engine.getMetronomeVolumeDb(), -12.0f, 0.1f);

            engine.setMetronomeAccentEnabled (true);
            expect (engine.isMetronomeAccentEnabled());
            engine.setMetronomeAccentEnabled (false);
            expect (! engine.isMetronomeAccentEnabled());

            engine.setMetronomeRecordingOnly (true);
            expect (engine.isMetronomeRecordingOnly());
            expect (engine.getEdit().clickTrackRecordingOnly.get());
            engine.setMetronomeRecordingOnly (false);
            expect (! engine.isMetronomeRecordingOnly());
        }

        beginTest ("click output: a missing pair falls back to the main output without marking the project changed");
        {
            const auto previous = engine.getClickOutput();
            const auto mainOut = tracktion::DeviceManager::getDefaultAudioOutDeviceName (false);

            expect (! engine.getClickOutputChoices().contains ("Aerion Test Output 99+100"));

            engine.markEditSaved();
            engine.setClickOutput ("Aerion Test Output 99+100");
            expectEquals (engine.getClickOutput(), juce::String ("Aerion Test Output 99+100"));
            expectEquals (engine.getEdit().getClickTrackDevice(), mainOut);
            expect (! engine.getEdit().hasChangedSinceSaved());

            engine.setClickOutput ({});
            expect (engine.getClickOutput().isEmpty());
            expectEquals (engine.getEdit().getClickTrackDevice(), mainOut);

            engine.setClickOutput (previous);
        }

        beginTest ("unfreeze restores trimmed audio from the clip snapshot");
        {
            const auto file = writeTestWav ("aerion_unfreeze_state.wav", 2.0);
            expect (file.existsAsFile());

            auto* track = engine.addAudioTrack();
            auto* clip = engine.insertAudioClipOnTrack (track, file, 1.25);
            expect (clip != nullptr);

            if (clip != nullptr)
            {
                clip->setName ("phrase");
                clip->setLength (tracktion::TimeDuration::fromSeconds (0.5), true);
                clip->setOffset (tracktion::TimeDuration::fromSeconds (0.35));
                clip->setFadeIn (tracktion::TimeDuration::fromSeconds (0.04));
                clip->setFadeOut (tracktion::TimeDuration::fromSeconds (0.06));

                const double start = clip->getPosition().getStart().inSeconds();
                const double length = clip->getPosition().getLength().inSeconds();
                const double offset = clip->getPosition().getOffset().inSeconds();

                juce::ValueTree preFreeze (IDs::preFreeze);
                auto cs = clipSnapshot (*clip, true);
                // Numeric fields deliberately disagree with the clip state. Restore
                // must prefer the state, otherwise a trimmed phrase comes back as a
                // different edit (or the whole source file).
                cs.setProperty ("offset", 9.0, nullptr);
                cs.setProperty ("fadeIn", 0.0, nullptr);
                cs.setProperty ("fadeOut", 0.0, nullptr);
                preFreeze.addChild (cs, -1, nullptr);

                clip->removeFromParent();
                installFrozenSnapshot (*track, preFreeze);
                engine.unfreezeTrack (track);

                expectEquals (track->getClips().size(), 1);
                if (track->getClips().size() == 1)
                {
                    auto* restored = dynamic_cast<tracktion::WaveAudioClip*> (track->getClips()[0]);
                    expect (restored != nullptr);
                    if (restored != nullptr)
                    {
                        expectEquals (restored->getName(), juce::String ("phrase"));
                        expectWithinAbsoluteError (restored->getPosition().getStart().inSeconds(), start, 0.02);
                        expectWithinAbsoluteError (restored->getPosition().getLength().inSeconds(), length, 0.02);
                        expectWithinAbsoluteError (restored->getPosition().getOffset().inSeconds(), offset, 0.02);
                        expectWithinAbsoluteError (restored->getFadeIn().inSeconds(), 0.04, 0.01);
                        expectWithinAbsoluteError (restored->getFadeOut().inSeconds(), 0.06, 0.01);
                        expect (restored->getPosition().getLength().inSeconds() < 1.0);
                    }
                }
            }

            engine.deleteTrack (track);
            file.deleteFile();
        }

        beginTest ("unfreeze of a legacy snapshot keeps length, offset and fades");
        {
            const auto file = writeTestWav ("aerion_unfreeze_legacy.wav", 2.0);
            expect (file.existsAsFile());

            auto* track = engine.addAudioTrack();
            auto* clip = engine.insertAudioClipOnTrack (track, file, 0.8);
            expect (clip != nullptr);

            if (clip != nullptr)
            {
                clip->setLength (tracktion::TimeDuration::fromSeconds (0.4), true);
                clip->setOffset (tracktion::TimeDuration::fromSeconds (0.22));
                clip->setFadeIn (tracktion::TimeDuration::fromSeconds (0.03));
                clip->setFadeOut (tracktion::TimeDuration::fromSeconds (0.05));

                const double start = clip->getPosition().getStart().inSeconds();
                auto cs = clipSnapshot (*clip, false);
                clip->removeFromParent();

                juce::ValueTree preFreeze (IDs::preFreeze);
                preFreeze.addChild (cs, -1, nullptr);
                installFrozenSnapshot (*track, preFreeze);
                engine.unfreezeTrack (track);

                expectEquals (track->getClips().size(), 1);
                if (track->getClips().size() == 1)
                {
                    auto* restored = dynamic_cast<tracktion::WaveAudioClip*> (track->getClips()[0]);
                    expect (restored != nullptr);
                    if (restored != nullptr)
                    {
                        expectWithinAbsoluteError (restored->getPosition().getStart().inSeconds(), start, 0.02);
                        expectWithinAbsoluteError (restored->getPosition().getLength().inSeconds(), 0.4, 0.02);
                        expectWithinAbsoluteError (restored->getPosition().getOffset().inSeconds(), 0.22, 0.02);
                        expectWithinAbsoluteError (restored->getFadeIn().inSeconds(), 0.03, 0.01);
                        expectWithinAbsoluteError (restored->getFadeOut().inSeconds(), 0.05, 0.01);
                    }
                }
            }

            engine.deleteTrack (track);
            file.deleteFile();
        }

        beginTest ("createNewProject clears the session back to empty");
        {
            engine.addAudioTrack();
            engine.addAudioTrack();
            expect (! engine.getAudioTracks().isEmpty());

            engine.createNewProject();

            expect (engine.getAudioTracks().isEmpty());
            expect (engine.getTopLevelTracks().isEmpty());
            expect (engine.getEdit().getMasterTrack() != nullptr);
        }

        beginTest ("a track's lane height is saved with the project");
        {
            auto* track = engine.addAudioTrack();
            expect (track != nullptr);
            track->state.setProperty (IDs::laneHeight, 140, nullptr);

            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("aerion_lane_height_test.aerion");
            engine.saveProject (file);
            engine.createNewProject();
            engine.loadProject (file);

            auto tracks = engine.getAudioTracks();
            expectEquals (tracks.size(), 1);
            if (! tracks.isEmpty())
                expectEquals ((int) tracks.getFirst()->state.getProperty (IDs::laneHeight, 0), 140);

            engine.createNewProject();
            file.deleteFile();
        }

        // With an automation curve the parameter follows the curve on every block,
        // so a fader move used to snap back at once. It now overrides the curve.
        beginTest ("moving an automated fader overrides its automation until re-enabled");
        {
            auto* track = engine.addAudioTrack();
            auto* vol = engine.getAutomationParam (track, AudioEngineManager::AutomationParamKind::Volume);
            expect (vol != nullptr);

            const float curveValue = std::exp ((-20.0f - 6.0f) / 20.0f); // -20 dB
            auto& curve = vol->getCurve();
            curve.addPoint (tracktion::TimePosition::fromSeconds (0.0), curveValue, 0.0f);
            curve.addPoint (tracktion::TimePosition::fromSeconds (10.0), curveValue, 0.0f);
            vol->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.0));
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -20.0f, 0.1f);
            expect (! engine.isTrackAutomationOverridden (track));

            engine.setTrackVolumeDb (track, -6.0f);
            vol->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.0)); // what playback does next
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -6.0f, 0.1f);
            expect (engine.isTrackAutomationOverridden (track));
            expectEquals (curve.getNumPoints(), 2, "the curve itself is kept");

            engine.reenableTrackAutomation (track);
            expect (! engine.isTrackAutomationOverridden (track));
            vol->updateToFollowCurve (tracktion::TimePosition::fromSeconds (1.0));
            expectWithinAbsoluteError (engine.getTrackVolumeDb (track), -20.0f, 0.1f);

            engine.deleteTrack (track);
        }

        beginTest ("a new MIDI track has no instrument until one is added");
        {
            auto* track = engine.addMidiTrack();
            expect (track != nullptr);
            expect (AudioEngineManager::getInsertDevices (track).isEmpty());
            expect (track->getLevelMeterPlugin() != nullptr);
            engine.deleteTrack (track);
        }

        // Plugins hand their settings to the Edit only when it is flushed (external
        // plugins call getStateInformation there). A plugin's window position takes
        // the same route, so it stands in for state changed inside a plugin's UI.
        beginTest ("saving a project flushes plugin state into the file");
        {
            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            auto plugin = engine.getEdit().getPluginCache()
                              .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            expect (plugin != nullptr);
            track->pluginList.insertPlugin (plugin, 0, nullptr);
            plugin->windowState->lastWindowBounds = juce::Rectangle<int> (123, 45, 300, 200);
            plugin = nullptr; // must not outlive its Edit

            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("aerion_plugin_flush_test.aerion");
            engine.saveProject (file);
            engine.createNewProject();
            engine.loadProject (file);

            int windowX = -1;
            if (auto tracks = engine.getAudioTracks(); ! tracks.isEmpty())
                for (auto* p : tracks.getFirst()->pluginList)
                    if (dynamic_cast<tracktion::ReverbPlugin*> (p) != nullptr)
                        windowX = p->state.getProperty (tracktion::IDs::windowX, -1);

            expectEquals (windowX, 123);

            engine.createNewProject();
            file.deleteFile();
        }

        beginTest ("every track and plugin parameter has an automation key that finds it again");
        {
            auto* track = engine.addAudioTrack();
            auto plugin = engine.getEdit().getPluginCache()
                              .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            track->pluginList.insertPlugin (plugin, 0, nullptr);

            using Kind = AudioEngineManager::AutomationParamKind;
            auto* volume = engine.getAutomationParam (track, Kind::Volume);
            expectEquals (engine.getAutomationParamKey (track, volume), juce::String (AudioEngineManager::kVolumeParamKey));
            expect (engine.findAutomationParam (track, AudioEngineManager::kPanParamKey)
                    == engine.getAutomationParam (track, Kind::Pan));
            expectEquals (engine.getAutomationParamName (track, AudioEngineManager::kVolumeParamKey), juce::String ("Volume"));

            // Groups: volume and pan first, then the reverb; the meter is left out.
            auto groups = engine.getAutomationParamGroups (track);
            expect (groups.size() >= 2);
            if (groups.size() >= 2)
            {
                expect (groups[0].name.isEmpty());
                expectEquals (groups[0].params.size(), 2);
                expectEquals (groups[1].name, plugin->getName());
            }
            for (auto& g : groups)
                for (auto* p : g.params)
                {
                    expect (dynamic_cast<tracktion::LevelMeterPlugin*> (p->getPlugin()) == nullptr);
                    expect (engine.findAutomationParam (track, engine.getAutomationParamKey (track, p)) == p);
                }

            auto* room = plugin->getAutomatableParameter (0).get();
            const auto roomKey = engine.getAutomationParamKey (track, room);
            expect (roomKey.startsWith (plugin->itemID.toString() + "/"));
            expect (engine.getAutomationParamName (track, roomKey).startsWith (plugin->getName() + ": "));

            expect (engine.getAutomatedParamKeys (track).isEmpty());
            room->getCurve().addPoint (tracktion::TimePosition::fromSeconds (1.0), 0.5f, 0.0f);
            expect (engine.getAutomatedParamKeys (track).contains (roomKey));

            // A removed plugin's key finds nothing.
            engine.removePlugin (plugin.get());
            plugin = nullptr;
            expect (engine.findAutomationParam (track, roomKey) == nullptr);
            expect (engine.findAutomationParam (track, "nonsense") == nullptr);
            engine.deleteTrack (track);
        }

        beginTest ("automation lanes and their curves are saved with the project");
        {
            auto* track = engine.addAudioTrack();
            auto plugin = engine.getEdit().getPluginCache()
                              .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            track->pluginList.insertPlugin (plugin, 0, nullptr);
            auto* room = plugin->getAutomatableParameter (0).get();
            const auto roomKey = engine.getAutomationParamKey (track, room);
            room->getCurve().addPoint (tracktion::TimePosition::fromSeconds (2.0), 0.25f, 0.0f);
            plugin = nullptr;

            AutomationLanes::add (*track, AudioEngineManager::kVolumeParamKey);
            AutomationLanes::add (*track, roomKey);
            AutomationLanes::add (*track, AudioEngineManager::kPanParamKey, 1);   // between the two
            AutomationLanes::setHeight (*track, 2, 120);
            expect (AutomationLanes::isShown (*track));

            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("aerion_automation_lanes_test.aerion");
            engine.saveProject (file);
            engine.createNewProject();
            engine.loadProject (file);

            auto tracks = engine.getAudioTracks();
            expectEquals (tracks.size(), 1);
            if (! tracks.isEmpty())
            {
                auto* reloaded = tracks.getFirst();
                auto lanes = AutomationLanes::get (*reloaded);
                expect (AutomationLanes::isShown (*reloaded));
                expectEquals ((int) lanes.size(), 3);
                if (lanes.size() == 3)
                {
                    expectEquals (lanes[0].param, juce::String (AudioEngineManager::kVolumeParamKey));
                    expectEquals (lanes[1].param, juce::String (AudioEngineManager::kPanParamKey));
                    expectEquals (lanes[2].param, roomKey);
                    expectEquals (lanes[0].height, AutomationLanes::kDefaultHeight);
                    expectEquals (lanes[2].height, 120);
                }

                auto* reloadedRoom = engine.findAutomationParam (reloaded, roomKey);
                expect (reloadedRoom != nullptr);
                if (reloadedRoom != nullptr)
                    expectEquals (reloadedRoom->getCurve().getNumPoints(), 1);

                // Hiding keeps the lanes; removing the last one hides them.
                AutomationLanes::setShown (*reloaded, false);
                expect (AutomationLanes::getVisible (*reloaded).empty());
                expectEquals ((int) AutomationLanes::get (*reloaded).size(), 3);
                AutomationLanes::setShown (*reloaded, true);
                for (int i = 2; i >= 0; --i)
                    AutomationLanes::remove (*reloaded, i);
                expect (! AutomationLanes::isShown (*reloaded));
            }

            engine.createNewProject();
            file.deleteFile();
        }

        // The master's inserts used to be unreachable once added.
        beginTest ("a plugin on the master can be removed");
        {
            auto* master = engine.getEdit().getMasterTrack();
            auto plugin = engine.getEdit().getPluginCache()
                              .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            master->pluginList.insertPlugin (plugin, master->pluginList.size(), nullptr);
            expect (master->pluginList.indexOf (plugin.get()) >= 0);

            engine.removePlugin (plugin.get());
            expect (master->pluginList.indexOf (plugin.get()) < 0);
            plugin = nullptr;
        }

        beginTest ("clip gain, reverse and normalise survive save and reload");
        {
            const auto file = writeTestWav ("aerion_clip_processing.wav", 1.0, 0.5f);
            auto* track = engine.addAudioTrack();
            auto* clip = engine.insertAudioClipOnTrack (track, file, 0.0);
            expect (clip != nullptr);

            if (clip != nullptr)
            {
                expectWithinAbsoluteError (engine.measureClipPeak (*clip), 0.5f, 0.01f);
                expect (engine.normaliseClip (*clip));
                const float expectedDb = AudioEngineManager::kNormaliseTargetDb - juce::Decibels::gainToDecibels (0.5f);
                expectWithinAbsoluteError (clip->getGainDB(), expectedDb, 0.1f);

                clip->setIsReversed (true);

                auto project = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("aerion_clip_processing.aerion");
                engine.saveProject (project);
                engine.createNewProject();
                engine.loadProject (project);

                auto* reloaded = engine.getAudioTracks().isEmpty() ? nullptr
                               : dynamic_cast<tracktion::WaveAudioClip*> (engine.getAudioTracks().getFirst()->getClips().getFirst());
                expect (reloaded != nullptr);
                if (reloaded != nullptr)
                {
                    expectWithinAbsoluteError (reloaded->getGainDB(), expectedDb, 0.1f);
                    expect (reloaded->getIsReversed());
                }

                engine.createNewProject();
                project.deleteFile();
            }
            else
            {
                engine.deleteTrack (track);
            }
            file.deleteFile();
        }

        beginTest ("normalising a silent clip changes nothing");
        {
            const auto file = writeTestWav ("aerion_clip_silent.wav", 0.5);
            auto* track = engine.addAudioTrack();
            if (auto* clip = engine.insertAudioClipOnTrack (track, file, 0.0))
            {
                expect (! engine.normaliseClip (*clip));
                expectWithinAbsoluteError (clip->getGainDB(), 0.0f, 0.001f);
            }
            engine.deleteTrack (track);
            file.deleteFile();
        }

        beginTest ("a sidechain source is offered, set and saved with the project");
        {
            auto* target = engine.addAudioTrack();
            auto* source = engine.addAudioTrack();
            source->setName ("Kick");

            auto plugin = engine.getEdit().getPluginCache()
                              .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            target->pluginList.insertPlugin (plugin, 0, nullptr);

            auto candidates = engine.getSidechainSourceCandidates (*plugin);
            expect (candidates.contains (source));
            expect (! candidates.contains (target));

            engine.setPluginSidechainSource (*plugin, source);
            const auto sourceID = source->itemID;
            expect (plugin->getSidechainSourceID() == sourceID);
            plugin = nullptr;

            auto project = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("aerion_sidechain_test.aerion");
            engine.saveProject (project);
            engine.createNewProject();
            engine.loadProject (project);

            bool found = false;
            for (auto* t : engine.getAudioTracks())
                for (auto* p : t->pluginList)
                    if (dynamic_cast<tracktion::ReverbPlugin*> (p) != nullptr)
                        found = p->getSidechainSourceID() == sourceID;
            expect (found);

            if (auto* p = engine.getAudioTracks().isEmpty() ? nullptr : engine.getAudioTracks().getFirst()->pluginList.getPluginsOfType<tracktion::ReverbPlugin>().getFirst())
            {
                engine.setPluginSidechainSource (*p, nullptr);
                expect (! p->getSidechainSourceID().isValid());
            }

            engine.createNewProject();
            project.deleteFile();
        }

        beginTest ("a template keeps tracks and plugins, and drops clips unless asked");
        {
            const auto wav = writeTestWav ("aerion_template_clip.wav", 0.5, 0.25f);
            auto* track = engine.addAudioTrack();
            track->setName ("Vocals");
            engine.insertAudioClipOnTrack (track, wav, 0.0);

            const juce::String name = "Aerion smoke test template " + juce::String (juce::Random::getSystemRandom().nextInt());
            const auto withClips = engine.saveProjectAsTemplate (name, nullptr, true);
            expect (withClips.existsAsFile());
            expect (engine.getProjectTemplates().contains (withClips));

            engine.createNewProject();
            engine.loadProject (withClips);
            if (! engine.getAudioTracks().isEmpty())
                expectEquals (engine.getAudioTracks().getFirst()->getClips().size(), 1);

            // Same name again replaces it, this time without the clips.
            const auto withoutClips = engine.saveProjectAsTemplate (name, nullptr, false);
            expect (withoutClips == withClips);
            engine.createNewProject();
            engine.loadProject (withoutClips);
            expectEquals (engine.getAudioTracks().size(), 1);
            if (! engine.getAudioTracks().isEmpty())
            {
                expectEquals (engine.getAudioTracks().getFirst()->getName(), juce::String ("Vocals"));
                expect (engine.getAudioTracks().getFirst()->getClips().isEmpty());
            }

            expect (engine.saveProjectAsTemplate ("   ", nullptr, false) == juce::File());

            engine.createNewProject();
            withoutClips.deleteFile();
            wav.deleteFile();
        }

        beginTest ("a track template keeps plugins and sends and inserts with new IDs");
        {
            const auto wav = writeTestWav ("aerion_track_template_clip.wav", 0.5, 0.25f);
            auto* track = engine.addAudioTrack();
            track->setName ("Lead Vox");
            track->pluginList.insertPlugin (engine.getEdit().getPluginCache()
                                                .createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {}), 0, nullptr);
            engine.addSendToNewBus (track);
            engine.insertAudioClipOnTrack (track, wav, 0.0);

            // A sidechain from a track outside the template is dropped.
            auto* kick = engine.addAudioTrack();
            if (auto* reverb = track->pluginList.getPluginsOfType<tracktion::ReverbPlugin>().getFirst())
            {
                engine.setPluginSidechainSource (*reverb, kick);
                // An automation lane on a reverb parameter follows the plugin's new ID.
                AutomationLanes::add (*track, engine.getAutomationParamKey (track, reverb->getAutomatableParameter (0).get()));
            }

            const juce::String name = "Aerion smoke test track template " + juce::String (juce::Random::getSystemRandom().nextInt());
            const auto file = engine.saveTrackAsTemplate (track, name, false);
            expect (file.existsAsFile());
            expect (engine.getTrackTemplates().contains (file));
            expect (engine.saveTrackAsTemplate (track, "  ", false) == juce::File());
            expect (engine.saveTrackAsTemplate (engine.getMasterTrack(), name, false) == juce::File());

            engine.createNewProject();
            auto* first  = engine.insertTrackTemplate (file);
            auto* second = engine.insertTrackTemplate (file);
            expect (first != nullptr && second != nullptr);

            if (first != nullptr && second != nullptr)
            {
                expect (first->itemID != second->itemID);
                expectEquals (first->getName(), juce::String ("Lead Vox"));

                auto* at = dynamic_cast<tracktion::AudioTrack*> (first);
                expect (at != nullptr && at->getClips().isEmpty());

                auto reverbs = first->pluginList.getPluginsOfType<tracktion::ReverbPlugin>();
                expectEquals (reverbs.size(), 1);
                if (! reverbs.isEmpty())
                    expect (! reverbs.getFirst()->getSidechainSourceID().isValid());
                expect (! first->pluginList.getPluginsOfType<tracktion::AuxSendPlugin>().isEmpty());

                auto otherReverbs = second->pluginList.getPluginsOfType<tracktion::ReverbPlugin>();
                if (! reverbs.isEmpty() && ! otherReverbs.isEmpty())
                    expect (reverbs.getFirst()->itemID != otherReverbs.getFirst()->itemID);

                for (auto* inserted : { first, second })
                {
                    auto lanes = AutomationLanes::get (*inserted);
                    expectEquals ((int) lanes.size(), 1);
                    if (! lanes.empty())
                    {
                        auto* p = engine.findAutomationParam (inserted, lanes[0].param);
                        expect (p != nullptr && p->getTrack() == inserted);
                    }
                }
            }

            engine.createNewProject();
            file.deleteFile();
            wav.deleteFile();
        }

        beginTest ("a duplicated track has clips, plugins and automation of its own");
        {
            engine.createNewProject();
            auto* lead = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            auto* after = engine.addAudioTrack();
            lead->setName ("Lead");
            after->setName ("Lead 2");   // taken
            auto clip = lead->insertMIDIClip ("Riff", { tracktion::TimePosition::fromSeconds (1.0), tracktion::TimePosition::fromSeconds (3.0) }, nullptr);
            clip->getSequence().addNote (64, tracktion::BeatPosition::fromBeats (1.0), tracktion::BeatDuration::fromBeats (1.0), 90, 0, nullptr);
            tracktion::Plugin::Ptr reverb = engine.getEdit().getPluginCache().createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
            lead->pluginList.insertPlugin (reverb, 0, nullptr);
            dynamic_cast<tracktion::ReverbPlugin&> (*reverb).setRoomSize (0.8f);
            auto* volume = engine.getAutomationParam (lead, AudioEngineManager::AutomationParamKind::Volume);
            volume->getCurve().addPoint (tracktion::TimePosition::fromSeconds (2.0), 0.3f, 0.0f);

            const auto made = engine.duplicateTracks ({ lead });
            auto* copy = made.isEmpty() ? nullptr : dynamic_cast<tracktion::AudioTrack*> (made.getFirst());
            expect (copy != nullptr);
            if (copy != nullptr)
            {
                expectEquals (copy->getName(), juce::String ("Lead 3"));
                expect (copy->itemID != lead->itemID);
                const auto all = tracktion::getAudioTracks (engine.getEdit());
                expectEquals (all.indexOf (copy), all.indexOf (lead) + 1);
                auto* other = dynamic_cast<tracktion::MidiClip*> (copy->getClips().getFirst());
                expect (other != nullptr && other->itemID != clip->itemID && other->getSequence().getNumNotes() == 1);
                if (other != nullptr)
                {
                    other->getSequence().removeAllNotes (nullptr);
                    expectEquals (clip->getSequence().getNumNotes(), 1);   // not shared
                }
                const auto reverbs = copy->pluginList.getPluginsOfType<tracktion::ReverbPlugin>();
                expect (reverbs.size() == 1 && reverbs.getFirst() != reverb.get());
                if (! reverbs.isEmpty())
                    expectWithinAbsoluteError (reverbs.getFirst()->getRoomSize(), 0.8f, 0.01f);
                auto* itsVolume = engine.getAutomationParam (copy, AudioEngineManager::AutomationParamKind::Volume);
                expect (itsVolume != volume && itsVolume->getCurve().getNumPoints() == 1);
            }
            engine.getUndoManager().undo();
            expect (engine.getEdit().state.getChildWithProperty (tracktion::IDs::name, "Lead 3") == juce::ValueTree());

            // A folder brings its tracks, once, also when they are selected too.
            auto* folder = engine.groupTracks ({ lead, after });
            const auto both = engine.duplicateTracks ({ folder, lead });
            expectEquals (both.size(), 1);
            if (! both.isEmpty())
                expectEquals (both.getFirst()->getAllSubTracks (false).size(), 2);

            expect (! engine.canDuplicateTrack (engine.getMasterTrack()) && engine.duplicateTracks ({ engine.getMasterTrack() }).isEmpty());
            lead->state.setProperty (tracktion::IDs::frozen, true, nullptr);
            expect (! engine.canDuplicateTrack (lead) && ! engine.canDuplicateTrack (folder));
            clip = nullptr;   // they must not outlive their project
            reverb = nullptr;
            engine.createNewProject();
        }

        beginTest ("a folder track template brings its sub-tracks");
        {
            auto* a = engine.addAudioTrack();
            auto* b = engine.addAudioTrack();
            a->setName ("Kick");
            b->setName ("Snare");
            auto* folder = engine.groupTracks ({ a, b });
            expect (folder != nullptr);
            if (folder != nullptr)
                folder->setName ("Drums");

            const juce::String name = "Aerion smoke test folder template " + juce::String (juce::Random::getSystemRandom().nextInt());
            const auto file = engine.saveTrackAsTemplate (folder, name, false);
            expect (file.existsAsFile());

            engine.createNewProject();
            auto* inserted = dynamic_cast<tracktion::FolderTrack*> (engine.insertTrackTemplate (file));
            expect (inserted != nullptr);
            if (inserted != nullptr)
            {
                expectEquals (inserted->getName(), juce::String ("Drums"));
                expectEquals (inserted->getAllSubTracks (false).size(), 2);
            }

            engine.createNewProject();
            file.deleteFile();
        }

        beginTest ("MIDI learn marks the parameter, and a mapping drives it, saves and clears");
        {
            using Kind = AudioEngineManager::AutomationParamKind;
            auto* track = engine.addAudioTrack();
            auto* volume = engine.getAutomationParam (track, Kind::Volume);
            expect (volume != nullptr);

            if (volume != nullptr)
            {
                engine.learnParameter (*volume);
                expect (engine.isMidiLearnActive());
                expect (engine.getEdit().getParameterChangeHandler().getPendingParam (false).get() == volume);
                engine.setMidiLearnActive (false);
                expect (! engine.isMidiLearnActive());
                expect (! engine.getEdit().getParameterChangeHandler().isParameterPending());

                // What a learnt mapping looks like in the Edit: CC 7 on channel 1.
                constexpr int cc7 = 0x10000 + 7;
                juce::ValueTree mappings (tracktion::IDs::CONTROLLERMAPPINGS);
                mappings.appendChild (tracktion::createValueTree (tracktion::IDs::MAP,
                                                                  tracktion::IDs::id, cc7,
                                                                  tracktion::IDs::channel, 1,
                                                                  tracktion::IDs::param, volume->getFullName(),
                                                                  tracktion::IDs::pluginID, volume->getOwnerID().toString()), nullptr);
                engine.getEdit().state.appendChild (mappings, nullptr);
                engine.getEdit().getParameterControlMappings().loadFromEdit();

                expectEquals (engine.getMidiMappingText (volume), juce::String (juce::CharPointer_UTF8 ("CC 7 \xc2\xb7 Ch 1")));
                expectEquals (engine.getMidiMappings().size(), 1);

                engine.getEdit().getParameterControlMappings().sendChange (cc7, 0.25f, 1);
                expectWithinAbsoluteError (volume->getCurrentNormalisedValue(), 0.25f, 0.01f);

                const auto trackID = track->itemID;
                auto project = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("aerion_midi_learn_test.aerion");
                engine.saveProject (project);
                engine.createNewProject();
                engine.loadProject (project);

                auto* reloaded = engine.getAutomationParam (tracktion::findTrackForID (engine.getEdit(), trackID), Kind::Volume);
                expect (reloaded != nullptr && engine.getMidiMappingText (reloaded).isNotEmpty());

                engine.clearMidiMapping (reloaded);
                expect (engine.getMidiMappingText (reloaded).isEmpty());
                expect (engine.getMidiMappings().isEmpty());

                engine.createNewProject();
                project.deleteFile();
            }
        }

        beginTest ("a plugin list that took in its own file loses those lines and keeps the real failures");
        {
            juce::KnownPluginList list;
            const juce::StringArray real { "C:\\Program Files\\Common Files\\VST3\\Broken & Co.vst3", "C:\\VST3\\Bad.vst3", "AudioUnit:Effects/aufx,abcd,Test" };
            list.addToBlacklist (real[1]);
            list.addToBlacklist (real[2]);
            if (auto xml = list.createXml())
                for (auto& line : juce::StringArray::fromLines (xml->toString()))
                    if (line.isNotEmpty()) list.addToBlacklist (line);
            list.addToBlacklist ("          version=\"1\" file=\"aerion:bass\"");
            expect (list.getBlacklistedFiles().size() > 5);
            expect (PluginListCleanup::run (list) > 3);
            expect (list.getBlacklistedFiles() == juce::StringArray (real[1], real[2]));
            expectEquals (PluginListCleanup::run (list), 0);

            // A file name may have an ampersand in it.
            list.addToBlacklist (real[0]);
            expectEquals (PluginListCleanup::run (list), 0);
        }

        beginTest ("default MIDI mappings are saved from a project and added to new projects and tracks");
        {
            using Kind = AudioEngineManager::AutomationParamKind;
            auto* settings = engine.getUserSettings();
            expect (settings != nullptr);

            // These tests share the user's settings file: keep what is there.
            auto previous = settings->getXmlValue (AudioEngineManager::kDefaultMidiMappingsKey);

            auto addMapping = [&engine] (tracktion::AutomatableParameter& p, int controller)
            {
                auto state = engine.getEdit().state.getOrCreateChildWithName (tracktion::IDs::CONTROLLERMAPPINGS, nullptr);
                state.appendChild (tracktion::createValueTree (tracktion::IDs::MAP,
                                                               tracktion::IDs::id, controller,
                                                               tracktion::IDs::channel, 1,
                                                               tracktion::IDs::param, p.getFullName(),
                                                               tracktion::IDs::pluginID, p.getOwnerID().toString()), nullptr);
                engine.getEdit().getParameterControlMappings().loadFromEdit();
            };

            engine.createNewProject();
            auto* first = engine.addAudioTrack();
            auto* masterVolume = engine.getAutomationParam (engine.getMasterTrack(), Kind::Volume);
            auto* trackPan     = engine.getAutomationParam (first, Kind::Pan);
            expect (masterVolume != nullptr && trackPan != nullptr);

            if (masterVolume != nullptr && trackPan != nullptr)
            {
                addMapping (*masterVolume, 0x10000 + 7);
                addMapping (*trackPan, 0x10000 + 10);
                // A plugin parameter is per project only.
                auto reverb = engine.getEdit().getPluginCache().createNewPlugin (tracktion::ReverbPlugin::xmlTypeName, {});
                first->pluginList.insertPlugin (reverb, 0, nullptr);
                if (auto p = reverb->getAutomatableParameter (0))
                    addMapping (*p, 0x10000 + 20);

                const auto saved = engine.saveMidiMappingsAsDefault();
                expectEquals (saved.saved, 2);
                expectEquals (saved.skipped, 1);
                expectEquals (engine.getNumDefaultMidiMappings(), 2);
                reverb = nullptr;

                // A new project gets the master mapping, its first new track the pan mapping.
                engine.createNewProject();
                expect (engine.getMidiMappingText (engine.getAutomationParam (engine.getMasterTrack(), Kind::Volume)).isNotEmpty());
                auto* newTrack = engine.addAudioTrack();
                expect (engine.getMidiMappingText (engine.getAutomationParam (newTrack, Kind::Pan)).isNotEmpty());
                expect (engine.getMidiMappingText (engine.getAutomationParam (newTrack, Kind::Volume)).isEmpty());
                // The second track has no default.
                auto* second = engine.addAudioTrack();
                expect (engine.getMidiMappingText (engine.getAutomationParam (second, Kind::Pan)).isEmpty());

                engine.clearDefaultMidiMappings();
                expectEquals (engine.getNumDefaultMidiMappings(), 0);
                engine.createNewProject();
                expect (engine.getMidiMappingText (engine.getAutomationParam (engine.getMasterTrack(), Kind::Volume)).isEmpty());
            }

            if (previous != nullptr)
                settings->setValue (AudioEngineManager::kDefaultMidiMappingsKey, previous.get());
            else
                settings->removeValue (AudioEngineManager::kDefaultMidiMappingsKey);
            settings->saveIfNeeded();
            engine.createNewProject();
        }

        // Quitting during a plugin scan ends the scanner child process, which also
        // lets a scan that waits on it stop.
        beginTest ("ending child processes ends a running child");
        {
            juce::ChildProcess child;
           #if JUCE_WINDOWS
            const juce::String program = "ping.exe";
            const bool started = child.start (juce::StringArray { program, "-n", "60", "127.0.0.1" }, 0);
           #else
            const juce::String program = "sleep";
            const bool started = child.start (juce::StringArray { "/bin/sleep", "60" }, 0);
           #endif
            expect (started);

            if (started)
            {
                expect (child.isRunning());
                ScannerProcesses::endChildren (program);
                expect (child.waitForProcessToFinish (5000), "the child was still running");
            }
        }

        beginTest ("thinning keeps a curve's shape with fewer points, and clearing empties it");
        {
            using Kind = AudioEngineManager::AutomationParamKind;
            auto* track = engine.addAudioTrack();
            auto* pan = engine.getAutomationParam (track, Kind::Pan);
            auto& curve = pan->getCurve();

            // A straight ramp of 41 points, then a sharp corner and a level stretch.
            for (int i = 0; i <= 40; ++i)
                curve.addPoint (tracktion::TimePosition::fromSeconds (i * 0.1), -1.0f + i * 0.05f, 0.0f);
            curve.addPoint (tracktion::TimePosition::fromSeconds (4.5), -0.5f, 0.0f);
            for (int i = 0; i < 10; ++i)
                curve.addPoint (tracktion::TimePosition::fromSeconds (5.0 + i * 0.2), -0.5f, 0.0f);

            const int before = curve.getNumPoints();
            const auto valueAt = [&] (double s) { return curve.getValueAt (tracktion::TimePosition::fromSeconds (s)); };
            const float atRamp = valueAt (1.25), atCorner = valueAt (4.5), atLevel = valueAt (6.0);

            const int removed = engine.thinAutomation (*pan);
            expectEquals (curve.getNumPoints(), before - removed);
            expectEquals (curve.getNumPoints(), 4);   // ramp start and end, the corner, the level's end
            expectWithinAbsoluteError (valueAt (1.25), atRamp, 0.01f);
            expectWithinAbsoluteError (valueAt (4.5), atCorner, 0.01f);
            expectWithinAbsoluteError (valueAt (6.0), atLevel, 0.01f);
            expectEquals (engine.thinAutomation (*pan), 0);

            engine.clearAutomation (*pan);
            expectEquals (curve.getNumPoints(), 0);
            engine.deleteTrack (track);
        }

        beginTest ("moving a clip's automation follows it in time and to another track");
        {
            using Kind = AudioEngineManager::AutomationParamKind;
            auto* a = engine.addAudioTrack();
            auto* b = engine.addAudioTrack();
            auto* volA = engine.getAutomationParam (a, Kind::Volume);
            auto* volB = engine.getAutomationParam (b, Kind::Volume);
            const auto at = [] (double s) { return tracktion::TimePosition::fromSeconds (s); };

            // A bump under a clip from 2 to 4 s.
            auto& curve = volA->getCurve();
            curve.addPoint (at (0.0), 0.5f, 0.0f);
            curve.addPoint (at (2.0), 0.5f, 0.0f);
            curve.addPoint (at (3.0), 0.9f, 0.0f);
            curve.addPoint (at (4.0), 0.5f, 0.0f);
            curve.addPoint (at (8.0), 0.5f, 0.0f);

            const tracktion::TimeRange clip (at (2.0), at (4.0));
            engine.moveClipAutomation (*a, clip, *a, tracktion::TimeDuration::fromSeconds (3.0));
            expectWithinAbsoluteError (curve.getValueAt (at (6.0)), 0.9f, 0.01f);   // the bump, 3 s later
            expectWithinAbsoluteError (curve.getValueAt (at (3.0)), 0.5f, 0.01f);   // gone from where it was

            const tracktion::TimeRange moved (at (5.0), at (7.0));
            engine.moveClipAutomation (*a, moved, *b, {});
            expectWithinAbsoluteError (volB->getCurve().getValueAt (at (6.0)), 0.9f, 0.01f);
            expectWithinAbsoluteError (curve.getValueAt (at (6.0)), 0.5f, 0.01f);

            engine.deleteTrack (a);
            engine.deleteTrack (b);
        }

        beginTest ("a track's automation mode is saved with the project, and Read is the default");
        {
            using Mode = tracktion::AutomationMode;
            auto* track = engine.addAudioTrack();
            expect (engine.getTrackAutomationMode (track) == Mode::read);
            expect (engine.getEdit().getAutomationRecordManager().isWritingAutomation());
            engine.setTrackAutomationMode (track, Mode::latch);

            auto file = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("aerion_automation_mode_test.aerion");
            engine.saveProject (file);
            engine.createNewProject();
            engine.loadProject (file);

            auto tracks = engine.getAudioTracks();
            expectEquals (tracks.size(), 1);
            if (! tracks.isEmpty())
                expect (engine.getTrackAutomationMode (tracks.getFirst()) == Mode::latch);
            expect (engine.getEdit().getAutomationRecordManager().isWritingAutomation());
            expectEquals (AudioEngineManager::automationModeName (Mode::write), juce::String ("Write"));

            engine.createNewProject();
            file.deleteFile();
        }

        // Last: plays the Edit through Tracktion's hosted audio interface (no
        // hardware), pulling blocks by hand. The recorder's 10 Hz flush timer
        // never fires without a message loop; ending a pass flushes it.
        beginTest ("Touch, Read and Write record fader moves while playing");
        {
            using Mode = tracktion::AutomationMode;
            using Kind = AudioEngineManager::AutomationParamKind;
            auto& edit = engine.getEdit();
            auto& arm = edit.getAutomationRecordManager();
            auto* track = engine.addAudioTrack();
            auto* vol = engine.getAutomationParam (track, Kind::Volume);
            auto* pan = engine.getAutomationParam (track, Kind::Pan);

            auto& io = edit.engine.getDeviceManager().getHostedAudioDeviceInterface();
            tracktion::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = 48000.0;
            params.blockSize = 512;
            params.inputChannels = 0;
            params.outputChannels = 2;
            io.initialise (params);
            io.prepareToPlay (params.sampleRate, params.blockSize);
            edit.engine.getDeviceManager().dispatchPendingUpdates();

            juce::AudioBuffer<float> buffer (2, params.blockSize);
            juce::MidiBuffer midi;
            auto process = [&] (int blocks)
            {
                for (int i = 0; i < blocks; ++i)
                {
                    buffer.clear();
                    io.processBlock (buffer, midi);
                }
            };

            auto& transport = edit.getTransport();
            auto startPlaying = [&]
            {
                transport.setPosition (tracktion::TimePosition());
                transport.ensureContextAllocated (true);
                transport.play (false);
                process (10);
            };

            startPlaying();
            expect (transport.isPlaying());

            // Touch: written while held, not after release.
            engine.setTrackAutomationMode (track, Mode::touch);
            engine.beginTrackParamGesture (track, Kind::Volume);
            engine.setTrackVolumeDb (track, -12.0f);
            process (20);
            engine.setTrackVolumeDb (track, -6.0f);
            process (20);
            engine.endTrackParamGesture (track, Kind::Volume);
            expect (vol->getCurve().getNumPoints() > 0, "Touch wrote nothing");
            expect (! arm.isParameterRecording (vol), "Touch kept writing after release");
            expect (! vol->getCurve().bypass.get());

            // Read: a move overrides, nothing is written.
            engine.setTrackAutomationMode (track, Mode::read);
            engine.setTrackPan (track, 0.5f);
            process (10);
            expectEquals (pan->getCurve().getNumPoints(), 0);
            expect (! arm.isParameterRecording (pan));

            // Write: the lanes are written from the start of playback, untouched.
            transport.stop (false, true);
            arm.punchOut (false);
            AutomationLanes::add (*track, AudioEngineManager::kPanParamKey);
            engine.setTrackAutomationMode (track, Mode::write);
            startPlaying();
            engine.startWriteModePasses();
            process (30);
            expect (arm.isParameterRecording (pan), "Write did not start on the pan lane");
            arm.punchOut (false);
            expect (pan->getCurve().getNumPoints() > 0, "Write wrote nothing");

            // Read ends the pass of its own track; another track's goes on.
            transport.stop (false, true);
            auto* other = engine.addAudioTrack();
            auto* otherPan = engine.getAutomationParam (other, Kind::Pan);
            AutomationLanes::add (*other, AudioEngineManager::kPanParamKey);
            engine.setTrackAutomationMode (other, Mode::write);
            startPlaying();
            engine.startWriteModePasses();
            process (20);
            expect (arm.isParameterRecording (pan) && arm.isParameterRecording (otherPan), "both tracks write");
            engine.setTrackAutomationMode (track, Mode::read);
            expect (! arm.isParameterRecording (pan), "Read did not end its track's pass");
            expect (arm.isParameterRecording (otherPan), "Read ended another track's pass");
            process (20);
            expect (arm.isParameterRecording (otherPan));
            arm.punchOut (false);
            expect (otherPan->getCurve().getNumPoints() > 0, "the other track wrote nothing");

            transport.stop (false, true);
            transport.freePlaybackContext();
            removeHostedAudio (edit.engine.getDeviceManager());
            expect (! engine.hasAudioDevice(), "a removed test device must not stay open");
            engine.deleteTrack (track);
        }

        beginTest ("copy, cut, paste and duplicate clips across tracks with automation and undo");
        {
            AudioEngineManager engine;
            const bool savedFollow = engine.isAutomationFollowingClips();
            const auto wav = writeTestWav ("aerion_clip_clipboard.wav", 3.0, 0.4f);

            auto* t1 = engine.addAudioTrack();
            auto* t2 = engine.addMidiTrack();
            expect (t1 != nullptr && t2 != nullptr);

            auto* wave = engine.insertAudioClipOnTrack (t1, wav, 1.0);
            expect (wave != nullptr);
            wave->setLength (tracktion::TimeDuration::fromSeconds (2.0), true);
            wave->setGainDB (-4.5f);
            wave->setFadeIn (tracktion::TimeDuration::fromSeconds (0.2));
            wave->setIsReversed (true);

            auto midiPtr = t2->insertMIDIClip ("Lead", tracktion::TimeRange (tracktion::TimePosition::fromSeconds (2.0),
                                                                             tracktion::TimePosition::fromSeconds (4.0)), nullptr);
            expect (midiPtr != nullptr);
            midiPtr->getSequence().addNote (64, tracktion::BeatPosition::fromBeats (0.5),
                                            tracktion::BeatDuration::fromBeats (1.0), 100, 0, nullptr);

            auto* vol1 = engine.getAutomationParam (t1, AudioEngineManager::AutomationParamKind::Volume);
            expect (vol1 != nullptr);
            vol1->getCurve().addPoint (tracktion::TimePosition::fromSeconds (0.0), 0.2f, 0.0f);
            vol1->getCurve().addPoint (tracktion::TimePosition::fromSeconds (1.1), 0.2f, 0.0f);
            vol1->getCurve().addPoint (tracktion::TimePosition::fromSeconds (2.0), 0.85f, 0.0f);
            vol1->getCurve().addPoint (tracktion::TimePosition::fromSeconds (2.9), 0.2f, 0.0f);
            vol1->getCurve().addPoint (tracktion::TimePosition::fromSeconds (4.0), 0.2f, 0.0f);

            engine.setAutomationFollowsClips (true);

            // Copy across two tracks and paste onto t2 at 5.0 s (auto-creates a third track for the second clip).
            expect (engine.copyClips ({ wave, midiPtr.get() }));
            expect (engine.hasCopiedClips());

            const auto pasted = engine.pasteClips (t2, 5.0);
            expectEquals (pasted.size(), 2);
            expect (engine.getAudioTracks().size() >= 3);

            auto* pastedWave = dynamic_cast<tracktion::WaveAudioClip*> (pasted[0]);
            auto* pastedMidi = dynamic_cast<tracktion::MidiClip*> (pasted[1]);
            expect (pastedWave != nullptr && pastedMidi != nullptr);
            if (pastedWave != nullptr && pastedMidi != nullptr)
            {
                expect (pastedWave->itemID != wave->itemID);
                expect (pastedWave->getTrack() == t2);
                expectWithinAbsoluteError (pastedWave->getPosition().getStart().inSeconds(), 5.0, 1.0e-3);
                expectWithinAbsoluteError (pastedWave->getPosition().getLength().inSeconds(), 2.0, 1.0e-3);
                expectWithinAbsoluteError (pastedWave->getGainDB(), -4.5f, 1.0e-3f);
                expectWithinAbsoluteError (pastedWave->getFadeIn().inSeconds(), 0.2, 1.0e-3);
                expect (pastedWave->getIsReversed());

                auto* vol2 = engine.getAutomationParam (t2, AudioEngineManager::AutomationParamKind::Volume);
                expect (vol2 != nullptr && vol2->getCurve().getNumPoints() > 0);
                if (vol2 != nullptr)
                    expectWithinAbsoluteError (vol2->getCurve().getValueAt (tracktion::TimePosition::fromSeconds (6.0)), 0.85f, 0.05f);

                expect (pastedMidi->itemID != midiPtr->itemID);
                expect (pastedMidi->getTrack() == engine.getAudioTracks()[2]);
                expectWithinAbsoluteError (pastedMidi->getPosition().getStart().inSeconds(), 6.0, 1.0e-3);
                expectEquals (pastedMidi->getSequence().getNotes().size(), 1);
                if (! pastedMidi->getSequence().getNotes().isEmpty())
                    expectEquals (pastedMidi->getSequence().getNotes()[0]->getNoteNumber(), 64);
            }

            // One undo step reverts the multi-track paste.
            engine.undo();
            expectEquals (t2->getClips().size(), 1);
            engine.redo();
            expectEquals (t2->getClips().size(), 2);
            engine.undo();

            // Duplicate places copies right after the selection's end (maxEnd - minStart = 4.0 - 1.0 = 3.0 s)
            // and copies automation when Automation Follows Clips is on.
            const auto duped = engine.duplicateClips ({ wave, midiPtr.get() });
            expectEquals (duped.size(), 2);
            if (duped.size() == 2)
            {
                expectWithinAbsoluteError (duped[0]->getPosition().getStart().inSeconds(), 4.0, 1.0e-3);
                expectWithinAbsoluteError (duped[1]->getPosition().getStart().inSeconds(), 5.0, 1.0e-3);
                expectWithinAbsoluteError (vol1->getCurve().getValueAt (tracktion::TimePosition::fromSeconds (5.0)), 0.85f, 0.05f);
            }
            engine.undo();
            expectEquals (t1->getClips().size(), 1);
            expectEquals (t2->getClips().size(), 1);

            // Cut removes the clip and its automation bump; pasting with Automation Follows Clips off leaves automation untouched.
            expect (engine.cutClips ({ wave }));
            expectEquals (t1->getClips().size(), 0);
            expectWithinAbsoluteError (vol1->getCurve().getValueAt (tracktion::TimePosition::fromSeconds (2.0)), 0.2f, 0.05f);

            engine.setAutomationFollowsClips (false);
            auto* t3 = engine.addAudioTrack();
            auto* vol3 = engine.getAutomationParam (t3, AudioEngineManager::AutomationParamKind::Volume);
            const auto pastedNoAuto = engine.pasteClips (t3, 0.0);
            expectEquals (pastedNoAuto.size(), 1);
            expect (vol3 != nullptr && vol3->getCurve().getNumPoints() == 0);

            // Save and reload keeps the pasted clip.
            const auto tempProj = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("aerion_clip_paste_roundtrip.aerion");
            tempProj.deleteFile();
            engine.saveProject (tempProj);
            {
                AudioEngineManager reloaded;
                reloaded.loadProject (tempProj);
                expect (reloaded.getAudioTracks().size() >= 3);
                auto* rt3 = reloaded.getAudioTracks().getLast();
                expectEquals (rt3->getClips().size(), 1);
                if (auto* rw = dynamic_cast<tracktion::WaveAudioClip*> (rt3->getClips()[0]))
                {
                    expectWithinAbsoluteError (rw->getGainDB(), -4.5f, 1.0e-3f);
                    expect (rw->getIsReversed());
                }
            }

            tempProj.deleteFile();
            wav.deleteFile();
            engine.setAutomationFollowsClips (savedFollow);
        }

        beginTest ("Mackie Control surface + XT extenders drive tracks and persist settings");
        {
            AudioEngineManager engine;
            const bool savedEnabled = engine.isMackieControlEnabled();
            const int  savedXtCount = engine.getMackieExtenderCount();
            juce::StringArray savedIns, savedOuts;
            {
                engine.setMackieExtenderCount (AudioEngineManager::kMaxMackieExtenders);
                for (const auto& u : engine.getMackieControlUnits())
                {
                    savedIns.add (u.midiInput);
                    savedOuts.add (u.midiOutput);
                }
            }

            engine.setMackieControlEnabled (true);
            engine.setMackieExtenderCount (1);
            engine.setMackieUnitMidiInput  (0, "Aerion Test MCU In");
            engine.setMackieUnitMidiOutput (0, "Aerion Test MCU Out");
            engine.setMackieUnitMidiInput  (1, "Aerion Test XT1 In");
            engine.setMackieUnitMidiOutput (1, "Aerion Test XT1 Out");

            const auto units = engine.getMackieControlUnits();
            expectEquals (units.size(), 2);
            if (units.size() == 2)
            {
                expectEquals (units[0].name, juce::String ("Mackie Control Universal"));
                expect (units[1].name.contains ("XT #1"));
                expectEquals (units[0].midiInput,  juce::String ("Aerion Test MCU In"));
                expectEquals (units[0].midiOutput, juce::String ("Aerion Test MCU Out"));
                expectEquals (units[1].midiInput,  juce::String ("Aerion Test XT1 In"));
                expectEquals (units[1].midiOutput, juce::String ("Aerion Test XT1 Out"));
            }

            // A fresh engine restores enabled state, XT count and saved ports.
            {
                AudioEngineManager second;
                expect (second.isMackieControlEnabled());
                expectEquals (second.getMackieExtenderCount(), 1);
                const auto restored = second.getMackieControlUnits();
                expectEquals (restored.size(), 2);
                if (restored.size() == 2)
                {
                    expectEquals (restored[0].midiInput,  juce::String ("Aerion Test MCU In"));
                    expectEquals (restored[1].midiOutput, juce::String ("Aerion Test XT1 Out"));
                }
            }

            // Add 10 tracks so main MCU covers Ch 1-8 and XT #1 covers Ch 9-10.
            juce::Array<tracktion::AudioTrack*> tracks;
            for (int i = 0; i < 10; ++i)
                tracks.add (engine.addAudioTrack());

            auto* mcuCtrl = engine.getMackieController (0);
            auto* xt1Ctrl = engine.getMackieController (1);
            expect (mcuCtrl != nullptr && xt1Ctrl != nullptr);

            if (mcuCtrl != nullptr && xt1Ctrl != nullptr)
            {
                // MCU Mute Ch 1 (note 0x10), Solo Ch 1 (note 0x08), Fader Ch 1 (pitch wheel ch 1).
                const float initialDb = engine.getTrackVolumeDb (tracks[0]);
                mcuCtrl->getControlSurface().acceptMidiMessage (0, juce::MidiMessage::noteOn (1, 0x10, (juce::uint8) 127));
                expect (tracks[0]->isMuted (false), "MCU Mute Ch 1 did not mute Track 1");

                mcuCtrl->getControlSurface().acceptMidiMessage (0, juce::MidiMessage::noteOn (1, 0x08, (juce::uint8) 127));
                expect (tracks[0]->isSolo (false), "MCU Solo Ch 1 did not solo Track 1");

                mcuCtrl->getControlSurface().acceptMidiMessage (0, juce::MidiMessage::pitchWheel (1, 4096));
                expect (std::abs (engine.getTrackVolumeDb (tracks[0]) - initialDb) > 1.0f, "MCU Fader Ch 1 did not move Track 1 volume");

                // XT #1 Ch 1 maps to Track 9 (tracks[8]).
                expect (! tracks[8]->isMuted (false));
                xt1Ctrl->getControlSurface().acceptMidiMessage (0, juce::MidiMessage::noteOn (1, 0x10, (juce::uint8) 127));
                expect (tracks[8]->isMuted (false), "XT #1 Mute Ch 1 did not mute Track 9");
            }

            // Replacing the Edit re-attaches ExternalControllerManager; disabling detaches it.
            engine.createNewProject();
            expect (engine.getEngine().getExternalControllerManager().isAttachedToEdit (engine.getEdit()));
            engine.setMackieControlEnabled (false);
            expect (! engine.getEngine().getExternalControllerManager().isAttachedToEdit (engine.getEdit()));

            // Restore user's original control-surface settings.
            engine.setMackieExtenderCount (AudioEngineManager::kMaxMackieExtenders);
            for (int i = 0; i < savedIns.size(); ++i)
            {
                engine.setMackieUnitMidiInput  (i, savedIns[i]);
                engine.setMackieUnitMidiOutput (i, savedOuts[i]);
            }
            engine.setMackieExtenderCount (savedXtCount);
            engine.setMackieControlEnabled (savedEnabled);
        }

        beginTest ("SoundTouch time-stretch: speed, pitch and Follow Tempo stretch audio");
        {
            AudioEngineManager engine;
            const auto wav = writeTestWav ("aerion_timestretch.wav", 2.0, 0.5f);

            engine.setTempo (120.0);
            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            auto* stretched = engine.insertAudioClipOnTrack (track, wav, 0.0);
            auto* unstretched = engine.insertAudioClipOnTrack (track, wav, 6.0);
            expect (stretched != nullptr && unstretched != nullptr);

            // Speed ratio rescales clip length and enables SoundTouch; undo restores both.
            engine.setClipSpeedRatio (*stretched, 2.0);
            expectWithinAbsoluteError (stretched->getSpeedRatio(), 2.0, 1.0e-4);
            expectWithinAbsoluteError (stretched->getPosition().getLength().inSeconds(), 1.0, 1.0e-3);
            expect (stretched->getTimeStretchMode() == tracktion::TimeStretcher::soundtouchBetter);
            engine.undo();
            expectWithinAbsoluteError (stretched->getSpeedRatio(), 1.0, 1.0e-4);
            expectWithinAbsoluteError (stretched->getPosition().getLength().inSeconds(), 2.0, 1.0e-3);

            // Pitch shift clamps within +-48 st, keeps length and uses SoundTouch.
            engine.setClipPitchSemitones (*stretched, 60.0f);
            expectWithinAbsoluteError (stretched->getPitchChange(), 48.0f, 1.0e-3f);
            engine.setClipPitchSemitones (*stretched, 7.0f);
            expectWithinAbsoluteError (stretched->getPitchChange(), 7.0f, 1.0e-3f);
            expectWithinAbsoluteError (stretched->getPosition().getLength().inSeconds(), 2.0, 1.0e-3);
            expect (stretched->getTimeStretchMode() == tracktion::TimeStretcher::soundtouchBetter);

            // Follow Tempo stretches the clip from 2.0 s to 4.0 s when tempo drops 120 -> 60 BPM,
            // while the clip without Follow Tempo stays 2.0 s long.
            engine.setClipAutoTempo (*stretched, true);
            expect (stretched->getAutoTempo());
            engine.setTempo (60.0);
            expectWithinAbsoluteError (stretched->getPosition().getLength().inSeconds(), 4.0, 1.0e-2);
            expectWithinAbsoluteError (unstretched->getPosition().getLength().inSeconds(), 2.0, 1.0e-2);

            // Real-time SoundTouch render through the hosted audio interface: the 2.0 s source
            // produces stretched audio well past 2.5 s (into [2.5 s .. 3.5 s]).
            stretched->setUsesProxy (false);
            auto& edit = engine.getEdit();
            auto& dm = edit.engine.getDeviceManager();
            auto& hosted = dm.getHostedAudioDeviceInterface();
            tracktion::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate = 44100.0;
            params.blockSize = 256;
            params.inputChannels = 0;
            params.outputChannels = 2;
            params.useMidiDevices = false;
            hosted.initialise (params);
            hosted.prepareToPlay (44100.0, 256);
            dm.dispatchPendingUpdates();

            auto& transport = edit.getTransport();
            transport.ensureContextAllocated (true);
            transport.setPosition (tracktion::TimePosition::fromSeconds (2.6));
            transport.play (false);

            juce::AudioBuffer<float> block (2, 256);
            juce::MidiBuffer midi;
            float maxAbsSample = 0.0f;
            for (int b = 0; b < 80; ++b)
            {
                block.clear();
                midi.clear();
                hosted.processBlock (block, midi);
                maxAbsSample = juce::jmax (maxAbsSample, block.getMagnitude (0, 256));
                // The stretched (SoundTouch) reader is fed by Tracktion's background file
                // cache. An optimised build renders these blocks far faster than real time
                // and outruns it, reading silence, so pace the loop like a real device would.
                juce::Thread::sleep (6);
            }
            expect (maxAbsSample > 0.02f, "Stretched 2 s clip was silent at 2.6..3.1 s after 120->60 BPM change");

            transport.stop (false, true);
            transport.freePlaybackContext();
            removeHostedAudio (dm);

            // Save and reload preserves Follow Tempo and pitch shift.
            const auto tempProj = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("aerion_timestretch_roundtrip.aerion");
            tempProj.deleteFile();
            engine.saveProject (tempProj);
            {
                AudioEngineManager reloaded;
                reloaded.loadProject (tempProj);
                expect (! reloaded.getAudioTracks().isEmpty());
                if (! reloaded.getAudioTracks().isEmpty() && ! reloaded.getAudioTracks()[0]->getClips().isEmpty())
                {
                    auto* rw = dynamic_cast<tracktion::WaveAudioClip*> (reloaded.getAudioTracks()[0]->getClips()[0]);
                    expect (rw != nullptr);
                    if (rw != nullptr)
                    {
                        expect (rw->getAutoTempo());
                        expectWithinAbsoluteError (rw->getPitchChange(), 7.0f, 1.0e-3f);
                    }
                }
            }

            tempProj.deleteFile();
            wav.deleteFile();
        }

        beginTest ("Clip gain envelope attenuates and boosts audio in real time, moves with clip, and round-trips");
        {
            AudioEngineManager engine;
            const auto wav = writeTestWav ("aerion_clip_gain_env.wav", 2.0, 0.25f);

            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            auto* clip = engine.insertAudioClipOnTrack (track, wav, 0.0);
            expect (clip != nullptr);
            clip->setUsesProxy (false);

            ClipGainEnvelope::setShown (*clip, true);
            expect (ClipGainEnvelope::isShown (*clip));
            expect (! ClipGainEnvelope::hasPoints (*clip));

            auto* um = &engine.getUndoManager();
            um->beginNewTransaction ("Add Clip Gain Points");
            ClipGainEnvelope::addPoint (*clip, 0.0,  -60.0f,   um);
            ClipGainEnvelope::addPoint (*clip, 0.8,  -60.0f,   um);
            ClipGainEnvelope::addPoint (*clip, 0.85,  6.0206f, um);
            ClipGainEnvelope::addPoint (*clip, 2.0,   6.0206f, um);

            expect (ClipGainEnvelope::hasPoints (*clip));
            expectEquals ((int) ClipGainEnvelope::getPoints (*clip).size(), 4);
            expectWithinAbsoluteError (ClipGainEnvelope::evaluateDb (*clip, 0.4), -60.0f,   1.0e-3f);
            expectWithinAbsoluteError (ClipGainEnvelope::evaluateDb (*clip, 1.4),  6.0206f, 1.0e-3f);

            auto& edit = engine.getEdit();
            auto& dm   = edit.engine.getDeviceManager();
            auto& hosted = dm.getHostedAudioDeviceInterface();
            tracktion::HostedAudioDeviceInterface::Parameters params;
            params.sampleRate     = 44100.0;
            params.blockSize      = 256;
            params.inputChannels  = 0;
            params.outputChannels = 2;
            params.useMidiDevices = false;
            hosted.initialise (params);
            hosted.prepareToPlay (44100.0, 256);
            dm.dispatchPendingUpdates();

            auto measurePeakAt = [&] (double startSecs, int numBlocks = 30) -> float
            {
                auto& transport = edit.getTransport();
                transport.stop (false, true);
                transport.freePlaybackContext();
                transport.setPosition (tracktion::TimePosition::fromSeconds (startSecs));
                transport.ensureContextAllocated (true);
                transport.play (false);

                juce::AudioBuffer<float> block (2, 256);
                juce::MidiBuffer midi;
                float peak = 0.0f;
                for (int b = 0; b < numBlocks; ++b)
                {
                    block.clear();
                    midi.clear();
                    hosted.processBlock (block, midi);
                    if (b >= 4) // skip initial graph fade-in block
                        peak = juce::jmax (peak, block.getMagnitude (0, 256));
                }
                transport.stop (false, true);
                return peak;
            };

            // [0.0 .. 0.8 s] is muted (-60 dB -> 0 gain); [0.85 .. 2.0 s] is boosted +6.02 dB (0.25 -> ~0.50).
            expect (measurePeakAt (0.15) < 1.0e-4f, "Muted clip gain envelope region should be silent");
            expectWithinAbsoluteError (measurePeakAt (1.10), 0.50f, 0.05f);

            // Moving the clip to 3.0 s shifts the clip-relative envelope along with it.
            clip->setStart (tracktion::TimePosition::fromSeconds (3.0), false, true);
            expect (measurePeakAt (3.15) < 1.0e-4f, "Moved clip muted region should stay silent at 3.15 s");
            expectWithinAbsoluteError (measurePeakAt (4.10), 0.50f, 0.05f);

            // Copy & paste to 6.0 s carries both the envelope points and the clip plugin.
            expect (engine.copyClips ({ clip }));
            auto pasted = engine.pasteClips (track, 6.0);
            expectEquals (pasted.size(), 1);
            if (auto* pw = dynamic_cast<tracktion::WaveAudioClip*> (pasted[0]))
            {
                pw->setUsesProxy (false);
                expectEquals ((int) ClipGainEnvelope::getPoints (*pw).size(), 4);
                expect (measurePeakAt (6.15) < 1.0e-4f);
                expectWithinAbsoluteError (measurePeakAt (7.10), 0.50f, 0.05f);
            }

            edit.getTransport().freePlaybackContext();
            removeHostedAudio (dm);

            // Undo / Redo of clearing the envelope.
            um->beginNewTransaction ("Clear Clip Gain Points");
            ClipGainEnvelope::clearPoints (*clip, um);
            expect (! ClipGainEnvelope::hasPoints (*clip));
            engine.undo();
            expectEquals ((int) ClipGainEnvelope::getPoints (*clip).size(), 4);
            engine.redo();
            expect (! ClipGainEnvelope::hasPoints (*clip));
            engine.undo();
            expectEquals ((int) ClipGainEnvelope::getPoints (*clip).size(), 4);

            // Save and reload preserves shown flag, points and clip plugin.
            const auto tempProj = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("aerion_clip_gain_env_roundtrip.aerion");
            tempProj.deleteFile();
            engine.saveProject (tempProj);
            {
                AudioEngineManager reloaded;
                reloaded.loadProject (tempProj);
                expect (! reloaded.getAudioTracks().isEmpty());
                if (! reloaded.getAudioTracks().isEmpty() && ! reloaded.getAudioTracks()[0]->getClips().isEmpty())
                {
                    auto* rw = dynamic_cast<tracktion::WaveAudioClip*> (reloaded.getAudioTracks()[0]->getClips()[0]);
                    expect (rw != nullptr);
                    if (rw != nullptr)
                    {
                        expect (ClipGainEnvelope::isShown (*rw));
                        expectEquals ((int) ClipGainEnvelope::getPoints (*rw).size(), 4);
                        expectWithinAbsoluteError (ClipGainEnvelope::evaluateDb (*rw, 1.4), 6.0206f, 1.0e-3f);
                    }
                }
            }

            tempProj.deleteFile();
            wav.deleteFile();
        }

        beginTest ("Audio clip warp markers remap source-to-warp timing, undo and survive save and reload");
        {
            AudioEngineManager engine;
            const auto wav = writeTestWav ("aerion_warp_markers.wav", 2.0, 0.35f);

            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            auto* clip = engine.insertAudioClipOnTrack (track, wav, 0.0);
            expect (clip != nullptr);
            expect (! clip->getWarpTime());

            engine.setClipWarpEnabled (*clip, true);
            expect (clip->getWarpTime());
            expect (clip->getTimeStretchMode() == tracktion::TimeStretcher::soundtouchBetter);

            auto& wtm = clip->getWarpTimeManager();
            expectEquals (wtm.getMarkers().size(), 2);

            // Insert an interior marker at 1.0 s source / 1.0 s warp, then drag it to 1.5 s warp:
            // [0..1.0 s] source now stretches over [0..1.5 s] warp, and [1.0..2.0 s] compresses into [1.5..2.0 s].
            const int idx = engine.insertClipWarpMarker (*clip, 1.0, 1.0);
            expectEquals (idx, 1);
            expectEquals (wtm.getMarkers().size(), 3);

            const double movedWarp = engine.moveClipWarpMarker (*clip, 1, 1.5, true);
            expectWithinAbsoluteError (movedWarp, 1.5, 1.0e-4);
            expectWithinAbsoluteError (wtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (0.75)).inSeconds(), 0.50, 1.0e-3);
            expectWithinAbsoluteError (wtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (1.75)).inSeconds(), 1.50, 1.0e-3);
            expectWithinAbsoluteError (wtm.sourceTimeToWarpTime (tracktion::TimePosition::fromSeconds (0.50)).inSeconds(), 0.75, 1.0e-3);
            expectWithinAbsoluteError (wtm.sourceTimeToWarpTime (tracktion::TimePosition::fromSeconds (1.50)).inSeconds(), 1.75, 1.0e-3);

            // Tracktion's WarpTimeRenderJob renders warped clips asynchronously on the message loop
            // from AudioSegmentList::create(clip, wtm, sourceFile); verify the generated segments directly.
            {
                const tracktion::AudioFile srcFile (engine.getEngine(), clip->getOriginalFile());
                auto segList = tracktion::AudioSegmentList::create (*clip, wtm, srcFile);
                expect (segList != nullptr);
                if (segList != nullptr)
                {
                    const auto& segs = segList->getSegments();
                    expectEquals (segs.size(), 2);
                    if (segs.size() == 2)
                    {
                        expectWithinAbsoluteError (segs[0].getRange().getStart().inSeconds(),  0.0, 0.02);
                        expectWithinAbsoluteError (segs[0].getRange().getEnd().inSeconds(),    1.5, 0.02);
                        expectWithinAbsoluteError (segs[1].getRange().getStart().inSeconds(),  1.5, 0.02);
                        expectWithinAbsoluteError (segs[1].getRange().getEnd().inSeconds(),    2.0, 0.02);
                        expect (segs[0].getStretchRatio() < 1.0f && segs[1].getStretchRatio() > 1.0f);
                    }
                }
            }

            // Undo / Redo of moving and removing the interior warp marker.
            engine.undo();
            expectWithinAbsoluteError (wtm.getMarkers()[1]->warpTime.inSeconds(), 1.0, 1.0e-4);
            engine.redo();
            expectWithinAbsoluteError (wtm.getMarkers()[1]->warpTime.inSeconds(), 1.5, 1.0e-4);

            engine.removeClipWarpMarker (*clip, 1);
            expectEquals (wtm.getMarkers().size(), 2);
            engine.undo();
            expectEquals (wtm.getMarkers().size(), 3);
            expectWithinAbsoluteError (wtm.getMarkers()[1]->warpTime.inSeconds(), 1.5, 1.0e-4);

            // Save and reload round-trips warpTime and all warp markers.
            const auto tempProj = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("aerion_warp_markers_roundtrip.aerion");
            tempProj.deleteFile();
            engine.saveProject (tempProj);
            {
                AudioEngineManager reloaded;
                reloaded.loadProject (tempProj);
                expect (! reloaded.getAudioTracks().isEmpty());
                if (! reloaded.getAudioTracks().isEmpty() && ! reloaded.getAudioTracks()[0]->getClips().isEmpty())
                {
                    auto* rw = dynamic_cast<tracktion::WaveAudioClip*> (reloaded.getAudioTracks()[0]->getClips()[0]);
                    expect (rw != nullptr);
                    if (rw != nullptr)
                    {
                        expect (rw->getWarpTime());
                        auto& rwtm = rw->getWarpTimeManager();
                        expectEquals (rwtm.getMarkers().size(), 3);
                        if (rwtm.getMarkers().size() == 3)
                        {
                            expectWithinAbsoluteError (rwtm.getMarkers()[1]->sourceTime.inSeconds(), 1.0, 1.0e-4);
                            expectWithinAbsoluteError (rwtm.getMarkers()[1]->warpTime.inSeconds(),   1.5, 1.0e-4);
                            expectWithinAbsoluteError (rwtm.warpTimeToSourceTime (tracktion::TimePosition::fromSeconds (0.75)).inSeconds(),
                                                       0.50, 1.0e-3);
                        }
                    }
                }
            }

            tempProj.deleteFile();
            wav.deleteFile();
        }

        beginTest ("Grid steps: names, menu ids, and the adaptive step");
        {
            namespace Grid = Aerion::Grid;
            expectEquals (Grid::nameOf (4.0), juce::String ("Bar"));
            expectEquals (Grid::nameOf (1.0 / 3.0), juce::String ("1/8T"));
            expectEquals (Grid::nameOf (0.75), juce::String ("1/8."));
            int found = 0;
            Grid::forEach ([&] (const Grid::Step& s, int i) { found += Grid::same (Grid::stepForId (10 + i, 10), s.beats) ? 1 : 0; });
            expectEquals (found, 17);
            expect (Grid::stepForId (9, 10) == 0.0);
            expect (Grid::same (Grid::adaptiveStep (80.0), 0.25), "80 px a beat: 1/16 lines are 20 px apart, 1/32 too close");
            expect (Grid::same (Grid::adaptiveStep (1.0), 4.0), "far out: bars");
        }

        beginTest ("swing moves every second step late, and straight is as before");
        {
            namespace Grid = Aerion::Grid;
            const Grid::Feel straight, swung { 1.0, 0.75 };
            for (double b = 0.0; b < 8.0; b += 0.037)
                for (double step : { 0.25, 1.0 / 3.0, 1.0, 4.0 })
                    expectWithinAbsoluteError (Grid::quantized (b, step, straight), std::round (b / step) * step, 1.0e-12);
            expectWithinAbsoluteError (Grid::quantized (0.24, 0.25, swung), 0.375, 1.0e-9);
            expectWithinAbsoluteError (Grid::quantized (0.10, 0.25, swung), 0.0, 1.0e-9);
            expectWithinAbsoluteError (Grid::quantized (0.48, 0.25, swung), 0.5, 1.0e-9);
            expectWithinAbsoluteError (Grid::quantized (2.9, 1.0, swung), 3.0, 1.0e-9, "quarters do not swing");
            for (double b = 0.0; b < 4.0; b += 0.01)
                expectWithinAbsoluteError (Grid::quantized (Grid::quantized (b, 0.25, swung), 0.25, swung), Grid::quantized (b, 0.25, swung), 1.0e-9, "twice is as once");
        }

        beginTest ("Quantize moves notes to the song's grid and keeps their lengths");
        {
            auto secs = [] (double t) { return tracktion::TimePosition::fromSeconds (t); };
            engine.setTempo (120.0);
            auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            expect (track != nullptr);
            // The clip starts half a 1/16 late: 0.125 beats.
            auto clip = track->insertMIDIClip ({ secs (0.0625), secs (4.0625) }, nullptr);
            auto& seq = clip->getSequence();
            seq.addNote (60, tracktion::BeatPosition::fromBeats (0.10), tracktion::BeatDuration::fromBeats (0.20), 100, 0, nullptr);
            seq.addNote (64, tracktion::BeatPosition::fromBeats (1.00), tracktion::BeatDuration::fromBeats (0.05), 100, 0, nullptr);
            expectEquals (engine.quantizeMidiClips ({ clip.get() }, 0.25), 2);
            for (auto* n : seq.getNotes())
            {
                const double inSong = 0.125 + n->getStartBeat().inBeats();
                expectWithinAbsoluteError (inSong, n->getNoteNumber() == 60 ? 0.25 : 1.25, 1.0e-6);
                expectWithinAbsoluteError (n->getLengthBeats().inBeats(), n->getNoteNumber() == 60 ? 0.20 : 0.05, 1.0e-6);
            }
            engine.undo();
            expectWithinAbsoluteError (seq.getNote (0)->getStartBeat().inBeats(), 0.10, 1.0e-6);
            expectEquals (engine.quantizeMidiClips ({}, 0.25), 0);

            // Half strength: half of the way. 0.225 and 1.125 in the song.
            engine.quantizeMidiClips ({ clip.get() }, 0.25, { 0.5, 0.5 });
            for (auto* n : seq.getNotes())
                expectWithinAbsoluteError (0.125 + n->getStartBeat().inBeats(), n->getNoteNumber() == 60 ? 0.2375 : 1.1875, 1.0e-6);
            engine.undo();

            // Humanize stays within its limits, and is one undo step.
            const auto most = Aerion::Grid::looseness[2];
            expectEquals (engine.humanizeMidiClips ({ clip.get() }, most), 2);
            bool changed = false;
            for (auto* n : seq.getNotes())
            {
                const double was = n->getNoteNumber() == 60 ? 0.10 : 1.00, moved = n->getStartBeat().inBeats() - was;
                changed = changed || std::abs (moved) > 1.0e-9;
                expect (std::abs (moved) <= most.milliseconds * 0.002 + 1.0e-9, "moved too far at 120 BPM");
                expect (std::abs (n->getVelocity() - 100) <= most.velocity);
            }
            expect (changed, "Humanize changed nothing");
            engine.undo();
            for (auto* n : seq.getNotes())
            {
                expectWithinAbsoluteError (n->getStartBeat().inBeats(), n->getNoteNumber() == 60 ? 0.10 : 1.00, 1.0e-6);
                expectEquals (n->getVelocity(), 100);
            }
            engine.deleteTrack (track);
        }

        beginTest ("Ripple edit closes gaps on its own track only");
        {
            auto secs = [] (double t) { return tracktion::TimePosition::fromSeconds (t); };
            engine.setTempo (120.0);
            auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            auto* other = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            auto add = [&] (tracktion::AudioTrack* t, double a, double b)
            {
                return t->insertMIDIClip (juce::String (a), { secs (a), secs (b) }, nullptr);
            };
            add (track, 0.0, 2.0);   add (track, 2.0, 4.0);   add (track, 5.0, 6.0);   add (track, 6.0, 8.0);
            add (other, 5.0, 6.0);
            auto starts = [] (tracktion::AudioTrack* t)
            {
                juce::StringArray out;
                for (auto* c : t->getClips())
                    out.add (juce::String (c->getPosition().getStart().inSeconds(), 2));
                out.sort (false);   // the engine lists them in the order they were added
                return out.joinIntoString (" ");
            };
            auto clipAt = [&] (double t) -> tracktion::Clip*
            {
                for (auto* c : track->getClips())
                    if (std::abs (c->getPosition().getStart().inSeconds() - t) < 0.001)
                        return c;
                return nullptr;
            };

            engine.getUndoManager().beginNewTransaction();
            engine.rippleDelete ({ clipAt (2.0), clipAt (5.0) });
            expectEquals (starts (track), juce::String ("0.00 3.00"), "2 s and 1 s closed");
            expectEquals (starts (other), juce::String ("5.00"));
            engine.undo();
            expectEquals (starts (track), juce::String ("0.00 2.00 5.00 6.00"));

            // Another clip still plays in the gap: it stays open.
            add (track, 2.5, 3.0);
            engine.getUndoManager().beginNewTransaction();
            engine.rippleDelete ({ clipAt (2.0) });
            expectEquals (starts (track), juce::String ("0.00 2.50 5.00 6.00"));

            engine.rippleShift (*track, secs (5.0), 2.0, clipAt (6.0));
            expectEquals (starts (track), juce::String ("0.00 2.50 6.00 6.00"), "5 s moved by 2 beats, the excepted clip did not");
            engine.deleteTrack (track);
            engine.deleteTrack (other);
        }

        beginTest ("Undo steps back through adding a MIDI track with its clip and erasing it");
        {
            engine.createNewProject();
            auto& um = engine.getUndoManager();
            expect (! um.canUndo(), "a new project has nothing to undo");
            const int before = engine.getAudioTracks().size();
            auto clips = [&] { auto t = engine.getAudioTracks(); return t.size() > before ? t.getLast()->getClips().size() : -1; };

            auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            track->insertMIDIClip ({ tracktion::TimePosition(), tracktion::TimePosition::fromSeconds (2.0) }, nullptr);
            expectEquals (clips(), 1);

            um.beginNewTransaction ("Erase Clips");
            track->getClips().getFirst()->removeFromParent();
            expectEquals (clips(), 0);

            struct Counter : AudioEngineManager::Listener
            {
                void editStateChanged() override { ++count; }
                int count = 0;
            } told;
            engine.addListener (&told);
            engine.undo();
            engine.removeListener (&told);
            expectEquals (told.count, 1, "the views are told, so they redraw");
            expectEquals (clips(), 1, "the erased clip is back");
            engine.undo();
            expectEquals (clips(), -1, "the new track is gone");
            engine.redo();
            expectEquals (clips(), 1, "the track is back with its clip");
            engine.redo();
            expectEquals (clips(), 0, "erased again");

            auto file = juce::File::createTempFile (".aerion");
            engine.saveProject (file);
            engine.loadProject (file);
            expect (! engine.getUndoManager().canUndo(), "an opened project has nothing to undo");
            file.deleteFile();
        }

        beginTest ("Track colours: shared until a folder, then the folder's; kept on move and delete, undoable");
        {
            juce::Array<tracktion::Track*> added;
            for (int i = 0; i < 4; ++i)
                added.add (engine.addAudioTrack());

            for (auto* t : added)
            {
                expect (! t->getColour().isTransparent(), "a new track's colour is stored with it");
                expect (engine.getTrackColour (t) == engine.getTrackColour (added[0]), "no folder yet: one colour");
            }

            auto* folderA = engine.addFolderTrack();
            auto* afterA  = engine.addMidiTrack();
            auto* folderB = engine.addFolderTrack();
            auto* afterB  = engine.addAudioTrack();
            const auto colourA = engine.getTrackColour (folderA), colourB = engine.getTrackColour (folderB);
            expect (colourA != engine.getTrackColour (added[0]) && colourB != colourA
                        && colourB != engine.getTrackColour (added[0]), "each folder has its own colour");
            expect (engine.getTrackColour (afterA) == colourA && engine.getTrackColour (afterB) == colourB,
                    "a track added after a folder takes its colour");
            engine.setTrackColour ({ folderB }, juce::Colour (0xff654321));
            auto* afterChange = engine.addAudioTrack();
            expect (engine.getTrackColour (afterChange) == juce::Colour (0xff654321), "also a colour the user picked");
            expect (engine.getTrackColour (afterB) == colourB, "existing tracks keep theirs");

            // Inside the first folder, though the second is nearer the end.
            engine.moveTrackAfter (afterB, nullptr, folderA);
            expect (engine.getTrackColour (afterB) == colourB, "moving into a folder keeps the colour");
            afterB->state.removeProperty (tracktion::IDs::colour, nullptr);
            engine.assignMissingTrackColours();
            expect (engine.getTrackColour (afterB) == colourA, "a new track in a folder takes that folder's colour");
            for (tracktion::Track* t : std::initializer_list<tracktion::Track*> { afterB, afterChange, afterA, folderA, folderB })
                engine.deleteTrack (t);

            const auto last = engine.getTrackColour (added[3]);
            engine.moveTrackAfter (added[3], added[0], nullptr);
            expect (engine.getTrackColour (added[3]) == last, "moving a track keeps its colour");
            engine.deleteTrack (added[1]);
            expect (engine.getTrackColour (added[3]) == last, "deleting another track keeps it too");

            const juce::Colour custom (0xff123456);
            engine.setTrackColour ({ added[2], added[3] }, custom);
            expect (engine.getTrackColour (added[2]) == custom && engine.getTrackColour (added[3]) == custom);
            engine.undo();
            expect (engine.getTrackColour (added[3]) == last, "one undo restores every track's colour");

            // A project from before tracks had colours.
            added[0]->state.removeProperty (tracktion::IDs::colour, nullptr);
            engine.assignMissingTrackColours();
            expect (! added[0]->getColour().isTransparent());

            expect (engine.getTrackColour (engine.getMasterTrack()) == Theme::masterColour);
            for (auto* t : { added[0], added[2], added[3] })
                engine.deleteTrack (t);
        }

        beginTest ("Deleting tracks takes what belongs to them, in one undo step");
        {
            namespace te = tracktion;
            const int before = te::getAllTracks (engine.getEdit()).size();
            auto* source = engine.addAudioTrack();
            engine.addSendToNewBus (source);
            auto* bus = engine.getMixerTracks().getLast();
            auto countSends = [&]
            {
                int n = 0;
                for (auto* p : source->pluginList)
                    n += dynamic_cast<te::AuxSendPlugin*> (p) != nullptr ? 1 : 0;
                return n;
            };
            expectEquals (countSends(), 1);
            engine.deleteTrack (bus);
            expectEquals (countSends(), 0, "the send goes with its bus");
            engine.undo();
            expectEquals (countSends(), 1, "undo brings both back");
            expectEquals (te::getAllTracks (engine.getEdit()).size(), before + 2);

            auto* folder = engine.addFolderTrack();
            auto* inside = engine.addMidiTrack();
            engine.moveTrackAfter (inside, nullptr, folder);
            engine.setTrackArmed (inside, true);
            const auto insideID = inside->itemID.toString(), folderID = folder->itemID.toString();   // undo makes new objects
            engine.deleteTracks ({ folder, inside, nullptr });   // the folder takes `inside` with it
            expect (engine.findTrackById (insideID) == nullptr);
            expectEquals (te::getAllTracks (engine.getEdit()).size(), before + 2);
            engine.undo();
            expect (engine.findTrackById (insideID) != nullptr, "one undo restores the folder and its track");
            expectEquals (te::getAllTracks (engine.getEdit()).size(), before + 4);

            juce::Array<te::Track*> all;
            for (auto* t : engine.getMixerTracks())
                if (t == source || t->itemID.toString() == folderID || t->itemID.toString() == insideID
                    || t->pluginList.findFirstPluginOfType<te::AuxReturnPlugin>() != nullptr)
                    all.add (t);
            engine.deleteTracks (all);
            expectEquals (te::getAllTracks (engine.getEdit()).size(), before);
        }

        beginTest ("track HPF and LPF are real filters, off at 20 Hz and 20 kHz");
        {
            AudioEngineManager engine;
            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            auto countFilters = [track]
            {
                int n = 0;
                for (auto* p : track->pluginList)
                    n += dynamic_cast<tracktion::LowPassPlugin*> (p) != nullptr ? 1 : 0;
                return n;
            };

            expectEquals (engine.getTrackHPF (track), 20.0f);
            expectEquals (engine.getTrackLPF (track), 20000.0f);
            expectEquals (countFilters(), 0);   // nothing is added until a filter is used

            engine.setTrackHPF (track, 120.0f);
            engine.setTrackLPF (track, 8000.0f);
            expectEquals (countFilters(), 2);
            expectWithinAbsoluteError (engine.getTrackHPF (track), 120.0f, 0.5f);
            expectWithinAbsoluteError (engine.getTrackLPF (track), 8000.0f, 1.0f);

            for (auto* p : track->pluginList)
                if (auto* f = dynamic_cast<tracktion::LowPassPlugin*> (p))
                    expect (f->isEnabled() && f->isLowPass() == (f->frequencyValue.get() > 1000.0f),
                            "the high-pass is a high-pass and the low-pass a low-pass, both on");

            engine.setTrackHPF (track, 20.0f);
            engine.setTrackLPF (track, 20000.0f);
            expectEquals (engine.getTrackHPF (track), 20.0f);
            expectEquals (engine.getTrackLPF (track), 20000.0f);
            expectEquals (countFilters(), 2);   // switched off, not removed
        }

        beginTest ("Plugins play before the fader and meter, also in older projects");
        {
            AudioEngineManager engine;
            auto describe = [&engine] (const juce::String& name, bool instrument)
            {
                juce::PluginDescription d;
                d.name = name;
                d.pluginFormatName = "VST3";
                d.fileOrIdentifier = "C:/missing/" + name + ".vst3";
                d.uniqueId = name.hashCode();
                d.isInstrument = instrument;
                engine.getEdit().engine.getPluginManager().knownPluginList.addType (d);
                return d;
            };
            auto order = [] (tracktion::Track* track)
            {
                juce::StringArray names;
                for (auto* p : track->pluginList)
                    names.add (dynamic_cast<tracktion::VolumeAndPanPlugin*> (p) != nullptr ? "fader"
                               : dynamic_cast<tracktion::LevelMeterPlugin*> (p) != nullptr ? "meter"
                               : dynamic_cast<tracktion::EqualiserPlugin*> (p) != nullptr  ? "eq"
                               : p->getName());
                return names.joinIntoString (" ");
            };

            auto* track = engine.addMidiTrack();
            track->pluginList.insertPlugin (engine.getEdit().getPluginCache().createNewPlugin (tracktion::EqualiserPlugin::xmlTypeName, {}), 0, nullptr);
            auto synth = engine.addPluginToTrack (track, describe ("Synth", true));
            auto a     = engine.addPluginToTrack (track, describe ("A", false));
            auto b     = engine.addPluginToTrack (track, describe ("B", false));
            expect (synth != nullptr && synth->isSynth());
            expectEquals (order (track), juce::String ("Synth eq A B fader meter"));

            engine.moveInsertDevice (track, a.get(), 2);
            expectEquals (order (track), juce::String ("Synth eq B A fader meter"), "last, but before the fader");
            engine.moveInsertDevice (track, a.get(), 0);
            expectEquals (order (track), juce::String ("A Synth eq B fader meter"));
            engine.moveInsertDevice (track, a.get(), 1);
            expectEquals (order (track), juce::String ("Synth eq A B fader meter"), "one place down, not two");

            // Undo knows about moves, so it finds what was added and removed before them.
            engine.getUndoManager().clearUndoHistory();
            engine.removePlugin (b.get());
            expectEquals (order (track), juce::String ("Synth eq A fader meter"));
            engine.moveInsertDevice (track, a.get(), 0);
            expectEquals (order (track), juce::String ("A Synth eq fader meter"));
            engine.undo();
            expectEquals (order (track), juce::String ("Synth eq A fader meter"), "the move is a step of its own");
            engine.undo();
            expectEquals (order (track), juce::String ("Synth eq A B fader meter"), "the plugin comes back where it was");
            engine.redo();
            engine.redo();
            expectEquals (order (track), juce::String ("A Synth eq fader meter"), "both again");
            engine.undo();
            engine.undo();
            auto c = engine.addPluginToTrack (track, describe ("C", false));
            engine.moveInsertDevice (track, c.get(), 0);
            engine.undo();
            engine.undo();
            expectEquals (order (track), juce::String ("Synth eq A B fader meter"), "Undo takes out the plugin that was added, not its neighbour");
            c = nullptr;

            // A copy on another track, and on the same one.
            auto* other = engine.addMidiTrack();
            const auto before = order (other);
            auto copy = engine.copyPluginTo (*a, *other);
            expect (copy != nullptr && copy->itemID != a->itemID, "a plugin of its own");
            expect (order (other).startsWith ("A ") && order (other).endsWith (before), order (other));
            expectEquals (order (track), juce::String ("Synth eq A B fader meter"), "the first one stays");
            engine.undo();
            expectEquals (order (other), before);
            expect (engine.canCopyPluginTo (*a, *engine.getMasterTrack()));
            expect (! engine.canCopyPluginTo (*synth, *engine.getMasterTrack()), "no instrument on the master");
            copy = engine.copyPluginTo (*a, *track);
            expectEquals (order (track), juce::String ("Synth eq A B A fader meter"));
            engine.undo();
            copy = nullptr;

            // As older versions left it: everything the user added after the meter.
            for (auto* p : { synth.get(), a.get(), b.get() })
                track->pluginList.insertPlugin (tracktion::Plugin::Ptr (p), -1, nullptr);
            expectEquals (order (track), juce::String ("eq fader meter Synth A B"));
            synth = nullptr;   a = nullptr;   b = nullptr;   // must not outlive their Edit

            const auto file = juce::File::createTempFile (".aerion");
            engine.saveProject (file);
            engine.createNewProject();
            engine.loadProject (file);
            file.deleteFile();
            const auto tracks = engine.getAudioTracks();
            expectEquals (order (tracks[tracks.size() - 2]), juce::String ("Synth eq A B fader meter"), "put right on loading");
            expect (! engine.fixPluginOrder (tracks[tracks.size() - 2]), "nothing left to move");
        }

        beginTest ("Copies wait for the first save; nothing in the project's folder is overwritten");
        {
            AudioEngineManager engine;
            const juce::TemporaryFile place;
            const auto home = place.getFile();
            home.createDirectory();
            const auto waiting = engine.getUnsavedMediaFolder();
            const bool hadFolder = waiting.isDirectory();
            waiting.createDirectory();
            const auto wav = writeTestWav ("aerion_media_test.wav", 1.0, 0.5f);
            const auto copy = waiting.getNonexistentChildFile ("aerion_media_test", ".wav", false);
            expect (wav.copyFileTo (copy));

            auto* track = engine.addAudioTrack();
            auto* one = engine.insertAudioClipOnTrack (track, copy, 0.0);
            auto* two = engine.insertAudioClipOnTrack (track, copy, 2.0);
            auto* local = engine.insertAudioClipOnTrack (track, wav, 4.0);
            expect (one != nullptr && two != nullptr && local != nullptr);
            auto fileOf = [] (tracktion::WaveAudioClip* c) { return c->getSourceFileReference().getFile(); };

            const auto project = home.getChildFile ("Song.aerion");
            const auto media = AudioEngineManager::getMediaFolderFor (project);
            engine.saveProject (project);
            expect (fileOf (one).getParentDirectory() == media && fileOf (one).existsAsFile(), "saving takes it into the project");
            expect (fileOf (two) == fileOf (one), "used twice, copied once");
            expect (fileOf (local) == wav, "other files stay where they are");
            expect (copy.existsAsFile(), "Undo may still need the first copy");
            engine.saveProject (project);
            expectEquals (media.getNumberOfChildFiles (juce::File::findFiles), 1, "saving again copies nothing");

            // Another sound with the name of one that is there.
            const auto other = home.getChildFile (fileOf (one).getFileName());
            expect (writeTestWav ("aerion_media_other.wav", 0.5, 0.2f).moveFileTo (other));
            auto* third = engine.insertAudioClipOnTrack (track, other, 6.0);
            const auto before = fileOf (one).getSize();
            expect (engine.collectAndSave (project).isEmpty());
            expect (fileOf (third).getParentDirectory() == media && fileOf (third) != fileOf (one));
            expectEquals (fileOf (one).getSize(), before, "the first sound is untouched");
            expectEquals (fileOf (third).getSize(), other.getSize());
            expect (fileOf (local).getParentDirectory() == media, "Collect takes everything");

            copy.deleteFile(); wav.deleteFile();
            if (! hadFolder) waiting.deleteRecursively();
            home.deleteRecursively();
        }

        beginTest ("Mute, solo and arm go the same way on several tracks");
        {
            using Switch = AudioEngineManager::TrackSwitch;
            AudioEngineManager engine;
            auto* a = engine.addAudioTrack(); auto* b = engine.addMidiTrack(); auto* folder = engine.addFolderTrack(); auto* in = engine.addAudioTrack();
            engine.moveTrackAfter (in, nullptr, folder);
            for (auto s : { Switch::mute, Switch::solo })
            {
                engine.toggleTracks (s, b, { b });
                expect (engine.isTrackSwitchOn (s, *b) && ! engine.isTrackSwitchOn (s, *a), "one track alone");
                engine.toggleTracks (s, a, { a, b, folder, in });   // the folder takes `in` along; it must not flip back
                for (tracktion::Track* t : std::initializer_list<tracktion::Track*> { a, b, folder, in })
                    expect (engine.isTrackSwitchOn (s, *t), "all as the first goes, also the one that was on");
                engine.toggleTracks (s, a, { b, a, folder, in });
                for (tracktion::Track* t : std::initializer_list<tracktion::Track*> { a, b, folder, in })
                    expect (! engine.isTrackSwitchOn (s, *t));
            }
            engine.toggleTracks (Switch::arm, a, { a, b, folder });
            expect (engine.isTrackArmed (a) && engine.isTrackArmed (b) && ! engine.isTrackArmed (folder), "a folder has nothing to record");
            engine.toggleTracks (Switch::arm, b, { a, b, folder });
            expect (! engine.isTrackArmed (a) && ! engine.isTrackArmed (b));
        }

        beginTest ("Clear all solos and mutes, jump between markers, tap a tempo");
        {
            AudioEngineManager engine;
            auto* one = engine.addAudioTrack(); auto* two = engine.addMidiTrack();
            expect (! engine.isAnyTrackSoloed() && ! engine.isAnyTrackMuted());
            engine.toggleTrackSolo (one); engine.toggleTrackSolo (two); engine.toggleTrackMute (two);
            expect (engine.isAnyTrackSoloed() && engine.isAnyTrackMuted());
            engine.clearAllSolos();
            expect (! engine.isAnyTrackSoloed() && ! one->isSolo (false) && two->isMuted (false), "mutes stay");
            engine.clearAllMutes();
            expect (! engine.isAnyTrackMuted());

            auto& ed = engine.getEdit();
            ed.ensureMarkerTrack();
            auto marker = [&] (double at) { ed.getMarkerManager().createMarker (-1, tracktion::TimePosition::fromSeconds (at), tracktion::TimeDuration::fromSeconds (0.1), nullptr); };
            marker (8.0); marker (2.0); marker (4.0);
            engine.addChord (3.0, 3.5, "Am");
            expectWithinAbsoluteError (engine.findMarker (0.0, true), 2.0, 0.001);
            expectWithinAbsoluteError (engine.findMarker (2.0, true), 4.0, 0.001, "past the chord");
            expectWithinAbsoluteError (engine.findMarker (8.0, false), 4.0, 0.001);
            expect (engine.findMarker (8.0, true) < 0.0 && engine.findMarker (2.0, false) < 0.0, "none beyond the ends");

            TapTempo taps;
            expect (taps.tap (1000.0) <= 0.0 && taps.tap (1500.0) <= 0.0, "two taps change nothing");
            expectWithinAbsoluteError (taps.tap (2000.0), 120.0, 0.05);
            taps.tap (2510.0);
            expectWithinAbsoluteError (taps.tap (3000.0), 120.0, 0.05, "small slips even out");
            expect (taps.tap (9000.0) <= 0.0, "a pause starts afresh");
            const double old = engine.getTempoAtPosition (0.0);
            engine.getUndoManager().clearUndoHistory();
            for (int i = 0; i < 6; ++i) engine.tapTempo (100000.0 + 600.0 * i);
            expectWithinAbsoluteError (engine.getTempoAtPosition (0.0), 100.0, 0.05);
            engine.undo();
            expectWithinAbsoluteError (engine.getTempoAtPosition (0.0), old, 0.001, "one step");
        }

        beginTest ("The fader changes what an instrument track plays, also in older projects");
        {
            AudioEngineManager engine;
            auto* track = dynamic_cast<tracktion::AudioTrack*> (engine.addMidiTrack());
            const tracktion::TimeRange range (tracktion::TimePosition::fromSeconds (0.0), tracktion::TimePosition::fromSeconds (1.0));
            auto clip = track->insertMIDIClip ("Note", range, nullptr);
            clip->getSequence().addNote (60, tracktion::BeatPosition(), tracktion::BeatDuration::fromBeats (2.0), 100, 0, nullptr);
            // Behind the fader, where older versions put instruments.
            track->pluginList.insertPlugin (engine.getEdit().getPluginCache().createNewPlugin (tracktion::FourOscPlugin::xmlTypeName, {}), -1, nullptr);

            auto peakWithFaderAt = [&] (float db)
            {
                engine.setTrackVolumeDb (track, db);
                juce::BigInteger tracks;
                tracks.setBit (track->getIndexInEditTrackList());
                const auto file = juce::File::createTempFile (".wav");
                tracktion::Renderer::renderToFile ("Fader", file, engine.getEdit(), range, tracks, true, true, {}, false);
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                float level = 0.0f;
                if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (file) })
                {
                    juce::AudioBuffer<float> audio (2, (int) reader->lengthInSamples);
                    reader->read (&audio, 0, audio.getNumSamples(), 0, true, true);
                    level = audio.getMagnitude (0, audio.getNumSamples());
                }
                file.deleteFile();
                return juce::Decibels::gainToDecibels (level);
            };
            const float oldLoud = peakWithFaderAt (0.0f), oldQuiet = peakWithFaderAt (-40.0f);
            expect (oldLoud > -60.0f, "the synth plays: " + juce::String (oldLoud) + " dB");
            expectWithinAbsoluteError (oldLoud - oldQuiet, 0.0f, 1.0f, "behind the fader it does nothing");

            expect (engine.fixPluginOrder (track));
            const float loud = peakWithFaderAt (0.0f), quiet = peakWithFaderAt (-40.0f);
            logMessage ("Synth with the fader at 0 / -40 dB: before " + juce::String (oldLoud, 1) + " / " + juce::String (oldQuiet, 1)
                          + " dB, now " + juce::String (loud, 1) + " / " + juce::String (quiet, 1) + " dB");
            expectWithinAbsoluteError (loud - quiet, 40.0f, 1.0f);
        }

        beginTest ("Insert rack knobs, project key and recording time survive save and reload");
        {
            AudioEngineManager engine;
            auto* track = engine.addAudioTrack();
            expect (track != nullptr);

            // Tracktion's four-band EQ has 12 parameters: enough to fill the 8 knobs.
            auto eq = engine.getEdit().getPluginCache().createNewPlugin (tracktion::EqualiserPlugin::xmlTypeName, {});
            expect (eq != nullptr);
            track->pluginList.insertPlugin (eq, -1, nullptr);

            const auto candidates = AudioEngineManager::getRackCandidateParameters (*eq);
            expect (candidates.size() > AudioEngineManager::kRackKnobCount);

            // By default the knobs show the first parameters, in order.
            auto shown = engine.getRackParameters (*eq);
            expectEquals (shown.size(), AudioEngineManager::kRackKnobCount);
            for (int i = 0; i < shown.size(); ++i)
                expect (shown[i] == candidates[i]);

            // Choosing a later parameter for knob 2 leaves the others where they were.
            auto* chosen = candidates[candidates.size() - 1];
            engine.setRackParameter (*eq, 2, chosen);
            shown = engine.getRackParameters (*eq);
            expect (shown[2] == chosen);
            expect (shown[0] == candidates[0] && shown[1] == candidates[1] && shown[3] == candidates[3]);

            // A parameter shows on one knob only: choosing it for knob 5 moves it there.
            engine.setRackParameter (*eq, 5, chosen);
            shown = engine.getRackParameters (*eq);
            expect (shown[5] == chosen);
            int count = 0;
            for (auto* p : shown)
                count += p == chosen ? 1 : 0;
            expectEquals (count, 1);
            expectEquals (shown.size(), AudioEngineManager::kRackKnobCount);

            // The project key is the Edit's pitch sequence, and undoable.
            expect (engine.getProjectKey() == AudioEngineManager::ProjectKey { 0, false });
            engine.setProjectKey ({ 6, true });
            expect (engine.getProjectKey() == AudioEngineManager::ProjectKey { 6, true });
            expectEquals (AudioEngineManager::getKeyName (engine.getProjectKey()), juce::String ("F#m"));
            engine.undo();
            expect (engine.getProjectKey() == AudioEngineManager::ProjectKey { 0, false });
            engine.redo();
            expect (engine.getProjectKey() == AudioEngineManager::ProjectKey { 6, true });

            // Timecode: rate and start belong to the project, are undoable,
            // and reach Tracktion's MTC settings, including after an undo.
            {
                using namespace Aerion::Timecode;
                auto& ed = engine.getEdit();
                expect (engine.getTimecodeSettings() == AudioEngineManager::TimecodeSettings {});
                expectEquals (engine.formatTimecode (0.0), juce::String ("00:00:00:00"));

                AudioEngineManager::TimecodeSettings film { Rate::fps24, { 1, 0, 0, 0 } };
                engine.setTimecodeSettings (film);
                expect (engine.getTimecodeSettings() == film);
                // Undoable, so the app marks the project unsaved. (Tracktion
                // attaches that mark from the message loop, which this test
                // does not run, so the undo history is checked instead.)
                expectEquals (ed.getUndoManager().getUndoDescription(), juce::String ("Set Timecode"));
                expectEquals (engine.formatTimecode (0.0),  juce::String ("01:00:00:00"));
                expectEquals (engine.formatTimecode (61.5), juce::String ("01:01:01:12"));
                expect (ed.getTimecodeFormat().type == tracktion::TimecodeType::fps24);
                expectWithinAbsoluteError (ed.getTimecodeOffset().inSeconds(), 3600.0, 1.0e-9);

                expectWithinAbsoluteError (*engine.parseTimecode ("01:00:10:12"), 10.5, 1.0e-9);
                expect (! engine.parseTimecode ("00:59:59:23").has_value(), "before the start time");
                expect (! engine.parseTimecode ("01:00:00:24").has_value(), "frame 24 at 24 fps");

                engine.undo();
                expect (engine.getTimecodeSettings() == AudioEngineManager::TimecodeSettings {});
                expect (ed.getTimecodeFormat().type == tracktion::TimecodeType::fps25, "undo reaches Tracktion");
                expectWithinAbsoluteError (ed.getTimecodeOffset().inSeconds(), 0.0, 1.0e-9);
                engine.redo();
                expect (engine.getTimecodeSettings() == film);
                expectWithinAbsoluteError (ed.getTimecodeOffset().inSeconds(), 3600.0, 1.0e-9);

                // Switching to drop-frame moves a skipped start label on to ;02.
                engine.setTimecodeSettings ({ Rate::fps2997df, { 0, 1, 0, 0 } });
                expect (engine.getTimecodeSettings().start == Parts { 0, 1, 0, 2 });
                expectEquals (engine.formatTimecode (0.0), juce::String ("00:01:00;02"));
                expect (ed.getTimecodeFormat().type == tracktion::TimecodeType::fps30);

                // MTC ports are machine settings; with no port, nothing is sent
                // and chase is off, and choosing a missing port changes nothing.
                const auto savedOut = engine.getMtcOutputPort(), savedIn = engine.getMtcInputPort();
                const bool savedFollow = engine.isFollowingMtc();
                ed.getUndoManager().beginNewTransaction ("Before sync settings");
                const int undoSteps = ed.getUndoManager().getNumActionsInCurrentTransaction();
                engine.setMtcOutputPort ("Aerion Test Port That Does Not Exist");
                engine.setMtcInputPort ("Aerion Test Port That Does Not Exist");
                engine.setFollowMtc (true);
                expect (! engine.isSendingMtc());
                expect (! engine.isChasingMtc());
                expect (! ed.isTimecodeSyncEnabled());
                expectEquals (ed.getUndoManager().getNumActionsInCurrentTransaction(), undoSteps,
                              "sync settings are not edits of the project");
                engine.setMtcOutputPort (savedOut);
                engine.setMtcInputPort (savedIn);
                engine.setFollowMtc (savedFollow);

                engine.setTimecodeSettings ({});
            }

            // Recording time is free space over 2 channels x 24 bits at the sample rate.
            const double recordSecs = engine.getRecordTimeRemainingSeconds();
            if (engine.getBufferInfo().sampleRate > 0.0)
                expect (recordSecs > 0.0, "a drive with free space should give some recording time");
            else
                expectEquals (recordSecs, -1.0);

            // Knob choices and the key are saved with the project.
            const auto chosenId = chosen->paramID;
            const auto tempProj = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                      .getChildFile ("aerion_rack_roundtrip.aerion");
            tempProj.deleteFile();
            eq = nullptr; // must not outlive its Edit
            engine.saveProject (tempProj);
            {
                AudioEngineManager reloaded;
                reloaded.loadProject (tempProj);
                expect (reloaded.getProjectKey() == AudioEngineManager::ProjectKey { 6, true });

                tracktion::Plugin* reloadedEq = nullptr;
                if (auto tracks = reloaded.getAudioTracks(); ! tracks.isEmpty())
                    for (auto* p : tracks.getFirst()->pluginList)
                        if (dynamic_cast<tracktion::EqualiserPlugin*> (p) != nullptr)
                            reloadedEq = p;

                expect (reloadedEq != nullptr);
                if (reloadedEq != nullptr)
                {
                    const auto again = reloaded.getRackParameters (*reloadedEq);
                    expect (again.size() > 5 && again[5]->paramID == chosenId);

                    reloaded.resetRackParameters (*reloadedEq);
                    const auto defaults = reloaded.getRackParameters (*reloadedEq);
                    const auto reloadedCandidates = AudioEngineManager::getRackCandidateParameters (*reloadedEq);
                    expect (defaults.size() > 2 && defaults[2] == reloadedCandidates[2]);
                }
            }
            tempProj.deleteFile();
        }

        // Unsaved-changes tracking (hasUnsavedEdits / markEditSaved) is checked by
        // `AerionBench --verify` instead: Tracktion attaches its change listener
        // on the message loop after an Edit is created, and running the loop here
        // would also run the deferred audio device init this runner must avoid.
    }

private:
    static juce::File writeTestWav (const juce::String& name, double seconds, float sineAmplitude = 0.0f)
    {
        auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
        file.deleteFile();

        const double sampleRate = 44100.0;
        const int numSamples = (int) (seconds * sampleRate);
        juce::AudioBuffer<float> buffer (1, numSamples);
        buffer.clear();
        for (int i = 0; i < numSamples; ++i)
            buffer.setSample (0, i, sineAmplitude * (float) std::sin (juce::MathConstants<double>::twoPi * 440.0 * i / sampleRate));

        juce::WavAudioFormat format;
        if (auto out = std::unique_ptr<juce::FileOutputStream> (file.createOutputStream()))
        {
            if (auto writer = std::unique_ptr<juce::AudioFormatWriter> (
                    format.createWriterFor (out.get(), sampleRate, 1, 16, {}, 0)))
            {
                out.release();
                writer->writeFromAudioSampleBuffer (buffer, 0, numSamples);
            }
        }

        return file;
    }

    static juce::ValueTree clipSnapshot (tracktion::Clip& clip, bool includeState)
    {
        juce::ValueTree cs ("ClipState");
        if (includeState)
            cs.appendChild (clip.state.createCopy(), nullptr);

        if (auto* wave = dynamic_cast<tracktion::WaveAudioClip*> (&clip))
        {
            cs.setProperty ("file", wave->getSourceFileReference().getFile().getFullPathName(), nullptr);
            cs.setProperty (IDs::preFreezeClipType, "audio", nullptr);
            cs.setProperty ("offset", wave->getPosition().getOffset().inSeconds(), nullptr);
            cs.setProperty ("fadeIn", wave->getFadeIn().inSeconds(), nullptr);
            cs.setProperty ("fadeOut", wave->getFadeOut().inSeconds(), nullptr);
        }

        cs.setProperty ("startBeat", clip.getStartBeat().inBeats(), nullptr);
        cs.setProperty ("endBeat", clip.getEndBeat().inBeats(), nullptr);
        return cs;
    }

    static void installFrozenSnapshot (tracktion::AudioTrack& track, const juce::ValueTree& preFreeze)
    {
        auto existing = track.state.getChildWithName (IDs::preFreeze);
        if (existing.isValid())
            track.state.removeChild (existing, nullptr);

        track.state.addChild (preFreeze.createCopy(), -1, nullptr);
        track.state.setProperty (IDs::frozen, true, nullptr);
    }
};

static AudioEngineTests audioEngineTests;
