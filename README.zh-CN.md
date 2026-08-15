# 🎛️ Mixotype — AI 原生混音工作站

[English](README.md) · [中文](README.zh-CN.md)

> 一款为 AI 混音时代打造的数字音频工作站。AI agent 通过实时控制接口像专业混音师一样操作混音，实时聆听结果并不断迭代，直到声音满意——而你始终掌控全局，与 AI 在同一工程上并肩工作。🎵

<p align="center">
  <img src="assets/logo.png" alt="Mixotype 图标" width="200"/>
</p>

---

## 🤖 Mixotype 是什么

Mixotype 是一款数字音频工作站，它的**第一类用户是 AI agent**。AI 不是事后为传统 DAW 补充的脚本层，而是这个工作站的"原生公民"——轨道、片段、插件、自动化、传输、工程文件、音频监听，每一个功能域都通过实时可编程接口暴露出来，AI agent 可以完成混音师能做的一切：

- 👁️ **能看**——随时感知工程状态：轨道、片段、插件、发送、自动化曲线；
- 🔊 **能听**——实时监听主输出，听到自己操作的结果；
- 🎚️ **能动手**——像真人混音师一样混音、路由、挂效果器、画自动化；
- 🤝 **能协作**——与你在同一工程、同一撤销历史上工作，互不覆盖。

理念很简单：混音是创作的一部分，不该交给无法解释的黑盒。Mixotype 是 AI 与人类共同混音的工作台。

## 💡 为什么需要它

混音是音乐制作中最耗时、最依赖经验积累的环节。一键式自动混音工具一直不好用，因为它们是黑盒——不可控、不可修改、不可解释，专业用户不会交出控制权；而现有 DAW 从诞生起就没打算让 AI 进来工作。

Mixotype 从根上回答这两个问题：给 AI 一个真实、可感知、实时的工作空间，同时把审美判断与最终控制权留给人类。

## ✨ 核心亮点

- 🎛️ **多轨混音引擎**——轨道、编组与灵活路由、发送效果链、全参数自动化，以及完整的片段编辑工具集：分割、交叉淡化、归一化、反向、增益包络、离线变速变调
- 🧩 **VST3 插件宿主**——加载常用效果器、调整参数、旁路、排序、浮动编辑器
- 🔌 **实时 AI 控制接口**——任何语言、任何框架的 AI 程序都能实时驱动整个混音台，无需改动产品内部
- 🔊 **实时音频监听**——AI 能听到自己的混音结果并据此迭代，形成"感知—行动"闭环
- 🧑‍🎤 **人机同台协作**——同一工程、同一撤销历史、两种工作方式，互不覆盖
- 📦 **工程管理**——便携工程目录、快照式撤销/重做、离线导出 WAV
- 🎨 **完整图形界面**——深色主题：编排视图、自适应 dB 对数刻度推子与电平表的混音台、插件浏览器、走带栏
- 🌐 **界面国际化**——内置简体中文翻译，运行时可即时切换语言

## 📸 界面预览

<p align="center">
  <img src="assets/screenshots/main-ui.png" alt="Mixotype 主界面"/>
</p>

<p align="center">
  <img src="assets/screenshots/mixer.png" alt="Mixotype 混音台窗口"/>
</p>

## 🚀 快速开始

> 主平台为 Windows，使用 Visual Studio 2026 与 CMake 构建。JUCE 9 已内置在仓库中，无需单独下载。

```powershell
cmake -B build -G "Visual Studio 18 2026" -A x64
cmake --build build --config Debug
```

**其他平台（参考）：**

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

运行 `build/Mixotype_artefacts/Debug/Mixotype.exe`。首次启动会自动扫描已安装的 VST3 插件，只需等待一次。随后新建工程、拖入音频，即可开始混音。

接入 AI：让 agent 连接应用的实时控制服务器，即可像混音师一样操作混音台——完整接口手册与示例会话见 [src/ControlAPI/ControlApi.md](src/ControlAPI/ControlApi.md)。

## 🔜 路线图

- 音频输入录制
- 自动化曲线形状（目前仅线性插值）
- MIDI 录制与合成
- 跨进程共享内存音频监听
- 事件推送通知

## 📖 文档

| 文档 | 内容 |
|------|------|
| [docs/Agents.md](docs/Agents.md) | 开发工作手册——项目地图、线程模型、红线、文档决策表 |
| [src/Audio/AGENTS.md](src/Audio/AGENTS.md) | 音频引擎——图、延迟回收、片段模型、自动化、渲染 |
| [src/ControlAPI/ControlApi.md](src/ControlAPI/ControlApi.md) | AI 控制接口——协议、错误码、全部方法参考 |
| [src/App/ProjectFileFormat.md](src/App/ProjectFileFormat.md) | `.mxp` 工程文件格式 |
| [src/UI/UiDesign.md](src/UI/UiDesign.md) | UI 设计规范——全部 UI 工作的唯一权威 |
| [docs/ProductIntroduction.md](docs/ProductIntroduction.md) | 产品定位、痛点与价值——非技术视角 |

## ⚖️ 许可

- **JUCE**（内置 `src/ThirdParty/JUCE/`）——双许可（AGPLv3 / 商业）；分发二进制前请阅读其许可条款。
- **MiSans**（UI 字体）——免费商用；许可见 `src/ThirdParty/Fonts/MiSans-LICENSE.txt`。
- **产品图标**（`src/Assets/logo.png`）——本项目自产。
- 本项目采用 **GNU Affero General Public License v3.0**——见 [`LICENSE`](LICENSE)。
