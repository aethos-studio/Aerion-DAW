# Development guide — Windows 11

Environment setup, build workflows and release packaging for developing Aerion DAW on **Windows 11** with **Visual Studio 2022** (MSVC).

> **Note:** Windows is the primary dev target. Linux/Flatpak support remains on the long-term roadmap (`ROADMAP.md` → Future USPs).

---

## Quick start

```powershell
# Prerequisites: Visual Studio 2022 (Desktop C++), CMake 3.20+, Git
# Open repo root in VS Code or Visual Studio — CMake Tools picks up presets via CMakePresets.json

cmake --preset win-msvc-debug -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug

# Run
& "build\AerionDaw_artefacts\Debug\Aerion DAW.exe"
```

---

## Repository layout

```text
Aerion-DAW/                    ← open this folder in your editor
  .vscode/                     ← CMake Tools defaults (tracked)
  CMakePresets.json            ← includes AerionDawCpp/CMakePresets.json
  README.md
  AerionDawCpp/                ← CMake project root (-S AerionDawCpp)
    CMakeLists.txt
    CMakePresets.json
    Documentation/             ← this file, ROADMAP, STATUS, PERFORMANCE
      releases/                ← release notes per version (v0.5.2.md, ...)
    Source/                    ← application C++
      Audio/                   ← DSP outside Tracktion: loudness, spectrum and correlation meters, output tap, and the real-time per-clip gain envelope plugin
      Updates/                 ← update check, download and install
      Export/                  ← mixdown, stems and freeze rendering
      Views/                   ← one header per UI view (UIComponents.h includes them all)
      UI/                      ← theme, icons, cached layers, dialogs
      Tests/                   ← AerionTests smoke tests, AerionBench
    Patches/                   ← Aerion's patches to Tracktion Engine (applied at configure)
    CMake/                     ← ApplyPatches.cmake, packaging helpers
    Resources/
    External/                  ← ASIO SDK (Windows; GPLv3)
  build/                       ← local only (gitignored)
```

**Important:** `CMakeLists.txt` and presets live under `AerionDawCpp/`. From the repo root, pass `-S AerionDawCpp` (or use root `CMakePresets.json` / `.vscode/settings.json`).

---

## Build presets (Windows)

| Preset | Configuration | Purpose |
|--------|---------------|---------|
| `win-msvc-debug` | Debug | Daily development |
| `win-msvc-release` | Release | Performance / shipping builds |
| `win-msvc-debug-tests` | Debug + `AERION_BUILD_TESTS=ON` | Smoke tests via `ctest` |
| `win-msvc-profiling` | Release + `AERION_ENABLE_PROFILING=ON` | Paint / hot-path measurement |

```powershell
# Debug (daily development)
cmake --preset win-msvc-debug -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug

# Release
cmake --build build --preset win-msvc-release

# Tests
cmake --preset win-msvc-debug-tests -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug-tests
ctest --test-dir build -C Debug -R Aerion --output-on-failure
```

All Windows presets use **Visual Studio 17 2022**, **x64**, and write output under `build/`
(`win-msvc-profiling` uses `build-profiling/` so it never clobbers your daily build tree).

The build presets build only Aerion's own targets: `AerionDaw`, plus `AerionTests` and
`AerionBench` for `win-msvc-debug-tests`. Tracktion Engine adds its example apps and plugins to
every configure (its `examples` folder ignores `TRACKTION_BUILD_EXAMPLES`), and one of them,
`EngineInPluginDemo`'s LV2 step, crashes on Windows. They are not built, so `ctest` without
`-R Aerion` lists Tracktion's `Benchmarks` and `TestRunner` as "Not Run"; that is not a failure.

---

## Measuring paint performance (Milestone 5)

Performance work starts with numbers, not guesses. `AERION_ENABLE_PROFILING` compiles in
the `AERION_PROFILE_*` probes from `Source/UI/Profiling.h`; with the option off every probe
expands to nothing, so profiled call sites are free in shipping builds.

