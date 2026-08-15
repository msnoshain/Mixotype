# 🎛️ Mixotype — AI-Native Mixing Workstation

[English](README.md) · [中文](README.zh-CN.md)

> A digital audio workstation built for the age of AI-assisted mixing. An AI agent drives the mixer through a live control interface, listens to the result in real time, and iterates until the mix feels right — while you stay in control, working on the same project side by side. 🎵

<p align="center">
  <img src="assets/logo.png" alt="Mixotype logo" width="200"/>
</p>

---

## 🤖 What is Mixotype

Mixotype is a digital audio workstation whose first-class user is an AI agent. AI is not an afterthought script layer bolted onto a traditional DAW — it is a native citizen of this one. Every functional domain (tracks, clips, plugins, automation, transport, project files, audio monitoring) is exposed through a live programmable interface, so an AI agent can do everything a mixing engineer does:

- 👁️ **See** — perceive the full project state: tracks, clips, plugins, sends, automation curves;
- 🔊 **Hear** — monitor the master output in real time and hear the result of its own actions;
- 🎚️ **Act** — mix, route, insert effects, draw automation, just like a human engineer;
- 🤝 **Collaborate** — work on the same project and the same undo history as you, neither overwriting the other.

The idea is simple: mixing is part of the creative process, far too valuable to hand over to an unexplainable black box. Mixotype is the workbench where AI and human mix together.

## 💡 Why it exists

Mixing is the most time-consuming, experience-heavy stage of music production. One-click auto-mix tools stay unusable because they are black boxes — uncontrollable, unmodifiable, unexplainable — and no professional will surrender control to one. Existing DAWs, meanwhile, were never built for AI to work inside them.

Mixotype answers both at the root: AI gets a real, observable, real-time workspace, and the human keeps aesthetic judgment and final control.

## ✨ Highlights

- 🎛️ **Multi-track mixing engine** — tracks, grouping and flexible routing, send effects, full automation of every parameter, and a full clip-editing toolkit: split, crossfade, normalize, reverse, gain envelopes, offline time-stretch & pitch shift
- 🧩 **VST3 plugin hosting** — load your favorite effects, tweak parameters, bypass, reorder, float their editors
- 🔌 **Live AI control interface** — any AI program in any language can drive the entire mixer in real time, no need to touch the internals
- 🔊 **Real-time audio monitoring** — the AI hears what it did and iterates, closing the perception–action loop
- 🧑‍🎤 **Human–AI collaboration** — one project, one undo history, two ways of working; nothing overwrites each other
- 📦 **Project management** — portable project folders, snapshot undo/redo, offline export to WAV
- 🎨 **Complete human UI** — a dark-themed interface: arrangement view, mixer with adaptive dB-scale faders and meters, plugin browser, transport bar
- 🌐 **Localized UI** — English and Chinese (Simplified), switchable live at runtime

## 📸 Screenshots

<p align="center">
  <img src="assets/screenshots/main-ui.png" alt="Mixotype main interface"/>
</p>

<p align="center">
  <img src="assets/screenshots/mixer.png" alt="Mixotype mixer window"/>
</p>

## 🚀 Getting started

> Windows is the primary platform, built with Visual Studio 2026 and CMake. JUCE 9 is vendored in this repo — no separate download needed.

```powershell
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Debug
```

**Other platforms (reference):**

```bash
# macOS
xcode-select --install
cmake -B build -G "Xcode"
cmake --build build --config Debug

# Linux (Ubuntu/Debian)
sudo apt install build-essential cmake ninja-build pkg-config libasound2-dev libx11-dev libxrandr-dev libxinerama-dev libxcursor-dev libxext-dev libxrender-dev libxi-dev libfreetype6-dev libfontconfig1-dev libcurl4-openssl-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Run `build/Mixotype_artefacts/Debug/Mixotype.exe`. On first launch the app scans your installed VST3 plugins — a one-time step. Then create a project, drag in your audio, and start mixing.

To bring an AI agent in, simply connect it to the app's live control server — the full interface manual and a sample session are in [src/ControlAPI/ControlApi.md](src/ControlAPI/ControlApi.md).

## 🔜 Roadmap

- Recording from audio inputs
- Automation curve shapes (beyond linear interpolation)
- MIDI recording and synthesis
- Cross-process shared-memory audio monitoring
- Event push notifications

## 📖 Documentation

| Doc | Contents |
|-----|----------|
| [docs/Agents.md](docs/Agents.md) | Development manual — project map, threading model, red lines, doc decision table |
| [src/Audio/AGENTS.md](src/Audio/AGENTS.md) | Audio engine — graph, graveyard, clip model, automation, render |
| [src/ControlAPI/ControlApi.md](src/ControlAPI/ControlApi.md) | AI control interface — protocol, error codes, full method reference |
| [src/App/ProjectFileFormat.md](src/App/ProjectFileFormat.md) | `.mxp` project file format |
| [src/UI/UiDesign.md](src/UI/UiDesign.md) | UI design spec — the single authority for all UI work |
| [docs/ProductIntroduction.md](docs/ProductIntroduction.md) | Product vision, pain points and use cases — non-technical |

## ⚖️ License

- The project is licensed under the **GNU Affero General Public License v3.0** — see [`LICENSE`](LICENSE).
- **JUCE** (vendored in `src/ThirdParty/JUCE/`) — dual-licensed (AGPLv3 / commercial); read its license before distributing binaries.
- **MiSans** (UI font) — free for commercial use; see `src/ThirdParty/Fonts/MiSans-LICENSE.txt`.
- **Logo** (`src/Assets/logo.png`) — original artwork of this project.
