<p align="center">
  <img src="AerionDawCpp/Resources/aerion_logo_horizontal.svg" alt="Aerion DAW Logo" width="800">
</p>

**Aerion DAW** is a native digital audio workstation built in **C++20** with **JUCE 8** and the **Tracktion Engine v3.2**. It targets serious home and project-studio production on **Windows 11** first, with **macOS** builds supported through CI and release packaging.

**Current version:** v0.7.4 Alpha · **Latest milestone:** M8 — Pro Composition & Audio Editing · **[User Manual](Aerion-DAW-Manual.html)**

[![Build & Smoke Tests](https://github.com/aethos-studio/Aerion-DAW/actions/workflows/build-test.yml/badge.svg)](https://github.com/aethos-studio/Aerion-DAW/actions/workflows/build-test.yml)

---

## About

Aerion is a free, open-source DAW for writing, recording, mixing and finishing whole songs. It comes with the instruments and effects to do it: 24 plugins of its own, the **Aetheris Suite**, from war drums and Celtic instruments to guitar amps and long ambient reverbs. It also hosts your own VST3 plugins, and Audio Units on a Mac.

Three things guide it:

- **Everything in reach.** A Command Palette for every command, panels you can put where you want them, and keymaps for people who come from another DAW.
- **Your work stays yours.** Projects are single files on your own computer, edits never change your recordings, and there is no account to make.
- **AI only when you ask.** It is optional, off until you turn it on, and your audio never leaves your computer.

Aerion is made by Aethos Studio and licensed under the GNU GPL v3. It is an **alpha**: you can finish a song with it today, but it is young, so keep backups and [tell us what breaks](https://github.com/aethos-studio/Aerion-DAW/issues).

---

## What Aerion is today

Aerion is a **working alpha DAW**. You can record, edit, mix, and export a complete song session on Windows today. Milestones 1–8 are complete: editing, mixing, recording, project workflow, polish and stability, the complete core, local audio analysis and, since **v0.7.0 Alpha**, composition tools, a pitch editor, a workspace you can rearrange and the Aetheris Suite. **v0.7.1** and **v0.7.2** refine them, and **v0.7.3** adds the Score and Stormcrest.

**Aerion's AI pledge:** AI in Aerion is optional, runs only when you ask for it, and your audio never leaves your computer. **Refract**, Aerion's AI tools (Convert to MIDI, Separate Stems, Break Down Song and the Refract chat), is opt-in: the Windows installer offers it as a component you tick, and on macOS you turn it on in Aerion. The audio tools work on your computer alone; their models come with Aerion, so nothing is downloaded. The **Refract chat** is the one part that goes online, and only after you enter your own API key: it carries out tasks in your project, writes MIDI parts and helps you mix when you ask. No credits sold by Aerion, no background CPU use when idle. Cloud project sync is still scaffolding only.

---

## What you can do

### Arrange and edit

- Multi-track **audio**, **MIDI**, and **folder** tracks with free reordering and submix folders
- **Position-aware drag-and-drop**: ghost previews, grid snap, consecutive multi-file import
- Clip trim, split, move, nudge, multi-clip **copy / cut / paste / duplicate** across tracks, fades, comps, loop regions, and markers
- Select clips with a **box**, move or **Alt-drag to copy** them together, and mute, reverse, normalise, tune or change the gain of all of them at once
- Non-destructive **clip gain**, **real-time clip gain envelope**, **normalise**, **reverse**, **Follow Tempo** time-stretching, per-clip **pitch** (±48 st) & **speed** (0.25×–4.0×), and **warp markers** with detected transient snap ticks
- **Follow Playback** (on by default) in the timeline and piano roll
- **Piano roll** with note editing, velocity lane, MIDI CC / pitch-bend lanes, snap, **quantize** with strength and swing, and **Humanize**
- **Play with the computer keyboard**: letters as piano keys, to play and record any instrument without a MIDI keyboard
- **Tempo map** and **time signature** changes on the timeline ruler, and **tap tempo**
- **MIDI file import** (`.mid`): drag in or import, one track per part
- **Guitar Pro import** (`.gp3`, `.gp4`, `.gp5`, `.gpx`, `.gp`): one track per part, with its tuning, frets, playing techniques, chords, lyrics, repeats and triplet feel
- **Automation** of volume, pan, sends and any plugin parameter, in several lanes per track, drawn or recorded (Read / Touch / Latch / Write), following clips when they are moved, copied, cut, pasted or duplicated

### Compose
- **Chord Track**: write, copy and transpose chords on their own lane, hear them, and turn them into MIDI with one command
- **Score**: the clip in the Piano Roll as notation and guitar tablature, written with the keyboard or mouse, with two voices, any tuning, drum notation and playing techniques (bends, slides, hammer-ons, harmonics and more) that Ravenstring and Grimroot play string by string, and the sustain pedal
- **Score files and paper**: print or save as PDF, export MusicXML, ASCII tab and MIDI, and open MusicXML and ASCII tabs
- **Whole songs in the Score**: all tracks in one score, repeats, endings, segno and coda shown once and played in full, sections, lyrics, triplet feel, chord diagrams and a chord finder
- **Practice tools in the Score**: a speed trainer that loops a passage and gets faster, playback at 25 to 150% with the pitch kept, a fretboard and keyboard, and a scale finder
- **Keys and scales** that can change along the song; the Piano Roll highlights the scale, hides other rows or snaps notes to it
- **Pitch Editor**: move, tune and stretch the single notes of a voice or instrument, or correct a selection to the key. The recording itself is never changed

### Aetheris Suite
24 instruments and effects come with Aerion, each with presets, a page of help and full control by Refract:
- **Thunderhide** (drums), **Grimroot** (bass), **Ravenstring** (electric guitar with its amps, steel-string and nylon-string acoustic guitars) and **Feywind** (Celtic instruments), played from recordings that are in the public domain or free for any use. Thunderhide has layered **war drums** for the biggest moments
- **Veilwalker**: hold a chord and hear a cinematic landscape, deep in the low octaves and light in the high ones; **Nightspire** (synth) and **Shardkeeper** (sampler)
- **Ivorygrave**: a concert grand and an upright piano, recorded key by key, with half pedal, soft pedal, string resonance and a felt tone, and an electric piano
- **Ironmaw**: a guitar amp that also loads Neural Amp Modeler captures
- **Everdeep** (very long, swelling reverb), **Voidtide** (echoes that dissolve into clouds), Stonehall, Echowraith, Tidewheel, Warpulse and Emberbite, plus EQ, Compressor, Gate, De-Esser, Limiter, Utility and Tuner
- **Stormcrest**: a mastering tool that listens to your song, matches its tone, width and dynamics to a style or to a song you like, and brings it to the loudness you choose
- **Beats & Riffs**: ready-made MIDI patterns by style, to drag onto a track
- **As VST3 plugins** too, for other music programs: a component of the Windows installer, a folder in the macOS disk image

### Make it yours
- **Workspaces**: dock, tab, resize and detach every panel; themes (dark, light, high contrast) and a theme editor; presets for users of other DAWs
- **Command Palette** for every command, and **macros** that run several as one undo step

### Analyse (Refract)

- **Detect Tempo** and **Detect Key** on audio and MIDI clips, with one-click Set for the project; a tempo suggestion for imported loops
- **Detect Chords**: every common chord type, inversions as slash chords, written as markers on the ruler
- **Convert to MIDI** with Spotify's Basic Pitch: live preview, sensitivity and shortest-note controls, pitch bends
- **Separate Stems** into vocals, drums, bass and other with HTDemucs, as time-aligned tracks in a folder, all undoable
- **Break Down Song**: the instruments in a finished recording and when they play, how the arrangement is built, and the level, width and dynamics of each part
- Runs on [ONNX Runtime](https://onnxruntime.ai) on the CPU, at low priority; results are cached per audio file
- Convert to MIDI, Separate Stems and Break Down Song come with **Refract**, opt-in on both systems: a component of the Windows installer, a switch in **Audio › Refract Models…** on macOS; tempo, key and chord detection are always there

### Refract chat (optional, online)

- A chat in the Browser, or in its own window, that does things in the open project: write and change MIDI parts (melodies, basslines, chords, drums), name, colour and group tracks, set levels, move clips, add plugins and set their parameters, add markers
- Helps mix: measures the song or single tracks (loudness, true peak, frequency balance, stereo), sets plugins by their real values, measures again, and tells you what it changed
- Works in other makers' plugins as well: sets their parameters, saves and loads presets for any of them, and on Windows, once you allow it, uses their windows by looking at them and clicking
- Uses your own API key from **Anthropic (Claude)**, **OpenAI** or **Google (Gemini)**, set up once for all projects and kept in Windows Credential Manager or the macOS Keychain; the provider bills you by use
- Sends what you type and project details (track, clip and plugin names and settings, notes, measured levels, and pictures of the plugin windows you let it work in) to that provider, never audio; off until you enter a key
- Asks before it deletes anything, and never records

### Record

- Per-track **record arm**, input routing, and monitor modes (Auto / On / Off)
- **ASIO**, WASAPI, and DirectSound on Windows; CoreAudio on macOS
- Metronome on its own bus (it never reaches the master plugins, meters or exports), count-in, punch in/out, plugin delay compensation
- **SMPTE timecode** (23.976 / 24 / 25 / 29.97 DF / 30 fps) with a project start time, and **MIDI Timecode** out and in
- Live recording waveform that grows under the playhead

### Mix

- Real-time level meters, faders, pan, mute, and solo
- **Detachable mixer** window and per-track inspector
- Phase invert, mono sum, HPF/LPF quick filters
- Serial **insert** chain with bypass and drag-to-reorder, on tracks, folders and the master; copy a plugin with its settings to another track
- **Sidechain** input for plugins that have one, fed from any audio track
- **Sends** to buses and mix **snapshots**
- **MIDI learn** with user-level default mappings, plus **Mackie Control Universal (MCU + up to 3 XT extenders)** control surface support
- **Loudness** (BS.1770-4 LUFS & true peak), **phase correlation**, and **spectrum analyser** meters
- **VST3** plugin hosting (Windows and macOS) and **Audio Units** (macOS)

### Project and export

- Save and load **`.aerion`** project files with full round-trip state
- Collect & save, auto-save, and crash recovery
- **Project templates** (with or without clips)
- **Plugin crash protection** (Windows): a plugin that crashes while processing audio, loading, saving or restoring its settings, or opening its editor is caught and switched off, and the session keeps going; plugin scanning runs in a separate process
- **Accessibility**: screen-reader labels and keyboard control for the Mixer, Transport, Toolbar, Inspector, track headers, clips and notes (F6 moves between panes)
- **Freeze / bounce** tracks; mixdown and **stems** export to WAV / AIFF / FLAC / OGG
- Customisable **keyboard shortcuts** (`.aerionkeys` import/export)
- **Workspace layouts** — built-in Editing / Mixing / Recording presets plus saved custom layouts

---

## Platforms

| Platform | Status |
|---|---|
| **Windows 11 / 10 (x64)** | Primary development and daily-use target. Visual Studio 2022 + MSVC. |
| **macOS** | Secondary. Built and packaged via GitHub Actions (universal ARM64 + Intel DMG). Refract needs Apple silicon. |
| **Linux (x64)** | New. Built and tested on Ubuntu and Fedora via GitHub Actions, with `.deb` and `.rpm` packages. ALSA and JACK (PipeWire works through both). Refract can't work inside other makers' plugin windows here. |

---

## Shipped milestones

**Milestone 1 — Editing (v0.0.1).** Trim, split, move and nudge clips; clip gain and fade handles; record takes and comp them; loop range and markers; snap to grid; in the Piano Roll, quantize, a velocity lane and MIDI CC / pitch-bend lanes.

**Milestone 2 — Mixing (v0.1).** Phase invert, mono sum and high-pass / low-pass quick filters per track; clip indicators and a K-14 meter scale on the master; folder tracks that can be submix buses, with mute and solo passing down to their tracks; sends to new buses; an insert chain with bypass and drag-to-reorder; mix snapshots.

**Milestone 3 — Recording & Monitoring (v0.2).** Monitor modes (Auto / On / Off); an audio input and a MIDI controller per track; plugin delay compensation; count-in, metronome with level and accented downbeat; punch in/out; a live waveform while recording; ASIO, WASAPI, DirectSound and Core Audio, with a one-click reset of the audio settings.

**Milestone 4 — Project & Workflow (v0.3).** Projects saved as one `.aerion` file, Collect & Save, freeze; mixdown and stem export to WAV / AIFF / FLAC / OGG with a preview, presets and file-name wildcards; tempo map and time-signature changes on the ruler; customisable keyboard shortcuts; recent projects; auto-save and crash recovery.

**Milestone 5 — Polish & Stability (v0.4).** A fast interface (every measured repaint fits a 60 Hz frame at 1080p) and a lean audio engine (4.6 % of a 128-sample block at the 99th percentile for 32 tracks); UI scaling up to 200 %; resizable tracks; plugin crash protection on Windows and out-of-process plugin scanning; screen-reader and keyboard access; a log console and local crash reports; workspace layouts; CI on Windows and macOS and signed-when-possible installers.

**Milestone 6 — Complete Core (v0.5.5).** Quiet background updates (`UPDATE READY` / `Restart Now`), sidechain routing, project and track templates, MIDI learn with default mappings, Mackie Control Universal (+ XT extenders) surface support, BS.1770-4 loudness / phase correlation / spectrum meters, full parameter automation (Read / Touch / Latch / Write, multi-lane, thinning, automation following clips across move / copy / cut / paste / duplicate), Timeline multi-clip copy / cut / paste / duplicate with DAW shortcut presets, SoundTouch time-stretching (Follow Tempo, per-clip speed and ±48 st pitch), real-time per-clip gain envelopes, audio warp markers with detected transient snap ticks, an insert rack under the Mixer with eight assignable knobs per plugin, and a transport bar with two switchable time displays, recording time left, song key and a master meter and fader.

**Milestone 7 — Local AI & Audio Analysis (v0.5.6).** Tempo, key and chord detection, audio-to-MIDI and stem separation on your own computer, and the optional Refract chat.

**Milestone 8 — Pro Composition & Audio Editing (v0.7.0).** A Chord Track, keys and scales along the song, a scale-aware Piano Roll, a Pitch Editor, a workspace that can be rearranged, a Command Palette with macros, and the Aetheris Suite, inside Aerion and as VST3 plugins.

---

## Recent progress (January 2027)

**v0.7.4 Alpha** is about keys and playing. **Ivorygrave** brings a grand, an upright and an electric piano. You can play and record with the computer keyboard, quantize with strength and swing, and humanize. The Score shows and writes the sustain pedal, and opens Guitar Pro 6 to 8 files. Clips and notes can be reached from the keyboard and with screen readers, and on Linux Aerion's shortcuts work while a plugin window has the focus and updates install themselves. **Break Down Song** listens to a finished recording and tells you which instruments play when and how each part sits in the mix, on your own computer.

**v0.7.3 Alpha** adds the **Score**: notation and guitar tablature with playing techniques, Guitar Pro 3 to 5 import, whole songs, printing, MusicXML and practice tools. **Stormcrest** finishes a song: it listens, compares it with a style or a song you like, and sets tone, width, dynamics and loudness. Aerion runs far lighter on Linux and can use many Windows plugins there through yabridge.

**v0.7.2 Alpha** makes recording and arranging quicker: Capture MIDI keeps what you just played, Join Clips, mute, solo and arm on several tracks at once, favourite and recently used plugins, your own, cloud and network folders in the Browser, a window that announces updates, and each plugin's delay in the insert bar.

**v0.7.1 Alpha** refines v0.7.0: war drums in Thunderhide, a Veilwalker that follows the octave you play in, a picture of every instrument in Feywind, clips selected with a box and edited, moved or copied together, plugins that are easy to move in the insert bar and can be copied to other tracks, tap tempo, and keys to jump between markers. Undo now also covers moving a plugin.

**v0.7.0 Alpha** ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.7.0)) completes **Milestone 8**: the Aetheris Suite, the Chord Track, scales, the Pitch Editor, workspaces, the Command Palette and macros.

**v0.5.6 Alpha** ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.6)) completes **Milestone 7**: Refract's audio analysis.

