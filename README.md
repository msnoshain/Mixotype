# 🎛️ Mixotype — AI-Native Mixing Workstation

[English](README.md) · [中文](README.zh-CN.md)

> A digital audio workstation built from the ground up for **AI-assisted mixing** 🤖 — an AI agent drives the mixer through a real-time JSON-RPC control interface, listens to the mix in real time to close the perception–action loop, and works on the **same project and the same undo stack** as the human — who keeps final control. 🎵

<p align="center">
  <img src="logo.png" alt="Mixotype logo" width="200"/>
</p>

---

## 🤖 What is Mixotype

Mixotype is a research-oriented DAW whose first-class user is an **AI agent**. Instead of bolting scripting onto a traditional DAW, Mixotype exposes every functional domain (track management, plugin parameters, automation curves, project files, transport, audio monitoring) through a live programmable interface, so AI can:

- 👁️ **See** the project state (tracks, clips, plugins, sends, automation),
- 🔊 **Hear** the mix result (real-time audio monitoring via a lock-free ring buffer),
- 🎚️ **Act** like a mixing engineer (mixing, routing, effects, automation — 77 JSON-RPC methods across 9 domains, TCP port 9832),
- 🤝 **Collaborate** with a human on the same project, with a shared undo stack — neither overwrites the other.

The human works in a full-featured graphical UI on the same project; AI does the repetitive technical work, the human keeps aesthetic judgment and final control.

## 💡 Why it exists

| Pain point | Today's situation |
|---|---|
| Mixing is expensive and hard | Professional mixing takes dozens of hours and costs more than most indie artists can afford |
| Auto-mix tools are black boxes | One-click auto-mix/mastering tools are uncontrollable, unmodifiable, unexplainable — but mixing is aesthetic judgment, part of creation, not a "bug fix"; users don't trust black boxes |
| AI can't get into existing DAWs | AI needs to see, hear, act and collaborate inside the DAW; the scripting interfaces of existing DAWs are fragile afterthoughts |
| Auto-mixing research lacks a platform | Research needs a programmable, observable, repeatable experiment environment |

Mixotype's answer: **not AI replacing the mix engineer, but AI and human working on the same workbench.** 🧑‍🎤🤖

## 🧭 Core design principles

1. **AI is a first-class citizen.** The entire interface surface is designed from the AI mixing engineer's complete workflow, contract-first (read/write symmetry, enumeration-first, aggregate reads, explicit parameter contracts).
2. **Perception–action loop.** The AI reads the live mix output and iterates — listening to its own results, like a real engineer. This is the essential difference from one-shot black-box auto-mixers.
3. **Human and AI share the workbench.** Both operate the same project with a shared undo stack; the human always retains final control.

## ✨ Feature highlights (implemented)

### ⚡ Audio engine

C++17, real-time safe (lock-free queues, atomic snapshots, deferred destruction):

- Multi-track mixing with clip playback (gain, fade in/out)
- Volume / pan / mute / solo, group tracks & flexible routing (output target or `<None>`), sends with per-send volume & mute (pre-fader tap)
- **Pre-fader and post-fader plugin chains** (the master bus is itself a track, id `-1`)
- Full automation: track volume / pan / mute, plugin parameters (both chains), send volume / mute — with orphan-curve cleanup on chain edits
- Loop playback, latency compensation, offline render to WAV

### 🎚️ VST3 plugin host

