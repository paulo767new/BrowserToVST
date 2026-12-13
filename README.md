<div align="center">

<img src="docs/banner.jpg" width="820" alt="A Chromium window with its audio waveform flowing out into a DAW">

<h1>BrowserToVST</h1>

<p><b>A full Chromium browser inside your DAW, as a VST3 instrument.</b><br>
Open Songsterr, YouTube, a web synth or an online lesson, and its audio arrives on a
track &mdash; mixed and monitored by your host, never touching the soundcard on its own.</p>

<p>
<img src="https://img.shields.io/badge/platform-Windows%2010%20%7C%2011-0078D4?logo=windows&logoColor=white" alt="Windows 10 / 11">
<img src="https://img.shields.io/badge/prebuilt%20%2B%20source-2ea44f" alt="Prebuilt and source">
<img src="https://img.shields.io/badge/C%2B%2B-20-0059a8?logo=cplusplus&logoColor=white" alt="C++20">
<img src="https://img.shields.io/badge/JUCE-8.0.15-a01e30" alt="JUCE 8.0.15">
<img src="https://img.shields.io/badge/CEF-150-4285F4?logo=googlechrome&logoColor=white" alt="CEF 150">
<img src="https://img.shields.io/badge/format-VST3-e8a33d" alt="VST3">
<img src="https://img.shields.io/badge/license-MIT-3da639" alt="MIT license">
</p>

</div>

---

