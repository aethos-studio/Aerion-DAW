# Patches to third-party code

`CMake/ApplyPatches.cmake` applies these at configure time, to whichever
source tree FetchContent uses (including a local
`FETCHCONTENT_SOURCE_DIR_TRACKTION_ENGINE` checkout). A patch already in the
tree is skipped; one that no longer applies stops the configure.

Keep patches small and generic. Put Aerion's own logic in Aerion's code
behind the hook a patch adds.

## tracktion/

| Patch | Why |
|---|---|
| `0001-external-plugin-process-hook.patch` | Adds `EngineBehaviour::processExternalPluginBlock`, which `ExternalPlugin` calls instead of calling the hosted plugin's `processBlock` directly. Aerion overrides it to catch plugin crashes (`Source/PluginFaultGuard.h`). |
| `0002-external-plugin-call-hook.patch` | Adds `EngineBehaviour::callExternalPlugin`, through which `ExternalPlugin` makes its other calls into the hosted plugin: creating the instance (synchronous path), `getStateInformation` when flushing its state and `setStateInformation` when restoring it. When the call reports failure, the plugin's saved state is left as it was. Aerion overrides it to catch crashes there too. |
| `0003-automation-write-mode.patch` | For the automation modes (`EngineBehaviour::enableExperimentalAutomation`, the v2 `AutomationRecordManager`): the write mode keeps writing until playback stops instead of punching out and switching the track to latch when a control is let go, and `AutomatableParameter::startWritingAutomation` starts recording a parameter at its current value, which Aerion calls for the parameters of a track in write mode when playback starts. |
| `0004-idle-audio-threads-sleep.patch` | The audio worker threads spin at the highest priority while the count of queued Nodes says there is work. That count can be wrong while the thread changing it is not running, which starved a normal-priority calling thread for up to 3.6 s. A worker that finds nothing 50 times now sleeps until the next block. Checked with `AerionBench --audio --audio-stall=60000`. |
| `0005-linux-work-area.patch` | JUCE, Linux: `Display::userArea` was the whole monitor, so a maximised window with Aerion's own title bar covered the desktop's top bar and dock. It is now the work area the window manager gives for each monitor, read again when a window is maximised. |
| `0006-linux-virtual-device-channels.patch` | JUCE, Linux: at most 64 channels on ALSA devices that are not hardware. With no saved audio settings every channel is opened, and PipeWire 1.6.2 (Ubuntu) crashes the app when its 128-channel default device is mixed with a stereo one. |
| `0007-practice-speed.patch` | For the Score's practice speed, which uses `EditPlaybackContext::setTempoAdjustment` (made for Ableton Link's small corrections): down to a quarter of the speed instead of half; MIDI and the metronome are timed as they sound, where late notes in a block were lost and early ones came too soon; and `EngineBehaviour::keepPitchWhenSpeedChanges`, with which audio clips and frozen tracks are read through a time-stretcher. |
| `0008-disconnect-ended-plugins.patch` | JUCE: `AudioPluginInstance::disconnectFromPlugin`. On Linux, yabridge runs Windows plugins in processes of their own; when one ends, calls into the plugin throw, some in a thread of yabridge's own, which takes the app down. This swaps the VST3 interfaces for stand-ins that do nothing, so the instance and its editor can still be used and deleted. Aerion calls it when the process ends (`Source/BridgedPluginWatch.h`). Checked with `AerionBench --plugin-lost=<plugin>`. |
| `0009-open-channels-only.patch` | Input and output devices are made only for the channels that were opened. PipeWire offers 64 on Linux; the 62 closed ones were served in every block, and in a debug build each logged a failed assertion from the audio thread, about 5,000 a second. |
| `0010-linux-realtime-audio.patch` | Linux: the audio callback asks for realtime scheduling (it never did), and the audio workers ask for a priority the system grants (99 is refused where the limit is 95, and nobody noticed). Without a realtime limit both run as before. |
| `0011-automation-punch-out-one.patch` | `AutomationRecordManager::punchOut` for a single parameter, which the v2 manager could do but did not offer. Aerion calls it when a track is set to Read during playback, so the other tracks keep recording. |
| `0012-midi-keyboard-touch.patch` | `EngineBehaviour::getIncomingNoteVelocity`, asked for every note a MIDI device sends before anything else sees it, so what is heard, recorded and captured agree. Aerion bends the velocity there for MIDI Keyboard Touch (`Source/KeyboardTouch.h`). |
| `0013-recording-keeps-time.patch` | Incoming MIDI and audio are timed by the sound device's clock and the play head by its own, which runs slower or faster at another practice speed. They stayed apart afterwards, so after two seconds at half speed a recording was written a second too late. The distance is now measured before each block and taken into account. |
| `0014-linux-file-drag.patch` | JUCE, Linux: it knew version 3 of the drag protocol and refused every drag with a newer one. GNOME on Wayland always announces 5, so files dragged in from its file manager never arrived. Also: files that are offered as text too count as files, the data is asked for with the right time, the end of a drag says whether it worked, and the answer is always "copy", never "move", after which a source may delete its file. Checked with `AerionBench --file-drag`. |

Patches apply in file-name order, each on top of the ones before it. Keep their
hunks at least four lines apart: the configure step tests each patch on its own
to see whether it is already in the tree, which fails when a later patch has
changed the context lines of an earlier one. To change
one, edit the files in the engine tree, then regenerate that patch as the
difference from the tree with only the earlier patches applied (LF line
endings, paths relative to the engine checkout, `a/` and `b/` prefixes). With a
single patch, `git diff -- modules > <patch>` from the engine checkout does it.
When updating Tracktion Engine, check that each patch still applies.
