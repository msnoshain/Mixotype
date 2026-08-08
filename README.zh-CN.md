# 🎛️ Mixotype — AI 原生混音工作站

[English](README.md) · [中文](README.zh-CN.md)

> 一款从底层为 **AI 自动混音**设计的数字音频工作站 🤖——AI agent 通过实时 JSON-RPC 控制接口像专业混音师一样操作混音，经环形缓冲实时监听混音结果形成"感知—行动闭环"，并与人类在**同一工程、共享撤销栈**上协作——人类保留最终控制权。🎵

<p align="center">
  <img src="logo.png" alt="Mixotype 图标" width="200"/>
</p>

---

## 🤖 项目简介

Mixotype 是一个研究导向的 DAW，其**第一类用户是 AI agent**。与在传统 DAW 上事后补充脚本不同，Mixotype 把每个功能域（轨道管理、插件参数、自动化曲线、工程文件、传输控制、音频监听）都通过实时可编程接口暴露出来，AI 可以：

- 👁️ **看**——感知工程状态（轨道、片段、插件、发送、自动化），
- 🔊 **听**——监听混音结果（经 lock-free 环形缓冲实时读取主输出），
- 🎚️ **动手**——像混音师一样操作（混音、路由、效果器、自动化——9 域 77 个 JSON-RPC 方法，TCP 端口 9832），
- 🤝 **协作**——与人类在同一工程上操作，共享撤销栈，互不覆盖。

人类在功能完整的图形界面中操作同一工程；AI 承担重复性技术工作，人类保留审美判断与最终控制权。

## 💡 背景与意义

混音是音乐制作中最耗时、最依赖经验积累的环节；一键式自动混音工具不可控、不可解释，而混音本质上是审美判断，是创作的一部分。同时，现有 DAW 的脚本接口是事后补充——脆弱、无法感知音频、不保证实时安全。Mixotype 的回答是：**AI 不替代混音师，而是与人在同一工作台上共事** 🧑‍🎤🤖：

| 痛点 | 现状 |
|------|------|
| 混音门槛高、成本高 | 专业混音耗时昂贵，独立音乐人望而却步 |
| 自动混音工具是黑盒 | 不可控、不可修改、不可解释；用户不信任黑盒 |
| AI 进不了现有 DAW | AI 需要"能看、能听、能动手、能协作"，现有脚本接口事后补充、脆弱 |
| 自动混音研究缺乏平台 | 研究需要可编程、可观测、可重复的实验环境 |

## 🧭 核心设计原则

1. **AI 是一等公民**——接口面从"AI 混音师完整工作流"倒推，契约先行（读写对称、枚举优先、聚合读取、参数契约显式）。
2. **感知—行动闭环**——AI 实时监听自己的混音结果并据此迭代，与"一次生成"的黑盒工具本质不同。
3. **人机同台**——共享撤销栈，AI 打底、人工精修，人类保留最终控制权。

## ✨ 已实现功能

### ⚡ 音频引擎

C++17，实时安全（lock-free 队列、原子快照、延迟回收）：

- 多轨混音、片段播放（增益/淡入淡出）、音量/声像/静音/独奏
- 编组轨道与灵活路由（输出目标或 `<None>`）、发送（推子前抽头、每发送独立音量/静音）
- **推子前/推子后双效果链**（master 总线本身即轨道，id `-1`，双链/自动化/序列化全部复用轨道基础设施）
- 全参数自动化（轨道 volume/pan/mute、双链插件参数、发送 volume/mute；链结构变更自动清理孤儿曲线）
- 循环播放、延迟补偿、离线渲染导出 WAV

### 🎚️ VST3 插件宿主

- 子进程后台扫描（SEH 保护 + XML 缓存 + dead man's pedal 黑名单）
- 加载、参数读写、旁路、链内排序、浮动编辑器窗口

### 🔌 Control API（JSON-RPC 2.0 over TCP，端口 9832）

- 9 域 77 方法：`project.*` `history.*` `transport.*` `track.*` `clip.*` `plugin.*` `automation.*` `audio.*` `system.*`
- 方法注册表分发：显式参数契约校验（`-32602`）+ 领域错误码（`-32000` 系）
- 同步修改自动进入**与 UI 共享的撤销栈**（人机互不覆盖）

### 📦 工程管理

- 工程目录模式：`Name.mxp` + `Audio/` 原始素材副本 + `Cache/` SRC 重采样缓存（哈希命名、自动失效）
- 保存/加载（.mxp XML v1.1）、快照式撤销/重做（60 步）、未保存提示
- 音频导入自动 SRC 到播放采样率；导出对话框（范围/位深/采样率）；设备采样率自动切换
- 欢迎页/无工程双状态（打开工程进入 DAW 布局）

### 🎨 UI

深色主题，全部样式 token 集中于 `MixotypeLookAndFeel`——改一处主题色即整体换肤：

- 编排视图（片段编辑、**dB 对数刻度**自动化包络线编辑、循环区、拖放导入）
- 混音台（110px 轨道条、pre/post 双链插槽、**dB 对数推子与电平表**、Master 条与普通条统一）
- 轨道列表、插件浏览器（三模式+搜索）、工具栏（JUCE 标准工具栏，模块可定制）、走带栏、全局快捷键
- ChromeWindow 自定义标题栏窗体（插件窗口/音频设置/新建与导出对话框）、欢迎页、MiSans 字体（运行目录资源、缺失回退系统字体）、产品图标（平台图标 + 运行时绘制副本）