**v0.5.5 Alpha** ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.5)) completes **Milestone 6 (Complete Core)** in full (Milestone 7 follows in v0.5.6). On top of the automation, metering, MIDI learn, sidechain and template work from the 0.5 alpha series, it adds quiet background updates without installer windows, Timeline multi-clip selection with copy / cut / paste / duplicate, Mackie Control Universal + XT extender support, SoundTouch Follow Tempo / speed / pitch time-stretching, a real-time per-clip gain envelope, audio warp markers with transient snap ticks, an insert rack that shows the selected track's plugins with assignable knobs under the Mixer, and a fuller transport bar (main and second time displays, recording time left, key, master level).

**v0.5.4 Alpha** ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.4)) completes **Full Parameter Automation** (Milestone 6): automate volume, pan, sends and any plugin parameter in several lanes per track; record it while playing with per-track Read / Touch / Latch / Write modes, from the mixer, a plugin's own window or a MIDI controller; thin or clear a lane; and let automation follow clips when they move. The piano roll's playhead now costs a fraction of what it did during playback.

**v0.5.3 Alpha** ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.3)) completes three more Milestone 6 items: a spectrum analyser and phase correlation meter (View > Meters), default MIDI mappings for new projects and tracks, and the CLAP hosting spike (verdict: not now). From tester feedback it adds separate horizontal and vertical zoom for the timeline, and keyboard shortcut presets for Cubase, Pro Tools, Logic Pro, Ableton Live, Studio One and REAPER. It also fixes meters that read on a different scale from their fader, the Inspector after a plugin drop, a stray focus frame and a freeze in the Export Mixdown preview.