Always profile a **Release** build — Debug paint timings are meaningless.

```powershell
cmake --preset win-msvc-profiling -S AerionDawCpp -B build-profiling
cmake --build build-profiling --preset win-msvc-profiling
& '.\build-profiling\AerionDaw_artefacts\Release\Aerion DAW.exe'
```

Every 5 seconds the app writes a table to the JUCE log listing, per zone, the call rate,
average and worst-case milliseconds, milliseconds spent per wall-clock second, and how many
items each pass iterated over.

The counters matter as much as the timings. `Timeline.rowsVisited` versus `Timeline.rowsDrawn`
shows how many track rows the paint loop walked against how many it actually painted, and
`Timeline.clipsVisited` does the same for clips. The gap between visited and drawn is the
work viewport culling removes.

To profile a new hot path, add one line and rebuild:

```cpp
void MyComponent::paint (juce::Graphics& g)
{
    AERION_PROFILE_SCOPE ("MyComponent::paint");
    AERION_PROFILE_COUNT ("MyComponent.items", items.size());
    ...
}
```

These probes are **message-thread only** — reporting formats strings and writes to the
logger, so never put them on the audio thread.

### Headless paint benchmark

`AerionBench` renders the real `Timeline` into an offscreen image, so paint cost is
measurable without a display. It is built by the test presets but deliberately **not**
registered with `ctest`: timings are machine-dependent, so it is a tool you run and read,
not a pass/fail gate.

```powershell
cmake --preset win-msvc-debug-tests -S AerionDawCpp -B build
cmake --build build --preset win-msvc-debug-tests
& '.\build\AerionBench_artefacts\Debug\AerionBench.exe' --tracks=32 --clips=20 --frames=100
```

It reports the Timeline's full repaint, playhead move, scroll steps and clip drag, the
Mixer, toolbar and transport, and the Piano Roll with a dense clip (`--notes=2000 --cc=1000`,
`--pianoroll-height=600`; full repaint with no notes and with all notes selected, and a
playhead move: the two strips one display frame repaints during playback), each
against a 60 Hz frame (16.7 ms). Timings belong to the Release profiling build
(`build-profiling`); see [`PERFORMANCE.md`](./PERFORMANCE.md).

- `--save-baseline=<file>` keeps a run's timings in a JSON file; a later run with
  `--compare=<file>` lists every timing against it and returns exit code 3 if any is more
  than 20 % slower (ignoring changes under 0.05 ms, or 0.5 % of an audio block). Works with
  `--audio` too. A baseline belongs to one machine, build type and set of arguments; the
  file records them and `--compare` warns when they differ. Keep baselines next to the build
  (`build-profiling\bench-baseline.json`), not in the repository; save one before a change,
  compare after it.

- `--verify` checks that partial repaints and scrolling give the same pixels as a full
  repaint, plus unsaved-changes tracking, fader drags (including a track whose automation
  drives its volume), track resizing, and accessibility (every painted control has a
  labelled stand-in; Up and Space work a fader and a mute button); exit code 2 on a
  failure. CI runs it at 100 % and at `--scale=1.25`.
- `--scale=<factor>` paints as a window at that display scale does (UI Size times Windows
  scaling); set `--width` / `--height` to the logical window size.
- `--verify` also checks partial repaints of the Piano Roll (keys and grid, CC and velocity
  lanes, right edge) with every note selected.
- `--snapshots=<dir>` renders the main components, the Piano Roll included, at 100 % and
  150 % to PNGs.

`--png=<path>` dumps a full repaint to disk. Two runs that should render identically — a
pure culling change, say — can then be compared byte-for-byte, which is the closest thing
to a visual regression test available without a display.

Caveat: `SmartThumbnail` loads waveforms asynchronously and the benchmark does not pump the
message loop, so clips render without waveforms and these numbers **exclude** waveform
rasterisation. Treat them as a floor on real paint cost.

### Headless audio benchmark