> **Get the compiled build** from the [**Releases**](../../releases) page &mdash; a
> self-contained Windows x64 VST3, no toolchain needed. Prefer to build it yourself?
> [**Build it from source**](#build-it-from-source) takes one dependency download and
> two commands.

## Contents

- [Why this exists](#why-this-exists)
- [What you get](#what-you-get)
- [Download and install](#download-and-install)
- [Build it from source](#build-it-from-source)
- [Using it in your DAW](#using-it-in-your-daw)
- [How it works](#how-it-works)
- [Project layout](#project-layout)
- [Troubleshooting](#troubleshooting)
- [Legal](#legal)

---

## Why this exists

Running REAPER in **WASAPI Exclusive Mode** is the fastest, cleanest way to get audio
out of Windows &mdash; and it *locks the soundcard*. No other application can open an
output device while the DAW owns it, so the usual "browser into a loopback cable"
workflow falls apart: the page's `AudioContext` never starts, or Chromium grabs a dead
device and everything is silent.

BrowserToVST sidesteps the device entirely:

- Chromium starts with `--disable-audio-output` and `--use-fake-device-for-media-stream`,
  so web audio initialises and renders normally but never opens the endpoint the DAW
  has locked.
- `CefAudioHandler` receives Chromium's decoded planar float packets on its audio
  thread.
- Those packets go into a lock-free ring buffer inside the processor and come back out
  of `processBlock` as the instrument's stereo output.

No virtual cable, no loopback driver, no second audio interface. One page, one track.

---

## What you get

| | |
| :-- | :-- |
| 🌐 **Real browser, in the plugin** | Chromium (CEF, Alloy runtime) in a native child window: pages render, cookies persist, logins stick, Spacebar play/pause works. |
| 🎧 **Audio straight onto the track** | Chromium's own PCM goes through a 4096-frame lock-free FIFO, with pre-roll, fade ramps and `LagrangeInterpolator` resampling when the page and the DAW disagree on sample rate. |
| 🔒 **Works with Exclusive Mode** | The plugin never calls into the OS audio device, so it behaves under WASAPI Exclusive, ASIO or anything else the host uses. |
| ⏯ **Survives losing focus** | Occlusion tracking, background media suspension and intensive timer throttling are disabled, so playback keeps running when you click back into the host. |
| ⭐ **Favorites** | A star saves the current page; the **Favorites** button opens a searchable list. Google, Songsterr and YouTube ship by default. |
| 🕘 **History** | Every page you visit is recorded, newest first. The **History** button opens a searchable list; click an entry to go back to that page, or **Clear** to empty the list. |
| 🛈 **Info panel** | The **i** button at the right of the toolbar shows the name, the version, the CEF/JUCE versions, the sample rates, the profile and log paths, and a **Copy debug info** button for pasting into a GitHub issue. |
| 🛡 **uBlock Lite on every page** | The MV3 extension is bundled and handed to Chromium with `--load-extension`, so its declarative rulesets apply to every page. The **uBO** button opens its dashboard, where the filtering mode can be raised to *Complete*. |
| 🏠 **Google home** | New editors start at `google.com`; Home returns there. |
| 💾 **State travels with the project** | Current URL, favorites and history are written into the plugin state, so reopening a project restores where you left off. |

---

## Download and install

1. Open [**Releases**](../../releases) and grab the latest
   `BrowserToVST-*-win64.vst3.zip`.
2. Unzip it and copy the **whole `BrowserToVST.vst3` folder** &mdash; not just the module
   inside it &mdash; into a VST3 folder. System-wide, from an elevated prompt:

   ```bat
   xcopy /E /I /Y BrowserToVST.vst3 "%CommonProgramFiles%\VST3\BrowserToVST.vst3"
   ```

   Per-user, no admin rights needed:

   ```bat
   xcopy /E /I /Y BrowserToVST.vst3 "%LOCALAPPDATA%\Programs\Common\VST3\BrowserToVST.vst3"
   ```
3. Rescan plugins in your DAW. The folder is self-contained: CEF, its locales, the
   Chromium subprocess helper and uBlock Lite all live inside it (~430 MB).

What the machine needs: **Windows 10 or 11, x64**, and the
[Microsoft Visual C++ 2015&ndash;2022 Redistributable (x64)](https://aka.ms/vs/17/release/vc_redist.x64.exe)
&mdash; Windows ships the UCRT, but not those DLLs. The build is unsigned, so SmartScreen
may warn the first time. No GPU is required: Chromium falls back to software rendering.

## Build it from source

### Prerequisites

| Requirement | Notes |
| :-- | :-- |
| **Windows 10 or 11, x64** | The plugin is Windows-only; it links `libcef.dll`. |
| **Visual Studio 2022** | Workload **Desktop development with C++**, with MSVC v143 and a Windows 10/11 SDK. Build Tools work too. |
| **CMake 3.22+** | The copy bundled with Visual Studio is fine. |
| **~3 GB free disk** | CEF is ~420 MB unpacked; the build tree is ~2.5 GB. |
| **Internet** | For the dependency download, JUCE (fetched by CPM at configure time) and the DAW side. |

### 1. Get the code

```sh
git clone https://github.com/YOUR-NAME/BrowserToVST.git
cd BrowserToVST
```

(or download the archive and open a shell in the extracted folder).

### 2. Fetch the dependencies

```powershell
powershell -ExecutionPolicy Bypass -File scripts\fetch-deps.ps1
```

The script downloads the pinned versions into git-ignored folders:

```
third_party\cef\              CEF 150.0.25 Minimal, windows64   (~420 MB unpacked)
third_party\ublock\uBOLite\   uBlock Lite 2026.1210.1510, unpacked
```

It is idempotent &mdash; anything already in place is skipped. If you would rather get
CEF by hand, download a **Minimal windows64** build from
<https://cef-builds.spotifycdn.com/> and extract it to `third_party\cef\` so that
`third_party\cef\cmake\FindCEF.cmake` and `third_party\cef\Release\libcef.dll` exist.
Skipping the extension is allowed: the build then warns and ships without ad blocking.

### 3. Build

```sh
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release --parallel
```

CPM fetches JUCE 8 on the first configure, so that step needs the network. The finished
bundle lands at:

```
build\BrowserToVST_artefacts\Release\VST3\BrowserToVST.vst3
```

Only CEF's **Release** binaries exist in the Minimal distribution, so they are used for
Debug builds too &mdash; build `Release` unless you are debugging the plugin itself.

### 4. Install

Copy the **whole `.vst3` folder**, not just the module inside it. From an elevated
Command Prompt:

```bat
xcopy /E /I /Y "build\BrowserToVST_artefacts\Release\VST3\BrowserToVST.vst3" "%CommonProgramFiles%\VST3\BrowserToVST.vst3"
```

Then rescan plugins in your DAW. The bundle is self-contained &mdash; CEF, its locales,
the Chromium subprocess helper and the extension all sit inside it:

```
BrowserToVST.vst3\Contents\x86_64-win\
├── BrowserToVST.vst3                the plugin module
├── BrowserToVSTCefHelper.exe        Chromium subprocess host
├── libcef.dll, chrome_elf.dll, libEGL.dll, libGLESv2.dll, ...
├── d3dcompiler_47.dll, dxcompiler.dll, dxil.dll
├── vk_swiftshader.dll, vk_swiftshader_icd.json, vulkan-1.dll
├── v8_context_snapshot.bin, icudtl.dat, *.pak
├── locales\
└── extensions\uBOLite\
```

### Updating

Close the DAW (Windows keeps the module locked while it is loaded), rebuild, and copy
the folder over the installed one:

```bat
rmdir /S /Q "%CommonProgramFiles%\VST3\BrowserToVST.vst3"
xcopy /E /I /Y "build\BrowserToVST_artefacts\Release\VST3\BrowserToVST.vst3" "%CommonProgramFiles%\VST3\BrowserToVST.vst3"
```

### When the build itself fails

| Symptom | Fix |
| :-- | :-- |
| `CEF was not found at ...` | Run `scripts\fetch-deps.ps1`, or extract CEF into `third_party\cef\`. |
| `uBlock Lite not found ...` warning | Same script. The build still produces a working plugin, just without ad blocking. |
| CPM/JUCE download error | Configure again with a working connection; CPM caches in `build\_deps`. |
| `LNK2019`/`LNK1120` around CEF | The CEF folder is incomplete &mdash; re-extract it, `cmake\FindCEF.cmake` must exist. |
| Builds fine, silent in the DAW | See [Troubleshooting](#troubleshooting) &mdash; usually a partial copy of the bundle. |

---

## Using it in your DAW

1. Add **BrowserToVST** as a new instrument (REAPER: `FX → add → VST3 → BrowserToVST`,
   on a new track).
2. Open the plugin UI. You get a 30 px toolbar &mdash; Back, Forward, Reload, Home,
   ⭐, **uBO**, URL bar, **History**, **Favorites**, **i** &mdash; and google.com loaded underneath.
3. Browse to a song, press play (or Space), and the audio arrives through the track:
   process it, mix it, monitor it, freeze it, whatever you like.
4. Log in to Songsterr or YouTube once. The Chromium profile lives in
   `%APPDATA%\BrowserToVST\`, so the session is reused from then on.
5. Use ⭐ to save a page. **Favorites** opens the searchable list, and **History** lists
the pages you visited, also searchable. **Clear** empties the history. Esc closes either
one.
6. Something broken? **i** at the right of the toolbar shows the version and the
diagnostics, and **Copy debug info** puts the whole block on the clipboard ready for a
GitHub issue.
6. Need stronger ad blocking? **uBO** opens uBlock Lite's own dashboard in place of the
   page: raise *Filtering mode* to **Complete**, then press **<** to go back to what you
   were playing. The panel is a normal page, so playback stops while it is open.

Because the plugin never opens an audio device, this works with WASAPI Exclusive Mode,
ASIO, WASAPI Shared or whatever else the host is driving.

> The plugin is an *instrument*: it exposes stereo out and no MIDI input. If nothing is
> heard, check the track is armed/monitored and the plugin is not bypassed.

---

## How it works

### CEF lifetime (`CefRuntimeManager`)

`chrome_elf.dll` and `libcef.dll` are loaded with `LoadLibraryExW(..., LOAD_WITH_ALTERED_SEARCH_PATH)`
from the module's own folder *before* `CefInitialize`, so they resolve from the bundle
rather than from `reaper.exe`. The module links `libcef.dll` with `/DELAYLOAD`, which is
why a plugin scanner can load it without the DLL being on `PATH`.

`CefInitialize` runs once per process behind a mutex and a reference count. Closing and
reopening the editor only bumps that count; CEF is **never** shut down while the DAW is
alive, because Chromium cannot be re-initialised after `CefShutdown` and doing so inside
an editor lifecycle is a classic crash.

Settings that matter:

- `multi_threaded_message_loop = true` &mdash; Chromium pumps its own loop; no
  `CefDoMessageLoopWork` timer.
- `windowless_rendering_enabled = false` &mdash; a real child HWND gives native input,
  focus and IME.
- `CefWindowInfo::runtime_style = CEF_RUNTIME_STYLE_ALLOY` &mdash; `CefAudioHandler` only
  exists for Alloy-style browsers. `SetAsChild` leaves the style at `DEFAULT`, which
  resolves to the Chrome runtime, and Chrome style silently never calls
  `GetAudioParameters`/`OnAudioStreamPacket`: the page plays, the plugin stays silent.
- `no_sandbox = true` &mdash; required to host CEF inside a DAW process.
- `cache_path`, `root_cache_path` and `log_file` (`cef_debug.log`, warnings and up) live
  in `%APPDATA%\BrowserToVST\`.

### Chromium command line (`OnBeforeCommandLineProcessing`)

```cpp
commandLine->AppendSwitchWithValue ("autoplay-policy", "no-user-gesture-required");
commandLine->AppendSwitch ("disable-audio-output");
commandLine->AppendSwitch ("use-fake-device-for-media-stream");

commandLine->AppendSwitch ("disable-background-timer-throttling");
commandLine->AppendSwitch ("disable-renderer-backgrounding");
commandLine->AppendSwitch ("disable-backgrounding-occluded-windows");
commandLine->AppendSwitch ("disable-background-media-suspend");
commandLine->AppendSwitchWithValue ("disable-features",
                                   "CalculateNativeWinOcclusion,IntensiveWakeUpThrottling");
commandLine->AppendSwitchWithValue ("load-extension", extensionDirectory);
```

- `disable-audio-output` is what keeps Chromium away from the soundcard WASAPI Exclusive
  Mode has locked, while the WebAudio graph still renders into `CefAudioHandler`.
- Clicking back into the DAW makes Windows report the plugin window as occluded; Chromium
  then marks the page hidden and suspends media. The occlusion/timer switches above are
  the fix for "playback dies when the plugin is not in the foreground".
- `AudioServiceOutOfProcess` is deliberately **not** disabled &mdash; doing so crashes
  modern Windows CEF builds during startup.

### Audio path

```
page WebAudio
  → Chromium audio renderer (no OS device)
    → CefAudioHandler::OnAudioStreamPacket   (planar float, stereo)
      → juce::AbstractFifo, 4096 frames      (lock-free)
        → processBlock: 512-frame pre-roll, fade ramps, LagrangeInterpolator
          → VST3 stereo output
```

`GetAudioParameters` asks for `CEF_CHANNEL_LAYOUT_STEREO` at the host's current sample
rate; if the page still renders at another rate, the processor resamples. The plugin
never calls `SetAudioMuted(true)` &mdash; muting the browser host stops the packet
callbacks along with the sound.

### uBlock Lite

CEF 150 removed `CefRequestContext::LoadExtension` and the extension headers entirely, so
the unpacked MV3 extension is passed to Chromium itself with `--load-extension`. Its
filtering lives in static `declarativeNetRequest` rulesets, which are installed at the
request-context level and therefore still apply to an Alloy-style browser (Chrome-runtime
UI features such as the popup panel are not available this way, which is expected).

### State persistence

`CefDisplayHandler::OnAddressChange` records the main-frame URL. It is written as a `url`
attribute in the plugin state XML and restored in `setStateInformation`, falling back to
`https://google.com`. Favorites (`<favorites>`) and history (`<history>`, newest first,
up to 200 entries) live in the same XML, so they travel with the project. Pages that are
not real visits &mdash; `chrome-extension://`, `data:` and `about:` URLs &mdash; are never
recorded in the history.

---

## Project layout

| Path | What lives there |
| :-- | :-- |
| `src/PluginProcessor.*` | Audio FIFO, resampling, URL/favorites/history state, `processBlock`. |
| `src/PluginEditor.*` | Toolbar, star button, favorites and history panels, browser HWND placement, hide/show. |
| `src/CefRuntimeManager.*` | DLL preload, `CefInitialize`, Chromium switches, profile paths. |
| `src/CefBrowserHandler.*` | Client/lifecycle handlers, audio handler bridge, browser visibility. |
| `src/CefAudioSink.h` | `CefAudioHandler` implementation feeding the processor. |
| `src/SubprocessMain.cpp` | `BrowserToVSTCefHelper.exe`, the Chromium subprocess host. |
| `cmake/CopyCefRuntime.cmake` | Post-build step: bundles CEF, locales, helper and extension. |
| `scripts/fetch-deps.ps1` | Downloads the pinned CEF build and uBlock Lite. |
| `docs/` | Artwork used by this README. |

---

## Troubleshooting

**The editor is empty / CEF does not start.**
Check `%APPDATA%\BrowserToVST\cef_debug.log`. If it mentions a missing `libcef.dll`, the
runtime was not copied into `Contents\x86_64-win\` &mdash; rebuild the VST3 target so the
post-build step runs, and copy the whole folder next time.

**No sound, but the page plays.**
Some pages need one interaction before the WebAudio graph exists &mdash; press play once
in the page. Also confirm the track is armed/monitored, the plugin is not bypassed and its
fader is up.

**Audio stops when the plugin loses focus.**
Update to the current build: the occlusion/background switches above are applied in
`OnBeforeCommandLineProcessing`, so an older build will not have them.

**A crash on DAW exit.**
CEF is intentionally kept alive until the process ends; do not add your own
`CefShutdown` call.

**Plugin scanner complains about `libcef.dll`.**
The module links the DLL with `/DELAYLOAD`, so scanning never needs it on `PATH`. This
only happens when `BrowserToVST.vst3` was copied out of its bundle &mdash; copy the whole
`Contents\x86_64-win\` folder instead.

**Ads still appear.**
Make sure `Contents\x86_64-win\extensions\uBOLite\manifest.json` exists in the installed
bundle (it is copied there by the build). Without it, Chromium is simply started without
the extension. With it in place, press **uBO** and set *Filtering mode* to **Complete**
for the strongest set of lists.

---

## Credits

BrowserToVST stands on the work of others. Credit to each one:

- **JUCE** (Jules' Utility Class Extensions) by ROLI / Raw Material Software — framework
  for the plugin, the audio processing, the GUI and the state management.
- **Chromium Embedded Framework (CEF)** by Marshall Greenblatt and contributors —
  embeds Chromium and provides the browser surface, the audio handler and the
  extension support.
- **Chromium** by Google and the Chromium authors — the browser engine itself.
- **uBlock Lite (uBOL)** by Raymond Hill (uBlock Origin) — the bundled MV3 ad blocker.
- **CPM.cmake** by Lars Melchior — fetches JUCE at configure time.
- **Windows / MSVC toolchain** — the build target.

Each of these keeps its own licence. See `third_party\cef\LICENSE.txt` after fetching
the dependencies, the JUCE licence terms, and the uBlock Lite licence in
`third_party\ublock\uBOLite\LICENSE.txt`.

---

## Legal

BrowserToVST is an unofficial client and is not affiliated with Songsterr, Google, YouTube
or uBlock Origin. It only displays public websites &mdash; respect their terms of service
and the rights of the music you play along to.

CEF/Chromium and uBlock Lite are distributed under their own licences (see
`third_party\cef\LICENSE.txt` after fetching dependencies), JUCE under its own licence
terms.

This project is released under the MIT licence &mdash; see [LICENSE](LICENSE).