**v0.5.2 Alpha** adds three Milestone 6 features and two fixes ([release notes](https://github.com/aethos-studio/Aerion-DAW/releases/tag/v0.5.2)):

- **Track templates**: save a track or folder with its plugins and sends, insert it into any project (Track > Insert from Template)
- **MIDI learn**: map controller knobs and faders to track faders, pan and plugin controls; mappings are saved with the project
- **Loudness meter**: integrated, short-term and momentary LUFS and true peak of the master output, against streaming and broadcast targets (View > Loudness Meter)
- Dragging a plugin or file from the Browser shows a small chip instead of the whole panel, and the Inspector keeps the master selected when you bypass one of its plugins

**v0.5.1 Alpha** is the first update through the in-app updater. It adds:

- **Follow Playback on by default**, and a following playhead in the piano roll
- **Master bus inserts** shown and editable in the mixer and Inspector (they could be added but not removed in v0.5.0), plus **Bypass All Master Plugins**
- **Clip gain, normalise and reverse** from the clip's right-click menu and a new Clip section in the Inspector
- **Sidechain routing** from a plugin's right-click menu
- **Project templates** — File → Save as Template… / New from Template
- **Plugin scan at every start**, in the background and shown on the splash; only new or changed plugins are loaded
- **Shortcuts in the macOS menu bar**, following the user's keymap

**v0.5.0 Alpha** is the first public release. The last days before it added:

- **Updates from inside Aerion** — Aerion checks GitHub for a newer release, shows what changed, downloads the installer, checks its checksum and installs it; **Help → Check for Updates** checks on demand
- **Follow Playback** — **Transport → Follow Playback**, the toolbar button or **F** keeps the playhead in view while the song plays
- **At home on a Mac** — menus in the menu bar at the top of the screen, Command shortcuts and the Mac Delete key, the native title bar, and trackpad gestures (two-finger scrolling and pinch zoom, also on Windows precision touchpads)
- **Installer** — waits for a running Aerion to close instead of failing; the Windows installer is signed with a certificate kept in Keeper
- **Piano Roll** — stays fast with thousands of notes selected (63 ms → 7 ms per repaint)
- **User manual** — [`Aerion-DAW-Manual.html`](Aerion-DAW-Manual.html), built into the app; **Help → User Manual** opens it in your browser

---

## Known limits

| Area | State |
|---|---|
| Performance | UI and audio targets met |
| Plugin crash protection | Windows catches crashes while processing, loading, saving, restoring and opening editors. Crashes inside an open editor, and all plugin crashes on macOS, need out-of-process plugin hosting (planned for Milestone 9) |
| Error reporting | Done: the app log shows in a **Console** bottom-panel tab; a crash writes a local report (stack, log, Windows minidump) that the next launch points to |
| High-DPI / UI scaling | Done: **View → UI Size** (Auto / 100–200 %) scales the whole interface; the Timeline stays fast and sharp on scaled displays |
| Track heights | Done: drag a track's bottom edge (or use Track Height in its context menu); saved per track |
| Tests | Smoke tests for `ProjectData`, `AerionKeymap`, `AudioEngineManager` (incl. plugin settings, track heights, clip gain / reverse and sidechain sources through save and load, normalise, templates, master inserts, automation override), graphics engine choice, UI size, plugin fault handling (processing and saving) and dialogs; `AerionBench --verify` (pixel checks, fader drags, accessibility) runs in CI at 100 % and 125 % UI size and passed on Windows and macOS for v0.4.0; `AerionBench --audio` measures the audio side |
| Packaging | Windows NSIS and macOS DMG; production signing and notarization wait on paid certificates (the workflow runs them once the secrets are added) |
| Accessibility | Mixer, Transport, Toolbar, Inspector and track headers; Timeline clips and Piano Roll notes not yet |
| Refract Tools | Done (M7): tempo, key and chord detection, Convert to MIDI (Basic Pitch), Separate Stems (HTDemucs), Break Down Song (EfficientAT) on ONNX Runtime, CPU only; GPU acceleration deferred |
| Cloud | Google Drive client has placeholder OAuth credentials |

---

## Getting started (Windows)

### Prerequisites

- **CMake** 3.20+
- **Visual Studio 2022** with the *Desktop development with C++* workload (MSVC, x64)
- **Git** (Tracktion Engine is fetched on first configure, and Aerion's small engine patches in `AerionDawCpp/Patches/` are applied with `git apply`)

Open the **repository root** in your editor. Root `CMakePresets.json` includes the Aerion presets; `.vscode/settings.json` points CMake Tools at `AerionDawCpp/`.

### Build

From the repository root in **PowerShell**:

```powershell
# Configure + build (Debug)
cmake --preset win-msvc-debug -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug

# Release
cmake --build build --preset win-msvc-release

# Smoke tests
cmake --preset win-msvc-debug-tests -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug-tests
ctest --test-dir build -C Debug --output-on-failure
```

If a full build fails in one of Tracktion's example programs, build only Aerion's targets:

```powershell
cmake --build build --config Debug --target AerionDaw AerionTests --parallel
```

The app binary:

```text
build\AerionDaw_artefacts\Debug\Aerion DAW.exe
```

For release packaging, see the workflows in [`.github/workflows`](.github/workflows).

### CI and releases

Both GitHub Actions workflows are **manual only** (`workflow_dispatch`):

- **build-test** — Debug build + smoke tests on Windows and macOS, and a check of the suite's VST3 plugins
- **release-package** — Windows NSIS installer and macOS DMG published to a GitHub Release, signed and notarized when the signing secrets are set (the secrets are listed at the top of [`package-release.yml`](.github/workflows/package-release.yml))

Run them from the [Actions tab](https://github.com/aethos-studio/Aerion-DAW/actions).

---

## Architecture

Aerion follows strict **Model–View–Controller** separation:

| Layer | Component | Role |
|---|---|---|
| Model | `ProjectData` | `juce::ValueTree` is the single source of truth for project state |
| Controller | `AudioEngineManager` | Wraps the Tracktion `Edit`, transport, and real-time audio graph |
| View | JUCE components | Observe the ValueTree; UI repaints when state changes |

Application code lives under `AerionDawCpp/Source/`. Each UI view (Timeline, Mixer, Piano Roll, Inspector, Browser, Transport, menu bar, toolbar, dialogs) has its own header in `Source/Views/`; `UIComponents.h` includes them all. Shared drawing code (theme, icons, cached layers, dialogs) is in `Source/UI/`.

Aerion carries three small patches to Tracktion Engine in `AerionDawCpp/Patches/` (hooks around hosted plugin calls and `processBlock` for plugin crash protection, and an automation Write-mode fix). CMake applies them at configure time.

---

## Repository layout

```text
Aerion-DAW/
  README.md                 This file
  Aerion-DAW-Manual.html    The user manual (also built into the app)
  LICENSE                   GPLv3
  CMakePresets.json         Includes AerionDawCpp presets
  .github/                  CI workflows
  AerionDawCpp/             CMake project root
    Source/                 Application code
      Views/                One header per UI view
      UI/                   Theme, icons, cached layers, dialogs
      Tests/                Smoke tests and the AerionBench paint benchmark
    Patches/                Aerion's patches to Tracktion Engine
    CMake/                  CMake helpers (patch application, packaging)
    Resources/              Icons, fonts, SVG assets
    External/               Third-party SDKs (e.g. Steinberg ASIO on Windows)
    Tools/                  Dev helper scripts
```

Build output (`build/`), IDE caches, and local scratch folders are gitignored.

---

## System requirements

| | Minimum | Recommended |
|---|---|---|
| **OS** | Windows 10 (64-bit) | Windows 11 (64-bit) |
| **CPU** | Intel Core i5 / AMD Ryzen 5 | Intel Core i7 / AMD Ryzen 7 |
| **RAM** | 4 GB (8 GB to separate stems) | 16 GB |
| **Graphics** | OpenGL 3.2 compatible | Dedicated GPU |
| **Audio** | Windows Audio / ASIO4ALL | Dedicated ASIO interface |

---

## License

This project is licensed under the terms in [`LICENSE`](LICENSE) (GNU GPL v3).

Aerion is built on the work of many others, and we want you to know whose. **[CREDITS.md](CREDITS.md)** names every library, recording, AI model and font in Aerion and the Aetheris Suite, and the tools we build with. The full licence texts are in [THIRD-PARTY-LICENSES.txt](THIRD-PARTY-LICENSES.txt).

The most important ones:
- **JUCE 8** (Raw Material Software Limited) — AGPLv3.
- **Tracktion Engine v3.2** (Tracktion Software Corporation) — GPLv3.
- **SoundTouch** (Olli Parviainen) — LGPL v2.1 or later. Time-stretching and pitch-shifting.
- **Steinberg ASIO SDK** and **VST 3 SDK** — GPLv3.
- **ONNX Runtime** (Microsoft) — MIT. Runs the AI models **Basic Pitch** (Spotify, Apache 2.0) and **HTDemucs** (Meta, MIT).
- **NeuralAmpModelerCore** (Steven Atkinson) — MIT. Plays amp captures.
- **Recordings** by Karoryfer Samples, Versilian Studios, FreePats, sfzinstruments and the University of Iowa — public domain (CC0) or free for any use. The drums, basses, guitars and Celtic instruments of the Aetheris Suite.

**Trademarks:** ASIO is a trademark of Steinberg Media Technologies GmbH. JUCE is a trademark of Raw Material Software Limited. VST is a trademark of Steinberg Media Technologies GmbH. Aerion uses VST3 plugin hosting only.
