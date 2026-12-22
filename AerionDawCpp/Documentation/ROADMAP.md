# Aerion DAW Roadmap

This document outlines the development path for Aerion DAW. The strategy is simple: **ship a rock-solid, feature-complete DAW first — then layer in the USPs that make Aerion unique.**

In practice that means two phases:

| Phase | Milestones | Goal |
|---|---|---|
| **Complete core** | M6 | In-app updates first, then the last gaps to a modern DAW baseline: full automation, time-stretch, sidechain, controller mapping, templates and metering. |
| **Differentiators** | M7–M10 + Future | What makes Aerion distinct: local AI and audio analysis (M7), composition tools, creative/performance workflows, mix assistance, cloud and collaboration. |

A milestone is done when its items are verified: benchmark targets for performance work (see [`PERFORMANCE.md`](./PERFORMANCE.md)), pixel checks and snapshot renders for UI work (`AerionBench --verify` / `--snapshots`), and smoke tests in CI for engine work.

---

## Where Aerion is now

Milestones 1–5 (editing, mixing, recording and monitoring, project workflow, polish and stability; through **v0.4.0**) are complete; what they delivered is summarised in the [README](../../README.md#shipped-milestones). **Milestone 6 (v0.5.0)** completes the core DAW baseline: the in-app update mechanism (including quiet background updates on quit / Restart Now), sidechain routing, clip gain / normalise / reverse, project and track templates, MIDI learn and default controller mappings, loudness / spectrum / phase correlation meters, full parameter automation, Timeline clip copy / cut / paste / duplicate, Mackie Control surface support, SoundTouch time-stretch, clip gain envelopes, and warp markers. Pre-release test builds use SemVer pre-release tags (`vX.Y.0-alpha.N`) leading up to each milestone release (`v0.5.0`, `v0.6.0`, …).

---

## Milestone 6 — DAW Essentials: Complete Core (v0.5.5)
*Close the gaps every mainstream DAW already covers, so Aerion is complete before it adds differentiators. Several items build on capabilities Tracktion Engine already ships, so they are exposure and UI work rather than new DSP. Built-in (stock) instruments and effects are not part of Aerion: they will come as a separate product (decided October 7, 2026). Aerion hosts the user's plugins; new MIDI tracks start without an instrument.*

- [ ] **Update Mechanism (first; ships in v0.5.5, done once a real update from 0.5.5 to a later release has gone through):** Aerion checks the GitHub releases for a newer version at startup (and on demand from Help → Check for Updates), downloads updates in the background, verifies size and SHA-256, shows **UPDATE READY** in the toolbar, and installs quietly when Aerion closes (or immediately with **Restart Now**). Alpha builds also see pre-releases; a setting turns automatic updates off.
- [x] **Full Parameter Automation:** Automate any plugin or mixer parameter, not just volume and pan. Per-track lane chooser, multiple visible lanes, automation modes (Read / Write / Touch / Latch) that record from UI and controller moves, point thinning, and copy/paste of automation with clips. *Shipped in v0.5.0; automation follows clips when they are moved, copied, cut, pasted and duplicated.*
- [x] **Clip Copy, Paste & Duplicate (v0.5.5):** Multi-select, copy, cut, paste and duplicate clips in the Timeline across tracks, with keyboard shortcuts in every DAW keymap preset and automation following under copied/cut/pasted/duplicated clips when Automation Follows Clips is on.
- [x] **Audio Warping & Time-Stretch (v0.5.5):** Audio clips follow tempo changes (Follow Tempo / auto-tempo), draggable warp markers with detected transient snap ticks for manual timing correction, and per-clip pitch (±48 semitones) and speed (0.25×–4.0×) controls powered by SoundTouch (`TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH=1`). *Higher-quality Rubber Band stretching under GPL remains an option to evaluate later; élastique is ruled out; see [`TIMESTRETCH.md`](./TIMESTRETCH.md).*
- [x] **Sidechain Routing:** Sidechain inputs for hosted plugins that support them, set up from the insert slot's context menu in the Inspector and the Mixer (for ducking, sidechain compression and gating).
- [x] **MIDI Learn & Controller Mapping:** Map hardware knobs, faders and buttons to any parameter by moving the control; mappings saved per project, with user-level defaults for master and track faders and pan.
- [x] **Control Surface Support (v0.5.5):** Mackie Control Universal (MCU, plus up to 3 XT extenders) transport, bank, fader, pan, mute, solo and arm control, configured under **Audio › Control Surfaces…**. *HUI is deferred because Tracktion Engine has no HUI implementation.*
- [x] **Insert Rack (v0.5.5):** The selected track's plugins as cards under the Mixer, each with bypass, editor, preset and eight assignable knobs saved with the project.
- [x] **Transport Bar Readouts (v0.5.5):** Main and second time displays in bars, time or samples, recording time left, song key, and a master level meter with a small fader.
- [x] **Audio Clip Processing (v0.5.5):** Non-destructive clip gain, normalise, reverse, real-time per-clip gain envelope (custom clip plugin that works on normal, reversed and warped clips alike), and per-clip pitch and speed.
- [x] **Project & Track Templates:** Save and start from project templates (tracks, routing, devices, layout) and insert track templates (a track or folder with its devices and sends).
- [x] **Analysis Metering:** Loudness meter on the master (integrated / short-term / momentary LUFS and true peak), spectrum analyser, and phase correlation meter (View › Meters), with loudness targets for common delivery platforms.
- [x] **CLAP Plugin Hosting — Feasibility Spike:** Check how JUCE 8 and Tracktion Engine support CLAP hosting today, then implement it if the support is solid enough. *Done: neither JUCE (8 or 9) nor Tracktion hosts CLAP, and the one JUCE host format is unfinished, so CLAP hosting is not implemented in M6; see [`CLAP_SPIKE.md`](./CLAP_SPIKE.md). Revisit after out-of-process plugin hosting.*

---

## Milestone 7 — Local AI & Audio Analysis (v0.6.0)
*Useful machine learning that runs on your computer: stem separation, audio-to-MIDI, and tempo, key and chord detection. Decided December 21, 2026, from the owner's research on what working engineers want (local utility ML, yes; generative music, AI credits, cloud training on user audio and idle background CPU, no). The full plan — licences, architecture, files and verification — is in [`MILESTONE_7.md`](./MILESTONE_7.md), the single source of truth for M7 work.*

**Aerion's AI pledge:** every AI feature is local, optional and off until you download its model. Your audio never leaves your computer. No generative music, no credits or subscription, no background process or CPU use when idle.

- [ ] **Stem Separation Spike (first):** Run HTDemucs (MIT) through ONNX Runtime from a console tool on a 3-minute song; record time, memory, model size and quality in `LOCAL_AI_SPIKE.md`; go / no-go for Stem Separation in M7.
- [ ] **ONNX Runtime Integration & Local AI Service:** Prebuilt ONNX Runtime (MIT) linked behind `AERION_ENABLE_LOCAL_AI`; a background job queue whose thread only exists while a job runs, with progress and cancel; replaces the `AIManager` mock.
- [ ] **Model Manager:** Download on demand, verify (SHA-256), update and remove models; size and licence shown for each. Models are not in the installer.
- [ ] **Analysis Cache:** Tempo, key, chord, transient and pitch results stored per audio file and reused; stems are cached as WAV.
- [ ] **Tempo & Key Detection:** Detect Tempo / Detect Key on audio clips (Tracktion `TempoDetect` and Aerion's own chroma key finder; no download needed), and apply the result to the project.
- [ ] **Real Audio-to-MIDI:** Convert to MIDI… with Spotify Basic Pitch (Apache-2.0): preview, thresholds and minimum note length, then commit to a new MIDI track.
- [ ] **Stem Separation:** Separate Stems… into vocals, drums, bass and other, as four time-aligned tracks in a folder under the source track, which is muted, not deleted. All undoable.
- [ ] **Chord Detection (first pass):** Chord names written as Timeline markers, to become Chord Track data in M8.
- [ ] **GPU Acceleration:** DirectML (Windows) and CoreML (macOS) with an Auto / CPU / GPU setting and automatic fallback to CPU.
- [ ] **Timecode & Sync:** SMPTE timecode in the transport display and ruler (23.976 / 24 / 25 / 29.97 drop / 30 fps), a project start time (e.g. 01:00:00:00), and MIDI Time Code out and in, so Aerion can follow or lead a video player or another DAW. *Moved up from Future after tester feedback (October 12, 2026): scoring to picture. Independent of the AI work.*

---

## Milestone 8 — Pro Composition & Audio Editing (v0.7.0)
*Close pro-composition DAW gaps for songwriters, composers, and vocal producers. Moved from M7 on December 21, 2026.*

*Custom keyboard shortcuts shipped in Milestone 4, and presets with other DAWs' keys (Cubase, Pro Tools, Logic Pro, Ableton Live, Studio One, REAPER) in v0.5.3 — see `AerionKeymap` / `AerionKeymapPreset` / `KeyboardShortcutsPanel`.*

- [ ] **Video Track:** Import a video file, show it in a floating or docked video window that follows the transport frame-accurately, with an offset, a thumbnail lane on the Timeline, and audio extraction from the video. Builds on Timecode & Sync (M7). Needs a decoder decision (platform frameworks: Media Foundation / AVFoundation, or FFmpeg and its licence).
- [ ] **Command Palette + Action Registry:** Centralise every menu item, toolbar action, shortcut, and context command behind a single action registry. This becomes the foundation for custom keymaps, macros, command search, and eventual scripting.
- [ ] **Macro Actions:** Let users chain existing commands into named macros, assign shortcuts, and store them in the project/user settings. This is the REAPER-style productivity bridge before full scripting.
- [ ] **Chord Track:** Add a global chord lane above the Timeline. Chords should be insertable/editable on the ruler, saved in the `.aerion` project, and exposed to MIDI tools and future Session Players. Takes over the chord markers from M7's Chord Detection.
- [ ] **Scale-Aware Piano Roll:** Add global/project scale selection, per-clip scale override, "highlight in scale", "filter to scale", and scale quantize for selected MIDI notes.
- [ ] **Arrangement Variants / Scratch Pads:** Add alternate arrangement lanes or scratch pads so users can try song structures without duplicating projects. Keep clips linked where possible; allow committing a scratch arrangement back to the main Timeline.
- [ ] **ARA / Integrated Pitch Workflow — Feasibility Spike:** Evaluate Tracktion Engine/JUCE support for ARA2 hosting and define the save/load/render contract for Melodyne/RePitch-style workflows.
- [ ] **Pitch + Timing Editor (First Pass):** If ARA is viable, integrate ARA plugin workflows. If not, build on M7's analysis cache: transient markers, basic pitch display, and elastic timing handles as a stepping stone.
- [ ] **Mastering / Project Page:** Add a release workspace for song sequencing, loudness analysis, inter-song spacing, export presets, revision notes, and album/EP delivery exports.

---

## Milestone 9 — Creative Production & Performance (v0.8.0)
*Close the Ableton / Bitwig / FL Studio gaps for loop-based writing, modulation, and beat production. Moved from M8 on December 21, 2026.*

- [ ] **Clip Launcher:** Add a non-linear scene/clip grid beside the Arranger. Clips should launch in sync, support follow actions later, and record performances back into the Timeline.
- [ ] **Pattern / Step Sequencer:** Add a drum-and-melody pattern editor with per-step velocity, probability, repeat, gate, and resolution. Patterns should appear as Timeline clips and open in a dedicated editor.
- [ ] **MIDI Operators:** Add note probability, repeats, randomisation, and conditional playback to MIDI clips, inspired by Bitwig Operators and modern generative sequencers.
- [ ] **Generative MIDI Tools:** Add transform/generate tools for chords, basslines, arpeggios, melodies, rhythms, humanise, strum, density, and variation. These should be deterministic when seeded so results can be recalled. *Rule-based, not AI-generated music (see the M7 pledge).*
- [ ] **Unified Modulation System:** Add track/clip modulators (LFO, envelope follower, step modulator, random, macro controls) assignable to plugin parameters, mixer parameters, and selected clip parameters.
- [ ] **Macro Controls:** Add per-track and per-project macro knobs that can control multiple destinations with ranges and polarity.
- [ ] **MPE Editing:** Extend the Piano Roll to display and edit per-note pitch, pressure, slide/timbre, and pan where supported by MIDI data and hosted instruments.
- [ ] **Sample / Loop Browser Intelligence:** Favourites, tags, "find similar sounds", and one-click preview sync to the project tempo, using M7's tempo/key detection and analysis cache.
- [ ] **Live Performance Mode:** Add a performance-focused workspace with large transport, launcher scenes, mixer macros, panic/stop-all, and hardware MIDI mapping.
- [ ] **Out-of-process plugin hosting:** run each third-party plugin in its own process, with audio and MIDI passed through shared memory and its editor hosted across the process boundary. Needed for crashes in an open plugin editor and for any plugin crash on macOS, which cannot be recovered in-process. Also the route to CLAP and ARA hosting ([`CLAP_SPIKE.md`](./CLAP_SPIKE.md)). A large architectural change; may be pulled forward as its own item.

---

## Milestone 10 — Mix Assistance, Cloud & Collaboration (v0.9.0+)
*Make Aerion feel distinct instead of just feature-complete. The local AI foundation (ONNX Runtime, Model Manager, Audio-to-MIDI, Stem Separation) moved to M7 on December 21, 2026; the AI items left here follow the same pledge.*

- [ ] **AI-Assisted Mixing:** Add gain staging suggestions, masking warnings, EQ matching, loudness targets, and mix snapshot comparison. Suggestions only, applied by the user.
- [ ] **AI Arrangement Assistant:** Use Chord Track, markers, clip metadata, and arrangement variants to suggest intros, drops, bridges, edits, and alternate structures.
- [ ] **Cloud Project Sync:** Sync `.aerion` project files plus referenced audio to Google Drive first, then abstract the provider layer for future services. *Scaffolding exists: `GoogleDriveClient` (OAuth2/PKCE, Browser Cloud tab) — OAuth client credentials must be configured before login works in the field.*
- [ ] **Version History:** Browse project snapshots, compare metadata, restore prior versions, and recover individual clips or mix states.
- [ ] **Collaboration Sessions:** Real-time or near-real-time multi-user project sessions with conflict rules for clips, tracks, mixer state, and comments.
- [ ] **Mobile Companion App:** Remote transport, marker navigation, recording controls, monitor mix controls, and macro control surface.

---

## Candidates — Engineering & Finishing Workstation
*Not yet assigned to a milestone. From the owner's research (December 2026): working engineers run several DAWs, and a new one wins its first seat as a clean mixing, editing and finishing environment that plugs into the others.*

- **DAWproject import / export:** the open project format from Bitwig and PreSonus (Cubase/Nuendo 14+, Studio One, Bitwig), with careful plugin-state translation.
- **Control Room / monitor bus:** kept out of exports; speaker switching, mono / dim checks, room-correction slot, headphone cue mixes.
- **Loudness-matched reference A/B:** compare against external WAV/FLAC files and internal tracks or mix snapshots, with band soloing and gain-matched bypass of a plugin chain.
- **Plugin latency readout and zero-latency bypass:** per-plugin sample latency shown in the Mixer; a bypassed or disabled plugin adds no delay; hardware inserts that measure their own delay.
- **Client-review markers:** import timestamped notes (CSV / JSON) from review services as markers you can tick off.
- **Scripting / RPC / MCP API:** documented session control plus live LUFS, true peak, spectrum and phase readings, with confirmation before destructive edits.
- **AAF / OMF import with repair:** split-mono pairs, mixed sample rates and missing media reported before load.

---

## Future — USPs & Differentiators (v1.0+)

These are long-horizon expansions after the DAW core, pro workflows, creative tools, AI, and cloud foundations are stable.

### Linux Support
Adding support for Linux Systems (Flatpak)

---

## Trademarks

- **ASIO** is a trademark and software of Steinberg Media Technologies GmbH. The Steinberg ASIO SDK is bundled in-tree at `AerionDawCpp/External/ASIO-SDK_*/` under GPLv3; the official ASIO-compatible mark appears small on the splash (bottom-left) and with full attribution in the About dialog.
- **JUCE** is a trademark of Raw Material Software Limited.
- **VST** is a trademark of Steinberg Media Technologies GmbH (Aerion uses VST3 plugin hosting only).