## 🔜 尚未实现（路线图）

- **录音**（音频输入录制）
- **自动化曲线形状**（仅线性插值，无贝塞尔/平直段）
- **片段交叉淡化/分割**（移动/裁剪/复制/删除/增益/淡化已有；`clip.split` 契约已定案，引擎能力待实现）
- **跨进程共享内存音频监听**（当前为进程内环形缓冲；`audio.readBuffer` 为预留）
- **MIDI 录制/合成**
- 撤销粒度优化（当前为整工程快照——插件需重新实例化，大工程较慢）
- 事件推送（`system.subscribe`，v2 预留）

## 🛠️ 技术栈

C++17 · [JUCE 9](https://github.com/juce-framework/JUCE) · CMake · 主平台 Windows（MSVC / Visual Studio 2026），应用完全便携（持久化文件均位于程序目录）；macOS/Linux 可构建（见下）。

## ⚙️ 构建环境配置（Windows）

> **依赖**：Visual Studio 2026（"使用 C++ 的桌面开发"工作负载——MSVC、Windows 11 SDK 10.0.26100.0、CMake 工具）。**JUCE 9 已内置**于 `src/ThirdParty/JUCE/`——无需单独下载或修补。

```powershell
# 1. 配置（首次或 CMakeLists.txt 变更后）
cmake -B build -G "Visual Studio 18 2026" -A x64

# 2. 构建（Debug / Release）
cmake --build build --config Debug
cmake --build build --config Release
```

产物：`build/Mixotype_artefacts/Debug/Mixotype.exe`（构建后 `POST_BUILD` 自动把 `MiSans-*.ttf` 与 `logo.png` 复制到 exe 目录）。

若 CMake 不在 `PATH` 中，用完整路径调用，例如
`D:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`。

> **关于内置的 JUCE**：固定于某个 JUCE `master` 提交，已包含两处必要的本地修补（见 `docs/ARCHITECTURE.md` §8.6）：CMake 4.x 兼容修补（`COMPATIBILITY SameMajorVersion`）与退出期崩溃修补（`StoredMemoryFonts` 有意泄漏）。升级 JUCE 时替换 `src/ThirdParty/JUCE/` 后需重新应用这两处修补。

### 其他平台（参考）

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

## ▶️ 运行

1. 启动 `Mixotype.exe`（首次启动会执行插件扫描——开屏页显示进度；无缓存时扫描约 470 个 VST3 插件需数分钟，有超时防御）。
2. 在欢迎页（或 File 菜单）新建/打开工程。
3. 接入 AI agent：`socket.create_connection(("127.0.0.1", 9832))`，逐行发送换行分隔的 JSON-RPC 2.0 请求（完整接口手册与示例会话见 `docs/CONTROL_API.md`）。
4. 崩溃报告与日志写在 exe 目录下的 `crashes/`、`logs/`。

## 📁 目录结构

```
src/
├── App/            # 入口、应用装配、启动序列、工程管理
├── Audio/          # 实时音频引擎核心（引擎、轨道、图、自动化）
├── PluginHost/     # VST3 扫描与实例化
├── ControlAPI/     # JSON-RPC 层（传输、分发、methods/ 下 77 个方法）
├── UI/             # 界面（Common/ Windows/ Arrangement/ Mixer/ TrackList/ Browser/ Transport/）
├── Utils/          # 通用工具（lock-free 队列、环形缓冲、增益换算、崩溃捕获）
├── Assets/         # 自产资源（logo.png）
└── ThirdParty/     # 字体（MiSans，免费商用）+ 内置 JUCE 9
docs/               # 完整文档（见下）
```

## 📖 文档

| 文档 | 内容 |
|------|------|
| `docs/PRODUCT_INTRODUCTION.md` | 产品定位、痛点、应用价值（非开发者友好） |
| `docs/ARCHITECTURE.md` | 线程模型、关键机制（lock-free 队列、延迟回收、拓扑更新）、红线、已知限制 |
| `docs/CONTROL_API.md` | **Control API 设计与使用手册**（连接、协议、错误码、全部 77 个方法契约、示例会话） |
| `docs/PROJECT_FILE_FORMAT.md` | `.mxp` 工程文件格式规范 v1.1 |
| `docs/UI_DESIGN.md` | UI 设计规范（全部 UI 工作的唯一权威） |

## 📄 第三方组件与许可

- **JUCE**（内置 `src/ThirdParty/JUCE/`）：[juce-framework/JUCE](https://github.com/juce-framework/JUCE) —— 双许可（GPLv3 / 商业），分发二进制前请阅读其许可条款。
- **MiSans**（UI 字体，内置 `src/ThirdParty/Fonts/`）：北京小米移动软件有限公司，免费商用（许可见 `src/ThirdParty/Fonts/MiSans-LICENSE.txt`）。
- 产品图标 `src/Assets/logo.png` 为本项目自产。

> 项目自身暂未附带明确的 License；若计划复用代码，请先联系作者。