- Background subprocess scanning (SEH-protected, XML cache, dead-man's pedal blacklist)
- Loading, parameter read/write, bypass, chain reordering, floating editor windows

### 🔌 Control API (JSON-RPC 2.0 over TCP, port 9832)

- 9 domains / 77 methods: `project.*` `history.*` `transport.*` `track.*` `clip.*` `plugin.*` `automation.*` `audio.*` `system.*`
- Method-registry dispatch with explicit parameter contracts (`-32602`) and domain error codes (`-32000` series)
- Sync modifications enter the **shared undo stack** with the UI automatically

### 📦 Project management

- Project-folder mode: `Name.mxp` + `Audio/` original material copies + `Cache/` SRC resample cache (hash-named, auto-invalidation)
- Save/load (.mxp XML, v1.1), snapshot-based undo/redo (60 steps), unsaved-changes prompt
- Audio import with automatic SRC to the playback sample rate; export dialog (range / bit depth / sample rate), automatic device sample-rate switching
- Welcome page / no-project state (open a project to enter the DAW layout)

### 🎨 UI

Dark theme, all style tokens centralized in `MixotypeLookAndFeel` — change one accent color to re-theme:

- Arrangement view (clip editing, automation envelope editing in **dB-log scale**, loop region, drag-and-drop import)
- Mixer (110px strips, pre/post-fader dual-chain slots, dB-logarithmic faders & meters, master strip unified with regular strips)
- Track list, plugin browser (3 modes + search), toolbar (JUCE standard toolbar with module customization), transport bar, global shortcuts
- ChromeWindow custom-titlebar windows (plugin editors, audio settings, new-project & export dialogs), welcome page, MiSans UI font (runtime resources, system-font fallback), product icon (platform icon + runtime-drawn copies)

## 🔜 Not yet implemented (roadmap)

- **Recording** (audio input recording)
- **Automation curve shapes** (linear interpolation only — no Bezier/flat segments)
- **Clip cross-fades / split** (move/crop/copy/delete/gain/fades exist; `clip.split` contract is defined, engine capability pending)
- **Cross-process shared-memory audio monitoring** (currently in-process ring buffer; `audio.readBuffer` is reserved)
- **MIDI recording / synthesis**
- Finer-grained undo (currently whole-project snapshots — plugin re-instantiation makes large projects slow)
- Event push notifications (`system.subscribe`, v2-reserved)

## 🛠️ Tech stack

C++17 · [JUCE 9](https://github.com/juce-framework/JUCE) · CMake · Windows (MSVC / Visual Studio 2026) primary platform, portable app (all persistent files live next to the exe). macOS/Linux buildable (see below).

## ⚙️ Building from source (Windows)

> **Dependencies:** Visual Studio 2026 (Desktop development with C++ workload — MSVC, Windows 11 SDK 10.0.26100.0, CMake tools). **JUCE 9 is vendored** at `src/ThirdParty/JUCE/` — no separate download or patching needed.

```powershell
# 1. Configure (first time, or after CMakeLists.txt changes)
cmake -B build -G "Visual Studio 18 2026" -A x64

# 2. Build (Debug / Release)
cmake --build build --config Debug
cmake --build build --config Release
```

Output: `build/Mixotype_artefacts/Debug/Mixotype.exe` (fonts `MiSans-*.ttf` and `logo.png` are copied next to the exe automatically by a POST_BUILD step).

If CMake is not on your `PATH`, call it by full path, e.g.
`D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`.

> **About the vendored JUCE:** it is pinned to a specific JUCE `master` commit and already contains two small local patches (see `docs/ARCHITECTURE.md` §8.6): a CMake 4.x compatibility fix (`COMPATIBILITY SameMajorVersion`) and an exit-time crash fix (`StoredMemoryFonts` intentional leak). To upgrade JUCE, replace `src/ThirdParty/JUCE/` with a newer checkout and re-apply both patches.

### Other platforms (reference)

```bash
# macOS
xcode-select --install
cmake -B build -G "Xcode"
cmake --build build --config Debug

# Linux (Ubuntu/Debian)
sudo apt install build-essential libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libfreetype6-dev libcurl4-openssl-dev cmake
cmake -B build -G "Unix Makefiles"
cmake --build build --config Debug
```

## ▶️ Running

1. Start `Mixotype.exe` (a plugin scan runs on first launch — a splash screen shows progress; scanning ~470 VST3 plugins takes a few minutes without a cache, and there is a timeout fallback).
2. Create/open a project from the welcome page (or File menu).
3. Connect an AI agent: `socket.create_connection(("127.0.0.1", 9832))` and send newline-delimited JSON-RPC 2.0 requests (see `docs/CONTROL_API.md` for the full interface manual and a complete example session).
4. Crash reports and logs are written to `crashes/` and `logs/` next to the exe.

## 📁 Repository layout

```
src/
├── App/            # entry point, application assembly, startup sequence, project manager
├── Audio/          # real-time engine core (engine, tracks, graph, automation)
├── PluginHost/     # VST3 scanning & instantiation
├── ControlAPI/     # JSON-RPC layer (transport, dispatcher, 77 methods in methods/)
├── UI/             # interface (Common/ Windows/ Arrangement/ Mixer/ TrackList/ Browser/ Transport/)
├── Utils/          # shared utilities (lock-free queue, ring buffer, gain conversions, crash handler)
├── Assets/         # first-party assets (logo.png)
└── ThirdParty/     # fonts (MiSans, free for commercial use) + vendored JUCE 9
docs/               # full documentation (see below)
```

## 📖 Documentation

| Doc | Content |
|---|---|
| `docs/PRODUCT_INTRODUCTION.md` | Product positioning, pain points, value (non-developer friendly) |
| `docs/ARCHITECTURE.md` | Thread model, key mechanisms (lock-free queues, deferred destruction, topology updates), red lines, known limitations |
| `docs/CONTROL_API.md` | **Control API — design & usage manual** (connection, protocol, error codes, all 77 method contracts, example session) |
| `docs/PROJECT_FILE_FORMAT.md` | `.mxp` project file format spec v1.1 |
| `docs/UI_DESIGN.md` | UI design spec (the single authority for all UI work) |

## 📄 Third-party components & licensing

- **JUCE** (vendored at `src/ThirdParty/JUCE/`): [juce-framework/JUCE](https://github.com/juce-framework/JUCE) — dual-licensed (GPLv3 / commercial); check its license before distributing a binary.
- **MiSans** (UI font, vendored in `src/ThirdParty/Fonts/`): Beijing Xiaomi Mobile Software Co., free for commercial use (license in `src/ThirdParty/Fonts/MiSans-LICENSE.txt`).
- The product icon `src/Assets/logo.png` is first-party.

> The project itself does not yet carry an explicit license; ask the author if you plan to reuse the code.