`AerionBench --audio [--audio-tracks=32] [--audio-blocks=3000]` plays a generated reference
project (tracks with a clip, EQ, compressor, send and volume automation, plus two reverb
buses) through Tracktion's playback graph, pulling blocks through Tracktion's hosted audio
interface instead of a sound card, so it runs on machines without audio hardware. It reports
the time per block as a share of the block's duration (128 and 256 samples at 48 kHz, one
thread and all CPUs, with and without pooled memory), heap allocations on the audio thread,
how long a graph rebuild takes, and what the output analysers (`Aerion::OutputTap`: loudness,
spectrum and phase correlation, run on every output block) cost per 256-sample block. Exit
code 2 if the output is silent, the allocation counter does not work, or the analysers allocate. Run it from the Release build; targets and results are in the Audio
section of [`PERFORMANCE.md`](./PERFORMANCE.md#audio).

### Manual configure (without presets)

```powershell
cmake -S AerionDawCpp -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Debug --target AerionDaw
```

---

## Visual Studio 2022 checklist

Install via **Visual Studio Installer**:

- Workload: **Desktop development with C++**
- Individual components (if not included):
  - MSVC v143 (or latest) x64/x86 build tools
  - Windows 10/11 SDK
  - CMake tools for Windows (optional; standalone CMake also works)

Verify from a **Developer PowerShell for VS 2022** or any shell where `cmake` is on PATH:

```powershell
cmake --version
cmake --preset win-msvc-debug -S AerionDawCpp -B build
```

---

## IDE integration (VS Code)

Tracked settings in `.vscode/settings.json`:

- `cmake.sourceDirectory` → `AerionDawCpp`
- `cmake.buildDirectory` → `build`
- Default configure/build preset → `win-msvc-debug`

After cloning or changing presets: **Developer: Reload Window**, then run **CMake: Configure** from the command palette.

Recommended extensions (`.vscode/extensions.json`): **CMake Tools**, **C/C++**.

---

## Audio on Windows

| Backend | Status |
|---------|--------|
| **ASIO** | Bundled SDK under `External/ASIO-SDK_*`; auto-enabled in CMake |
| **WASAPI** | JUCE default |
| **DirectSound** | JUCE default |
| **WinRT MIDI** | Enabled in `CMakeLists.txt` for Windows 10+ |

Use **Audio Settings** in the app to pick ASIO or WASAPI. Reset Audio Settings is available if a bad device state is saved.

---

## First configure notes

- **Tracktion Engine** must be pre-cloned with **HTTPS submodules** (FetchContent alone fails on Windows because Tracktion's JUCE submodule uses SSH). Run once per machine:

```powershell
git clone --depth 1 --branch v3.2.0 https://github.com/Tracktion/tracktion_engine.git tracktion_engine-src
Push-Location tracktion_engine-src
git submodule set-url modules/juce https://github.com/juce-framework/JUCE.git
git submodule update --init --recursive --depth 1
Pop-Location

$te = (Resolve-Path tracktion_engine-src).Path
cmake --preset win-msvc-debug -S AerionDawCpp -B build "-DFETCHCONTENT_SOURCE_DIR_TRACKTION_ENGINE=$te"
cmake --build build --preset win-msvc-debug
```

  `tracktion_engine-src/` is gitignored (local cache, same pattern as CI).

- **Engine patches:** configure applies each patch in `AerionDawCpp/Patches/tracktion/` to the engine tree it uses, including this local checkout, with `git apply`. So `git status` in `tracktion_engine-src/` shows them as local changes; that is expected. A patch already applied is skipped; one that no longer applies stops the configure with the `git apply` error. See `Patches/README.md` for how to change a patch.
- **Exception model:** MSVC builds use `/EHa` instead of `/EHsc` (set in `CMakeLists.txt`), which plugin crash protection needs. Changing it rebuilds everything.
- **Full builds:** if building everything fails in one of Tracktion's example programs, build only Aerion's targets: `cmake --build build --config Debug --target AerionDaw AerionTests --parallel`.

- **ASIO SDK** is already in-tree — no download step.
- **Tests** are off by default; use `win-msvc-debug-tests` or `-DAERION_BUILD_TESTS=ON`.
- **Plugin scan** on first launch runs in the background after the main window appears.

---

## CI parity

GitHub Actions (`.github/workflows/build-test.yml`) uses:

```text
cmake -S AerionDawCpp -B build -G "Visual Studio 17 2022" -A x64 -DAERION_BUILD_TESTS=ON
cmake --build build --config Release --target AerionDaw
cmake --build build --config Release --target AerionTests
ctest --test-dir build -C Release -R Aerion --output-on-failure
```

Local Debug presets are fine for day-to-day work; run Release + tests before opening a PR.

## Release packaging and signing

`release-package` (`.github/workflows/package-release.yml`, run from the Actions tab) builds the Windows NSIS installer and the macOS DMG and attaches them to a GitHub Release for the `tag_name` input. Installers are named after the tag without its `v` (`v0.5.1-alpha` → `AerionDAW-0.5.1-alpha-Windows.exe` and `AerionDAW-0.5.1-alpha-macOS.dmg`), passed to CMake as `AERION_PACKAGE_VERSION`.

**The tag is the app's one version.** `CMakeLists.txt` takes the numeric part (`0.5.1`, or `0.5.1.1` with a fourth number) as the project version, which becomes the exe's file version and the macOS bundle version, and the whole tag goes into the app as `AERION_BUILD_VERSION`. The update check, the About dialog, update messages, crash reports and the log all read it through `Updates::buildVersionText()`, so they cannot disagree. A local build, with no tag, uses `AERION_DEFAULT_VERSION` at the top of `CMakeLists.txt`; bump it with each release so local builds match. The release stage (`AERION_RELEASE_STAGE`, default `Alpha`) is added to a final tag's version ("0.5.1 Alpha") and left out when the tag already has a pre-release label ("0.5.1-alpha.2"); change it in `CMakeLists.txt` when the stage changes.

Installed copies find new releases through **Help → Check for Updates** (and a quiet check after startup), so tag names matter: the update check reads each release's tag as a semantic version (`v0.5.1`, `v0.6.0-alpha.1`; three numbers, an optional `-` suffix) and ignores tags it cannot read (the log says so from 0.5.2 on), drafts, and releases without a `.exe` (Windows) or `.dmg` (macOS) asset. Builds with a release stage, or of a pre-release tag, are also offered pre-releases; final builds only final releases. A build knows its own version from `AERION_PACKAGE_VERSION` (`AERION_BUILD_VERSION` in the code), so a new release must have a higher tag than the one before. The download is checked against the size and SHA-256 digest GitHub lists for the asset. Logic and tests: `Source/Updates/UpdateChecker.cpp`, `Source/Tests/UpdateTests.cpp`.

**How an update installs (from 0.5.5).** `Updates::chooseInstallMethod` decides per copy:

- **Windows, installed by the installer** (an `Uninstall.exe` next to the exe): the installer runs silently, `<installer> /S [/RELAUNCH] [/DESKTOP] /D=<install folder>`. `/RELAUNCH` (Restart Now) and `/DESKTOP` (a desktop shortcut existed, which the old version's uninstaller removes) are read by `Packaging/Windows/AerionUpdate.nsh`, which CPack puts into the script through `CPACK_NSIS_DEFINES`, `CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS` and `CPACK_NSIS_EXTRA_INSTALL_COMMANDS`. The installer runs as administrator, so it opens Aerion again through `explorer.exe`, which starts it as the signed-in user. Windows still asks for elevation once (UAC).
- **macOS, a bundle the user may replace** (`Updates::canReplaceAppBundle`: not on a disk image, not translocated, not a build folder, writable) **and a release with a `-macOS.zip`**: at quit Aerion writes `apply-update.sh` next to the download and starts it in its own session. It waits for Aerion to exit, unpacks the zip with `ditto` next to the installed app, swaps the bundles (the old one is put back if the swap fails), and opens the new app if asked. It logs to `update.log` in the download folder.
- **Anything else** (a local build, a Mac app in a folder the user can't write to, releases without the zip): the installer runs with its pages, or the DMG opens, as before.

Quiet installs download in the background after the startup check and show **UPDATE READY** in the toolbar; they install at any quit. The version handed over is noted in the user settings (`updates.installing`), and the next start reports **UPDATED TO …** or that the update did not install (`Updates::takeLastUpdate`). Earlier alpha test builds still install their next update with the installer's pages or the DMG once.

- **Draft releases are invisible.** The workflow's `draft` input defaults to on; nobody gets the update until the release is published on GitHub.
- **macOS releases need the zip.** `release-package` attaches `AerionDAW-<version>-macOS.zip` next to the DMG; without it, Mac copies fall back to opening the DMG.
- **Release checklist:** bump `AERION_DEFAULT_VERSION` and the version in README, STATUS and the manual; write `Documentation/releases/vX.Y.Z.md` (paste it into the workflow's `notes` input); run `build-test`; make sure the tag does not exist yet; run `release-package`; publish the draft; check that an older installed build is offered the update.
- **Four-part tags are refused.** Builds from 0.5.2 on read a fourth number (`0.5.1.1`), but builds up to 0.5.1 do not and skip such a release silently, as happened to v0.5.1.1. The workflow's first job (`validate-tag`) therefore fails for anything but `vMAJOR.MINOR.PATCH[-suffix]`; relax it only once no build older than 0.5.2 is in use.

To try the update window and download against the real releases without publishing anything, start any build with `AERION_PRETEND_VERSION` set to an older version; its update check then acts as that version would (the log says so):

```powershell
$env:AERION_PRETEND_VERSION = "0.4.0"; & '.\build\AerionDaw_artefacts\Release\Aerion DAW.exe'
```

`AerionTests --check-updates <version>` does the same check and download without the app.

Signing is optional; each part runs only when its repository secrets exist:

| Secrets | What they enable |
|---|---|
| `KSM_CONFIG` (secret) and `KEEPER_CODESIGN_RECORD` (variable) | Signs the app and installer with a certificate fetched from a Keeper vault record at run time, so GitHub never stores it. The record holds the `.pfx` as a file attachment (named `aerion-codesign.pfx`, or set the variable `KEEPER_CODESIGN_PFX`) and its password in the Password field. `KSM_CONFIG` is the base64 config of a Keeper Secrets Manager application with read access to that record. Takes precedence over the two secrets below; if Keeper is set up and the fetch fails, the job fails. The log names the certificate (subject, thumbprint, expiry) and where it came from. |
| `WINDOWS_CERT_PFX_BASE64`, `WINDOWS_CERT_PASSWORD` | Signs the app and installer when Keeper is not set up. A self-signed certificate from `Tools/New-AerionSelfSignedCert.ps1` works but still shows SmartScreen's "unknown publisher"; a paid OV/EV certificate clears it. |
| `APPLE_DEVELOPER_ID_P12_BASE64`, `APPLE_DEVELOPER_ID_P12_PASSWORD` | Signs the app (hardened runtime, `Packaging/macOS/AerionDaw.entitlements`) and the DMG with a Developer ID Application certificate. Needs a paid Apple Developer account. Without it the DMG is ad-hoc signed. |
| `APPLE_ID`, `APPLE_TEAM_ID`, `APPLE_APP_PASSWORD` | With the Developer ID secrets: notarizes the DMG with `notarytool` and staples the ticket, so Gatekeeper opens it without warnings. `APPLE_APP_PASSWORD` is an app-specific password for the Apple ID. |
| `RELEASE_TOKEN` | Used instead of `GITHUB_TOKEN` to create or update the release: a fine-grained token with Contents read and write on this repository. Only needed if `GITHUB_TOKEN` is refused (`HTTP 403: Resource not accessible by integration`). |

---

## See also

- [`ROADMAP.md`](./ROADMAP.md) — feature milestones
- [`STATUS.md`](./STATUS.md) — current milestone inventory
- [`../../README.md`](../../README.md) — public build instructions
